#!/usr/bin/env python3
"""Capture an attempt's generated sources.

Called by src/harness/run_experiment.sh once an attempt finishes:

  * flatten every kept source file into <attempt>/candidate/
  * check the copied test directories against the repository originals and
    preserve anything the agent touched

The working directory lives in the run's scratch folder and is removed with it.

Flattening keeps browsing cheap: candidate/new_mkdir.c rather than
candidate/src/new_mkdir/new_mkdir.c. analyze_experiment.py resolves the source
as `<attempt>/candidate/<source_path>`, so the experiment metadata records the
flattened name.
"""

from __future__ import annotations

import argparse
import fnmatch
import hashlib
import json
import shutil
import sys
from pathlib import Path


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def is_within(path: Path, parents: list[Path]) -> bool:
    return any(path == parent or parent in path.parents for parent in parents)


def collect_sources(
    workdir: Path,
    keep_globs: list[str],
    excluded: list[Path],
) -> list[Path]:
    found = []
    for path in sorted(workdir.rglob("*")):
        if not path.is_file() or path.is_symlink():
            continue
        if is_within(path, excluded):
            continue
        if any(fnmatch.fnmatch(path.name, pattern) for pattern in keep_globs):
            found.append(path)
    return found


def flatten_name(relative: Path, taken: set[str]) -> str:
    """Basename, disambiguated by parent directory only when it collides."""
    name = relative.name
    if name not in taken:
        return name
    parent = relative.parent.name or "root"
    mangled = f"{parent}__{name}"
    suffix = 2
    while mangled in taken:
        mangled = f"{parent}__{suffix}__{name}"
        suffix += 1
    return mangled


def capture(
    workdir: Path,
    attempt_dir: Path,
    keep_globs: list[str],
    test_dirs: list[str],
) -> dict:
    excluded = [workdir / split_test_dir(spec)[1] for spec in test_dirs]
    excluded.append(workdir / "build")
    # Legacy OpenCode attempts contain a scratch .git boundary. It is never
    # agent-authored source; new generator attempts use --no-git and do not create
    # it, but retaining the exclusion keeps legacy capture/pruning safe.
    excluded.append(workdir / ".git")

    candidate_dir = attempt_dir / "candidate"
    if candidate_dir.exists():
        shutil.rmtree(candidate_dir)
    candidate_dir.mkdir(parents=True, exist_ok=True)

    sources = collect_sources(workdir, keep_globs, excluded)

    manifest: dict[str, str] = {}
    taken: set[str] = set()

    for source in sources:
        relative = source.relative_to(workdir)
        flat = flatten_name(relative, taken)
        taken.add(flat)
        manifest[str(relative)] = flat
        shutil.copy2(source, candidate_dir / flat)

    (candidate_dir / "manifest.json").write_text(
        json.dumps(
            {"workdir_relative_to_flat": manifest}, indent=2, sort_keys=True
        )
        + "\n",
        encoding="utf-8",
    )

    return {
        "files_captured": len(sources),
        "flattened": manifest,
        "collisions_mangled": sorted(
            flat for relative, flat in manifest.items() if Path(relative).name != flat
        ),
    }


def is_python_bytecode_artifact(relative: Path) -> bool:
    return "__pycache__" in relative.parts or relative.suffix == ".pyc"


def relative_files(root: Path) -> dict[str, Path]:
    return {
        str(path.relative_to(root)): path
        for path in sorted(root.rglob("*"))
        if path.is_file()
        and not path.is_symlink()
        and not is_python_bytecode_artifact(path.relative_to(root))
    }


def split_test_dir(spec: str) -> tuple[str, str]:
    """`SRC[:DEST]` -> (source, destination).

    DEST is where the agent saw the tests inside the working directory; SRC is
    where that content came from, which for a lineage stage is a generated
    per-checkpoint bundle rather than the suite itself. With no DEST the two are
    the same, which is the original behavior.

    Split on the LAST colon, not the first: DEST is a normalized relative path
    and so never contains one, while SRC may be absolute -- and on Windows an
    absolute path starts with a drive letter and a colon.
    """
    source, separator, destination = spec.rpartition(":")
    return (source, destination) if separator else (destination, destination)


def check_test_dirs(
    workdir: Path,
    attempt_dir: Path,
    repository: Path,
    test_dirs: list[str],
) -> dict:
    """Compare the per-attempt test copies with the originals they came from.

    Every prompt forbids modifying the visible tests, and the continuation
    prompt repeats that instruction each loop. Deleting the copies without
    checking would destroy the evidence that the instruction was violated.
    """
    report: dict[str, dict] = {}
    preserved_root = attempt_dir / "tampered-tests"
    tampered_total = 0

    for spec in test_dirs:
        source, relative = split_test_dir(spec)
        copy_root = workdir / relative
        source_path = Path(source)
        source_root = source_path if source_path.is_absolute() else repository / source
        if not copy_root.is_dir() or not source_root.is_dir():
            continue

        copies = relative_files(copy_root)
        originals = relative_files(source_root)

        modified, added, deleted = [], [], []
        for name, path in copies.items():
            original = originals.get(name)
            if original is None:
                added.append(name)
            elif sha256_file(path) != sha256_file(original):
                modified.append(name)
        deleted = sorted(set(originals) - set(copies))

        for name in modified + added:
            destination = preserved_root / relative / name
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(copies[name], destination)

        tampered_total += len(modified) + len(added) + len(deleted)
        report[relative] = {
            "modified": sorted(modified),
            "added": sorted(added),
            "deleted": deleted,
        }

    return {
        "clean": tampered_total == 0,
        "tampered_file_count": tampered_total,
        "directories": report,
    }


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--workdir", type=Path, required=True)
    parser.add_argument("--attempt-dir", type=Path, required=True)
    parser.add_argument("--repository", type=Path, default=Path("."))
    parser.add_argument("--keep-glob", action="append", default=[])
    parser.add_argument(
        "--test-dir",
        action="append",
        default=[],
        help="SRC[:DEST]; DEST is the workdir-relative path the agent saw.",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if not args.workdir.is_dir():
        raise SystemExit(f"working directory not found: {args.workdir}")

    keep_globs = args.keep_glob or ["*.c", "*.h", "*.rs"]
    result = capture(args.workdir, args.attempt_dir, keep_globs, args.test_dir)
    integrity = check_test_dirs(
        args.workdir, args.attempt_dir, args.repository, args.test_dir
    )
    print(
        json.dumps(
            {
                "files_captured": result["files_captured"],
                "collisions_mangled": result["collisions_mangled"],
                "test_dir_integrity": integrity,
            },
            separators=(",", ":"),
        )
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
