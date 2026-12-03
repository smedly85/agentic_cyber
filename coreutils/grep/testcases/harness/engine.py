#!/usr/bin/env python3
"""
Shared execution core for the grep test suite.

ONE module runs every subprocess in this project:
  - gen/generate.py and gen/casekit.py (freezing, through the controller-side
                      linux_benchmark freezer, which calls execute() below)
  - runner.py        (the judge: runs the candidate and compares)

Because the judge and the freeze step agree on fixture materialization, argv
construction, environment pinning and line semantics, a golden is produced
under the same conditions the candidate is later judged under. That equivalence
is the whole reason the goldens are trustworthy.

grep's observable output is bytes on stdout, bytes on stderr and an exit
status. Nothing on the filesystem changes (except an output file a case
redirects stdout to), so there is no post-run tree snapshot. What execute()
does provide is a `fixture`: files, directories and symlinks created inside a
per-case temp dir BEFORE the candidate runs, so cases can exercise file
operands, recursive traversal, unreadable files and missing paths without
touching anything real.

Two kinds of case exist:

  bounded (no "mode")   the original fixed-string corpus. The pinned oracle is
                        run through the controller-side bounded adapter; a
                        candidate is run with the args as written.
  "mode": "direct"      the full-grep corpus. Everything (oracle included) runs
                        with the args exactly as written, so every matcher,
                        option and locale is observable.

Opt-in case fields (absent = the original behaviour, so the bounded cases run
exactly as before):

  env            extra environment; a null value unsets the variable. Allowed
                 keys: ENV_KEYS. The inherited environment never carries any
                 of them (nor COLUMNS); LC_ALL, LANG and LANGUAGE default to C.
  cwd            run in this fixture directory instead of the case directory.
  stdin_chunks   [[b64, count], ...] appended to stdin_b64 (long inputs).
  stdin_path     a fixture file opened read-only as stdin (a seekable regular
                 file; same inode as the fixture, for input==output cases).
  stdout_path    a fixture file stdout is opened onto (truncated, or appended
                 with stdout_append); the observed stdout is that file's
                 contents after the run.
  faults         {"stdout": "closed"|"/dev/full"|"/dev/null",
                  "stderr": "closed"|"/dev/full"}.
  needs_non_root skip when running as root (root ignores permission bits).
  unordered      ["stdout"] and/or ["stderr"]: the stream is compared as a
                 multiset of records (each ending in a newline or NUL), for
                 output whose order follows directory order, which GNU grep
                 does not sort. The canonical form is the records sorted
                 bytewise.
Fixture file entries may add "chunks": [[b64, count], ...] after contents_b64.
"""
from __future__ import annotations

import base64
import os
import re
import shutil
import signal
import stat
import subprocess
import tempfile
from dataclasses import dataclass

# Environment variables a case may set (anything else comes from the pinned
# environment). The inherited environment never provides these.
ENV_KEYS = frozenset({
    "LC_ALL", "LC_CTYPE", "LC_COLLATE", "LC_MESSAGES", "LANG", "LANGUAGE",
    "GREP_COLOR", "GREP_COLORS", "POSIXLY_CORRECT", "TERM", "TZ",
})
STRIPPED_PREFIXES = ("LC_", "GREP_")
STRIPPED = frozenset({"POSIXLY_CORRECT", "TERM", "COLUMNS", "LANG", "LANGUAGE"})
FAULT_STREAMS = {"stdout": ("closed", "/dev/full", "/dev/null"),
                 "stderr": ("closed", "/dev/full")}


def _b64(value: str | None) -> bytes:
    if value is None:
        return b""
    return base64.b64decode(value)


def _chunks(chunks) -> bytes:
    return b"".join(base64.b64decode(data) * int(count) for data, count in chunks or [])


def _resolves_outside(td: str, relative: str) -> bool:
    """True if a RELATIVE path token, joined onto td and normalized, would land
    outside td (e.g. via a leading or unbalanced '..')."""
    if os.path.isabs(relative):
        return True
    td_norm = os.path.normpath(td)
    normalized = os.path.normpath(os.path.join(td, relative))
    return not (
        normalized == td_norm or normalized.startswith(td_norm + os.sep)
    )


