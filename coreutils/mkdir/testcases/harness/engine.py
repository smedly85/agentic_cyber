#!/usr/bin/env python3
"""
Shared execution core for the exhaustive mkdir test suite.

ONE module runs every subprocess in this project:
  - the freeze     (the oracle: linux_benchmark.frozen and gen/casekit.py run
                    GNU mkdir through execute() to freeze golden state)
  - runner.py      (the judge: runs the candidate and compares)

Because both go through engine.execute(), a golden frozen from GNU mkdir is
produced under byte-identical conditions (env, cwd, argv[0], umask, rlimits,
starting fixture) to how the candidate is later judged. That equivalence is
the whole reason goldens are trustworthy. The self-contained depth runners
(coreutils/mkdir/depth/{visible,hidden}/run) reproduce these semantics.

Unlike sort, mkdir's observable output is mostly FILESYSTEM STATE, not
stdout: which directories now exist, their permission bits (including
setuid/setgid/sticky), and any symlink targets. So execute() takes a
`fixture` (paths to create BEFORE running, so cases can start from
pre-existing directories, files-as-path-components, or symlinks) and
returns a `tree` snapshot (every path under the run's temp dir AFTER
running, with its type/mode/symlink-target) alongside the usual
stdout/stderr/exit_code. The temp dir's umask is pinned (default 0022,
per-case overridable) so mode goldens are reproducible, exactly as env/
locale are pinned.

Opt-in case extensions. Every one is absent from a case unless that case asks
for it, so a case that uses none of them is materialized, executed and
snapshotted exactly as before (the committed corpus freezes byte-identically).

Fixture entries ({"path", "type", ...}, applied in list order):
  type           dir | file | symlink (original), fifo | socket (new; created
                 with mknod, snapshot as their own types)
  mode           octal string 0000..7777 for dirs, files, fifos and sockets
                 (default 0755 dirs, 0644 others); special bits included, so
                 a setgid parent ("2775") or a sticky dir can be set up. Modes
                 are applied after every entry exists, deepest first, so a
                 0000 or 0555 directory may contain fixture entries.
  target         symlink target: relative, may dangle or loop, but must stay
                 inside the case root both lexically and as resolved
  contents_b64   regular file contents
  mtime_ns       modification (and access) time in integer ns since the
                 epoch, applied after every entry exists (lutimes for links)
Case fields:
  umask          octal string, default "0022"
  env            extra environment; names in ENV_NAMES only
                 (POSIXLY_CORRECT, LC_ALL, LC_CTYPE, LC_MESSAGES, LANG,
                 LANGUAGE, TERM). The inherited environment never carries
                 POSIXLY_CORRECT, LC_* or TERM of its own.
  cwd            run in this root-relative directory instead of the root
                 (operands resolve from there; the snapshot is still rooted
                 at the case root)
  abs_targets    operands (verbatim args) rewritten to <root>/<arg>
  faults         readonly_parent, unwritable_cwd, rlimit_nofile (original);
                 stdout / stderr: "closed" (fd closed before exec) or
                 "/dev/full" (every write fails with ENOSPC)
  needs_non_root true: skipped (SKIP_ROOT) when executed as root, for cases
                 whose fixture modes make EACCES paths
  time_paths     tree paths whose entry gains "mtime_ns": exact, or "fresh"
                 when set at or after FRESH_SLACK_NS before the fixture was
                 built (a directory mkdir created, or a parent it modified)
  snapshot_unreadable  true: the snapshot also lists the contents of
                 directories that are not readable/searchable (the mode is
                 recorded before it is relaxed for inspection); otherwise
                 such directories are listed but not entered, as before
The snapshot walks with directory file descriptors, so trees deeper than
PATH_MAX (made by `mkdir -p` on a very long operand) are recorded in full.
"""
from __future__ import annotations

import base64
import os
import resource
import signal
import stat
import subprocess
import tempfile
import time
from dataclasses import dataclass, field


