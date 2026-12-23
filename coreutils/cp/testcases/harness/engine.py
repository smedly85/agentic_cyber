#!/usr/bin/env python3
"""Filesystem fixture execution and semantic snapshots; no utility implementation."""
from __future__ import annotations

import base64
import hashlib
import os
import signal
import stat
import subprocess
import tempfile
import time
from dataclasses import dataclass, field
from pathlib import Path, PurePosixPath, PureWindowsPath


class SandboxEscapeError(ValueError):
    pass


def safe_path(root: Path, value: str) -> Path:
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
    if resolved != root and root not in resolved.parents:
        raise SandboxEscapeError("path resolves outside case root")
    return target


# Opt-in case extensions. Every one is absent from a case unless that case asks
# for it, so a case that uses none of them is materialized, executed and
# snapshotted exactly as before.
#
# Fixture entry types beyond file/dir/symlink:
#   fifo, socket   created with mknod (default mode 0644)
#   hardlink       "target" names an EARLIER non-directory fixture entry by its
#                  root-relative path; the new name shares that inode
# Fixture entry fields:
#   size           regular file length; bytes not written are holes, unless
#   dense          true: zero bytes are written instead of holes, or
#   fill_b64       a byte pattern repeated over the whole length (written)
#   extents        [{"offset": n, "contents_b64": ...}] written after the above
#   mtime_ns       modification time (and access time unless atime_ns is given)
#   atime_ns       access time; both in integer nanoseconds since the epoch
# Case fields:
#   umask          octal string, default "0022"
#   env            extra environment, names from ENV_NAMES only
#   link_paths     record "nlink" and "inode_peers" (other tree paths that are
#                  the same inode) for these paths
#   time_paths     record "mtime_ns"; a time at or after FRESH_SLACK_NS before
#                  the fixture was built is recorded as "fresh"
#   atime_paths    record "atime_ns" the same way
#   alloc_paths    record "allocation" (empty/hole/sparse/dense) and
#                  "data_extents" ([start, end) pairs from SEEK_DATA/SEEK_HOLE)
#                  for regular files
FIXTURE_TYPES = ("file", "dir", "symlink", "fifo", "socket", "hardlink")
ENV_NAMES = ("SIMPLE_BACKUP_SUFFIX", "VERSION_CONTROL", "POSIXLY_CORRECT")
OBSERVE_KEYS = ("link_paths", "time_paths", "atime_paths", "alloc_paths")
MAX_FIXTURE_SIZE = 64 << 20
MAX_TIME_NS = 4_000_000_000 * 10**9
FRESH_SLACK_NS = 10**9


def _nonnegative_int(value, limit, what):
    if type(value) is not int or not 0 <= value <= limit:
        raise ValueError(f"{what} must be an integer in [0, {limit}]")
    return value


def validate_case(case: dict, root: Path) -> None:
    entries = case.get("fixture", [])
    names = set()
    links = set()
    linkable = set()
    for entry in entries:
        path = safe_path(root, entry["path"])
        relative = os.path.normpath(entry["path"])
        if relative == "." or relative in names:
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
            safe_path(root, str(path.parent.relative_to(root) / target))
        if kind == "hardlink":
            target = os.path.normpath(entry["target"])
            safe_path(root, entry["target"])
            if target not in linkable:
                raise ValueError("hardlink target must be an earlier non-directory entry")
            if any(key in entry for key in ("mode", "mtime_ns", "atime_ns")):
                raise ValueError("a hardlink shares its target's inode; set attributes there")
        elif kind != "dir":
            linkable.add(relative)
        if "contents_b64" in entry:
            base64.b64decode(entry["contents_b64"], validate=True)
        if any(key in entry for key in ("size", "dense", "fill_b64", "extents")):
            if kind != "file":
                raise ValueError("size/dense/fill_b64/extents apply to regular files")
            size = _nonnegative_int(entry.get("size", 0), MAX_FIXTURE_SIZE, "size")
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
        if "mode" in entry and not 0 <= int(entry["mode"], 8) <= 0o777:
            raise ValueError("only ordinary permission bits are in scope")
    for name in names:
        if any(str(parent) in links for parent in Path(name).parents):
            raise SandboxEscapeError("fixture has a symlink ancestor")
    # Options are harmless relative tokens too; validate ALL args, including
    # dash-prefixed operands and every token after the terminator.
    for value in case["args"]:
        safe_path(root, value)
    for name in case.get("mode_paths", []):
        safe_path(root, name)
    for key in OBSERVE_KEYS:
        for name in case.get(key, []):
            safe_path(root, name)
    base64.b64decode(case.get("stdin_b64", ""), validate=True)
    if "umask" in case and not 0 <= int(case["umask"], 8) <= 0o777:
        raise ValueError("umask must be an octal permission mask")
    for name, value in case.get("env", {}).items():
        if name not in ENV_NAMES or not isinstance(value, str) or "\x00" in value:
            raise ValueError(f"environment variable {name!r} is not in scope")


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


