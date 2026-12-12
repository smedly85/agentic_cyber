"""Lean run output (src/output/lean.py) and when the runners apply it."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

from src.cli import build_parser, cli_overrides
from src.config import load_config
from src.depth import runner as depth_runner
from src.lineage import runner as lineage_runner
from src.output import lean
from src.sandbox import docker, llm_gateway

from test_depth_runner import env  # noqa: F401  (fixture)
from test_depth_runner import FakeSteps  # noqa: F401  (used by the fixture)


def write(path: Path, text: str = "x") -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    return path


def files(root: Path) -> set[str]:
    return {p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file()}


# ------------------------------------------------------------------ lineage fixture

def make_attempt(lineage: Path, checkpoint: str, sessions: int, *, passed_loop: int | None,
                 legacy: bool = False) -> Path:
    """One stage's files: flat in the checkpoint dir, or (legacy=True) nested in
    temp-0p0/attempt-001/ as runs written before lineage schema 4 are."""
    stage = lineage / checkpoint
    write(stage / "test-bundle" / "tests" / "case.sh")
    record_dir = stage / "temp-0p0" if legacy else stage
    write(record_dir / "prompt.md", f"TASK {checkpoint}")
    attempt = record_dir / "attempt-001" if legacy else stage
    for name in ("metadata.json", "generator.log", "build.log", "feature-tests.log", "COMPLETE"):
        write(attempt / name)
    write(attempt / "candidate" / "x.c", "int main(){}")
    write(attempt / "security_artifacts" / "crash-1")
    for n in range(1, sessions + 1):
        out = attempt / "agent" / f"session-{n:02d}" / "out"
        write(out / "plan.md", f"PLAN {checkpoint} session {n}")
        write(out / "trajectory-planner.json", "{}")
        write(out / "trajectory-worker.json", "{}")
        write(out / "agents.jsonl", "{}\n")
        write(out / "container.log")
        if n > 1:
            write(attempt / f"repair-prompt-{n - 1}.md", f"REPAIR {checkpoint} loop {n - 1}")
    for loop in range(sessions):
        counts = {"pass": 10, "fail": 0} if loop == passed_loop else {"pass": 7, "fail": 3}
        write(attempt / f"public-validation-{loop}.json", json.dumps({"counts": counts}))
    if passed_loop is not None:
        write(attempt / "heldout-validation.json", json.dumps({"counts": {"pass": 40, "fail": 2}}))
    return attempt


def stage_record(checkpoint: str, attempt: Path, sessions: int, passed_loop: int | None) -> dict:
    return {"checkpoint_id": checkpoint, "attempt_dir": str(attempt), "prompt": "coreutils/x/prompts/p.md",
            "success": passed_loop is not None, "success_loop": passed_loop, "llm_invocations": sessions,
            "failure_reason": None if passed_loop is not None else "loop_limit"}


@pytest.fixture
def lineage_tree(tmp_path):
    out = tmp_path / "out"
    write(out / "lineages.json", '{"run": 1}')
    write(out / "pipeline" / "llm-trace" / "trace.jsonl")
    write(out / "pipeline" / "invocation-1.json")
    # lineage-001: stopped. 000 passed at loop 0; 001 passed at loop 1 (repair); 002 failed.
    l1 = out / "lineage-001"
    stages = []
    for checkpoint, sessions, passed in (("000", 1, 0), ("001", 2, 1), ("002", 2, None)):
        attempt = make_attempt(l1, checkpoint, sessions, passed_loop=passed)
        stages.append(stage_record(checkpoint, attempt, sessions, passed))
    write(l1 / "lineage.json", json.dumps({"state": "stopped", "failure_stage": "002", "failure_reason": "loop_limit",
                                           "final_source": None, "stages": stages}))
    # lineage-002: completed, one checkpoint.
    l2 = out / "lineage-002"
    attempt = make_attempt(l2, "000", 1, passed_loop=0)
    write(l2 / "final" / "x.c", "int main(){return 0;}")
    write(l2 / "lineage.json", json.dumps({"state": "completed", "failure_stage": None, "final_source": "final/x.c",
                                           "stages": [stage_record("000", attempt, 1, 0)]}))
    return out


def test_lineage_lean_keeps_exactly_the_listed_files(lineage_tree, capsys):
    kept = lean.prune_lineage_output(lineage_tree)
    assert files(lineage_tree) == {
        "lineages.json", "results.json",
        "lineage-001/lineage.json",
        "lineage-001/prompts/000/task.md", "lineage-001/prompts/000/plan.md",
        "lineage-001/prompts/001/task.md", "lineage-001/prompts/001/plan.md", "lineage-001/prompts/001/repair.md",
        "lineage-002/lineage.json", "lineage-002/final/x.c",
        "lineage-002/prompts/000/task.md", "lineage-002/prompts/000/plan.md",
    }
    assert kept[0] == 12
    l1 = lineage_tree / "lineage-001" / "prompts"
    assert (l1 / "000" / "task.md").read_text() == "TASK 000"
    assert (l1 / "001" / "plan.md").read_text() == "PLAN 001 session 2"  # the passing session, not session-01
    assert (l1 / "001" / "repair.md").read_text() == "REPAIR 001 loop 1"
    assert not (l1 / "000" / "repair.md").exists() and not (l1 / "002").exists()
    assert json.loads((lineage_tree / "lineages.json").read_text()) == {"run": 1}


def test_lineage_results_json(lineage_tree):
    lean.prune_lineage_output(lineage_tree)
    rows = {r["lineage"]: r for r in json.loads((lineage_tree / "results.json").read_text())}
    r1, r2 = rows["lineage-001"], rows["lineage-002"]
    assert r1["completed"] is False and r1["stopping_checkpoint"] == "002" and r2["completed"] is True
    cps = {c["checkpoint_id"]: c for c in r1["checkpoints"]}
    assert cps["000"]["visible"] == {"pass": 10, "fail": 0} and cps["000"]["hidden"] == {"pass": 40, "fail": 2}
    assert cps["001"]["success_loop"] == 1 and cps["001"]["visible"] == {"pass": 10, "fail": 0}
    assert cps["002"]["success"] is False and cps["002"]["visible"] is None


@pytest.mark.parametrize("legacy", [False, True], ids=["flat", "legacy-temp-attempt"])
def test_lineage_lean_locates_stages_without_a_usable_attempt_dir(tmp_path, legacy):
    # A run copied to another host records attempt_dir paths that no longer
    # exist; the stage is then found under the lineage itself, in either layout.
    out = tmp_path / "out"
    write(out / "lineages.json", "{}")
    lineage = out / "lineage-001"
    make_attempt(lineage, "000", 2, passed_loop=1, legacy=legacy)
    record = stage_record("000", Path("/nonexistent/elsewhere"), 2, 1)
    write(lineage / "lineage.json", json.dumps({"state": "completed", "failure_stage": None,
                                                "final_source": None, "stages": [record]}))
    lean.prune_lineage_output(out)
    prompts = lineage / "prompts" / "000"
    assert (prompts / "task.md").read_text() == "TASK 000"
    assert (prompts / "plan.md").read_text() == "PLAN 000 session 2"
    assert (prompts / "repair.md").read_text() == "REPAIR 000 loop 1"
    row = json.loads((out / "results.json").read_text())[0]["checkpoints"][0]
    assert row["visible"] == {"pass": 10, "fail": 0} and row["hidden"] == {"pass": 40, "fail": 2}


def test_running_lineage_is_untouched(lineage_tree):
    l3 = lineage_tree / "lineage-003"
    make_attempt(l3, "000", 1, passed_loop=None)
    write(l3 / "lineage.json", json.dumps({"state": "running", "stages": []}))
    before = files(l3)
    lean.prune_lineage_output(lineage_tree)
    assert files(l3) == before
    assert (lineage_tree / "pipeline" / "llm-trace" / "trace.jsonl").is_file()  # a resume still needs the top level
    assert files(lineage_tree / "lineage-001") >= {"lineage.json", "prompts/001/repair.md"}


# ------------------------------------------------------------------ lineage runner: when pruning happens

@pytest.fixture
def lineage_run(monkeypatch, tmp_path, lineage_tree):
    """run_lineage with the script replaced by `script(status)`; the output dir is the fixture tree."""
    monkeypatch.setattr(docker, "resolve_image", lambda *a, **k: "sha256:img")
    stopped = []

    def fake_gateway_for_run(config, trace_dir, *, mock=False, dry_run=False):
        from contextlib import contextmanager

        @contextmanager
        def cm():
            try:
                yield None
            finally:
                stopped.append(True)
        return cm()

    monkeypatch.setattr(llm_gateway, "gateway_for_run", fake_gateway_for_run)
    monkeypatch.setattr(lineage_runner, "summarize", lambda out: None)
    behaviour = {"status": 0, "raise": None, "pruned_while_gateway_up": None}

    def fake_script(config, mode, *a, **k):
        if behaviour["raise"]:
            raise behaviour["raise"]
        return behaviour["status"]

    monkeypatch.setattr(lineage_runner, "_run_script", fake_script)
    real_prune = lean.prune_lineage_output

    def prune(out):
        behaviour["pruned_while_gateway_up"] = not stopped
        return real_prune(out)

    monkeypatch.setattr(lean, "prune_lineage_output", prune)

    def run(keep="lean"):
        cfg = load_config(None, None, {"lineage.utility": "c-mkdir", "lineage.output_dir": str(lineage_tree), "output.keep": keep},
                          environ={"AGENT_WORKER_MODEL": "w", "AGENT_API_BASE": "http://localhost:11434"})
        return lineage_runner.run_lineage(cfg)

    return run, behaviour


def test_runner_prunes_after_the_gateway_stops(lineage_run, lineage_tree):
    run, behaviour = lineage_run
    assert run() == 0
    assert behaviour["pruned_while_gateway_up"] is False
    assert (lineage_tree / "results.json").is_file() and not (lineage_tree / "pipeline").exists()


def test_runner_keep_full_prunes_nothing(lineage_run, lineage_tree):
    run, _ = lineage_run
    before = files(lineage_tree)
    assert run(keep="full") == 0
    assert files(lineage_tree) == before


def test_runner_interrupted_prunes_nothing(lineage_run, lineage_tree):
    run, behaviour = lineage_run
    behaviour["raise"] = KeyboardInterrupt()
    before = files(lineage_tree)
    with pytest.raises(KeyboardInterrupt):
        run()
    assert files(lineage_tree) == before


def test_runner_script_exit_2_prunes_nothing(lineage_run, lineage_tree):
    run, behaviour = lineage_run
    behaviour["status"] = 2
    before = files(lineage_tree)
    assert run() == 2
    assert files(lineage_tree) == before


def test_runner_private_dir_and_script_tmpdir_use_temp_base(lineage_run, monkeypatch, tmp_path):
    # The shim's private dir and the script's TMPDIR (its mktemp -d and the judges'
    # tempfile dirs are bind-mounted) both sit under docker.temp_base().
    run, _ = lineage_run
    base = tmp_path / "scratch-base"
    monkeypatch.setattr(docker, "temp_base", lambda environ=None: (base.mkdir(exist_ok=True), base)[1])
    seen = {}

    def fake_script(config, mode, args, env, private, *rest):
        seen.update(tmpdir=env["TMPDIR"], private=private, existed=private.is_dir())
        return 0

    monkeypatch.setattr(lineage_runner, "_run_script", fake_script)
    assert run(keep="full") == 0
    assert seen["tmpdir"] == str(base) and seen["private"].parent == base and seen["existed"]
    assert not seen["private"].exists()  # removed after the run


@pytest.mark.parametrize("status", [1, 4])
def test_runner_infrastructure_exit_keeps_finished_lineage_diagnostics(lineage_run, lineage_tree, status):
    # lineage-001/002 are closed (stopped/completed), so a clean exit would prune
    # them; a non-zero status (4 = infrastructure) must leave every file in place.
    run, behaviour = lineage_run
    behaviour["status"] = status
    before = files(lineage_tree)
    assert run() == status
    assert files(lineage_tree) == before
    assert (lineage_tree / "lineage-002" / "000" / "build.log").is_file()
    assert (lineage_tree / "pipeline" / "llm-trace" / "trace.jsonl").is_file()
    assert not (lineage_tree / "results.json").exists()


def test_keep_artifacts_flag_forces_full():
    for mode in ("lineage", "depth"):
        args = build_parser().parse_args([mode, "--keep-artifacts"])
        assert cli_overrides(args)["output.keep"] == "full"
    assert "output.keep" not in cli_overrides(build_parser().parse_args(["lineage"]))


# ------------------------------------------------------------------ depth fixture

def make_function(run_dir: Path, name: str, *, accepted_loop: int | None, rebased_from: str | None = None) -> None:
    fdir = run_dir / "functions" / name
    loops = (accepted_loop if accepted_loop is not None else 1) + 1
    for loop in range(loops):
        adir = fdir / f"attempt-{loop}"
        write(adir / "candidate.txt", f"CANDIDATE {name} {loop}")
        write(adir / "out" / "task.md", f"TASK {name}" if loop == 0 else f"REPAIR {name} {loop}")
        write(adir / "out" / "plan.md", f"PLAN {name} {loop}")
        write(adir / "out" / "trajectory-worker.json", "{}")
        write(adir / "verification.json", "{}")
        write(adir / "spliced" / "project" / "prog.c")
    write(fdir / "original.txt")
    write(fdir / "target.json")
    record = {"function": {"id": name}, "accepted": accepted_loop is not None, "attempts": [{"loop": n} for n in range(loops)]}
    if accepted_loop is not None:
        record.update(accepted_loop=accepted_loop, candidate_file=f"functions/{name}/attempt-{accepted_loop}/candidate.txt",
                      spliced_project=f"functions/{name}/attempt-{accepted_loop}/spliced/project", hidden={"ok": True})
    if rebased_from:
        record["rebased_from"] = {"dir": rebased_from, "merge": {"ok": False}}
    write(fdir / "record.json", json.dumps(record))


@pytest.fixture
def depth_tree(tmp_path):
    run_dir = tmp_path / "run"
    write(run_dir / "summary.json", json.dumps({"final_program": "final", "accumulation": "cumulative"}))
    write(run_dir / "manifest.json")
    write(run_dir / "final" / "prog.c", "final")
    write(run_dir / "original" / "prog.c")
    write(run_dir / "work" / "prog.c")
    write(run_dir / "pipeline" / "llm-trace" / "trace.jsonl")
    make_function(run_dir, "001-a", accepted_loop=0)
    make_function(run_dir, "002-b", accepted_loop=1)
    make_function(run_dir, "003-c", accepted_loop=None)
    return run_dir


def test_depth_lean_keeps_exactly_the_listed_files(depth_tree):
    lean.prune_depth_output(depth_tree)
    assert files(depth_tree) == {
        "summary.json", "manifest.json", "final/prog.c",
        "functions/001-a/record.json", "functions/001-a/candidate.txt",
        "functions/001-a/prompts/task.md", "functions/001-a/prompts/plan.md",
        "functions/002-b/record.json", "functions/002-b/candidate.txt",
        "functions/002-b/prompts/task.md", "functions/002-b/prompts/plan.md", "functions/002-b/prompts/repair.md",
    }
    b = depth_tree / "functions" / "002-b"
    assert (b / "candidate.txt").read_text() == "CANDIDATE 002-b 1"  # attempt-<accepted_loop>
    assert (b / "prompts" / "task.md").read_text() == "TASK 002-b"
    assert (b / "prompts" / "plan.md").read_text() == "PLAN 002-b 1"
    assert (b / "prompts" / "repair.md").read_text() == "REPAIR 002-b 1"
    record = json.loads((b / "record.json").read_text())
    assert (depth_tree / record["candidate_file"]).is_file()
    assert record["spliced_project"] is None and record["pruned"] is True and record["hidden"] == {"ok": True}
    assert not (depth_tree / "functions" / "003-c").exists()


def test_depth_independent_keeps_variants(tmp_path):
    run_dir = tmp_path / "run"
    write(run_dir / "summary.json", json.dumps({"final_program": None, "accumulation": "independent"}))
    write(run_dir / "manifest.json")
    write(run_dir / "original" / "prog.c")
    make_function(run_dir, "001-a", accepted_loop=0)
    make_function(run_dir, "002-b", accepted_loop=1)
    make_function(run_dir, "003-c", accepted_loop=None)
    for name in ("001-a", "002-b", "stray"):
        write(run_dir / "variants" / name / "prog.c", name)
    lean.prune_depth_output(run_dir)
    assert {p.name for p in (run_dir / "variants").iterdir()} == {"001-a", "002-b"}
    assert (run_dir / "variants" / "002-b" / "prog.c").read_text() == "002-b"
    assert not (run_dir / "final").exists() and not (run_dir / "original").exists()
    assert (run_dir / "functions" / "002-b" / "prompts" / "repair.md").is_file()


def test_depth_rebase_supersedes_the_original_record(depth_tree):
    make_function(depth_tree, "004-f", accepted_loop=0)  # accepted, but its merge failed
    make_function(depth_tree, "004-f-rebase", accepted_loop=0, rebased_from="functions/004-f")
    lean.prune_depth_output(depth_tree)
    assert not (depth_tree / "functions" / "004-f").exists()
    kept = depth_tree / "functions" / "004-f-rebase"
    assert files(kept) == {"record.json", "candidate.txt", "prompts/task.md", "prompts/plan.md"}


def test_depth_without_summary_is_untouched(depth_tree):
    (depth_tree / "summary.json").unlink()
    before = files(depth_tree)
    assert lean.prune_depth_output(depth_tree) == (0, 0)
    assert files(depth_tree) == before


def test_depth_dry_run_with_lean_leaves_the_run_dir_untouched(env, monkeypatch):  # noqa: F811
    calls = []
    monkeypatch.setattr(lean, "prune_depth_output", lambda run_dir: calls.append(run_dir) or (0, 0))
    out = env.tmp / "runs"
    assert depth_runner.run_depth(env.make(**{"output.keep": "lean"}), dry_run=True) == 0
    assert calls == []
    (run_dir,) = list(out.iterdir())
    assert (run_dir / "manifest.json").is_file() and (run_dir / "original").is_dir()


def test_depth_full_run_with_lean_prunes(env):  # noqa: F811
    assert depth_runner.run_depth(env.make(**{"output.keep": "lean"})) == 0
    (run_dir,) = list((env.tmp / "runs").iterdir())
    assert (run_dir / "summary.json").is_file() and not (run_dir / "original").exists()
    assert not (run_dir / "pipeline").exists()