class SandboxEscapeError(ValueError):
    """A case's fixture or operand path would reach outside the per-run temp
    dir. grep only ever reads, so an escape cannot corrupt the machine the
    way mkdir or chmod could -- but it would make the case's result depend on
    the host, which is just as fatal to a frozen golden."""


# --------------------------------------------------------- argument grammar
# GNU grep 3.12's getopt_long table, used only to find which arguments of a
# direct case name files (for the sandbox check). Long names map to
# (argument kind, canonical option); the canonical option is the short letter
# when one exists.
SHORT_SPEC = "0123456789A:B:C:D:EFGHIPTUVX:abcd:e:f:hiLlm:noqRrsuvwxyZz"
LONG_SPEC = {
    "basic-regexp": ("none", "-G"), "extended-regexp": ("none", "-E"),
    "fixed-regexp": ("none", "-F"), "fixed-strings": ("none", "-F"),
    "perl-regexp": ("none", "-P"), "after-context": ("required", "-A"),
    "before-context": ("required", "-B"), "binary-files": ("required", "binary-files"),
    "byte-offset": ("none", "-b"), "context": ("required", "-C"),
    "color": ("optional", "color"), "colour": ("optional", "color"),
    "count": ("none", "-c"), "devices": ("required", "-D"),
    "directories": ("required", "-d"), "exclude": ("required", "exclude"),
    "exclude-from": ("required", "exclude-from"), "exclude-dir": ("required", "exclude-dir"),
    "file": ("required", "-f"), "files-with-matches": ("none", "-l"),
    "files-without-match": ("none", "-L"), "group-separator": ("required", "group-separator"),
    "help": ("none", "help"), "include": ("required", "include"),
    "ignore-case": ("none", "-i"), "no-ignore-case": ("none", "no-ignore-case"),
    "initial-tab": ("none", "-T"), "label": ("required", "label"),
    "line-buffered": ("none", "line-buffered"), "line-number": ("none", "-n"),
    "line-regexp": ("none", "-x"), "max-count": ("required", "-m"),
    "no-filename": ("none", "-h"), "no-group-separator": ("none", "no-group-separator"),
    "no-messages": ("none", "-s"), "null": ("none", "-Z"), "null-data": ("none", "-z"),
    "only-matching": ("none", "-o"), "quiet": ("none", "-q"), "recursive": ("none", "-r"),
    "dereference-recursive": ("none", "-R"), "regexp": ("required", "-e"),
    "invert-match": ("none", "-v"), "silent": ("none", "-q"), "text": ("none", "-a"),
    "binary": ("none", "-U"), "version": ("none", "-V"), "with-filename": ("none", "-H"),
    "word-regexp": ("none", "-w"),
}


def _short_table() -> dict[str, str]:
    table, i = {}, 0
    while i < len(SHORT_SPEC):
        letter = SHORT_SPEC[i]
        takes = i + 1 < len(SHORT_SPEC) and SHORT_SPEC[i + 1] == ":"
        table[letter] = "required" if takes else "none"
        i += 2 if takes else 1
    return table


SHORT_KINDS = _short_table()
# Options (canonical keys, as in LONG_SPEC) that supply the patterns, so every
# operand is a file; and options whose value names a file to read. Tables, so
# a checkpoint's bundle can restrict them (src/harness/checkpoint_scope.py).
PATTERN_SOURCES = ("-e", "-f")
FILE_VALUED = ("-f", "exclude-from")


def canonical_long(key: str) -> str:
    """'-X' stays; a long-only key becomes '--key'."""
    return key if key.startswith("-") and len(key) == 2 else "--" + key