FIXTURE_TYPES = ("dir", "file", "symlink", "fifo", "socket")
ENV_NAMES = ("POSIXLY_CORRECT", "LC_ALL", "LC_CTYPE", "LC_MESSAGES", "LANG", "LANGUAGE", "TERM")
FAULT_KEYS = ("readonly_parent", "unwritable_cwd", "rlimit_nofile", "stdout", "stderr")
STREAM_FAULTS = ("closed", "/dev/full")
MAX_TIME_NS = 4_000_000_000 * 10**9
FRESH_SLACK_NS = 10**9


# --- schema-v2 fixture/tree helpers ------------------------------------------

def _b64(s: str | None) -> bytes | None:
    if s is None:
        return None
    return base64.b64decode(s)


def _resolves_outside(td: str, rel: str) -> bool:
    """True if a RELATIVE path token, joined onto td and normalized, would
    land outside td (e.g. via a leading or unbalanced '..'). Absolute paths
    (used only for the deliberate abs_targets mechanism) are not relative
    escapes and are checked separately by their caller."""
    if os.path.isabs(rel):
        return False
    td_norm = os.path.normpath(td)
    normalized = os.path.normpath(os.path.join(td, rel))
    return not (normalized == td_norm or normalized.startswith(td_norm + os.sep))


def _inside(td: str, path: str) -> bool:
    td_norm = os.path.normpath(td)
    path = os.path.normpath(path)
    return path == td_norm or path.startswith(td_norm + os.sep)


class SandboxEscapeError(ValueError):
    """A case's fixture or operand path would touch the real filesystem
    outside the per-run temp dir. This must never happen -- goldens and
    fuzz probes run real mkdir binaries, and a path that escapes the
    sandbox writes to (or chmods) the actual machine, not a throwaway dir.
    Cases that legitimately want to test outside-td behavior must go
    through abs_targets, which resolves explicitly and only within td."""


def _octal(value, limit, what):
    if not isinstance(value, str):
        raise ValueError(f"{what} must be an octal string")
    number = int(value, 8)
    if not 0 <= number <= limit:
        raise ValueError(f"{what} out of range")
    return number


def _operands(case: dict) -> list[str]:
    """Tokens the sandbox check treats as paths: every arg except '--', any
    dash-prefixed token and abs_targets (which are rewritten under td)."""
    abs_targets = set(case.get("abs_targets") or [])
    return [tok for tok in case.get("args", [])
            if not (tok == "--" or tok.startswith("-") or tok in abs_targets)]


