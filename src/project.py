"""Input program discovery and working copies."""

from __future__ import annotations

import ast
import json
import shutil
import tomllib
from dataclasses import dataclass
from pathlib import Path, PurePosixPath
from typing import Collection, Mapping

IGNORED_DIRS = {".git", "target", "build", "__pycache__", ".agent", ".venv", "venv"}


@dataclass(frozen=True)
class Project:
    root: Path  # directory holding the program (a working copy owned by the pipeline)
    language: str  # "c" | "rust" | "python"
    kind: str  # "c_single" | "c_multi" | "rust_single" | "cargo" | "py_single" | "py_multi"
    sources: tuple[str, ...]  # paths relative to root (C: .c files; Rust: crate root file; Python: entry first, then every .py)
    crate_name: str | None = None
    source_flags: Mapping[str, tuple[str, ...]] | None = None  # build.sources: each listed file's own compiler flags


def read_source_list(root: Path, name: str) -> dict[str, tuple[str, ...]]:
    """The `build.sources` file: JSON [{"file": "a/b.c", "flags": ["-Iinc", ...]}, ...], paths relative to `root`."""
    try:
        rows = json.loads((root / name).read_text())
        listed = [(row["file"], tuple(row.get("flags", []))) for row in rows]
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as exc:
        raise ValueError(f"build.sources: cannot read {root / name}: {exc!r}") from exc
    out: dict[str, tuple[str, ...]] = {}
    for file, flags in listed:
        path = PurePosixPath(file)
        if path.is_absolute() or ".." in path.parts or path.as_posix() != file or path.suffix != ".c":
            raise ValueError(f"build.sources: not a plain relative .c path: {file!r}")
        if file in out:
            raise ValueError(f"build.sources: {file} is listed twice")
        if not (root / file).is_file():
            raise ValueError(f"build.sources: no such file: {file}")
        out[file] = flags
    if not out:
        raise ValueError(f"build.sources: {name} lists no files")
    return out


def kept_dirs(sources: Collection[str]) -> frozenset[str]:
    """Names in IGNORED_DIRS that hold a listed source (cFS has cfe/cmake/target/), so copies must keep them."""
    return frozenset(part for source in sources for part in PurePosixPath(source).parts[:-1] if part in IGNORED_DIRS)


def _rel_files(root: Path, suffix: str) -> list[str]:
    files = []
    for path in sorted(root.rglob(f"*{suffix}")):
        if any(part in IGNORED_DIRS for part in path.relative_to(root).parts[:-1]):
            continue
        files.append(path.relative_to(root).as_posix())
    return files


def discover(root: Path, language: str, source_list: str | None = None) -> Project:
    root = root.resolve()
    if source_list is not None:
        if language != "c":
            raise ValueError("build.sources is only supported for C programs")
        flags = read_source_list(root, source_list)
        return Project(root, "c", "c_single" if len(flags) == 1 else "c_multi", tuple(flags), source_flags=flags)
    if language == "c":
        sources = _rel_files(root, ".c")
        if not sources:
            raise ValueError(f"no .c files under {root}")
        return Project(root, "c", "c_single" if len(sources) == 1 else "c_multi", tuple(sources))
    if language == "rust":
        manifest = root / "Cargo.toml"
        if manifest.is_file():
            data = tomllib.loads(manifest.read_text())
            name = data.get("package", {}).get("name", root.name)
            main = "src/main.rs"
            for target in data.get("bin", []):
                if target.get("path"):
                    main = target["path"]
                    break
            if not (root / main).is_file():
                raise ValueError(f"cargo project has no binary root {main}")
            return Project(root, "rust", "cargo", (main,), name.replace("-", "_"))
        sources = _rel_files(root, ".rs")
        if len(sources) != 1:
            raise ValueError(f"expected Cargo.toml or exactly one .rs file under {root}, found {sources}")
        return Project(root, "rust", "rust_single", tuple(sources), Path(sources[0]).stem.replace("-", "_"))
    if language == "python":
        sources = _rel_files(root, ".py")
        if not sources:
            raise ValueError(f"no .py files under {root}")
        entry = python_entry(root, sources)
        ordered = (entry, *[s for s in sources if s != entry])
        return Project(root, "python", "py_single" if len(sources) == 1 else "py_multi", ordered)
    raise ValueError(f"unknown language {language!r}")


def _defines_main(path: Path) -> bool:
    try:
        tree = ast.parse(path.read_bytes())
    except (SyntaxError, ValueError):
        return False
    return any(isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)) and n.name == "main" for n in tree.body)


def python_entry(root: Path, sources: list[str]) -> str:
    """The script that is run: the only .py, else __main__.py, main.py, or the one top-level file defining main()."""
    if len(sources) == 1:
        return sources[0]
    for name in ("__main__.py", "main.py"):
        if name in sources:
            return name
    top = [s for s in sources if "/" not in s and _defines_main(root / s)]
    if len(top) == 1:
        return top[0]
    raise ValueError(f"cannot pick the Python entry script under {root}: expected __main__.py, main.py or exactly one top-level file defining main(), found {top}")


def make_working_copy(input_path: Path, dest: Path, keep: Collection[str] = ()) -> Path:
    """Copy the user's program into `dest` (never modify the input)."""
    input_path = input_path.resolve()
    if dest.exists():
        shutil.rmtree(dest)
    if input_path.is_file():
        dest.mkdir(parents=True)
        shutil.copy2(input_path, dest / input_path.name)
    elif input_path.is_dir():
        shutil.copytree(input_path, dest, ignore=shutil.ignore_patterns(*IGNORED_DIRS.difference(keep)))
    else:
        raise FileNotFoundError(input_path)
    return dest


def copy_tree(src: Path, dest: Path, keep: Collection[str] = ()) -> Path:
    if dest.exists():
        shutil.rmtree(dest)
    shutil.copytree(src, dest, ignore=shutil.ignore_patterns(*IGNORED_DIRS.difference(keep)))
    return dest