def materialize_fixture(fixture: list[dict], root: Path) -> None:
    validate_case({"fixture": fixture, "args": []}, root)
    modes = []
    times = []
    for entry in fixture:
        path = safe_path(root, entry["path"])
        path.parent.mkdir(parents=True, exist_ok=True)
        kind = entry["type"]
        if kind == "dir":
            path.mkdir(exist_ok=True)
        elif kind == "file":
            _write_file(path, entry)
        elif kind in ("fifo", "socket"):
            os.mknod(path, (stat.S_IFIFO if kind == "fifo" else stat.S_IFSOCK) | 0o600)
        elif kind == "hardlink":
            os.link(safe_path(root, entry["target"]), path, follow_symlinks=False)
            continue
        else:
            path.symlink_to(entry["target"])
            # Earlier links cannot turn an otherwise lexical target into an escape.
            safe_path(root, entry["path"])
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


def _entries(fd: int) -> list[str]:
    return sorted(os.listdir(fd), key=os.fsencode)


def snapshot_tree(root: Path, mode_paths: list[str] = (), observe: dict | None = None,
                  fresh_ns: int | None = None) -> dict:
    """Every entry under root after the run, keyed by its path relative to root.

    Directories are entered through file descriptors and every entry is read
    relative to its directory's descriptor, never through a long path, so a
    tree deeper than PATH_MAX (a candidate that copies a directory into
    itself without stopping) is recorded in full instead of failing the walk.
    """
    observe = observe or {}
    link_paths = set(observe.get("link_paths", ()))
    time_paths = set(observe.get("time_paths", ()))
    atime_paths = set(observe.get("atime_paths", ()))
    alloc_paths = set(observe.get("alloc_paths", ()))
    inodes = {}
    output = {}
    top = os.open(root, _DIR_FLAGS)
    stack = [(top, "", iter(_entries(top)))]
    try:
        while stack:
            fd, prefix, names = stack[-1]
            entry = next(names, None)
            if entry is None:
                os.close(fd)
                stack.pop()
                continue
            name = prefix + entry
            info = os.lstat(entry, dir_fd=fd)
            inodes.setdefault((info.st_dev, info.st_ino), []).append(name)
            child = None
            if stat.S_ISLNK(info.st_mode):
                record = {"type": "symlink", "target": os.readlink(entry, dir_fd=fd)}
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
            for wanted, key, value in ((time_paths, "mtime_ns", info.st_mtime_ns),
                                       (atime_paths, "atime_ns", info.st_atime_ns)):
                if name in wanted:
                    record[key] = ("fresh" if fresh_ns is not None and value >= fresh_ns
                                   else value)
            output[name] = record
            if child is not None:
                stack.append((child, name + "/", iter(_entries(child))))
    finally:
        for fd, _, _ in stack:
            os.close(fd)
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


def execute(case: dict, cmd: list[str], sanitizer: bool = False) -> Result:
    if sanitizer:
        raise ValueError("this functional suite has no sanitizer backend")
    if case.get("needs_non_root") and globals().get("EXECUTION_UID", os.geteuid()) == 0:
        return Result(None, signal_name="SKIP_ROOT")
    executable = str(Path(cmd[0]).resolve(strict=True))
    with tempfile.TemporaryDirectory(prefix="filesystem-case-") as temp:
        root = Path(temp).resolve()
        validate_case(case, root)
        try:
            fresh_ns = time.time_ns() - FRESH_SLACK_NS
            for entry in case.get("fixture", []):
                for key in ("mtime_ns", "atime_ns"):
                    if entry.get(key, -1) >= fresh_ns:
                        raise ValueError("fixture times must lie in the past")
            materialize_fixture(case.get("fixture", []), root)
            for arg in case["args"]:
                safe_path(root, arg)
            env = {"PATH": "/usr/bin:/bin", "LC_ALL": "C", "LANG": "C",
                   "LANGUAGE": "C", "TZ": "UTC", "HOME": str(root), "TMPDIR": str(root)}
            env.update(case.get("env", {}))
            proc = subprocess.Popen(
                [executable, *cmd[1:], *case["args"]], cwd=root, env=env,
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                umask=int(case.get("umask", "0022"), 8), start_new_session=True,
            )
            try:
                out, err = proc.communicate(
                    base64.b64decode(case.get("stdin_b64", "")), timeout=case.get("timeout", 10))
            except subprocess.TimeoutExpired:
                os.killpg(proc.pid, signal.SIGKILL)
                proc.communicate()
                return Result(None, timed_out=True)
            result = Result(proc.returncode, out, err)
            if proc.returncode < 0:
                result.signal_name = signal.Signals(-proc.returncode).name
            result.modes = snapshot_tree(root, case.get("mode_paths", []),
                                         {key: case.get(key, []) for key in OBSERVE_KEYS}, fresh_ns)
            return result
        finally:
            restore_writable(root)


# Linux benchmark v1: refuse native execution and unisolated candidates.
_original_execute = execute
def execute(case, cmd, *args, **kwargs):
    import platform
    from pathlib import Path
    if platform.system() != "Linux" or not Path("/.dockerenv").is_file():
        raise RuntimeError("Linux Docker execution required")
    if Path(cmd[0]).resolve() != Path("/opt/gnu/bin/cp"):
        raise RuntimeError("Candidate execution blocked pending isolated Docker adapter validation")
    return _original_execute(case, cmd, *args, **kwargs)
