"""Shared pytest setup.

With --basetemp, the pipeline's container-mounted scratch dirs (src.sandbox.docker.temp_base)
go next to it, so `pytest --basetemp=runs/tmp/pytest` keeps every bind-mount source under one
Docker-readable dir. A sibling, not a child: pytest empties --basetemp when it first uses it.
"""

from __future__ import annotations

import os
import tempfile
from pathlib import Path


def pytest_configure(config):
    basetemp = config.option.basetemp
    if basetemp:
        scratch = Path(basetemp).resolve()
        scratch = scratch.with_name(scratch.name + "-scratch")
        scratch.mkdir(parents=True, exist_ok=True)
        os.environ["TMPDIR"] = str(scratch)
        tempfile.tempdir = None  # drop gettempdir()'s cached value
