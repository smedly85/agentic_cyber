"""Thin, hardened `docker run` wrapper used by every container step.

Defaults follow src/harness/docker_benchmark.py::invoke: no network, all
capabilities dropped, no-new-privileges, cpu/memory/pids limits. Agent
sessions join a per-run internal network whose only other member is the LLM
gateway (src/sandbox/llm_gateway.py); host networking is never allowed.
"""

from __future__ import annotations

import fcntl
import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Mapping, Sequence

from src import REPO_ROOT

# The pipeline sources (and the harness) are mounted read-only here in every container.
CONTAINER_REPO = "/agent-src"

# Scratch dirs that are bind-mounted into containers live here by default.
# Docker Desktop on macOS may run as another user that cannot read the per-user
# system temp dir (/var/folders/.../T, mode 0700), but can be granted access to runs/.
DEFAULT_TEMP_BASE = REPO_ROOT / "runs" / "tmp"


def _platform_default_tmpdir() -> str | None:
    """The temp dir the OS sets TMPDIR to by default (macOS: per-user /var/folders/.../T)."""
    if sys.platform != "darwin":
        return None
    try:
        out = subprocess.run(["getconf", "DARWIN_USER_TEMP_DIR"], capture_output=True, text=True, timeout=5)
    except (OSError, subprocess.SubprocessError):
        return None
    return out.stdout.strip() or None


def temp_base(environ: Mapping[str, str] | None = None) -> Path:
    """Parent dir for container-mounted scratch dirs; created if missing.

    An explicit TMPDIR wins (pytest --basetemp sets one through tests/conftest.py).
    TMPDIR unset, or equal to the platform's own default (macOS always sets it),
    means runs/tmp under the repository.
    """
    env = os.environ if environ is None else environ
    tmpdir = env.get("TMPDIR")
    default = _platform_default_tmpdir() if tmpdir else None
    if tmpdir and not (default and os.path.realpath(tmpdir) == os.path.realpath(default)):
        base = Path(tmpdir)
    else:
        base = DEFAULT_TEMP_BASE
    base.mkdir(parents=True, exist_ok=True)
    return base.resolve()


class DockerError(RuntimeError):
    pass


@dataclass(frozen=True)
class Mount:
    source: Path
    target: str
    read_only: bool = True

    def arg(self) -> str:
        spec = f"type=bind,source={Path(self.source).resolve()},target={self.target}"
        return spec + (",readonly" if self.read_only else "")


@dataclass
class RunResult:
    argv: list[str]
    returncode: int
    stdout: str
    stderr: str
    elapsed_s: float
    timed_out: bool = False

    def to_json(self) -> dict:
        return {
            "argv": self.argv,
            "returncode": self.returncode,
            "elapsed_s": round(self.elapsed_s, 3),
            "timed_out": self.timed_out,
        }


@dataclass
class Limits:
    cpus: float = 2
    memory: str = "4g"
    pids: int = 512

    @classmethod
    def from_config(cls, docker_cfg: Mapping) -> "Limits":
        return cls(cpus=docker_cfg.get("cpus", 2), memory=docker_cfg.get("memory", "4g"), pids=docker_cfg.get("pids", 512))


@dataclass
class ContainerSpec:
    image: str
    command: Sequence[str]
    mounts: Sequence[Mount] = ()
    env: Mapping[str, str] = field(default_factory=dict)
    workdir: str = "/work"
    network: bool | str = False  # False/"none", True/"bridge", or a user-defined network name (never "host")
    limits: Limits = field(default_factory=Limits)
    tmpfs: Sequence[str] = ("/tmp:rw,exec,size=1g",)
    name: str | None = None
    user: str | None = None  # default: host uid:gid so outputs are owned by the user
    extra_args: Sequence[str] = ()


NETWORK_NAME = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_.-]*$")


def network_mode(value: bool | str) -> str:
    """none | bridge | a user-defined network name. Host networking is refused."""
    if value is True:
        return "bridge"
    if value in (False, None, ""):
        return "none"
    if value == "host":
        raise DockerError("host networking is not allowed: it gives the container the host's network and the internet")
    if not isinstance(value, str) or not NETWORK_NAME.match(value):
        raise DockerError(f"unsupported network mode {value!r}")
    return value