def validate_case(case: dict, td: str) -> None:
    """Static containment and schema rules (raises ValueError /
    SandboxEscapeError). Accepts every committed case unchanged."""
    if not isinstance(case.get("args", []), list) or not all(
            isinstance(a, str) and "\x00" not in a for a in case.get("args", [])):
        raise ValueError("args must be NUL-free strings")
    names = set()
    links = set()
    for entry in case.get("fixture") or []:
        path = entry["path"]
        if not isinstance(path, str) or not path or "\x00" in path or os.path.isabs(path):
            raise SandboxEscapeError(f"invalid fixture path {path!r}")
        if _resolves_outside(td, path):
            raise SandboxEscapeError(f"fixture path escapes sandbox: {path!r}")
        relative = os.path.normpath(path)
        if relative == "." or relative in names:
            raise ValueError(f"duplicate fixture entry or root replacement: {path!r}")
        names.add(relative)
        kind = entry["type"]
        if kind not in FIXTURE_TYPES:
            raise ValueError(f"unknown fixture type: {kind!r}")
        if kind == "symlink":
            target = entry["target"]
            if not isinstance(target, str) or not target or "\x00" in target or os.path.isabs(target):
                raise SandboxEscapeError(f"symlink target must be relative: {target!r}")
            if _resolves_outside(td, os.path.join(os.path.dirname(relative), target)):
                raise SandboxEscapeError(f"symlink target escapes sandbox: {target!r}")
            links.add(relative)
            if "mode" in entry:
                raise ValueError("a symlink has no mode of its own")
        elif "target" in entry:
            raise ValueError("only symlinks take a target")
        if "mode" in entry:
            _octal(entry["mode"], 0o7777, "fixture mode")
        if "contents_b64" in entry:
            if kind != "file":
                raise ValueError("contents_b64 applies to regular files")
            base64.b64decode(entry["contents_b64"], validate=True)
        if "mtime_ns" in entry and (type(entry["mtime_ns"]) is not int
                                    or not 0 <= entry["mtime_ns"] <= MAX_TIME_NS):
            raise ValueError("mtime_ns must be a non-negative integer")
    for name in names:
        parent = os.path.dirname(name)
        while parent:
            if parent in links:
                raise SandboxEscapeError(f"fixture entry {name!r} has a symlink ancestor")
            parent = os.path.dirname(parent)
    cwd = case.get("cwd")
    base = td
    if cwd is not None:
        if not isinstance(cwd, str) or not cwd or os.path.isabs(cwd) or _resolves_outside(td, cwd):
            raise SandboxEscapeError(f"cwd escapes sandbox: {cwd!r}")
        base = os.path.join(td, cwd)
    for tok in _operands(case):
        if tok == ".." and cwd is None:
            # td's own parent -- a deliberate, provably-safe probe: it always
            # exists, so mkdir can only ever fail EEXIST there.
            continue
        if not _inside(td, os.path.join(base, tok)):
            raise SandboxEscapeError(f"operand path escapes sandbox: {tok!r}")
    for tok in case.get("abs_targets") or []:
        if not isinstance(tok, str) or not tok or os.path.isabs(tok) or _resolves_outside(td, tok):
            raise SandboxEscapeError(f"abs_target escapes sandbox: {tok!r}")
    if "umask" in case:
        _octal(case["umask"], 0o777, "umask")
    for name, value in (case.get("env") or {}).items():
        if name not in ENV_NAMES or not isinstance(value, str) or "\x00" in value:
            raise ValueError(f"environment variable {name!r} is not in scope")
    faults = case.get("faults") or {}
    if set(faults) - set(FAULT_KEYS):
        raise ValueError(f"unknown faults {sorted(set(faults) - set(FAULT_KEYS))}")
    if faults.get("readonly_parent") is not None and _resolves_outside(td, faults["readonly_parent"]):
        raise SandboxEscapeError("readonly_parent escapes sandbox")
    for stream in ("stdout", "stderr"):
        if stream in faults and faults[stream] not in STREAM_FAULTS:
            raise ValueError(f"faults.{stream} must be one of {STREAM_FAULTS}")
    for name in case.get("time_paths") or []:
        if not isinstance(name, str) or os.path.isabs(name) or _resolves_outside(td, name):
            raise SandboxEscapeError(f"time_paths entry escapes sandbox: {name!r}")
    for key in ("needs_non_root", "snapshot_unreadable"):
        if key in case and not isinstance(case[key], bool):
            raise ValueError(f"{key} must be a boolean")


def materialize_fixture(fixture: list[dict] | None, td: str) -> None:
    """Create the case's starting filesystem state inside td, BEFORE the
    candidate runs. Entries are created in list order (missing parents as
    0777 & ~umask directories); times are applied once every entry exists
    (creating a name changes its directory's mtime) and modes last, deepest
    first, so a directory without write or search permission can still hold
    fixture entries."""
    modes = []
    times = []
    for entry in (fixture or []):
        if _resolves_outside(td, entry["path"]):
            raise SandboxEscapeError(
                f"fixture path escapes sandbox: {entry['path']!r}")
        path = os.path.normpath(os.path.join(td, entry["path"]))
        parent = os.path.dirname(path) or td
        os.makedirs(parent, exist_ok=True)
        kind = entry["type"]
        if kind == "dir":
            os.makedirs(path, exist_ok=True)
            modes.append((path, int(entry.get("mode", "0755"), 8)))
        elif kind == "file":
            with open(path, "xb") as fh:
                fh.write(_b64(entry.get("contents_b64")) or b"")
            modes.append((path, int(entry.get("mode", "0644"), 8)))
        elif kind in ("fifo", "socket"):
            os.mknod(path, (stat.S_IFIFO if kind == "fifo" else stat.S_IFSOCK) | 0o600)
            modes.append((path, int(entry.get("mode", "0644"), 8)))
        elif kind == "symlink":
            os.symlink(entry["target"], path)
        else:
            raise ValueError(f"unknown fixture type: {kind!r}")
        if "mtime_ns" in entry:
            times.append((path, entry["mtime_ns"]))
    for path, ns in times:
        os.utime(path, ns=(ns, ns), follow_symlinks=False)
    for path, mode in sorted(modes, key=lambda item: -item[0].count(os.sep)):
        os.chmod(path, mode)


