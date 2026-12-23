#!/usr/bin/env python3
"""Filesystem fixture execution and semantic snapshots; no utility implementation."""
from __future__ import annotations

import base64
import hashlib
import os
import pty
import shutil
import signal
import stat
import subprocess
import tempfile
import time
from dataclasses import dataclass, field
from pathlib import Path, PurePosixPath, PureWindowsPath


class SandboxEscapeError(ValueError):
    pass


def safe_path(root: Path, value: str, realms=()) -> Path:
    """`value` as a path under `root`; it must stay inside `root` lexically and, as
    resolved, inside `root` or one of `realms` (the case's second-filesystem
    directory, when it has one)."""
    if not isinstance(value, str) or not value or "\x00" in value:
        raise SandboxEscapeError("invalid path")
    if PurePosixPath(value).is_absolute() or PureWindowsPath(value).drive or "\\" in value:
        raise SandboxEscapeError("absolute or foreign path")
    depth = 0
    for part in value.split("/"):
        if part == "..":
            depth -= 1
        elif part not in ("", "."):
            depth += 1
        if depth < 0:
            raise SandboxEscapeError("unbalanced parent path")
    target = root / value
    resolved = Path(os.path.realpath(target))
    for realm in (root, *realms):
        if resolved == realm or realm in resolved.parents:
            return target
    raise SandboxEscapeError("path resolves outside case root")


# Opt-in case extensions. Every one is absent from a case unless that case asks
# for it, so a case that uses none of them is materialized, executed and
# snapshotted exactly as before (the original corpus freezes byte-identically).
#
# Fixture entry types beyond file/dir/symlink:
#   fifo, socket   created with mknod (default mode 0644)
#   hardlink       "target" names an EARLIER non-directory fixture entry by its
#                  root-relative path; the new name shares that inode
# Fixture entry fields:
#   mode           octal string 0000..7777 (special bits included); applied
#                  after every entry exists, deepest first
#   size           regular file length; bytes not written are holes, unless
#   dense          true: zero bytes are written instead of holes, or
#   fill_b64       a byte pattern repeated over the whole length (written)
#   extents        [{"offset": n, "contents_b64": ...}] written after the above
#   mtime_ns       modification time (and access time unless atime_ns is given)
#   atime_ns       access time; both in integer nanoseconds since the epoch
# Case fields:
#   umask          octal string, default "0022"
#   env            extra environment, names from ENV_NAMES only (the base
#                  environment never carries any of them except LC_ALL=C,
#                  LANG=C and LANGUAGE=C, which `env` may override)
#   xdev           a single path component NAME: the engine creates a fresh
#                  directory on a SECOND filesystem (XDEV_PARENT, /dev/shm)
#                  and the symlink root/NAME -> that directory, so "NAME/..."
#                  operands and fixture entries live on another device and a
#                  move between NAME/... and any other path is cross-device
#                  (rename fails with EXDEV; mv copies and removes)
#   stdin_tty      true: stdin is a pseudo-terminal (isatty); stdin_b64 is
#                  typed into it before the run, followed by end-of-file
#   faults         {"stdin": "closed"} and/or {"stdout"|"stderr": "closed" |
#                  "/dev/full"}: the descriptor is closed before exec, or is
#                  /dev/full (every write fails with ENOSPC)
#   link_paths     record "nlink" and "inode_peers" (other tree paths that are
#                  the same inode) for these paths
#   origin_paths   record "origin": the fixture paths whose inode (before the
#                  run) this path has now; [] for a new inode (a rename keeps
#                  the inode, a copy, e.g. a cross-device move, does not)
#   time_paths     record "mtime_ns"; a time at or after FRESH_SLACK_NS before
#                  the fixture was built is recorded as "fresh"
#   atime_paths    record "atime_ns" the same way
#   alloc_paths    record "allocation" (empty/hole/sparse/dense) and
#                  "data_extents" ([start, end) pairs from SEEK_DATA/SEEK_HOLE)
#                  for regular files
# Snapshot with xdev: the second filesystem's directory is recorded under the
# key "NAME/" and its contents under "NAME/<relative path>"; any symlink whose
# target is that directory's absolute path is recorded with target XDEV_TOKEN.
# argv[0] is always "mv" (GNU prints it in prompts), whatever the binary path.
FIXTURE_TYPES = ("file", "dir", "symlink", "fifo", "socket", "hardlink")
ENV_NAMES = ("SIMPLE_BACKUP_SUFFIX", "VERSION_CONTROL", "POSIXLY_CORRECT", "TERM",
             "LC_ALL", "LC_CTYPE", "LC_MESSAGES", "LANG", "LANGUAGE")
