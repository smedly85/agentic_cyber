"""C lineage function contracts (c-mkdir): manifest, selection, bundle, prompts, judges.

No Docker here: the judge paths are exercised with a fake worker. The real
worker path is checked offline by staging bundles and running both judges.
"""

from __future__ import annotations

import json
import re
import shlex
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "src" / "harness"))

import contract_tests as ct  # noqa: E402
import stage_test_bundle  # noqa: E402
from linux_utilities_catalog import available_selectors, manifest_path  # noqa: E402

SELECTOR = "c-mkdir"
CHECKPOINTS = ("000", "001", "002")


@pytest.fixture(scope="module")
def paths():
    found = ct.config(REPO, SELECTOR)
    assert found is not None
    return found


@pytest.fixture(scope="module")
def cmap(paths):
    return ct.load_map(paths)


@pytest.fixture(scope="module")
def bundles():
    out = {}
    for checkpoint in CHECKPOINTS:
        test_dir, entry = stage_test_bundle.resolve_checkpoint(REPO, SELECTOR, checkpoint)
        out[checkpoint] = stage_test_bundle.build_payload(REPO, test_dir, entry, SELECTOR)
    return out


def tags(source: str) -> list[str]:
    return [m.group(1) for m in ct._TEST_LINE.finditer(source)]


# ------------------------------------------------------------------ manifest

def test_only_c_mkdir_declares_contracts():
    enabled = [s for s in available_selectors(REPO) if ct.enabled(REPO, s)]
    assert enabled == [SELECTOR]
    for selector in available_selectors(REPO):
        manifest = json.loads(manifest_path(REPO, selector).read_text())
        if selector != SELECTOR:
            assert "contract_map" not in manifest
            assert all("contracts" not in c for c in manifest["checkpoints"])


def test_manifest_contracts_match_map(paths, cmap):
    manifest = json.loads(paths["manifest"].read_text())
    assert [c["id"] for c in manifest["checkpoints"]] == list(CHECKPOINTS)
    assert {c["id"]: c["contracts"] for c in manifest["checkpoints"]} == {
        "000": ["main", "process_dir"],
        "001": ["make_dir_parents", "mkancesdirs", "process_dir_parents"],
        "002": ["make_dir_parents_mode", "mode_adjust", "mode_compile", "mode_free",
                "process_dir_mode"],
    }
    for checkpoint in manifest["checkpoints"]:
        assert sorted(checkpoint["contracts"]) == cmap["checkpoints"][checkpoint["id"]]["introduces"]


def test_manifest_mismatch_is_refused(paths, tmp_path):
    manifest = json.loads(paths["manifest"].read_text())
    manifest["checkpoints"][1]["contracts"] = ["make_dir_parents"]
    broken = tmp_path / "c.json"
    broken.write_text(json.dumps(manifest))
    with pytest.raises(ct.ContractError, match="differ"):
        ct.load_map(dict(paths, manifest=broken))


# ------------------------------------------------------------------ selection

def test_selection_rule(paths, cmap):
    previous: set[tuple[str, str]] = set()
    for checkpoint in CHECKPOINTS:
        scope = cmap["checkpoints"][checkpoint]
        chosen = {(f, t) for f, names in ct.selection(paths, cmap, checkpoint, "visible") for t in names}
        expected = {(t["file"], t["test"]) for t in cmap["tests"].values()
                    if t["set"] == "visible"
                    and set(t["contracts"]) <= set(scope["contracts"])
                    and set(t["flags"]) <= set(scope["implemented_flags"])}
        assert chosen == expected and chosen
        assert previous <= chosen          # cumulative
        previous = chosen
        hidden = {(f, t) for f, names in ct.selection(paths, cmap, checkpoint, "hidden") for t in names}
        assert {t for _, t in hidden} == {t for _, t in chosen}   # one dual per visible test
    # nothing outside the ladder (e.g. -v) is ever selected
    assert all("-v" not in cmap["tests"][f"visible/{f}::{t}"]["flags"] for f, t in previous)


def test_selection_keeps_source_order(paths, cmap):
    for file, names in ct.selection(paths, cmap, "002", "visible"):
        order = tags((paths["visible"] / file).read_text())
        assert names == [t for t in order if t in names]


# ------------------------------------------------------------------ bundle

