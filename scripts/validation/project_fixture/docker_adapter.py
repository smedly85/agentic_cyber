"""Docker-only adapter for the deterministic controller fixture."""
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import uuid

from project_tree import files

LOCK = Path(__file__).resolve().parents[3] / "docker/linux-utilities/lock-amd64.json"


def container(image, options, command, **kwargs):
    name = "project-fixture-" + uuid.uuid4().hex
    args = ["docker", "run", "--rm", "--pull=never", "--platform", "linux/amd64",
            "--name", name, "--network", "none", "--cap-drop", "ALL",
            "--security-opt", "no-new-privileges", "--read-only", "--user", "65534:65534",
            "--pids-limit", "64", "--memory", "256m", "--ulimit", "fsize=33554432:33554432",
            *options, image, *command]
    try:
        return subprocess.run(args, timeout=30, **kwargs).returncode
    except subprocess.TimeoutExpired:
        subprocess.run(["docker", "rm", "-f", name], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return 124


def dispatch(action, manifest, checkpoint):
    image = json.loads(LOCK.read_text())["compiler_image"]
    if action == "preflight":
        status = container(image, [], ["cc", "--version"], stdout=subprocess.DEVNULL)
        if status:
            print(f"Docker compiler preflight failed with status {status}", file=sys.stderr)
        return 2 if status else 0
    build = Path(os.environ["PROJECT_BUILD_DIR"])
    build.mkdir(exist_ok=True)
    binary = build / "fixture"
    if action == "build":
        binary.unlink(missing_ok=True)
        root = Path(manifest["source_root"])
        archive = io.BytesIO()
        names = files(root)
        units = ["./" + name for name in names if name.endswith(".c")]
        if not units:
            print("missing C translation units")
            return 1
        with tarfile.open(fileobj=archive, mode="w") as tar:
            for name in names:
                tar.add(root / name, arcname=name)
        with binary.open("wb") as output:
            status = container(image, ["-i", "--tmpfs", "/tmp:rw,exec,size=64m", "-w", "/tmp"],
                               ["sh", "-ec", 'tar xf - && cc -I. -std=c11 -Wall -Werror "$@" -o /tmp/program && cat /tmp/program',
                                "build", *units], input=archive.getvalue(), stdout=output)
        if status:
            binary.unlink()
            return 2 if status >= 125 else 1
        binary.chmod(0o555)
        return 0
    if action not in {"public", "heldout", "boundary"}:
        raise ValueError("unsupported Docker fixture action")
    if not binary.is_file():
        return 1
    checkpoint = checkpoint or os.environ["PROJECT_CHECKPOINT"]
    cases = [([], 5)]
    if checkpoint == "001":
        cases.append((["double"], 10))
    if action == "boundary":
        cases = [(["double"], 1)] if checkpoint == "000" else []
    if action == "heldout":
        cases = [(["unrecognized"], 1)]
    for operands, expected in cases:
        status = container(image, ["-v", f"{binary.resolve()}:/fixture:ro"], ["/fixture", *operands],
                           stdout=subprocess.DEVNULL)
        if status >= 125:
            return 2
        if status != expected:
            print(f"{action} fixture returned status {status}, expected {expected}")
            return 1
    return 0
