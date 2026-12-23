"""Checkpoint case selection (user decision b): the option-spelling rule,
dual consistency, neutral case ids, and that the bundle and both judges use
the one selection (src/harness/checkpoint_scope.py)."""

from __future__ import annotations

import base64
import gzip
import json
import re
import shutil
import sys
import types
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "src" / "harness"))

import checkpoint_scope as cs  # noqa: E402
import docker_benchmark as db  # noqa: E402
import stage_test_bundle  # noqa: E402
from linux_utilities_catalog import manifest_path, public_corpus_path, heldout_corpus_path, suite_root  # noqa: E402

C_SELECTORS = ("c-cp", "c-mkdir", "c-mv", "c-sort", "c-grep", "c-nas", "c-fsw")
GNU_SOURCES = {u: f"coreutils/{u}/gnu/src/{u}.c" for u in ("mkdir", "cp", "mv", "sort", "grep")}
GNU_SOURCES["nas"] = "5g/nas/open5gs/driver/nas.c"
GNU_SOURCES["fsw"] = "cfs/fsw/cfs/driver/fsw.c"


def checkpoints(selector):
    return json.loads(manifest_path(REPO, selector).read_text())["checkpoints"]


ALL = [(s, c["id"], tuple(c["implemented_flags"])) for s in C_SELECTORS for c in checkpoints(s)]


# --- GNU option tables ------------------------------------------------------------

@pytest.mark.parametrize("utility", sorted(GNU_SOURCES))
def test_gnu_option_table_matches_the_vendored_source(utility):
    source = (REPO / GNU_SOURCES[utility]).read_text(errors="replace")
    short = re.search(r'short_options\[\]\s*=\s*"([^"]*)"', source.replace('"\n"', ""))
    if short is None:
        short = re.search(r'getopt_long ?\(argc, argv, "([^"]*)"', source)
    spec = short.group(1).lstrip("+-")
    longs = set()
    for table in re.finditer(r"(?:const )?struct option(?: const)? \w+\[\]\s*=\s*\{(.*?)\};", source, re.S):
        longs |= set(re.findall(r'\{\s*"([^"]+)"', table.group(1)))
        if "GETOPT_SELINUX_CONTEXT_OPTION_DECL" in table.group(1):
            longs.add("context")
    longs -= cs.EXEMPT_LONG
    expected_spec, expected_longs = cs.GNU_OPTIONS[utility]
    assert spec == expected_spec
    assert longs == set(expected_longs)


def test_manifest_flags_and_aliases_are_gnu_options():
    for selector in C_SELECTORS:
        manifest = json.loads(manifest_path(REPO, selector).read_text())
        for checkpoint in manifest["checkpoints"]:
            cs.forbidden_spellings(selector[2:], checkpoint["implemented_flags"],
                                   manifest["flag_aliases"])   # raises when not


# --- the spelling rule ----------------------------------------------------------

def spell(selector, flags):
    return cs.checkpoint_spellings(selector, flags)


@pytest.mark.parametrize("args,leak", [
    (["--", "-p", "-v"], True),            # option spellings used as operands
    (["--", "--mode=700"], True),
    (["-W", "parents", "d"], True),        # -W NAME names --NAME
    (["-Wparents", "d"], True),
    (["--parentsx", "d"], True),           # contains --parents
    (["--par", "d"], True),                # abbreviation of --parents
    (["--help"], False),                   # exempt (every prompt names it)
    (["--", "plain", "dir/sub"], False),
    (["-", "d"], False),
])
def test_mkdir_000_argv_rule(args, leak):
    assert bool(spell("c-mkdir", []).in_args(args)) is leak


@pytest.mark.parametrize("args,leak", [
    (["-mv", "d"], True), (["-mZ", "d"], True), (["-m", "755", "d"], False),
    (["-pm", "u+rwx", "d"], False), (["--mode=a+t", "--parents", "d"], False),
    (["--verb", "d"], True),
])
def test_mkdir_002_argv_rule(args, leak):
    assert bool(spell("c-mkdir", ["-p", "-m"]).in_args(args)) is leak


def test_text_rule_reads_regex_as_text_and_respects_word_boundaries():
    rule = spell("c-cp", [])
    case = {"args": ["-i", "a", "b"], "stderr_regex": r"\(mode\ 0444,\ r\-\-r\-\-r\-\-\)"}
    assert cs.case_problems(case, spell("c-cp", ["-f", "-i"])) == []
    assert cs.case_problems({"args": ["a"], "stderr_b64": "Y3A6IC1yIG5vdCBzcGVjaWZpZWQK"}, rule)
    assert rule.in_text("x", "well-known re-run") == []
    assert rule.in_text("x", "Try 'cp --help' for more information.") == []


def test_named_examples_are_excluded():
    excluded = {cid: set(cs.selection("c-mkdir", flags)["visible"]["excluded"])
                for _, cid, flags in [a for a in ALL if a[0] == "c-mkdir"]}
    assert {"grammar-dashdash-option-names", "grammar-dashdash-long-mode-name",
            "grammar-invalid-short-W", "grammar-invalid-unrecognized-prefix-plus"} <= excluded["000"]
    assert {"grammar-bundle-mv-is-mode-value", "grammar-bundle-mZ-is-mode-value"} <= excluded["002"]