def test_bundle_contains_only_selected_visible_tests(paths, cmap, bundles):
    for checkpoint, payload in bundles.items():
        files = payload["files"]
        contract = {n for n in files if n.startswith("contract/")}
        chosen = dict(ct.selection(paths, cmap, checkpoint, "visible"))
        assert contract == ({"contract/contract.h", "contract/tests.json"}
                            | {f"contract/{n}" for n in ct.HARNESS_FILES}
                            | {f"contract/tests/{f}" for f in chosen})
        for name in files:
            assert "hidden" not in name and "gnu" not in name and "map.json" not in name
        for file, names in chosen.items():
            source = files[f"contract/tests/{file}"].decode()
            assert tags(source) == names
            full = tags((paths["visible"] / file).read_text())
            for absent in set(full) - set(names):
                assert not re.search(rf"\b{absent}\b", source), (checkpoint, file, absent)
        header = files["contract/contract.h"].decode()
        assert header == ct.checkpoint_header(paths, cmap, checkpoint)
        for name, contract in cmap["contracts"].items():
            declared = re.search(rf"\b{contract['symbol']}\s*\(", header) is not None
            assert declared == (name in cmap["checkpoints"][checkpoint]["contracts"]), (checkpoint, name)
        index = json.loads(files["contract/tests.json"])
        assert index["checkpoint"] == checkpoint
        assert "CONTRACT_CHECKPOINT" not in json.dumps(index)
        assert sorted(index["contracts"]) == cmap["checkpoints"][checkpoint]["contracts"]
        assert [(t["file"], t["test"]) for t in index["tests"]] == [
            (f, t) for f, names in chosen.items() for t in names]
        text = files["contract/tests.json"].decode()
        assert "hidden" not in text and "dual" not in text
        summary = payload["manifest"]["contract_tests"]
        assert summary["visible_tests_included"] == sum(len(v) for v in chosen.values())


def test_bundle_never_carries_hidden_material(paths, bundles):
    visible_lines = set()
    for source in paths["visible"].glob("test_*.c"):
        visible_lines |= {line.strip() for line in source.read_text().splitlines()}
    hidden_only = set()
    for source in paths["hidden"].glob("test_*.c"):
        for line in source.read_text().splitlines():
            line = line.strip()
            if len(line) >= 24 and line not in visible_lines:
                hidden_only.add(line)
    assert len(hidden_only) > 1000        # the duals really do differ
    for checkpoint, payload in bundles.items():
        for name, data in payload["files"].items():
            if not name.startswith("contract/"):
                continue
            lines = {line.strip() for line in data.decode().splitlines()}
            leaked = lines & hidden_only
            assert not leaked, (checkpoint, name, sorted(leaked)[:3])


def test_bundle_test_counts(bundles):
    counts = {c: p["manifest"]["contract_tests"]["visible_tests_included"] for c, p in bundles.items()}
    assert counts["000"] < counts["001"] < counts["002"]


def test_regression_part_of_bundle_is_untouched(bundles, monkeypatch):
    """The c-mkdir regression files are exactly what they were without contracts."""
    monkeypatch.setattr(stage_test_bundle.contract_tests, "bundle_files", lambda *a: {})
    for checkpoint, payload in bundles.items():
        test_dir, entry = stage_test_bundle.resolve_checkpoint(REPO, SELECTOR, checkpoint)
        plain = stage_test_bundle.build_payload(REPO, test_dir, entry, SELECTOR)
        for name, data in plain["files"].items():
            assert payload["files"][name] == data
        assert "contract_tests" not in plain["manifest"]


@pytest.mark.parametrize("selector", ["rust-mkdir", "py-mkdir", "c-cp"])
def test_other_bundles_have_no_contracts(selector):
    if selector not in available_selectors(REPO):
        pytest.skip(f"{selector} not present")
    test_dir, entry = stage_test_bundle.resolve_checkpoint(REPO, selector, "000")
    payload = stage_test_bundle.build_payload(REPO, test_dir, entry, selector)
    assert not any(n.startswith("contract/") for n in payload["files"])
    assert "contract_tests" not in payload["manifest"]
    assert ct.bundle_files(REPO, selector, "000") == {}
    assert ct.inventory(REPO, selector) == ()