OBSERVE_KEYS = ("link_paths", "time_paths", "atime_paths", "alloc_paths", "origin_paths")
FAULT_VALUES = {"stdin": ("closed",), "stdout": ("closed", "/dev/full"),
                "stderr": ("closed", "/dev/full")}
XDEV_PARENT = "/dev/shm"
XDEV_TOKEN = "<xdev>"
ARGV0 = "mv"
MAX_FIXTURE_SIZE = 64 << 20
MAX_XDEV_BYTES = 16 << 20
MAX_TTY_INPUT = 1024
MAX_TIME_NS = 4_000_000_000 * 10**9
FRESH_SLACK_NS = 10**9


def _nonnegative_int(value, limit, what):
    if type(value) is not int or not 0 <= value <= limit:
        raise ValueError(f"{what} must be an integer in [0, {limit}]")
    return value


def _xdev_name(case: dict) -> str | None:
    name = case.get("xdev")
    if name is None:
        return None
    if not isinstance(name, str) or not name or "/" in name or name in (".", "..") \
            or "\x00" in name or name.startswith("-"):
        raise ValueError("xdev must be a single path component")
    return name


def _on_xdev(relative: str, xdev: str | None) -> bool:
    return xdev is not None and relative.split("/", 1)[0] == xdev


def validate_case(case: dict, root: Path, realms=()) -> None:
    entries = case.get("fixture", [])
    xdev = _xdev_name(case)
    names = set()
    links = set()
    linkable = set()
    xdev_bytes = 0
    for entry in entries:
        path = safe_path(root, entry["path"], realms)
        relative = os.path.normpath(entry["path"])
        if relative == "." or relative in names or relative == xdev:
            raise ValueError("duplicate fixture or root replacement")
        names.add(relative)
        kind = entry["type"]
        if kind not in FIXTURE_TYPES:
            raise ValueError("unsupported fixture object")
        if kind == "symlink":
            links.add(relative)
            target = entry["target"]
            if PurePosixPath(target).is_absolute() or PureWindowsPath(target).drive:
                raise SandboxEscapeError("absolute link target")
            safe_path(root, str(path.parent.relative_to(root) / target), realms)
        if kind == "hardlink":
            target = os.path.normpath(entry["target"])
            safe_path(root, entry["target"], realms)
            if target not in linkable:
                raise ValueError("hardlink target must be an earlier non-directory entry")
            if _on_xdev(target, xdev) != _on_xdev(relative, xdev):
                raise ValueError("a hardlink and its target must be on the same filesystem")
            if any(key in entry for key in ("mode", "mtime_ns", "atime_ns")):
                raise ValueError("a hardlink shares its target's inode; set attributes there")
        elif kind != "dir":
            linkable.add(relative)
        if "contents_b64" in entry:
            contents = base64.b64decode(entry["contents_b64"], validate=True)
            if _on_xdev(relative, xdev):
                xdev_bytes += len(contents)
        if any(key in entry for key in ("size", "dense", "fill_b64", "extents")):
            if kind != "file":
                raise ValueError("size/dense/fill_b64/extents apply to regular files")
            size = _nonnegative_int(entry.get("size", 0), MAX_FIXTURE_SIZE, "size")
            if _on_xdev(relative, xdev):
                xdev_bytes += size
            if "fill_b64" in entry and (entry.get("dense") or not base64.b64decode(entry["fill_b64"], validate=True)):
                raise ValueError("fill_b64 must be non-empty and excludes dense")
            if len(base64.b64decode(entry.get("contents_b64", ""), validate=True)) > size:
                raise ValueError("contents_b64 longer than size")
            for extent in entry.get("extents", []):
                offset = _nonnegative_int(extent["offset"], MAX_FIXTURE_SIZE, "extent offset")
                if offset + len(base64.b64decode(extent["contents_b64"], validate=True)) > size:
                    raise ValueError("extent ends beyond size")
        for key in ("mtime_ns", "atime_ns"):
            if key in entry:
                _nonnegative_int(entry[key], MAX_TIME_NS, key)
        if "atime_ns" in entry and "mtime_ns" not in entry:
            raise ValueError("atime_ns requires mtime_ns")
        if "mode" in entry and not 0 <= int(entry["mode"], 8) <= 0o7777:
            raise ValueError("mode must be an octal string 0000..7777")
    if xdev_bytes > MAX_XDEV_BYTES:
        raise ValueError(f"second-filesystem fixture exceeds {MAX_XDEV_BYTES} bytes")
    for name in names:
        if any(str(parent) in links for parent in Path(name).parents):
            raise SandboxEscapeError("fixture has a symlink ancestor")
    # Options are harmless relative tokens too; validate ALL args, including
    # dash-prefixed operands and every token after the terminator.
    for value in case["args"]:
        safe_path(root, value, realms)
    for name in case.get("mode_paths", []):
        safe_path(root, name, realms)
    for key in OBSERVE_KEYS:
        for name in case.get(key, []):
            safe_path(root, name, realms)
    stdin = base64.b64decode(case.get("stdin_b64", ""), validate=True)
    if "umask" in case and not 0 <= int(case["umask"], 8) <= 0o777:
        raise ValueError("umask must be an octal permission mask")
    for name, value in case.get("env", {}).items():
        if name not in ENV_NAMES or not isinstance(value, str) or "\x00" in value:
            raise ValueError(f"environment variable {name!r} is not in scope")
    faults = case.get("faults", {})
    for stream, value in faults.items():
        if value not in FAULT_VALUES.get(stream, ()):
            raise ValueError(f"faults.{stream} must be one of {FAULT_VALUES.get(stream, ())}")
    if "stdin_tty" in case:
        if case["stdin_tty"] is not True:
            raise ValueError("stdin_tty, when present, must be true")
        if "stdin" in faults:
            raise ValueError("stdin_tty excludes faults.stdin")
        if len(stdin) > MAX_TTY_INPUT or any(b < 0x20 and b not in (9, 10) or b == 0x7f for b in stdin):
            raise ValueError("terminal input is at most 1024 bytes without control characters "
                             "other than tab and newline")