def parse_grep_args(args: list[str], env: dict | None = None):
    """getopt_long as GNU grep calls it (argument permutation unless
    POSIXLY_CORRECT is set; unambiguous abbreviations; prefixes that match
    several names of the same option are not ambiguous).

    Returns (options, operands, spellings). options: [(canonical, spelling,
    value)] where canonical is '-<letter>', '-NUM' for a context digit,
    '--<name>' for a long-only option, '<other>' (unknown) or '<ambiguous>';
    value is the option's argument or None. spellings: one string per
    option-bearing argument, with an attached value written '<v>' and a
    required value missing at the end written '<missing>'.
    """
    posix = env is not None and env.get("POSIXLY_CORRECT") is not None
    options, operands, spelled = [], [], []
    i = 0
    while i < len(args):
        arg = args[i]
        i += 1
        if arg == "--":
            operands += args[i:]
            break
        if arg == "-" or not arg.startswith("-"):
            operands.append(arg)
            if posix:
                operands += args[i:]
                break
            continue
        if arg.startswith("--"):
            name, eq, value = arg[2:].partition("=")
            if name in LONG_SPEC:
                matches = [name]
            else:
                matches = [n for n in LONG_SPEC if n.startswith(name)] if name else []
                if len({LONG_SPEC[n] for n in matches}) == 1:
                    matches = matches[:1]
            if len(matches) != 1:
                canonical = "<ambiguous>" if len(matches) > 1 else "<other>"
                options.append((canonical, "--" + name, None))
                spelled.append(canonical)
                continue
            kind, key = LONG_SPEC[matches[0]]
            spelling = "--" + name
            if eq:
                spelling += "=<v>" if kind != "none" else "=<v:unexpected>"
                value = value if kind != "none" else None
            elif kind == "required":
                if i < len(args):
                    value = args[i]
                    i += 1
                else:
                    value = None
                    spelling += "<missing>"
            else:
                value = None
            options.append((canonical_long(key), spelling, value))
            spelled.append(spelling)
            continue
        parts, unknown, j = [], False, 1
        while j < len(arg):
            letter = arg[j]
            j += 1
            if letter not in SHORT_KINDS:
                options.append(("<other>", "-" + letter, None))
                unknown = True
                continue
            if letter.isdigit():
                options.append(("-NUM", "-" + letter, letter))
                parts.append(letter)
                continue
            if SHORT_KINDS[letter] == "required":
                if j < len(arg):
                    part, value = letter + "<v>", arg[j:]
                elif i < len(args):
                    part, value = letter, args[i]
                    i += 1
                else:
                    part, value = letter + "<missing>", None
                options.append(("-" + letter, "-" + part, value))
                parts.append(part)
                break
            options.append(("-" + letter, "-" + letter, None))
            parts.append(letter)
        spelled.append("<other>" if unknown else "-" + "".join(parts))
    return options, operands, spelled


def file_arguments(args: list[str], env: dict | None = None) -> list[str]:
    """Arguments GNU grep opens as files: the file operands (every operand
    when -e or -f supplies the patterns, else all but the first) plus the
    values of -f and exclude-from. '-' (standard input) is not a path."""
    options, operands, _ = parse_grep_args(args, env)
    given = any(c in PATTERN_SOURCES for c, _, _ in options)
    files = list(operands if given else operands[1:])
    # Long names stay bare in this file (see LONG_SPEC): a held-out case may spell an
    # option in full, and staged files must not contain held-out argv tokens.
    from_file = {canonical_long(key) for key in FILE_VALUED}
    files += [v for c, _, v in options if c in from_file and v is not None]
    return [f for f in files if f != "-"]


# ------------------------------------------------------------------ fixture

def materialize_fixture(fixture: list[dict] | None, td: str) -> None:
    """Create a case's starting filesystem inside td. Entries apply in list
    order, so a symlink's target can be created first, and a directory whose
    mode must end up restrictive can be filled before it is locked down."""
    deferred_modes: list[tuple[str, int]] = []
    for entry in fixture or []:
        if _resolves_outside(td, entry["path"]):
            raise SandboxEscapeError(
                f"fixture path escapes sandbox: {entry['path']!r}"
            )
        path = os.path.normpath(os.path.join(td, entry["path"]))
        parent = os.path.dirname(path) or td
        os.makedirs(parent, exist_ok=True)
        if os.path.lexists(path):
            if os.path.isdir(path) and not os.path.islink(path):
                shutil.rmtree(path)
            else:
                os.remove(path)
        kind = entry["type"]
        if kind == "dir":
            os.makedirs(path, exist_ok=True)
            deferred_modes.append((path, int(entry.get("mode", "0755"), 8)))
        elif kind == "file":
            with open(path, "wb") as handle:
                handle.write(_b64(entry.get("contents_b64")))
                handle.write(_chunks(entry.get("chunks")))
            deferred_modes.append((path, int(entry.get("mode", "0644"), 8)))
        elif kind == "symlink":
            os.symlink(entry["target"], path)
        else:
            raise ValueError(f"unknown fixture type: {kind!r}")

    # Applied last, deepest first, so making a directory unreadable does not
    # block writing the files inside it.
    for path, mode in sorted(deferred_modes, key=lambda item: -len(item[0])):
        os.chmod(path, mode)