def test_prune_removes_dead_helpers_and_banners():
    source = """/* file header describing every test */
#include "x.h"

#define ONLY_B(v) helper_b (v)
static int shared = 3;
static int a_only, b_only;

static void
helper_a (int v)
{
  (void) v;
}

static void
helper_b (int v)
{
  if (v) { (void) "}"; }
}

/* ===== base ===== */

CONTRACT_TEST (keep_me, "main", "")
{
  helper_a (shared);
}

/* ===== -p ===== */

/* about drop_me */
CONTRACT_TEST (drop_me, "main", "-p")
{
  ONLY_B ('}');
}
"""
    out = ct.prune_tests(source, {"keep_me"}, "/* new header */\n")
    assert out.startswith("/* new header */\n#include")
    assert "keep_me" in out and "helper_a" in out and "shared" in out
    for gone in ("drop_me", "helper_b", "ONLY_B", "-p", "about drop_me", "every test"):
        assert gone not in out
    assert "a_only, b_only" in out        # several declarators: kept
    assert "===== base =====" in out
    assert re.search(r"^CONTRACT_TEST \(keep_me", out, re.M)
    with pytest.raises(ct.ContractError):
        ct.prune_tests(source, {"nope"})


def test_fingerprint_moves_with_contract_inputs(paths, monkeypatch):
    test_dir, entry = stage_test_bundle.resolve_checkpoint(REPO, SELECTOR, "001")
    before = stage_test_bundle.fingerprint(REPO, test_dir, entry, SELECTOR)
    real = ct.bundle_files
    monkeypatch.setattr(stage_test_bundle.contract_tests, "bundle_files",
                        lambda *a: {**real(*a), "contract/extra": b"x"})
    monkeypatch.setattr(stage_test_bundle.contract_tests, "inventory", lambda *a: (("changed", 0, 0),))
    assert stage_test_bundle.fingerprint(REPO, test_dir, entry, SELECTOR) != before


# ------------------------------------------------------------------ prompts

def test_prompts_are_generated_and_current(paths, cmap):
    assert ct.render_prompts(REPO, SELECTOR, check=True) == []
    manifest = json.loads(paths["manifest"].read_text())
    for checkpoint in manifest["checkpoints"]:
        text = (REPO / checkpoint["prompt"]).read_text()
        section = text[text.index(ct.PROMPT_HEADING):text.index(ct.PROMPT_NEXT_HEADING)]
        assert text.index(ct.PROMPT_HEADING) < text.index(ct.PROMPT_NEXT_HEADING)
        assert "non-static (external)" in section and "Do not imitate GNU" in section
        cumulative = cmap["checkpoints"][checkpoint["id"]]["contracts"]
        for name in cmap["contracts"]:
            heading = f"### Contract `{name}`"
            assert (heading in section) == (name in cumulative), (checkpoint["id"], name)
            # a later contract is not even named
            assert (re.search(rf"\b{name}\b", text) is not None) == (name in cumulative), \
                (checkpoint["id"], name)
        docs = ct._header_module(paths).checkpoint_docs(cmap, checkpoint["id"])
        for name in cumulative:     # the doc as rendered for the checkpoint, modulo heading level
            for line in docs[name].splitlines():
                if line and not line.startswith("#"):
                    assert line in section
        assert "CONTRACT_CHECKPOINT" not in section
        assert "hidden" not in section.lower().replace("hidden contract tests", "")
        # the whole prompt, hand-written prose included, passes the exposure check
        assert ct._header_module(paths).exposure_problems(
            cmap, checkpoint["id"], {checkpoint["prompt"]: text}) == []


def test_prompt_text_outside_the_section_is_unchanged(paths):
    manifest = json.loads(paths["manifest"].read_text())
    for checkpoint in manifest["checkpoints"]:
        text = (REPO / checkpoint["prompt"]).read_text()
        begin = text.index(ct.PROMPT_HEADING)
        end = text.index(ct.PROMPT_NEXT_HEADING)
        stripped = text[:begin] + text[end:]
        assert ct.splice_prompt(stripped, "SECTION\n") == text[:begin] + "SECTION\n\n" + text[end:]
        assert "Generate the program" in stripped or "Inherit only" in stripped
        assert stripped.count("## Implementation and validation") == 1