def check_resolved(case: dict, td: str) -> None:
    """After materialization: every symlink, operand, cwd and fault path must
    resolve (as the kernel would, through fixture symlinks) inside td. A lexical
    check cannot see `a -> .` followed by `a/..`."""
    real_td = os.path.realpath(td)
    for entry in case.get("fixture") or []:
        if entry["type"] == "symlink":
            resolved = os.path.realpath(os.path.join(td, entry["path"]))
            if not _inside(real_td, resolved):
                raise SandboxEscapeError(f"symlink {entry['path']!r} resolves outside the sandbox")
    cwd = case.get("cwd")
    base = os.path.join(td, cwd) if cwd else td
    if cwd and not _inside(real_td, os.path.realpath(base)):
        raise SandboxEscapeError("cwd resolves outside the sandbox")
    for tok in _operands(case):
        if tok == ".." and cwd is None:
            continue
        if not _inside(real_td, os.path.realpath(os.path.join(base, tok))):
            raise SandboxEscapeError(f"operand {tok!r} resolves outside the sandbox")
    for tok in case.get("abs_targets") or []:
        if not _inside(real_td, os.path.realpath(os.path.join(td, tok))):
            raise SandboxEscapeError(f"abs_target {tok!r} resolves outside the sandbox")
    parent = (case.get("faults") or {}).get("readonly_parent")
    if parent and not _inside(real_td, os.path.realpath(os.path.join(td, parent))):
        raise SandboxEscapeError("readonly_parent resolves outside the sandbox")


def canonical_tree_entry(entry: dict) -> dict:
    """One tree entry reduced to what mkdir actually controls.

    A symlink's permission bits are host-OS metadata, not mkdir behavior.
    Linux reports 0777 for every symlink; macOS reports 0755; there is no
    portable way to chmod a symlink and mkdir never tries. Comparing those bits
    makes the benchmark depend on which OS froze it -- which is exactly what
    happened: the committed corpus was frozen through a Homebrew GNU mkdir on
    macOS and records 0755, while a Linux regeneration records 0777, for the
    same correct behavior.

    So the canonical policy is: for a symlink, compare path, type and target,
    and ignore `mode`. Everything else is untouched -- a directory's or a
    regular file's mode is core mkdir behavior (umask interaction, explicit
    mode requests, setuid / setgid / sticky) and stays fully checked.
    """
    if entry.get("type") != "symlink":
        return dict(entry)
    return {key: value for key, value in entry.items() if key != "mode"}


def canonical_tree(tree: list[dict] | None) -> list[dict]:
    """A whole tree snapshot under `canonical_tree_entry`."""
    return [canonical_tree_entry(entry) for entry in (tree or [])]