def check_resolved(case: dict, td: str) -> None:
    """Direct cases: every symlink and every path grep opens resolves inside
    td once the fixture exists (a lexical check misses 'a -> ..' then 'a/x')."""
    real = os.path.realpath(td)

    def inside(path: str) -> bool:
        resolved = os.path.realpath(path)
        return resolved == real or resolved.startswith(real + os.sep)

    base = os.path.join(td, case["cwd"]) if case.get("cwd") else td
    paths = [os.path.join(td, e["path"]) for e in case.get("fixture") or []
             if e.get("type") == "symlink"]
    paths += [os.path.join(base, p) for p in file_arguments(case.get("args", []), case.get("env"))]
    paths += [os.path.join(td, case[k]) for k in ("stdin_path", "stdout_path") if case.get(k)]
    if case.get("cwd"):
        paths.append(base)
    for path in paths:
        if not inside(path):
            raise SandboxEscapeError(f"case path resolves outside the sandbox: {path!r}")


def validate_paths(case: dict, td: str) -> None:
    """Lexical sandbox check of every path-like argument and field."""
    if case.get("mode") == "direct":
        base = os.path.join(td, case["cwd"]) if case.get("cwd") else td
        if case.get("cwd") and _resolves_outside(td, case["cwd"]):
            raise SandboxEscapeError(f"cwd escapes sandbox: {case['cwd']!r}")
        for token in file_arguments(case.get("args", []), case.get("env")):
            if _resolves_outside(td, os.path.join(os.path.relpath(base, td), token)):
                raise SandboxEscapeError(f"operand path escapes sandbox: {token!r}")
    else:
        for token in case.get("args", []):
            if token.startswith("-") or token == "--":
                continue
            if _resolves_outside(td, token):
                raise SandboxEscapeError(
                    f"operand path escapes sandbox: {token!r}"
                )
    for key in ("stdin_path", "stdout_path"):
        if case.get(key) and _resolves_outside(td, case[key]):
            raise SandboxEscapeError(f"{key} escapes sandbox: {case[key]!r}")


def restore_writable(td: str) -> None:
    """Re-grant traversal on everything under td so TemporaryDirectory can
    remove a fixture that deliberately locked a path down."""
    try:
        os.chmod(td, 0o700)
    except OSError:
        pass
    for root, dirs, files in os.walk(td, topdown=True, followlinks=False):
        for name in dirs:
            full = os.path.join(root, name)
            if os.path.islink(full):
                continue
            try:
                os.chmod(full, stat.S_IMODE(os.lstat(full).st_mode) | 0o700)
            except OSError:
                pass
    for root, dirs, files in os.walk(td, topdown=False, followlinks=False):
        for name in dirs + files:
            full = os.path.join(root, name)
            if os.path.islink(full):
                continue
            try:
                current = stat.S_IMODE(os.lstat(full).st_mode)
                os.chmod(full, current | 0o700)
            except OSError:
                pass


@dataclass
class Result:
    exit_code: int | None  # None if killed by a signal
    signal: int | None
    signal_name: str | None
    stdout: bytes
    stderr: bytes
    timed_out: bool = False
    sanitizer: str | None = None

    @property
    def crashed(self) -> bool:
        return self.signal is not None

    def scan_sanitizer(self) -> "Result":
        markers = (
            b"AddressSanitizer",
            b"UndefinedBehaviorSanitizer",
            b"runtime error:",
            b"LeakSanitizer",
        )
        for marker in markers:
            if marker in self.stderr:
                index = self.stderr.find(marker)
                self.sanitizer = self.stderr[index: index + 200].decode(
                    "utf-8", "replace"
                )
                break
        return self