def test_drifted_doc_makes_prompt_stale(paths, tmp_path, monkeypatch):
    original = ct.prompt_section
    monkeypatch.setattr(ct, "prompt_section", lambda *a: original(*a) + "drift\n")
    assert ct.render_prompts(REPO, SELECTOR, check=True) == [
        c["prompt"] for c in json.loads(paths["manifest"].read_text())["checkpoints"]]


# ------------------------------------------------------------------ build recipe

def _make_var(text: str, name: str) -> list[str]:
    """A Makefile variable's plain words (continuations joined, $(...) dropped)."""
    match = re.search(rf"^{name}\s*:=\s*((?:.*\\\n)*.*)$", text, re.M)
    assert match, name
    value = match.group(1).replace("\\\n", " ")
    while "$(" in value:
        value = re.sub(r"\$\([^()]*\)", " ", value)
    return value.split()


def test_recipe_matches_contract_makefile(paths):
    makefile = (paths["harness"] / "Makefile").read_text()
    assert tuple(_make_var(makefile, "LINEAGE_CFLAGS")) == ct.CANDIDATE_CFLAGS
    assert tuple(_make_var(makefile, "WRAPS")) == ct.WRAPS
    test_flags = [f for f in _make_var(makefile, "TEST_CFLAGS") if not f.startswith("-I")]
    assert tuple(test_flags) == ct.TEST_CFLAGS
    worker = (REPO / "src/harness/docker_benchmark_worker.py").read_text()
    compile_flags = "'-std=c11', '-D_POSIX_C_SOURCE=200809L',\n                                     '-Wall', '-Wextra', '-Werror', '-pedantic', '-O2'"
    assert compile_flags in worker        # the lineage build itself
    assert "-Dmain=mkdir_main" in worker


# ------------------------------------------------------------------ judges

class FakeWorker:
    def __init__(self, status="pass"):
        self.calls = []
        self.status = status

    def __call__(self, action, request, timeout=90):
        self.calls.append((action, request, timeout))
        tests = [{"set": request["set"], "file": f, "test": t, "status": self.status,
                  "contracts": [], "flags": [], "message": "boom" if self.status == "fail" else ""}
                 for f, names in request["selection"] for t in names]
        return {"results": ct.summary(tests, request["checkpoint"], request["set"])}


@pytest.fixture()
def benchmark(monkeypatch):
    import docker_benchmark
    worker = FakeWorker()
    monkeypatch.setattr(docker_benchmark, "invoke", worker)
    return docker_benchmark, worker


def _source(tmp_path):
    source = tmp_path / "src" / "c_mkdir" / "c_mkdir.c"
    source.parent.mkdir(parents=True)
    source.write_text("int main(int argc, char *argv[]) { (void) argc; (void) argv; return 0; }\n")
    return source


@pytest.mark.parametrize("hidden", [False, True])
def test_contract_pass_sends_one_set(benchmark, paths, cmap, tmp_path, hidden):
    docker_benchmark, worker = benchmark
    manifest = json.loads(paths["manifest"].read_text())
    results = docker_benchmark.contract_pass(SELECTOR, ["-p"], hidden, _source(tmp_path), manifest)
    (action, request, timeout), = worker.calls
    set_name = "hidden" if hidden else "visible"
    assert action == "contract" and timeout >= 600
    assert request["set"] == set_name and request["checkpoint"] == "001"
    assert "checkpoint_number" not in request
    chosen = ct.selection(paths, cmap, "001", set_name)
    assert request["selection"] == [[f, n] for f, n in chosen]
    assert set(request["tests"]) == {f for f, _ in chosen}
    for file, names in chosen:      # pruned to the checkpoint, like the bundle
        assert tags(request["tests"][file]) == names
    assert set(request["harness"]) == {*ct.HARNESS_FILES, "contract_results.py", "contract.h"}
    assert request["harness"]["contract.h"] == ct.checkpoint_header(paths, cmap, "001")
    assert "process_dir_mode" not in request["harness"]["contract.h"]
    assert results["set"] == set_name and results["ok"]


def test_contract_pass_is_noop_for_other_selectors(benchmark):
    docker_benchmark, worker = benchmark
    manifest = json.loads(manifest_path(REPO, "c-cp").read_text())
    assert docker_benchmark.contract_pass("c-cp", [], False, None, manifest) is None
    assert worker.calls == []


