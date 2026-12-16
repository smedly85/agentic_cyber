"""Frozen regression assertions must not depend on the oracle's program path.

The freeze runs GNU as /opt/gnu/bin/<utility> (cp's engine passes the full
path as argv[0], so GNU prints "Try '/opt/gnu/bin/cp --help'"), while the
case worker gives every candidate argv[0] = the utility name. An assertion
that includes the path (e.g. a stderr regex ending in "Try '/") fails every
correct candidate. Checked for every case a C lineage checkpoint can select.
"""

from __future__ import annotations

import base64
import gzip
import json
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
UTILITIES = ("cp", "mkdir", "mv", "sort", "grep")


def in_scope_cases(utility):
    manifest = json.loads((REPO / f"coreutils/{utility}/lineage/manifests/c.json").read_text())
    flags = set(manifest["checkpoints"][-1]["implemented_flags"])
    config = json.loads((REPO / f"coreutils/{utility}/testcases/harness/config.json").read_text())
    excluded = set(config.get("excluded_tags", []))
    for split in ("visible", "hidden"):
        path = REPO / f"coreutils/{utility}/testcases/{split}/cases.json.gz"
        for case in json.loads(gzip.decompress(path.read_bytes()))["cases"]:
            if set(case.get("flags", [])) <= flags and not set(case.get("tags", [])) & excluded:
                yield split, case


@pytest.mark.parametrize("utility", UTILITIES)
def test_no_selectable_assertion_names_the_oracle_path(utility):
    offenders = []
    for split, case in in_scope_cases(utility):
        regex = case.get("stderr_regex", "")
        texts = [base64.b64decode(case[k]) for k in ("stderr_b64", "stdout_b64") if k in case]
        if "/opt/gnu" in regex or "Try\\ '/" in regex or any(b"/opt/gnu" in t for t in texts):
            offenders.append((split, case["name"]))
    assert not offenders


def test_no_cp_case_names_the_oracle_path_even_outside_the_ladder():
    # The in-scope check above skips cases no checkpoint selects today; those
    # still ship in the corpora and count under GNU cp (--all-flags).
    offenders = []
    for split in ("visible", "hidden"):
        path = REPO / f"coreutils/cp/testcases/{split}/cases.json.gz"
        for case in json.loads(gzip.decompress(path.read_bytes()))["cases"]:
            regex = case.get("stderr_regex", "")
            if "/opt/gnu" in regex or "Try\\ '/" in regex:
                offenders.append((split, case["name"]))
    assert not offenders


def test_cp_usage_dual_is_argv0_independent():
    path = REPO / "coreutils/cp/testcases/hidden/cases.json.gz"
    case = next(c for c in json.loads(gzip.decompress(path.read_bytes()))["cases"]
                if c["name"] == "heldout-usage-no-operands-try")
    assert case["stderr_regex"] == "cp:\\ missing\\ file\\ operand\\\nTry\\ '"
    assert case["flags"] == []