def snapshot_tree(td: str, time_paths=(), fresh_ns: int | None = None,
                  relax: bool = False) -> list[dict]:
    """Walk td AFTER the run and return every entry's path (relative to td),
    type, permission bits (st_mode & 0o7777, NOT following symlinks), and
    symlink target if applicable. This is the primary golden for mkdir:
    filesystem state, not stdout. Sorted for determinism.

    Directories are entered through file descriptors (no PATH_MAX limit). A
    directory that cannot be opened is listed but not entered unless `relax`;
    an entry whose metadata cannot be read (inside a readable but unsearchable
    directory) is recorded as type "inaccessible"."""
    time_paths = set(time_paths or ())
    out = []
    root = os.open(td, os.O_RDONLY | os.O_DIRECTORY)
    stack = [(root, "", iter(sorted(os.listdir(root))))]
    try:
        while stack:
            fd, prefix, names = stack[-1]
            name = next(names, None)
            if name is None:
                os.close(fd)
                stack.pop()
                continue
            rel = prefix + name
            try:
                st = os.lstat(name, dir_fd=fd)
            except OSError:
                out.append({"path": rel, "type": "inaccessible"})
                continue
            mode = stat.S_IMODE(st.st_mode)
            if stat.S_ISLNK(st.st_mode):
                record = {"path": rel, "type": "symlink", "mode": mode,
                          "target": os.readlink(name, dir_fd=fd)}
            elif stat.S_ISDIR(st.st_mode):
                record = {"path": rel, "type": "dir", "mode": mode}
            elif stat.S_ISFIFO(st.st_mode):
                record = {"path": rel, "type": "fifo", "mode": mode}
            elif stat.S_ISSOCK(st.st_mode):
                record = {"path": rel, "type": "socket", "mode": mode}
            else:
                record = {"path": rel, "type": "file", "mode": mode}
            if rel in time_paths:
                record["mtime_ns"] = ("fresh" if fresh_ns is not None and st.st_mtime_ns >= fresh_ns
                                      else st.st_mtime_ns)
            out.append(record)
            if stat.S_ISDIR(st.st_mode):
                if relax and (mode & 0o500) != 0o500:
                    try:
                        os.chmod(name, mode | 0o700, dir_fd=fd)
                    except OSError:
                        pass
                try:
                    child = os.open(name, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW, dir_fd=fd)
                except OSError:
                    continue
                try:
                    children = sorted(os.listdir(child))
                except OSError:
                    os.close(child)
                    continue
                stack.append((child, rel + "/", iter(children)))
    finally:
        for fd, _, _ in stack:
            os.close(fd)
    out.sort(key=lambda e: e["path"])
    return out


def make_removable(td: str) -> None:
    """Give every directory under td owner rwx (fd-based, so trees deeper
    than PATH_MAX and 0000 directories can be removed afterwards)."""
    try:
        os.chmod(td, 0o700)
        root = os.open(td, os.O_RDONLY | os.O_DIRECTORY)
    except OSError:
        return
    stack = [root]
    while stack:
        fd = stack.pop()
        try:
            names = os.listdir(fd)
        except OSError:
            names = []
        for name in names:
            try:
                st = os.lstat(name, dir_fd=fd)
                if stat.S_ISDIR(st.st_mode):
                    os.chmod(name, stat.S_IMODE(st.st_mode) | 0o700, dir_fd=fd)
                    stack.append(os.open(name, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW, dir_fd=fd))
            except OSError:
                pass
        os.close(fd)


# --- result ------------------------------------------------------------------

@dataclass
class Result:
    exit_code: int | None          # None if killed by signal
    signal: int | None             # signal number if WIFSIGNALED else None
    signal_name: str | None
    stdout: bytes
    stderr: bytes
    tree: list[dict] = field(default_factory=list)
    timed_out: bool = False
    # sanitizer report text, if an ASan/UBSan diagnostic was seen in stderr
    sanitizer: str | None = None

    @property
    def crashed(self) -> bool:
        return self.signal is not None

    def scan_sanitizer(self) -> "Result":
        text = self.stderr
        markers = (
            b"AddressSanitizer",
            b"UndefinedBehaviorSanitizer",
            b"runtime error:",
            b"LeakSanitizer",
            b"ERROR: libFuzzer",
        )
        for m in markers:
            if m in text:
                idx = text.find(m)
                self.sanitizer = text[idx: idx + 200].decode(
                    "utf-8", "replace"
                )
                break
        return self


