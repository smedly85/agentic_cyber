"""Decision (b) audit: nothing a C lineage agent sees at a checkpoint -- the
staged bundle, the rendered prompt, judge feedback and the repair prompt --
names a later or out-of-ladder option, a later contract, a GNU source path or
a corpus case name (src/harness/checkpoint_audit.py)."""

from __future__ import annotations

import json
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "src" / "harness"))

import checkpoint_audit  # noqa: E402
import checkpoint_scope  # noqa: E402
from linux_utilities_catalog import manifest_path  # noqa: E402

C_SELECTORS = ("c-cp", "c-mkdir", "c-mv", "c-sort", "c-grep")
ALL = [(selector, checkpoint) for selector in C_SELECTORS
       for checkpoint in json.loads(manifest_path(REPO, selector).read_text())["checkpoints"]]


@pytest.mark.parametrize("selector,checkpoint", ALL,
                         ids=[f"{s}-{c['id']}" for s, c in ALL])
def test_checkpoint_material_has_no_findings(selector, checkpoint):
    assert checkpoint_audit.checkpoint_findings(selector, checkpoint) == []


def test_audit_catches_each_kind_of_finding():
    spellings = checkpoint_scope.checkpoint_spellings("c-mkdir", [])
    assert checkpoint_audit.option_spellings(spellings, "use --parents here") == ["--parents"] * 3
    assert checkpoint_audit.option_spellings(spellings, r"stderr regex 'a\ \-v\ b'")
    assert not checkpoint_audit.option_spellings(spellings, "    cc -std=c11 -o build/c_mkdir -p")
    gnu = checkpoint_audit.gnu_path_pattern("c-mkdir", REPO)
    assert gnu.search("see lib/mkdir-p.c:122")
    assert gnu.search("mkdir-p.c:122-128")
    assert not gnu.search("src/c_mkdir/c_mkdir.c") or gnu.search("src/c_mkdir/c_mkdir.c").group(0) \
        == "src/c_mkdir/c_mkdir.c"
    assert not gnu.search("test_main_cli.c:57: CHECK failed")


def test_feedback_sample_uses_neutral_ids(tmp_path):
    checkpoint = json.loads(manifest_path(REPO, "c-mv").read_text())["checkpoints"][0]
    log, report = checkpoint_audit.feedback_sample("c-mv", checkpoint, REPO, tmp_path)
    data = json.loads(report.read_text())
    assert data["failures"] and all(name.startswith("case-") for name, _, _ in data["failures"])
    assert "FAIL      case-0001" in log