def test_missing_source_is_build_failed(benchmark, tmp_path):
    docker_benchmark, worker = benchmark
    manifest = json.loads(manifest_path(REPO, SELECTOR).read_text())
    results = docker_benchmark.contract_pass(SELECTOR, [], False, tmp_path / "absent.c", manifest)
    assert worker.calls == [] and not results["ok"]
    assert set(results["counts"]) == {"build_failed"}


def test_feedback_and_status():
    results = ct.summary([
        {"file": "test_a.c", "test": "t1", "status": "pass", "contracts": ["main"]},
        {"file": "test_a.c", "test": "t2", "status": "fail", "contracts": ["main"], "message": "x == 1"},
        {"file": "test_b.c", "test": "t3", "status": "missing", "contracts": ["process_dir"],
         "message": "contract process_dir is not defined"},
    ], "000", "visible")
    text = ct.feedback(results)
    assert "Contract tests (checkpoint 000, visible): 3 selected: 1 pass, 1 fail, 1 missing" in text
    assert "test_a.c::t2 [main]: x == 1" in text and "t1" not in text
    assert ct.combine_status(0, results) == 1
    assert ct.combine_status(3, results) == 3
    assert ct.combine_status(0, {"ok": True}) == 0
    with pytest.raises(ct.ContractError):
        ct.feedback(dict(results, set="hidden"))


def test_contract_action_uses_compiler_image_as_normal_user(monkeypatch):
    import docker_benchmark
    monkeypatch.setattr(docker_benchmark, "settings", lambda: {
        "platform": "linux/amd64", "oracle_image": "sha256:" + "a" * 64,
        "compiler_image": "sha256:" + "b" * 64})
    args = docker_benchmark.command("contract", "n")
    assert args[args.index("-i") + 1] == "sha256:" + "b" * 64
    assert args[args.index("--user") + 1] == "1000:1000"
    assert "--network" in args and args[args.index("--network") + 1] == "none"


def _judge_stub(docker_benchmark, monkeypatch, captured):
    def judge(selector, candidate, flags, hidden=False, report_path=None, **kwargs):
        captured.update(selector=selector, flags=flags, hidden=hidden, **kwargs)
        return {"status": 0}
    monkeypatch.setattr(docker_benchmark, "judge", judge)


def test_visible_judge_entry_passes_the_source(monkeypatch):
    import docker_benchmark
    captured = {}
    _judge_stub(docker_benchmark, monkeypatch, captured)
    judge_sh = (REPO / "coreutils/mkdir/lineage/judges/c.sh").read_text()
    assert "docker_benchmark.py\" judge --utility c-mkdir" in judge_sh
    assert docker_benchmark.main(["judge", "--utility", SELECTOR, "--candidate", "build/c_mkdir",
                                  "--", "-p"]) == 0
    assert captured["contract_source"] == Path("src/c_mkdir/c_mkdir.c")
    assert captured["hidden"] is False and captured["flags"] == ["-p"]


def test_heldout_judge_runs_hidden_contracts(monkeypatch, tmp_path):
    import docker_benchmark
    import heldout_judge
    captured = {}
    _judge_stub(docker_benchmark, monkeypatch, captured)
    suite = tmp_path / "tests" / "c-mkdir-test-suite"
    suite.mkdir(parents=True)
    (suite / "config.json").write_text(json.dumps({"implemented": ["-p", "-m"]}))
    manifest = json.loads(manifest_path(REPO, SELECTOR).read_text())
    command = shlex.split(manifest["extra_test_command"])
    assert command[1].endswith("heldout_judge.py")
    assert heldout_judge.main([*command[2:], "--workdir", str(tmp_path)]) == 0
    assert captured["hidden"] is True and captured["flags"] == ["-p", "-m"]
    assert captured["contract_source"] == (tmp_path / "src/c_mkdir/c_mkdir.c").resolve()


def test_hidden_results_print_counts_only(benchmark, capsys, monkeypatch, tmp_path):
    """judge(hidden=True) never prints individual hidden contract tests."""
    docker_benchmark, worker = benchmark
    worker.status = "fail"
    manifest = json.loads(manifest_path(REPO, SELECTOR).read_text())
    results = docker_benchmark.contract_pass(SELECTOR, [], True, _source(tmp_path), manifest)
    assert not results["ok"]
    source = (REPO / "src/harness/docker_benchmark.py").read_text()
    block = source[source.index("contracts = None if cases_override"):source.index("if report_path:")]
    assert "if not hidden:" in block and "feedback(contracts)" in block
    assert "Held-out contract tests complete; counts=" in source