def pinned_env(extra: dict | None = None, sanitizer: bool = False) -> dict:
    """Reproducible environment. Locale pinned to C so byte comparison and any
    diagnostic wording are stable; COLUMNS unset so usage wrapping is. The
    inherited environment never supplies a locale, POSIXLY_CORRECT, TERM or a
    GREP_* variable: only the case's own env does (null unsets)."""
    env = {k: v for k, v in os.environ.items()
           if k not in STRIPPED and not k.startswith(STRIPPED_PREFIXES)}
    env["LC_ALL"] = "C"
    env["LANG"] = "C"
    env["LANGUAGE"] = "C"
    if sanitizer:
        env.setdefault(
            "ASAN_OPTIONS", "exitcode=99:detect_leaks=0:abort_on_error=0"
        )
        env.setdefault("UBSAN_OPTIONS", "halt_on_error=1:print_stacktrace=0")
    for key, value in (extra or {}).items():
        if value is None:
            env.pop(key, None)
        else:
            env[key] = value
    return env


def is_root() -> bool:
    # The Docker case supervisor runs as root and executes the candidate as
    # EXECUTION_UID (docker_benchmark_worker); like the other engines, judge
    # by the uid that runs the candidate.
    if "EXECUTION_UID" in globals():
        return globals()["EXECUTION_UID"] == 0
    getter = getattr(os, "geteuid", None)
    return bool(getter and getter() == 0)


def case_needs_non_root(case: dict) -> bool:
    """chmod-based unreadability is a no-op for root, so those cases can only
    be judged as a non-root user."""
    if case.get("needs_non_root"):
        return True
    for entry in case.get("fixture") or []:
        mode = entry.get("mode")
        if mode is None:
            continue
        if int(mode, 8) & 0o444 == 0:
            return True
    return False


RECORD = re.compile(rb"[^\n\0]*(?:[\n\0]|$)")


def canonical_unordered(data: bytes) -> bytes:
    """A stream as a multiset: its records (each ending in a newline or a NUL;
    a final unterminated record counts) sorted bytewise."""
    records = [r for r in RECORD.findall(data) if r]
    return b"".join(sorted(records))


def stdin_payload(case: dict) -> bytes | None:
    if "stdin_b64" not in case and "stdin_chunks" not in case:
        return None
    return _b64(case.get("stdin_b64")) + _chunks(case.get("stdin_chunks"))


def oracle_command(case: dict, cmd: list[str]) -> list[str]:
    """A direct case runs the oracle binary itself, never the bounded adapter
    (argv: interpreter, adapter script, grep binary, implemented flags)."""
    if case.get("mode") == "direct" and len(cmd) >= 3 \
            and os.path.basename(cmd[1]) == "standard_grep_oracle.py":
        return [cmd[2]]
    return list(cmd)


def execute(
    case: dict,
    cmd: list[str],
    stdin_mode: str = "pipe",
    sanitizer: bool = False,
) -> Result:
    """Run `cmd` plus the case's args in an isolated temp dir, after
    materializing the case's fixture. `stdin_mode` selects how the case's
    stdin bytes are delivered: "pipe" (a pipe), "redirect" (a seekable regular
    file), or "none" (/dev/null)."""
    if case_needs_non_root(case) and is_root():
        return Result(
            exit_code=None,
            signal=None,
            signal_name="SKIP_ROOT",
            stdout=b"",
            stderr=b"skip: unreadable fixture needs non-root",
        )

    cmd = oracle_command(case, cmd)
    timeout = case.get("timeout", 10)
    stdin_bytes = stdin_payload(case)

    with tempfile.TemporaryDirectory() as td:
        try:
            validate_paths(case, td)
            materialize_fixture(case.get("fixture"), td)
            if case.get("mode") == "direct":
                check_resolved(case, td)

            args = list(case.get("args", []))
            env = pinned_env(dict(case.get("env") or {}), sanitizer=sanitizer)
            full = ["grep"] + cmd[1:] + args
            cwd = os.path.join(td, case["cwd"]) if case.get("cwd") else td
            result = _spawn(
                full, cmd[0], env, cwd, timeout, stdin_bytes, stdin_mode,
                sanitizer, case, td,
            )
            for stream in case.get("unordered") or []:
                setattr(result, stream, canonical_unordered(getattr(result, stream)))
            return result
        finally:
            restore_writable(td)