def _write_file(path: Path, entry: dict) -> None:
    contents = base64.b64decode(entry.get("contents_b64", ""), validate=True)
    if not any(key in entry for key in ("size", "dense", "fill_b64", "extents")):
        path.write_bytes(contents)
        return
    size = entry.get("size", 0)
    with path.open("wb") as stream:
        if "fill_b64" in entry or entry.get("dense"):
            pattern = base64.b64decode(entry.get("fill_b64", ""), validate=True) or b"\0"
            written = 0
            while written < size:
                count = min(65536, size - written)
                phase = written % len(pattern)
                stream.write((pattern * ((phase + count) // len(pattern) + 1))[phase:phase + count])
                written += count
        else:
            stream.truncate(size)
        stream.seek(0)
        stream.write(contents)
        for extent in entry.get("extents", []):
            stream.seek(extent["offset"])
            stream.write(base64.b64decode(extent["contents_b64"], validate=True))


def make_xdev(root: Path, name: str) -> Path:
    """A fresh directory on the second filesystem and the symlink root/name -> it."""
    if not os.path.isdir(XDEV_PARENT):
        raise RuntimeError(f"cross-device cases need {XDEV_PARENT}")
    directory = Path(tempfile.mkdtemp(prefix="mv-xdev-", dir=XDEV_PARENT)).resolve()
    if os.stat(directory).st_dev == os.stat(root).st_dev:
        shutil.rmtree(directory)
        raise RuntimeError(f"{XDEV_PARENT} is on the same filesystem as the case root")
    os.chmod(directory, 0o755)
    (root / name).symlink_to(directory)
    return directory


def materialize_fixture(fixture: list[dict], root: Path, realms=()) -> None:
    validate_case({"fixture": fixture, "args": []}, root, realms)
    modes = []
    times = []
    for entry in fixture:
        path = safe_path(root, entry["path"], realms)
        path.parent.mkdir(parents=True, exist_ok=True)
        kind = entry["type"]
        if kind == "dir":
            path.mkdir(exist_ok=True)
        elif kind == "file":
            _write_file(path, entry)
        elif kind in ("fifo", "socket"):
            os.mknod(path, (stat.S_IFIFO if kind == "fifo" else stat.S_IFSOCK) | 0o600)
        elif kind == "hardlink":
            os.link(safe_path(root, entry["target"], realms), path, follow_symlinks=False)
            continue
        else:
            path.symlink_to(entry["target"])
            # Earlier links cannot turn an otherwise lexical target into an escape.
            safe_path(root, entry["path"], realms)
            if "mtime_ns" in entry:
                times.append((path, entry))
            continue
        if "mtime_ns" in entry:
            times.append((path, entry))
        modes.append((path, int(entry.get("mode", "0755" if kind == "dir" else "0644"), 8)))
    # Times after every name exists (creating a name changes its directory's
    # mtime) and before modes (a 0000 directory could not be traversed).
    for path, entry in times:
        os.utime(path, ns=(entry.get("atime_ns", entry["mtime_ns"]), entry["mtime_ns"]),
                 follow_symlinks=False)
    for path, mode in sorted(modes, key=lambda item: -len(item[0].parts)):
        path.chmod(mode)


def fixture_inodes(fixture: list[dict], root: Path, xdev: tuple[str, Path] | None = None) -> dict:
    """(st_dev, st_ino) -> sorted fixture paths, taken after the fixture is built."""
    inodes: dict = {}
    named = [(os.path.normpath(e["path"]), root / e["path"]) for e in fixture]
    if xdev is not None:
        named.append((xdev[0] + "/", xdev[1]))
    for name, path in named:
        info = os.lstat(path)
        inodes.setdefault((info.st_dev, info.st_ino), []).append(name)
    return {key: sorted(value, key=os.fsencode) for key, value in inodes.items()}


def _data_extents(fd: int, size: int) -> list[list[int]]:
    """The data extents of an open regular file."""
    extents = []
    offset = 0
    while offset < size:
        try:
            start = os.lseek(fd, offset, os.SEEK_DATA)
        except OSError:
            break
        end = os.lseek(fd, start, os.SEEK_HOLE)
        extents.append([start, end])
        offset = end
    return extents


def _allocation(info: os.stat_result) -> str:
    if info.st_size == 0:
        return "empty"
    if info.st_blocks == 0:
        return "hole"
    return "sparse" if info.st_blocks * 512 < info.st_size else "dense"


_DIR_FLAGS = os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW


def snapshot_tree(root: Path, mode_paths: list[str] = (), observe: dict | None = None,
                  fresh_ns: int | None = None, xdev: tuple[str, Path] | None = None,
                  origins: dict | None = None) -> dict:
    """Every entry under root (and the second-filesystem tree) after the run.

    Directories are entered through file descriptors and every entry is read
    relative to its directory's descriptor, never through a long path, so a
    tree deeper than PATH_MAX is recorded in full instead of failing the walk.
    """
    observe = observe or {}
    link_paths = set(observe.get("link_paths", ()))
    time_paths = set(observe.get("time_paths", ()))
    atime_paths = set(observe.get("atime_paths", ()))
    alloc_paths = set(observe.get("alloc_paths", ()))
    origin_paths = set(observe.get("origin_paths", ()))
    inodes = {}
    output = {}

    def record_of(fd: int, entry: str, name: str, info: os.stat_result) -> int | None:
        """Record `entry` of directory `fd`; for a directory, return its open descriptor."""
        inodes.setdefault((info.st_dev, info.st_ino), []).append(name)
        child = None
        if stat.S_ISLNK(info.st_mode):
            target = os.readlink(entry, dir_fd=fd)
            if xdev is not None and (target == str(xdev[1]) or target.startswith(str(xdev[1]) + "/")):
                target = XDEV_TOKEN + target[len(str(xdev[1])):]
            record = {"type": "symlink", "target": target}
        elif stat.S_ISDIR(info.st_mode):
            record = {"type": "dir"}
            # Capture first, relax only for inspection/cleanup; never follow links.
            record_mode = stat.S_IMODE(info.st_mode)
            os.chmod(entry, record_mode | 0o700, dir_fd=fd)
            child = os.open(entry, _DIR_FLAGS, dir_fd=fd)
        elif stat.S_ISREG(info.st_mode):
            record_mode = stat.S_IMODE(info.st_mode)
            os.chmod(entry, record_mode | 0o400, dir_fd=fd)
            digest = hashlib.sha256()
            file_fd = os.open(entry, os.O_RDONLY | os.O_NOFOLLOW, dir_fd=fd)
            try:
                for chunk in iter(lambda: os.read(file_fd, 65536), b""):
                    digest.update(chunk)
                record = ({"type": "file", "contents_b64": ""} if info.st_size == 0
                          else {"type": "file", "sha256": digest.hexdigest()})
                if name in alloc_paths:
                    record["allocation"] = _allocation(info)
                    record["data_extents"] = _data_extents(file_fd, info.st_size)
            finally:
                os.close(file_fd)
        elif stat.S_ISFIFO(info.st_mode):
            record = {"type": "fifo"}
        elif stat.S_ISSOCK(info.st_mode):
            record = {"type": "socket"}
        else:
            record = {"type": "unsupported"}
        if name in mode_paths and not stat.S_ISLNK(info.st_mode):
            record["mode"] = format(stat.S_IMODE(info.st_mode), "04o")
        if name in link_paths:
            record["nlink"] = info.st_nlink
            record["inode"] = (info.st_dev, info.st_ino)
        if name in origin_paths:
            record["origin"] = list((origins or {}).get((info.st_dev, info.st_ino), []))
        for wanted, key, value in ((time_paths, "mtime_ns", info.st_mtime_ns),
                                   (atime_paths, "atime_ns", info.st_atime_ns)):
            if name in wanted:
                record[key] = ("fresh" if fresh_ns is not None and value >= fresh_ns
                               else value)
        output[name] = record
        return child

    def walk(top: int, prefix: str) -> None:
        """Record everything under the open directory `top` (closed when done)."""
        stack = [(top, prefix, iter(sorted(os.listdir(top), key=os.fsencode)))]
        try:
            while stack:
                fd, base, names = stack[-1]
                entry = next(names, None)
                if entry is None:
                    os.close(fd)
                    stack.pop()
                    continue
                name = base + entry
                child = record_of(fd, entry, name, os.lstat(entry, dir_fd=fd))
                if child is not None:
                    stack.append((child, name + "/", iter(sorted(os.listdir(child), key=os.fsencode))))
        finally:
            for fd, _, _ in stack:
                os.close(fd)

    walk(os.open(root, _DIR_FLAGS), "")
    if xdev is not None:
        info = os.lstat(xdev[1]) if os.path.lexists(xdev[1]) else None
        if info is not None and stat.S_ISDIR(info.st_mode):
            parent = os.open(Path(xdev[1]).parent, _DIR_FLAGS)
            try:
                top = record_of(parent, Path(xdev[1]).name, xdev[0] + "/", info)
            finally:
                os.close(parent)
            walk(top, xdev[0] + "/")
    for name, record in output.items():
        if "inode" in record:
            record["inode_peers"] = sorted(
                (peer for peer in inodes[record.pop("inode")] if peer != name), key=os.fsencode)
    return dict(sorted(output.items()))


def restore_writable(root: Path) -> None:
    """Give root and every entry under it (not symlinks) owner rwx, so the
    case directory can be removed. Descriptor-based like snapshot_tree, so
    trees deeper than PATH_MAX are handled; errors are ignored."""
    try:
        os.chmod(root, stat.S_IMODE(os.lstat(root).st_mode) | 0o700)
        pending = [os.open(root, _DIR_FLAGS)]
    except OSError:
        return
    while pending:
        fd = pending.pop()
        try:
            names = os.listdir(fd)
        except OSError:
            names = []
        for entry in names:
            try:
                info = os.lstat(entry, dir_fd=fd)
                if stat.S_ISLNK(info.st_mode):
                    continue
                os.chmod(entry, stat.S_IMODE(info.st_mode) | 0o700, dir_fd=fd)
                if stat.S_ISDIR(info.st_mode):
                    pending.append(os.open(entry, _DIR_FLAGS, dir_fd=fd))
            except OSError:
                pass
        os.close(fd)


@dataclass
class Result:
    exit_code: int | None
    stdout: bytes = b""
    stderr: bytes = b""
    modes: dict = field(default_factory=dict)
    signal_name: str | None = None
    timed_out: bool = False
    sanitizer: str | None = None

    @property
    def crashed(self):
        return self.signal_name is not None and self.signal_name != "SKIP_ROOT"


def _tty_input(data: bytes) -> bytes:
    """Typed input then end-of-file (VEOF; a second one when the last line is unterminated)."""
    return data + (b"\x04" if data and not data.endswith(b"\n") else b"") + b"\x04"


def execute(case: dict, cmd: list[str], sanitizer: bool = False) -> Result:
    if sanitizer:
        raise ValueError("this functional suite has no sanitizer backend")
    if case.get("needs_non_root") and globals().get("EXECUTION_UID", os.geteuid()) == 0:
        return Result(None, signal_name="SKIP_ROOT")
    executable = str(Path(cmd[0]).resolve(strict=True))
    xdev_name = _xdev_name(case)
    with tempfile.TemporaryDirectory(prefix="filesystem-case-") as temp:
        root = Path(temp).resolve()
        validate_case(case, root)
        xdev_dir = None
        opened: list = []
        try:
            fresh_ns = time.time_ns() - FRESH_SLACK_NS
            for entry in case.get("fixture", []):
                for key in ("mtime_ns", "atime_ns"):
                    if entry.get(key, -1) >= fresh_ns:
                        raise ValueError("fixture times must lie in the past")
            realms = ()
            if xdev_name is not None:
                xdev_dir = make_xdev(root, xdev_name)
                realms = (xdev_dir,)
            xdev = (xdev_name, xdev_dir) if xdev_dir is not None else None
            materialize_fixture(case.get("fixture", []), root, realms)
            for arg in case["args"]:
                safe_path(root, arg, realms)
            origins = (fixture_inodes(case.get("fixture", []), root, xdev)
                       if case.get("origin_paths") else None)
            env = {"PATH": "/usr/bin:/bin", "LC_ALL": "C", "LANG": "C",
                   "LANGUAGE": "C", "TZ": "UTC", "HOME": str(root), "TMPDIR": str(root)}
            env.update(case.get("env", {}))
            faults = case.get("faults", {})
            stdin_data = base64.b64decode(case.get("stdin_b64", ""))
            stdin, feed = subprocess.PIPE, stdin_data
            if case.get("stdin_tty"):
                master, slave = pty.openpty()
                opened += [master, slave]
                os.write(master, _tty_input(stdin_data))
                stdin, feed = slave, None
            elif faults.get("stdin") == "closed":
                stdin, feed = subprocess.DEVNULL, None
            streams = {}
            for name in ("stdout", "stderr"):
                if faults.get(name) == "/dev/full":
                    streams[name] = os.open("/dev/full", os.O_WRONLY)
                    opened.append(streams[name])
                else:
                    streams[name] = subprocess.PIPE
            closed = [fd for fd, name in ((0, "stdin"), (1, "stdout"), (2, "stderr"))
                      if faults.get(name) == "closed"]
            preexec = None
            if closed:
                def preexec():
                    for fd in closed:
                        os.close(fd)
            proc = subprocess.Popen(
                [ARGV0, *cmd[1:], *case["args"]], executable=executable, cwd=root, env=env,
                stdin=stdin, stdout=streams["stdout"], stderr=streams["stderr"],
                umask=int(case.get("umask", "0022"), 8), start_new_session=True,
                **({"preexec_fn": preexec} if preexec else {}),
            )
            if case.get("stdin_tty"):
                os.close(opened.pop())  # the parent's copy of the terminal's slave side
            try:
                out, err = proc.communicate(feed, timeout=case.get("timeout", 10))
            except subprocess.TimeoutExpired:
                os.killpg(proc.pid, signal.SIGKILL)
                proc.communicate()
                return Result(None, timed_out=True)
            result = Result(proc.returncode, out or b"", err or b"")
            if proc.returncode < 0:
                result.signal_name = signal.Signals(-proc.returncode).name
            result.modes = snapshot_tree(root, case.get("mode_paths", []),
                                         {key: case.get(key, []) for key in OBSERVE_KEYS}, fresh_ns,
                                         xdev, origins)
            return result
        finally:
            for fd in opened:
                try:
                    os.close(fd)
                except OSError:
                    pass
            restore_writable(root)
            if xdev_dir is not None and os.path.lexists(xdev_dir):
                restore_writable(xdev_dir)
                shutil.rmtree(xdev_dir, ignore_errors=True)


# Linux benchmark v1: refuse native execution and unisolated candidates.
_original_execute = execute
def execute(case, cmd, *args, **kwargs):
    import platform
    from pathlib import Path
    if platform.system() != "Linux" or not Path("/.dockerenv").is_file():
        raise RuntimeError("Linux Docker execution required")
    if Path(cmd[0]).resolve() != Path("/opt/gnu/bin/mv"):
        raise RuntimeError("Candidate execution blocked pending isolated Docker adapter validation")
    return _original_execute(case, cmd, *args, **kwargs)