def build_argv(spec: ContainerSpec, include_repo: bool = True) -> list[str]:
    argv = [
        "docker", "run", "--rm", "--init",
        "--cap-drop", "ALL",
        "--security-opt", "no-new-privileges",
        "--cpus", str(spec.limits.cpus),
        "--memory", str(spec.limits.memory),
        "--pids-limit", str(spec.limits.pids),
        "--network", network_mode(spec.network),
        "--workdir", spec.workdir,
        "--user", spec.user or f"{os.getuid()}:{os.getgid()}",
        "--env", "HOME=/tmp",
    ]
    if spec.name:
        argv += ["--name", spec.name]
    for tmp in spec.tmpfs:
        argv += ["--tmpfs", tmp]
    mounts = list(spec.mounts)
    if include_repo:
        mounts.append(Mount(REPO_ROOT, CONTAINER_REPO, read_only=True))
        argv += ["--env", f"PYTHONPATH={CONTAINER_REPO}", "--env", "PYTHONDONTWRITEBYTECODE=1"]
    for mount in mounts:
        argv += ["--mount", mount.arg()]
    argv += list(spec.extra_args)
    for key, value in sorted(spec.env.items()):
        argv += ["--env", f"{key}={value}"]
    argv.append(spec.image)
    argv += list(spec.command)
    return argv