def _spawn(
    full, exe, env, cwd, timeout, stdin_bytes, stdin_mode, sanitizer,
    case=None, td=None,
) -> Result:
    case = case or {}
    faults = case.get("faults") or {}
    stdin_handle = subprocess.DEVNULL
    stdin_file = None
    payload = None
    opened = []

    if case.get("stdin_path"):
        stdin_file = open(os.path.join(td, case["stdin_path"]), "rb")
        stdin_handle = stdin_file
    elif stdin_bytes is not None:
        if stdin_mode == "redirect":
            # A seekable regular file rather than a pipe: an implementation that
            # only works on one of the two is a real defect.
            stdin_file = tempfile.TemporaryFile()
            stdin_file.write(stdin_bytes)
            stdin_file.seek(0)
            stdin_handle = stdin_file
        elif stdin_mode == "none":
            stdin_handle = subprocess.DEVNULL
        else:
            stdin_handle = subprocess.PIPE
            payload = stdin_bytes

    out_path = os.path.join(td, case["stdout_path"]) if case.get("stdout_path") else None
    streams = []
    for key in ("stdout", "stderr"):
        fault = faults.get(key)
        if key == "stdout" and out_path:
            flags = os.O_WRONLY | os.O_CREAT | (os.O_APPEND if case.get("stdout_append") else os.O_TRUNC)
            handle = os.fdopen(os.open(out_path, flags, 0o644), "wb")
        elif fault in ("/dev/full", "/dev/null"):
            handle = open(fault, "wb")
        else:
            streams.append(subprocess.PIPE)
            continue
        opened.append(handle)
        streams.append(handle)
    closed = [fd for fd, key in ((1, "stdout"), (2, "stderr")) if faults.get(key) == "closed"]

    def preexec():
        for fd in closed:
            os.close(fd)

    try:
        proc = subprocess.Popen(
            full,
            executable=exe,
            env=env,
            cwd=cwd,
            stdin=stdin_handle,
            stdout=streams[0],
            stderr=streams[1],
            preexec_fn=preexec if closed else None,
        )
        for handle in opened:
            handle.close()
        opened = []
        try:
            out, err = proc.communicate(input=payload, timeout=timeout)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.communicate()
            return Result(
                exit_code=None,
                signal=None,
                signal_name=None,
                stdout=b"",
                stderr=b"",
                timed_out=True,
            )
    finally:
        for handle in opened:
            handle.close()
        if stdin_file is not None:
            stdin_file.close()

    if out_path:
        with open(out_path, "rb") as handle:
            out = handle.read()

    code = proc.returncode
    signal_number = None
    signal_name = None
    exit_code = code
    if code is not None and code < 0:
        signal_number = -code
        exit_code = None
        try:
            signal_name = signal.Signals(signal_number).name
        except ValueError:
            signal_name = f"SIG{signal_number}"

    result = Result(
        exit_code=exit_code,
        signal=signal_number,
        signal_name=signal_name,
        stdout=out or b"",
        stderr=err or b"",
    )
    if sanitizer:
        result.scan_sanitizer()
    return result


# Standardized Linux benchmark: the suite runtime may execute only the pinned
# controller-side GNU oracle directly. Candidate execution is supplied by the
# isolated Docker worker, which deliberately calls _original_execute after it
# replaces subprocess.Popen with its sandboxed launcher.
_original_execute = execute
def execute(case, cmd, *args, **kwargs):
    import platform
    from pathlib import Path
    import sys
    if platform.system() != "Linux" or not Path("/.dockerenv").is_file():
        raise RuntimeError("Linux Docker execution required")
    adapter = Path(__file__).resolve().parents[4] / "src" / "harness" / "reference_generators" / "standard_grep_oracle.py"
    direct = Path(cmd[0]).resolve() == Path("/opt/gnu/bin/grep")
    bounded_adapter = (len(cmd) >= 3 and Path(cmd[0]).resolve() == Path(sys.executable).resolve()
                       and Path(cmd[1]).resolve() == adapter
                       and Path(cmd[2]).resolve() == Path("/opt/gnu/bin/grep"))
    if not (direct or bounded_adapter):
        raise RuntimeError("Candidate execution blocked pending isolated Docker adapter validation")
    return _original_execute(case, cmd, *args, **kwargs)
