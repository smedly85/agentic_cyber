"""Snapshot the editable C project by relative name and exact contents."""

import argparse
import hashlib
import json
import os
from pathlib import Path, PureWindowsPath
import shutil
import tempfile


def relative_name(name):
    if (not isinstance(name, str) or "\\" in name or PureWindowsPath(name).drive or not name.isprintable()
            or any(part in ("", ".", "..") for part in name.split("/"))):
        raise ValueError(f"invalid project path: {name!r}")
    return name


def raise_error(error):
    raise error


def files(root):
    root = Path(root).absolute()
    if any(path.is_symlink() for path in (root, *root.parents)) or not root.is_dir():
        raise ValueError(f"expected a real project directory: {root}")
    entries = []
    for parent, dirs, names in os.walk(root, onerror=raise_error):
        for name in dirs + names:
            path = Path(parent, name)
            rel = relative_name(path.relative_to(root).as_posix())
            if path.is_symlink():
                raise ValueError(f"symlink in project: {rel}")
            if name in names:
                if path.suffix not in (".c", ".h") or not path.is_file() or path.stat().st_nlink != 1:
                    raise ValueError(f"expected a regular C source or header: {rel}")
                entries.append(rel)
    return sorted(entries)


def digest(root):
    # JSON frames paths unambiguously. File digests cover bytes, independent of
    # timestamps, traversal order, permissions and the enclosing directory.
    items = [(name, hashlib.sha256((root / name).read_bytes()).hexdigest()) for name in files(root)]
    return hashlib.sha256(json.dumps(items, separators=(",", ":")).encode()).hexdigest()


def copy_tree(source, destination):
    names = files(source)
    destination = destination.absolute()
    if any(path.is_symlink() for path in (destination, *destination.parents)):
        raise ValueError(f"symlink in snapshot destination: {destination}")
    if destination.exists() and any(destination.iterdir()):
        raise ValueError(f"snapshot destination must be empty: {destination}")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        tree = Path(tmp, "tree")
        tree.mkdir()
        for name in names:
            target = tree / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source / name, target)
        tree.replace(destination)


def validated_digest(attempt, root):
    recorded = json.loads((attempt / "metadata.json").read_text())["loops"][-1]["source_sha256_after"]
    value = digest(attempt / "candidate" / relative_name(root))
    if value != recorded:
        raise ValueError("captured project differs from the validated tree")
    return value


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["hash", "copy", "files", "present", "verify-attempt"])
    parser.add_argument("root", type=Path)
    parser.add_argument("destination", nargs="?", type=Path)
    args = parser.parse_args()
    try:
        if args.action == "copy":
            copy_tree(args.root, args.destination)
        elif args.action == "verify-attempt":
            print(validated_digest(args.root, str(args.destination)))
        elif args.action == "hash":
            print(digest(args.root))
        elif args.action == "files":
            for entry in files(args.root):
                print(args.root / entry)
        else:
            raise SystemExit(0 if any((args.root / n).stat().st_size for n in files(args.root)) else 1)
    except (OSError, ValueError, KeyError, IndexError) as error:
        parser.exit(2, f"project tree: {error}\n")