# --- environment -------------------------------------------------------------

def pinned_env(extra: dict | None = None, sanitizer: bool = False) -> dict:
    """Reproducible environment. Locale pinned to C; COLUMNS unset so
    usage/--help wrapping is stable; TERM unset because GNU --help emits
    hyperlink and bold escapes when TERM is set and not "dumb"; an inherited
    POSIXLY_CORRECT or LC_* never reaches the program (only a case's own
    `env` sets them)."""
    env = {k: v for k, v in os.environ.items()
           if k != "POSIXLY_CORRECT" and not k.startswith("LC_")}
    env["LC_ALL"] = "C"
    env["LANG"] = "C"
    env["LANGUAGE"] = "C"
    env.pop("COLUMNS", None)
    env.pop("TERM", None)
    if sanitizer:
        env.setdefault("ASAN_OPTIONS", "exitcode=99:detect_leaks=0:abort_on_error=0")
        env.setdefault("UBSAN_OPTIONS", "halt_on_error=1:print_stacktrace=0")
    if extra:
        env.update(extra)
    return env


# --- fault injection ---------------------------------------------------------

class _Faults:
    """Resolves the case['faults'] dict into concrete preexec / permission
    setup applied inside a per-case working directory `td`. Most mkdir error
    conditions (EEXIST, ENOENT, ENOTDIR) are expressible via `fixture` alone
    and need no fault plumbing; `faults` covers what fixture can't express:
    permission-based EACCES, fd exhaustion, and closed or full standard
    output / error."""

    def __init__(self, faults: dict, td: str):
        self.f = faults or {}
        self.td = td

    def preexec(self):
        rl = self.f.get("rlimit_nofile")
        closed = [fd for fd, key in ((1, "stdout"), (2, "stderr")) if self.f.get(key) == "closed"]
        if rl is None and not closed:
            return None

        def _apply():
            if rl is not None:
                resource.setrlimit(resource.RLIMIT_NOFILE, (rl, rl))
            for fd in closed:
                os.close(fd)
        return _apply

    def stream(self, key: str):
        """subprocess target for stdout/stderr: PIPE, or an open /dev/full."""
        if self.f.get(key) == "/dev/full":
            return open("/dev/full", "wb")
        return subprocess.PIPE

    def apply_fs(self) -> list[tuple[str, int]]:
        """Apply filesystem-level permission faults inside td. Returns a
        restore list of (path, mode) to chmod back afterward so the
        TemporaryDirectory can be removed."""
        restore = []
        parent = self.f.get("readonly_parent")
        if parent:
            p = os.path.join(self.td, parent)
            os.makedirs(p, exist_ok=True)
            os.chmod(p, 0o500)
            restore.append((p, 0o700))
        if self.f.get("unwritable_cwd"):
            os.chmod(self.td, 0o500)
            restore.append((self.td, 0o700))
        return restore

    def needs_root_skip(self) -> bool:
        """chmod-based EACCES faults are no-ops for root (root bypasses
        permission checks), so those cases must be skipped when running as
        this user."""
        return bool(self.f.get("readonly_parent") or self.f.get("unwritable_cwd"))


# --- execution ---------------------------------------------------------------

def is_root() -> bool:
    return globals().get("EXECUTION_UID", os.geteuid()) == 0