def test_repair_prompt_lists_visible_contract_failures(tmp_path):
    import repair_prompt
    contract = ct.summary([
        {"file": "test_a.c", "test": "t1", "status": "pass"},
        {"file": "test_a.c", "test": "t2", "status": "fail", "message": "errno == 2, expected 17"},
    ], "001", "visible")
    report = tmp_path / "public-validation-1.json"
    report.write_text(json.dumps({"counts": {"PASS": 9, "FAIL": 1},
                                  "failures": [["case-1", "FAIL", "stderr differs"]],
                                  "contract_tests": contract}))
    failures, summary = repair_prompt.failures_from_json_report(report)
    assert [f.name for f in failures] == ["case-1", "test_a.c::t2"]
    assert failures[1].group == "contract fail" and "expected 17" in failures[1].detail
    assert summary == "9/10 pass; contract tests 1/2 pass"
    # regression clean, contracts failing: still structured failures
    report.write_text(json.dumps({"counts": {"PASS": 10}, "failures": [], "contract_tests": contract}))
    failures, _ = repair_prompt.failures_from_json_report(report)
    assert [f.name for f in failures] == ["test_a.c::t2"]
    # a hidden-set report is never turned into repair input
    report.write_text(json.dumps({"counts": {"PASS": 10}, "failures": [],
                                  "contract_tests": dict(contract, set="hidden")}))
    assert repair_prompt.failures_from_json_report(report) == ([], "")


# ------------------------------------------------------------------ exposure and GNU bugs

def test_exposure_is_refused(paths, cmap, monkeypatch):
    real = ct.prune_tests
    monkeypatch.setattr(ct, "prune_tests", lambda *a: real(*a) + "/* try mkdir -m 755 */\n")
    with pytest.raises(ct.ContractError, match="later flag -m"):
        ct.bundle_files(REPO, SELECTOR, "001")
    monkeypatch.setattr(ct, "prune_tests", lambda *a: real(*a) + "/* --verbose */\n")
    with pytest.raises(ct.ContractError, match="outside the ladder"):
        ct.judge_request(REPO, SELECTOR, "002", "hidden", b"")


def test_gnu_bug_tests_are_pruned_like_others():
    source = """/* h */
CONTRACT_TEST (plain, "main", "")
{
}

CONTRACT_TEST_GNU_BUG (deviant, "main", "-m", "GNU gets this wrong")
{
}
"""
    assert tags(source) == ["plain", "deviant"]
    kept = ct.prune_tests(source, {"plain"})
    assert "deviant" not in kept and "GNU gets" not in kept
    assert tags(ct.prune_tests(source, {"deviant"})) == ["deviant"]


def test_gnu_bug_regression_cases_never_reach_lineage(bundles):
    import gzip
    config = json.loads((REPO / "coreutils/mkdir/testcases/harness/config.json").read_text())
    assert "gnu-bug" in config["excluded_tags"]
    tagged = [c["name"] for path in ("visible", "hidden")
              for c in json.loads(gzip.decompress(
                  (REPO / f"coreutils/mkdir/testcases/{path}/cases.json.gz").read_bytes()))["cases"]
              if "gnu-bug" in c.get("tags", [])]
    assert "modes-sym-t-plus-umask-0000-drops-gw" in tagged
    assert "heldout-modes-sym-t-plus-umask-0000-drops-gw" in tagged
    import checkpoint_scope
    for payload in bundles.values():
        cases = json.loads(payload["files"]["suites/linux.json.gz"])["cases"]
        # shipped cases carry neutral ids and no tags; map them back controller-side
        assert not [c for c in cases if "tags" in c]
        names = checkpoint_scope.case_names(SELECTOR, payload["manifest"]["implemented_flags"],
                                            "visible")
        assert not [c["name"] for c in cases if names[c["name"]] in tagged]
        # cases are filtered at bundle time; the tag names are not shipped
        assert "excluded_tags" not in json.loads(payload["files"]["config.json"])
    # depth mode (GNU and a depth rewrite) still runs them
    run = (REPO / "coreutils/mkdir/testcases/visible/run").read_text()
    assert "gnu-bug" not in run
