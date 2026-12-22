"""Every lineage prompt names what its checkpoint's visible tests check.

The prompts are minimal by design (docs/DECISIONS.md, "Prompts"): the
interface plus the behaviour the visible cases check. This test keeps them in
step with the frozen cases. For each selector and checkpoint, the rendered
prompt must contain every diagnostic form and stderr-regex fragment the visible
cases compare (operands as '%s', strerror text as %m, modes as %o/%p), every
environment variable and special fixture type they use, and every option
spelling the checkpoint implements; it must not name a later option. The
held-out twins of the visible cases must need nothing more. The Rust and
Python prompts must be the generated variants of the C prompts.

These are string checks, a smoke test: whether a rule actually explains the
behaviour is decided by review and by runs.
"""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "src" / "harness"))

import checkpoint_scope  # noqa: E402
import prompt_inventory  # noqa: E402
import prompt_render  # noqa: E402
import prompt_variants  # noqa: E402
from linux_utilities_catalog import laid_out_selectors, manifest_path  # noqa: E402

FIXTURE_WORDS = {"hardlink": ("hardlink", "hard link"), "fifo": ("fifo",), "socket": ("socket",)}


def _checkpoints():
    # Every target with a manifest, registered or not: prompts are checked before
    # a target is registered (docs/DECISIONS.md, "5G NAS target").
    for selector in laid_out_selectors(REPO):
        manifest = json.loads(manifest_path(REPO, selector).read_text())
        for checkpoint in manifest["checkpoints"]:
            yield pytest.param(selector, checkpoint, id=f"{selector}-{checkpoint['id']}")


def _rendered(checkpoint):
    return prompt_render.render((REPO / checkpoint["prompt"]).read_text(),
                                prompt_render.notice_text(REPO))


def _templated(text: str) -> str:
    """The prompt with every line and every `code span` templated like the cases."""
    pieces = text.splitlines() + re.findall(r"`([^`]+)`", text)
    return "\n".join(prompt_inventory.template(piece) for piece in pieces)


@pytest.mark.parametrize("selector,checkpoint", list(_checkpoints()))
def test_prompt_names_what_the_visible_cases_check(selector, checkpoint):
    text = _rendered(checkpoint)
    templated = _templated(text)
    lower = text.lower()
    missing = []
    for kind, terms in prompt_inventory.required_terms(selector, checkpoint["implemented_flags"]).items():
        for term in terms:
            if kind == "fixture types":
                found = any(word in lower for word in FIXTURE_WORDS.get(term, (term,)))
            elif kind in ("environment variables", "options", "message names", "field names"):
                found = term in text
            else:
                found = term in templated or term in text
            if not found:
                missing.append(f"{kind}: {term}")
    assert missing == []


@pytest.mark.parametrize("selector,checkpoint", list(_checkpoints()))
def test_prompt_names_no_later_option(selector, checkpoint):
    assert checkpoint_scope.text_problems(selector, checkpoint["implemented_flags"], "prompt",
                                          _rendered(checkpoint)) == []


@pytest.mark.parametrize("selector,checkpoint",
                         [p for p in _checkpoints() if p.values[0].startswith("c-")])
def test_held_out_twins_need_nothing_more(selector, checkpoint):
    flags = checkpoint["implemented_flags"]
    visible = prompt_inventory.inventory(selector, flags, "visible")
    hidden = prompt_inventory.inventory(selector, flags, "hidden")
    for key in ("stderr_forms", "env", "fixture_types", "messages", "fields"):
        assert set(hidden[key]) <= set(visible[key]), key


def test_rust_and_python_prompts_are_generated_from_c():
    assert prompt_variants.stale(REPO) == []