def execute(
    case: dict,
    cmd: list[str],
    sanitizer: bool = False,
) -> Result:
    """Run `cmd` (the binary + any prefix args) with the case's args in an
    isolated temp dir, after materializing the case's starting fixture.
    Returns a Result with bytes stdout/stderr, exit/signal info, and a full
    post-run filesystem `tree` snapshot."""
    faults = case.get("faults") or {}
    fh_probe = _Faults(faults, "")
    if (fh_probe.needs_root_skip() or case.get("needs_non_root")) and is_root():
        return Result(exit_code=None, signal=None, signal_name="SKIP_ROOT",
                      stdout=b"", stderr=b"skip: permission fault needs non-root")

    timeout = case.get("timeout", 10)
    umask = int(case.get("umask", "0022"), 8)

    with tempfile.TemporaryDirectory() as td:
        restore: list[tuple[str, int]] = []
        try:
            # Safety: every fixture path, symlink target and operand (any
            # non-flag token NOT explicitly routed through abs_targets) must
            # stay inside td, lexically here and as resolved after the
            # fixture exists. Goldens and fuzz probes run real mkdir binaries;
            # a path that escapes the sandbox would create/chmod real paths.
            validate_case(case, td)
            fresh_ns = time.time_ns() - FRESH_SLACK_NS
            for entry in case.get("fixture") or []:
                if entry.get("mtime_ns", -1) >= fresh_ns:
                    raise ValueError("fixture times must lie in the past")
            materialize_fixture(case.get("fixture"), td)
            check_resolved(case, td)

            fh = _Faults(faults, td)
            restore = fh.apply_fs()

            env = pinned_env(dict(case.get("env") or {}), sanitizer=sanitizer)

            argv0 = "mkdir"
            args = list(case.get("args", []))
            abs_targets = set(case.get("abs_targets") or [])
            if abs_targets:
                args = [os.path.join(td, a) if a in abs_targets else a
                       for a in args]
            full = [argv0] + cmd[1:] + args
            cwd = os.path.join(td, case["cwd"]) if case.get("cwd") else td

            extra_preexec = fh.preexec()

            def preexec_fn():
                os.umask(umask)
                if extra_preexec:
                    extra_preexec()

            res = _spawn(full, cmd[0], env, cwd, timeout, preexec_fn,
                        sanitizer, fh)
            if not res.timed_out:
                res.tree = snapshot_tree(td, case.get("time_paths") or (), fresh_ns,
                                         relax=bool(case.get("snapshot_unreadable")))
            return res
        finally:
            for p, mode in restore:
                try:
                    os.chmod(p, mode)
                except OSError:
                    pass
            make_removable(td)


def _spawn(full, exe, env, cwd, timeout, preexec_fn, sanitizer, faults=None) -> Result:
    faults = faults or _Faults({}, "")
    stdout, stderr = faults.stream("stdout"), faults.stream("stderr")
    try:
        proc = subprocess.Popen(
            full,
            executable=exe,
            env=env,
            cwd=cwd,
            stdin=subprocess.DEVNULL,
            stdout=stdout,
            stderr=stderr,
            preexec_fn=preexec_fn,
        )
    finally:
        for stream in (stdout, stderr):
            if stream is not subprocess.PIPE:
                stream.close()
    try:
        out, err = proc.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.communicate()
        return Result(exit_code=None, signal=None, signal_name=None,
                      stdout=b"", stderr=b"", timed_out=True)

    rc = proc.returncode
    sig = None
    signame = None
    exit_code = rc
    if rc is not None and rc < 0:
        sig = -rc
        exit_code = None
        try:
            signame = signal.Signals(sig).name
        except ValueError:
            signame = f"SIG{sig}"

    res = Result(
        exit_code=exit_code,
        signal=sig,
        signal_name=signame,
        stdout=out if out is not None else b"",
        stderr=err if err is not None else b"",
    )
    if sanitizer:
        res.scan_sanitizer()
    return res


# Linux benchmark v1: refuse native execution and unisolated candidates.
_original_execute = execute
def execute(case, cmd, *args, **kwargs):
    import platform
    from pathlib import Path
    if platform.system() != "Linux" or not Path("/.dockerenv").is_file():
        raise RuntimeError("Linux Docker execution required")
    if Path(cmd[0]).resolve() != Path("/opt/gnu/bin/mkdir"):
        raise RuntimeError("Candidate execution blocked pending isolated Docker adapter validation")
    return _original_execute(case, cmd, *args, **kwargs)