@pytest.mark.parametrize("selector,cid,flags", ALL)
def test_no_selected_case_spells_a_forbidden_option(selector, cid, flags):
    rule = spell(selector, flags)
    for set_name in ("visible", "hidden"):
        for case in cs.checkpoint_cases(selector, flags, set_name):
            assert cs.case_problems(case, rule) == [], (set_name, case["name"])


@pytest.mark.parametrize("selector,cid,flags", ALL)
def test_duals_stay_consistent(selector, cid, flags):
    chosen = cs.selection(selector, flags)
    visible = set(chosen["visible"]["names"].values())
    visible_base = visible | set(chosen["visible"]["excluded"])
    hidden_cases = {c["name"]: c for c in cs.load_corpus(heldout_corpus_path(REPO, selector))}
    for name in chosen["hidden"]["names"].values():
        dual = hidden_cases[name].get("dual_of")
        if dual in visible_base:
            assert dual in visible, (name, dual)
    for name in chosen["hidden"]["excluded"]:
        dual = hidden_cases[name].get("dual_of")
        assert dual not in visible, (name, dual)


@pytest.mark.parametrize("selector,cid,flags", ALL)
def test_selection_keeps_the_existing_scope_rules(selector, cid, flags):
    names = cs.case_names(selector, flags, "visible")
    original = {c["name"]: c for c in cs.load_corpus(public_corpus_path(REPO, selector))}
    config = json.loads((suite_root(REPO, selector) / "config.json").read_text())
    for name in names.values():
        case = original[name]
        assert set(case.get("flags", [])) <= set(flags)
        assert not set(case.get("tags", [])) & set(config["excluded_tags"])
        assert not case.get("absent_flags")


# --- public form ------------------------------------------------------------------

@pytest.mark.parametrize("selector", C_SELECTORS)
def test_public_cases_have_neutral_ids_and_runtime_fields_only(selector):
    flags = checkpoints(selector)[-1]["implemented_flags"]
    fields = cs.runtime_fields(selector)
    for set_name in ("visible", "hidden"):
        cases = cs.checkpoint_cases(selector, flags, set_name)
        names = cs.case_names(selector, flags, set_name)
        original = {c["name"]: c for c in cs.load_corpus(
            (public_corpus_path if set_name == "visible" else heldout_corpus_path)(REPO, selector))}
        assert [c["name"] for c in cases] == [f"case-{i:04d}" for i in range(1, len(cases) + 1)]
        for case in cases:
            assert set(case) - {"name"} <= fields
            assert not set(case) & {"tags", "flags", "dual_of", "schema", "absent_flags"}
            source = original[names[case["name"]]]
            assert {k: v for k, v in case.items() if k != "name"} == \
                {k: v for k, v in source.items() if k in fields}
            # every execution input still reaches the case container
            assert db.input_case(case, selector) == db.input_case(source, selector)


def test_rule_is_enforced_on_a_new_leaking_case(tmp_path):
    """A case added to a corpus that spells a later option never reaches a
    checkpoint, and neither does its dual."""
    root = tmp_path / "repo"
    harness = root / "coreutils/mkdir/testcases/harness"
    shutil.copytree(REPO / "coreutils/mkdir/testcases/harness", harness,
                    ignore=shutil.ignore_patterns("unit", "__pycache__"))
    public = cs.load_corpus(public_corpus_path(REPO, "c-mkdir"))
    hidden = cs.load_corpus(heldout_corpus_path(REPO, "c-mkdir"))
    template = next(c for c in public if c["name"] == "err-eexist")
    dual = next(c for c in hidden if c.get("dual_of") == "err-eexist")
    public.append(dict(template, name="new-leak", args=["--", "--verbose"]))
    hidden.append(dict(dual, name="heldout-new-leak", dual_of="new-leak"))
    public.append(dict(template, name="new-clean"))
    hidden.append(dict(dual, name="heldout-new-clean", dual_of="new-clean",
                       stderr_b64="bWtkaXI6IC1aIHNlZW4K"))   # "mkdir: -Z seen"
    for split, cases in (("visible", public), ("hidden", hidden)):
        path = root / f"coreutils/mkdir/testcases/{split}/cases.json.gz"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(gzip.compress(json.dumps({"cases": cases}).encode()))
    chosen = cs.selection("c-mkdir", [], repo=root)
    assert "new-leak" in chosen["visible"]["excluded"]
    assert "heldout-new-leak" in chosen["hidden"]["excluded"]
    assert "new-clean" in chosen["visible"]["excluded"]          # its dual leaks
    assert "heldout-new-clean" in chosen["hidden"]["excluded"]
    assert "new-leak" not in chosen["visible"]["names"].values()


# --- one selection for bundle and judges --------------------------------------------

