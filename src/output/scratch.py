"""Scratch folders: where a run's working files live, outside its output.

A run's output folder receives only what is kept (results, code, prompts,
model conversations). Everything else a run needs while it works -- project
copies, agent workspaces, test bundles, raw logs, gateway traces -- goes in a
scratch folder under the Docker-readable temp base (`runs/tmp` by default),
which is removed when the run ends, however it ends.

Containers write files as the Docker daemon's user, which on macOS Docker
Desktop is not the host user, so a plain `shutil.rmtree` can leave them behind.
`remove_tree` deletes what is left through a container.
"""

from __future__ import annotations

import contextlib
import shutil
import subprocess
import tempfile
from pathlib import Path
from typing import Iterator

DEFAULT_IMAGE = "agent-base:latest"


def remove_tree(path: Path, image: str = DEFAULT_IMAGE) -> bool:
    """Delete PATH and everything under it; True when nothing is left."""
    path = Path(path)
    if not path.exists() and not path.is_symlink():
        return True
    if path.is_symlink() or not path.is_dir():
        path.unlink(missing_ok=True)
        return not path.exists()
    shutil.rmtree(path, ignore_errors=True)
    if path.exists():
        subprocess.run(["docker", "run", "--rm", "--network", "none", "-v", f"{path.resolve()}:/clear", image,
                        "find", "/clear", "-mindepth", "1", "-delete"], capture_output=True, check=False)
        shutil.rmtree(path, ignore_errors=True)
    return not path.exists()


def empty_dir(path: Path, image: str = DEFAULT_IMAGE) -> bool:
    """Remove everything inside PATH (keeping PATH itself); True when it is empty."""
    path = Path(path)
    for entry in list(path.iterdir()):
        try:
            if entry.is_dir() and not entry.is_symlink():
                shutil.rmtree(entry)
            else:
                entry.unlink()
        except OSError:
            pass
    if any(path.iterdir()):
        subprocess.run(["docker", "run", "--rm", "--network", "none", "-v", f"{path.resolve()}:/clear", image,
                        "find", "/clear", "-mindepth", "1", "-delete"], capture_output=True, check=False)
    return not any(path.iterdir())


@contextlib.contextmanager
def run_scratch(label: str, image: str = DEFAULT_IMAGE) -> Iterator[Path]:
    """A fresh scratch folder for one run, removed on exit."""
    from src.sandbox import docker

    root = Path(tempfile.mkdtemp(prefix=f"{label}-", dir=docker.temp_base()))
    try:
        yield root
    finally:
        remove_tree(root, image)
