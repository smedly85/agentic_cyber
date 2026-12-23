#!/usr/bin/env python3
"""
Execution core of the fsw checkpoint cases: the one subprocess path the judge uses.

A fsw case is a command line and its standard input, nothing else (no fixture, no
environment, no faults):

  args       the program's arguments (strings)
  stdin_b64  the input, one packet (hex), text line or script line per line
  timeout    seconds, default 10

The program runs in a fresh temporary directory with the C locale, its input on a
pipe and its output captured as bytes. argv[0] is "fsw", as the cases were frozen
with the reference. Everything is bytes.
"""
from __future__ import annotations

import base64
import os
import signal
import subprocess
import tempfile
from dataclasses import dataclass, field

PROGRAM = "fsw"
REFERENCE = "/opt/ref/bin/fsw"
MAX_STDIN = 1 << 20
MAX_TIMEOUT = 60


@dataclass
class Result:
    exit_code: int | None          # None if killed by signal
    signal: int | None             # signal number if WIFSIGNALED else None
    signal_name: str | None
    stdout: bytes
    stderr: bytes
    outfiles: dict[str, bytes] = field(default_factory=dict)
    timed_out: bool = False
    # sanitizer report text, if an ASan/UBSan diagnostic was seen in stderr
    sanitizer: str | None = None
    tree: dict | None = None

    @property
    def crashed(self) -> bool:
        return self.signal is not None

    def scan_sanitizer(self) -> "Result":
        for marker in (b"AddressSanitizer", b"UndefinedBehaviorSanitizer", b"runtime error:",
                       b"LeakSanitizer"):
            if marker in self.stderr:
                index = self.stderr.find(marker)
                self.sanitizer = self.stderr[index: index + 200].decode("utf-8", "replace")
                break
        return self


def validate_case(case: dict) -> tuple[list[str], bytes, float]:
    """(args, stdin bytes, timeout) of CASE; ValueError when it is malformed."""
    args = case.get("args", [])
    if not isinstance(args, list) or not all(isinstance(a, str) and "\0" not in a for a in args):
        raise ValueError("args must be a list of strings without NUL")
    encoded = case.get("stdin_b64")
    stdin = base64.b64decode(encoded, validate=True) if encoded else b""
    if len(stdin) > MAX_STDIN:
        raise ValueError("stdin is too large")
    timeout = case.get("timeout", 10)
    if not isinstance(timeout, (int, float)) or not 0 < timeout <= MAX_TIMEOUT:
        raise ValueError("timeout must be a number of seconds in (0, 60]")
    return args, stdin, timeout


def pinned_env() -> dict:
    """The C locale and a fixed PATH; nothing else from the caller's environment."""
    return {"LC_ALL": "C", "LANG": "C", "LANGUAGE": "C", "PATH": "/usr/bin:/bin", "TZ": "UTC"}


def execute(case: dict, cmd: list[str], stdin_mode: str = "pipe", sanitizer: bool = False) -> Result:
    """Run CMD (the program and any prefix arguments) on CASE in a temporary directory."""
    if stdin_mode != "pipe":
        raise ValueError("fsw cases read standard input from a pipe")
    args, stdin, timeout = validate_case(case)
    with tempfile.TemporaryDirectory() as td:
        proc = subprocess.Popen([PROGRAM] + cmd[1:] + args, executable=cmd[0], env=pinned_env(),
                                cwd=td, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, start_new_session=True)
        try:
            out, err = proc.communicate(input=stdin, timeout=timeout)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except OSError:
                proc.kill()
            proc.communicate()
            return Result(exit_code=None, signal=None, signal_name=None, stdout=b"", stderr=b"",
                          timed_out=True)
    rc = proc.returncode
    sig = -rc if rc is not None and rc < 0 else None
    name = None
    if sig is not None:
        try:
            name = signal.Signals(sig).name
        except ValueError:
            name = f"SIG{sig}"
    result = Result(exit_code=None if sig is not None else rc, signal=sig, signal_name=name,
                    stdout=out or b"", stderr=err or b"")
    if sanitizer:
        result.scan_sanitizer()
    return result


# Outside the case container only the reference may run (the controller's own
# checks); candidates run through the trusted worker's sandboxed executor.
_original_execute = execute
def execute(case, cmd, *args, **kwargs):
    import platform
    from pathlib import Path
    if platform.system() != "Linux" or not Path("/.dockerenv").is_file():
        raise RuntimeError("Linux Docker execution required")
    if Path(cmd[0]).resolve() != Path(REFERENCE):
        raise RuntimeError("Candidate execution blocked pending isolated Docker adapter validation")
    return _original_execute(case, cmd, *args, **kwargs)