@pytest.mark.parametrize("selector", C_SELECTORS)
def test_bundle_ships_exactly_the_visible_judge_cases(selector):
    manifest = json.loads(manifest_path(REPO, selector).read_text())
    checkpoint = manifest["checkpoints"][0]
    payload = stage_test_bundle.build_payload(REPO, manifest["test_dir"], checkpoint, selector)
    shipped = json.loads(payload["files"]["suites/linux.json.gz"])["cases"]
    assert shipped == cs.checkpoint_cases(selector, checkpoint["implemented_flags"], "visible")
    assert payload["manifest"]["cases_included"] == len(shipped)
    config = json.loads(payload["files"]["config.json"])
    assert set(config) <= {"implemented", "required_platform", "scope"}


@pytest.mark.parametrize("hidden", [False, True])
def test_judge_sends_the_checkpoint_selection(monkeypatch, hidden):
    seen = {}

    class Stop(Exception):
        pass

    def fake_cases(selector, flags, set_name, repo=None):
        seen.update(selector=selector, flags=list(flags), set=set_name)
        raise Stop

    monkeypatch.setattr(cs, "checkpoint_cases", fake_cases)
    monkeypatch.setattr(db, "settings", lambda: {"platform": "linux/arm64"})  # the committed corpora's
    with pytest.raises(Stop):
        db.judge("c-mkdir", Path("/nonexistent"), ["-p"], hidden=hidden)
    assert seen == {"selector": "c-mkdir", "flags": ["-p"], "set": "hidden" if hidden else "visible"}


# --- shipped runtime ----------------------------------------------------------------

def _load(source, name):
    module = types.ModuleType(name)
    sys.modules[name] = module          # dataclasses resolve annotations through it
    try:
        exec(compile(source, name, "exec"), module.__dict__)
    finally:
        del sys.modules[name]
    return module


@pytest.mark.parametrize("selector,cid,flags", [a for a in ALL if a[0] in ("c-grep", "c-sort")])
def test_restricted_engine_parses_selected_cases_identically(selector, cid, flags):
    utility = selector[2:]
    source = (REPO / "coreutils" / utility / "testcases/harness/engine.py").read_text()
    manifest = json.loads(manifest_path(REPO, selector).read_text())
    restricted = cs.restrict_option_tables(source, utility, flags, manifest["flag_aliases"])
    full, cut = _load(source, "engine_full"), _load(restricted, "engine_cut")
    for set_name in ("visible", "hidden"):
        for case in cs.checkpoint_cases(selector, flags, set_name):
            if utility == "grep":
                assert full.file_arguments(case["args"], case.get("env")) == \
                    cut.file_arguments(case["args"], case.get("env")), case["args"]
            else:
                assert full.file_arguments(case) == cut.file_arguments(case), case["args"]
                assert full.parse_args(case["args"], case.get("env"))["operands"] == \
                    cut.parse_args(case["args"], case.get("env"))["operands"]


def test_shipped_runtime_has_no_comments_or_docstrings():
    manifest = json.loads(manifest_path(REPO, "c-grep").read_text())
    payload = stage_test_bundle.build_payload(REPO, manifest["test_dir"], manifest["checkpoints"][0],
                                              "c-grep")
    for name in ("engine.py", "runner.py", "config.py", "props.py"):
        text = payload["files"][name].decode()
        assert "#" not in "".join(line.split("'")[0].split('"')[0] for line in text.splitlines()) \
            or name == "props.py", name
        assert "LONG_SPEC" not in text or "exclude-from" not in text


@pytest.mark.parametrize("utility,flag,option", [
    ("nas", "-e", "-e"), ("nas", "-e", "--encode"), ("nas", "-k", "-k"), ("nas", "-k", "--key"),
    ("nas", "-E", "-E"), ("nas", "-E", "--eps"), ("fsw", "-e", "-e"), ("fsw", "-e", "--encode"),
    ("fsw", "-b", "-b"), ("fsw", "-b", "--bus"), ("fsw", "-r", "-r"), ("fsw", "-r", "--reports")])
def test_line_program_boundary_probe_gives_input_the_option_would_process(monkeypatch, tmp_path, utility,
                                                                          flag, option):
    """A nas or fsw candidate that implements a later option must write output on the probe, so
    the probe's input is one that option processes; only engine inputs are sent."""
    sent = {}

    def fake_execute(selector, binary, case, mode="pipe", **kwargs):
        sent.update(case)
        return {"result": {"exit_code": 1, "stdout": {"$bytes": ""},
                           "stderr": {"$bytes": "eA=="}, "timed_out": False, "signal_name": None}}

    monkeypatch.setattr(db, "execute_case", fake_execute)
    monkeypatch.setattr(db, "settings", lambda: {})
    monkeypatch.setattr(db, "execution_profile", lambda: {})
    program = tmp_path / "program"
    program.write_bytes(b"")
    probe = db.boundary_probe(program, f"c-{utility}", option, flag)
    assert probe["rejected"]
    assert sent["args"][0] == option
    assert set(sent) == {"args", "stdin_b64"}
    assert base64.b64decode(sent["stdin_b64"]) == {"nas": db.NAS_PROBE_INPUT, "fsw": db.FSW_PROBE_INPUT}[utility][flag]
    assert (len(sent["args"]) == 2) == (flag == "-k")