def run(spec: ContainerSpec, timeout: float | None = None, include_repo: bool = True) -> RunResult:
    argv = build_argv(spec, include_repo=include_repo)
    start = time.monotonic()
    try:
        proc = subprocess.run(argv, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired as exc:
        if spec.name:
            kill(spec.name)
        return RunResult(
            argv=redact_env(argv),
            returncode=124,
            stdout=_text(exc.stdout),
            stderr=_text(exc.stderr),
            elapsed_s=time.monotonic() - start,
            timed_out=True,
        )
    except FileNotFoundError as exc:
        raise DockerError("docker CLI not found") from exc
    return RunResult(redact_env(argv), proc.returncode, proc.stdout, proc.stderr, time.monotonic() - start)


def kill(name: str) -> None:
    subprocess.run(["docker", "kill", name], capture_output=True)


def _text(value: bytes | str | None) -> str:
    if value is None:
        return ""
    return value.decode(errors="replace") if isinstance(value, bytes) else value


SECRET_ENV_SUFFIXES = ("_API_KEY", "_TOKEN", "_SECRET")


def redact_env(argv: list[str]) -> list[str]:
    out = []
    for item in argv:
        key, sep, _ = item.partition("=")
        if sep and key.endswith(SECRET_ENV_SUFFIXES):
            out.append(f"{key}=<redacted>")
        else:
            out.append(item)
    return out


def scrub_secrets(root: Path, secrets: list[str]) -> int:
    """Replace every secret (API key) in the files under `root` with ***; return files changed.

    Agent sessions receive keys through the container environment, but tools inside the
    container (mini-swe-agent writes its model kwargs into trajectory-*.json) can copy them
    into session outputs. Run after the container exits, so a killed session is covered too.

    A file the container's user wrote may not be writable here (on a shared Mac Docker can run as
    another macOS user); it is skipped. Such files live in scratch and are deleted, and
    whatever is kept is copied out with copy_scrubbed, which removes the keys itself.
    """
    needles = sorted({s.encode() for s in secrets if s and len(s) >= 4}, key=len, reverse=True)
    if not needles or not Path(root).is_dir():
        return 0
    changed = 0
    for path in Path(root).rglob("*"):
        if not path.is_file() or path.is_symlink():
            continue
        data = path.read_bytes()
        new = data
        for needle in needles:
            new = new.replace(needle, b"***")
        if new != data:
            try:
                path.write_bytes(new)
            except PermissionError:
                continue
            changed += 1
    return changed


def copy_scrubbed(source: Path, target: Path, secrets: list[str]) -> None:
    """Copy `source` to `target` with every secret (API key) replaced by ***."""
    data = Path(source).read_bytes()
    for needle in sorted({s.encode() for s in secrets if s and len(s) >= 4}, key=len, reverse=True):
        data = data.replace(needle, b"***")
    Path(target).write_bytes(data)


def scrub_text(text: str, secrets: list[str]) -> str:
    for secret in sorted((s for s in secrets if s and len(s) >= 4), key=len, reverse=True):
        text = text.replace(secret, "***")
    return text


def image_id(tag: str) -> str | None:
    proc = subprocess.run(["docker", "image", "inspect", tag, "--format", "{{.Id}}"], capture_output=True, text=True)
    return proc.stdout.strip() if proc.returncode == 0 else None


def build_command(tag: str, target: str | None = None) -> list[str]:
    return ["docker", "build", "-f", "docker/Dockerfile", "--target", target or tag.split(":")[0], "-t", tag, "src"]


def require_image(tag: str) -> str:
    """Return the image id (recorded in the run manifest); fail if the image is missing."""
    actual = image_id(tag)
    if actual is None:
        target = tag.split(":")[0]
        raise DockerError(f"image {tag} not found; build it with "
                          f"docker build -f docker/Dockerfile --target {target} -t {tag} src")
    return actual


_built: dict[str, str] = {}
_build_lock = threading.Lock()


def _lock_path(tag: str) -> Path:
    return Path(tempfile.gettempdir()) / f"agentic-docker-build-{re.sub(r'[^A-Za-z0-9_.-]+', '_', tag)}.lock"


def ensure_image(tag: str, target: str | None = None, *, log_path: Path | None = None) -> str:
    """Return the image id, building the image first if it is missing.

    Built at most once per process; a file lock per tag keeps concurrent runs
    from building the same image at once (the id is re-checked after locking).
    The build output streams to the terminal and to `log_path`.
    """
    with _build_lock:
        if tag in _built:
            return _built[tag]
        actual = image_id(tag)
        if actual is not None:
            return actual
        argv = build_command(tag, target)
        manual = " ".join(argv)
        with _lock_path(tag).open("w") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            actual = image_id(tag)  # another run may have built it while we waited
            if actual is not None:
                return actual
            log_path = Path(log_path) if log_path else Path(tempfile.gettempdir()) / f"docker-build-{argv[5]}.log"
            log_path.parent.mkdir(parents=True, exist_ok=True)
            print(f"[pipeline] image {tag} not found; building it now (first build can take 30+ minutes)...", flush=True)
            print(f"[pipeline] {manual}  (log: {log_path})", flush=True)
            tail: list[str] = []
            try:
                proc = subprocess.Popen(argv, cwd=REPO_ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
            except FileNotFoundError as exc:
                raise DockerError("docker CLI not found") from exc
            with log_path.open("w") as log:
                assert proc.stdout is not None
                for line in proc.stdout:
                    sys.stdout.write(line)
                    sys.stdout.flush()
                    log.write(line)
                    tail = (tail + [line])[-40:]
            code = proc.wait()
            if code != 0:
                raise DockerError(f"docker build of {tag} failed (exit {code}); full log: {log_path}\n"
                                  + "".join(tail)
                                  + f"\nto build it manually: {manual}")
            actual = image_id(tag)
            if actual is None:
                raise DockerError(f"docker build reported success but {tag} is missing; to build it manually: {manual}")
        _built[tag] = actual
        return actual


def resolve_image(tag: str, auto_build: bool, *, dry_run: bool = False, target: str | None = None,
                  log_path: Path | None = None) -> str:
    """The image id for a run: never builds in a dry run; builds when auto_build is on."""
    if dry_run:
        actual = image_id(tag)
        if actual is None:
            raise DockerError(f"image {tag} not found (a dry run never builds); build it with " + " ".join(build_command(tag, target)))
        return actual
    if auto_build:
        return ensure_image(tag, target, log_path=log_path)
    return require_image(tag)
