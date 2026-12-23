"""DepthRun controller decisions, with every Docker/LLM boundary replaced by fakes.

The fakes model a tiny C program `prog.c` with one function per line:
  * locate      finds the line `int <name>(` in the given base program;
  * evaluate    splices the candidate line in, fails any candidate containing
                "BAD" (visible suite) and any program containing "HIDDENBUG"
                (hidden suite), and emits the spliced project like the real step;
  * generator   returns scripted candidate texts per function key, in order.
"""

from __future__ import annotations

import datetime as real_dt
import json
import shutil
import threading
import types
from pathlib import Path

import pytest

from src import registry
from src.config import load_config
from src.depth import runner
from src.depth.runner import DepthRun
from src.model import CallGraph, CGFunction
from src.sandbox import docker, llm_gateway, steps

PROG = (
    "int f1(void) { return 1; }\n"
    "int f2(void) { return 2; }\n"
    "int f3(void) { return 3; }\n"
    "int main(void) { return f1() + f2() + f3() - 6; }\n"
)
NAMES = ("f1", "f2", "f3")
HIDDEN_SECRET = "HIDDEN-SECRET-CASE expected 6 got 7"


def orig(name: str) -> str:
    return next(l for l in PROG.splitlines() if l.startswith(f"int {name}("))


def good(name: str, n: int = 0) -> str:
    return f"int {name}(void) {{ return {n} + {name[1]}; }}"


def bad(name: str, n: int = 0) -> str:
    return f"int {name}(void) {{ return {n}; }} /* BAD */"


# ---------------------------------------------------------------- fakes
class FakeSteps:
    def __init__(self):
        self.lock = threading.Lock()
        self.calls: list[dict] = []
        self.baseline_fail: set[str] = set()
        self.locate_fail: set[str] = set()
        self.merge_conflicts: dict[str, str] = {}  # candidate marker -> program text that breaks it

    def locate(self, image, base, context, key, config):
        file, _, name = key.rpartition("::")
        if name in self.locate_fail:
            raise steps.StepError(f"no function {name}")
        lines = (Path(base) / file).read_text().splitlines()
        idx = next(i for i, l in enumerate(lines) if l.startswith(f"int {name}("))
        return {"key": key, "name": name, "file": file, "line": idx + 1, "original_text": lines[idx], "language": "c"}

    def evaluate(self, image, project, context, suite, config, target=None, text=None, emit_dir=None):
        project, suite = Path(project), Path(suite)
        with self.lock:
            self.calls.append({"project": project, "suite": suite, "target": target, "text": text, "emit": emit_dir})
        program = (project / "prog.c").read_text()
        if target is None:
            label = suite.name
            if label in self.baseline_fail or (label == "hidden" and "HIDDENBUG" in program):
                summary = HIDDEN_SECRET if label == "hidden" else "TESTS: FAIL visible"
                return {"ok": False, "stage": "tests", "summary": summary, "tests": {"passed": 0, "failed": 1}}
            return {"ok": True, "stage": "done", "summary": "TESTS: PASS", "tests": {"passed": 3, "failed": 0}}
        assert suite.name == "visible", "verification must only ever use the visible suite"
        for marker, breaker in self.merge_conflicts.items():
            if marker in text and breaker in program:
                return {"ok": False, "stage": "build", "summary": f"conflict {marker}"}
        if not text.strip():
            return {"ok": False, "stage": "splice", "summary": "SPLICE: empty function file"}
        if "BAD" in text:
            return {"ok": False, "stage": "tests", "summary": f"TESTS: FAIL case_{target['name']}: wrong value"}
        spliced = program.replace(target["original_text"], text)
        if emit_dir is not None:
            out = Path(emit_dir) / "project"
            shutil.copytree(project, out, dirs_exist_ok=True)
            (out / "prog.c").write_text(spliced)
        return {"ok": True, "stage": "done", "summary": "TESTS: PASS", "additions": {"helpers": []}}

    def evals(self, *, target: bool | None = None, suite: str | None = None):
        out = self.calls
        if target is not None:
            out = [c for c in out if (c["target"] is not None) == target]
        if suite is not None:
            out = [c for c in out if c["suite"].name == suite]
        return out


class FakeGenerator:
    """Scripted sessions: key -> list of final texts (or dicts with extra session fields)."""

    def __init__(self, script: dict[str, list]):
        self.script = {k: list(v) for k, v in script.items()}
        self.requests: list[dict] = []
        self.lock = threading.Lock()

    def __call__(self, config):  # registry.resolve(...)(cfg)
        return self

    def run_session(self, request):
        key = request["target"]["key"]
        with self.lock:
            self.requests.append(dict(request))
            item = self.script[key].pop(0) if self.script.get(key) else request["start_text"]
        Path(request["session_dir"]).mkdir(parents=True, exist_ok=True)
        extra = {}
        if isinstance(item, dict):
            extra = dict(item)
            item = extra.pop("text", "")
        session = {
            "final_text": item,
            "agents": [{"api_calls": 2, "tokens": 10, "cost": 0.0, "exit_status": "Submitted", "cache_hits": 1}],
            "timed_out": False,
        }
        session.update(extra)
        return session

    def for_key(self, key):
        return [r for r in self.requests if r["target"]["key"] == key]


class FakeBackend:
    builds = 0

    def build(self, project, config, keep_dir=None):
        FakeBackend.builds += 1
        keep_dir.mkdir(parents=True, exist_ok=True)
        (keep_dir / "raw.txt").write_text("raw")
        fns = [CGFunction(id="prog.c::main", name="main", file="prog.c", def_line=4, depth=0, is_entry=True)]
        fns += [CGFunction(id=f"prog.c::{n}", name=n, file="prog.c", def_line=i + 1, depth=1) for i, n in enumerate(NAMES)]
        return CallGraph("fake", "prog.c::main", fns, [("prog.c::main", f"prog.c::{n}") for n in NAMES])


@pytest.fixture(autouse=True)
def scratch_in_tmp_path(tmp_path, monkeypatch):
    """DepthRun.prepare() makes its own scratch folder when run_depth did not;
    keep it in this test's temp folder so nothing is left in runs/tmp."""
    monkeypatch.setattr(docker, "temp_base", lambda environ=None: tmp_path)


@pytest.fixture
def env(tmp_path, monkeypatch):
    src = tmp_path / "input"
    src.mkdir()
    (src / "prog.c").write_text(PROG)
    suites = {}
    for label in ("visible", "hidden"):
        d = tmp_path / "suites" / label
        d.mkdir(parents=True)
        (d / "run").write_text("#!/bin/sh\nexit 0\n")
        (d / "run").chmod(0o755)
        suites[label] = d
    fake = FakeSteps()
    monkeypatch.setattr(steps, "locate", fake.locate)
    monkeypatch.setattr(steps, "evaluate", fake.evaluate)
    monkeypatch.setattr(docker, "require_image", lambda tag: "sha256:fakeimage")
    monkeypatch.setattr(docker, "resolve_image", lambda tag, auto_build, **kw: docker.require_image(tag))
    gateways = {"started": [], "stopped": []}

    def ensure_gateway(upstream, trace_dir, *, image, run_id=None):
        gw = llm_gateway.Gateway(name=f"gw-{run_id}", network=f"agentic-llm-{run_id}", url=llm_gateway.URL,
                                 trace_dir=Path(trace_dir), upstream=upstream)
        gateways["started"].append(gw)
        return gw

    monkeypatch.setattr(llm_gateway, "ensure_gateway", ensure_gateway)
    monkeypatch.setattr(llm_gateway, "stop_gateway", lambda gw=None, **kw: gateways["stopped"].append(kw.get("network")))
    monkeypatch.setattr(llm_gateway, "prune_stale_networks", lambda: [])
    monkeypatch.setattr(docker, "run", lambda *a, **k: pytest.fail("docker.run must not be called"))
    monkeypatch.setattr(runner, "git_commit", lambda: "deadbeef")
    FakeBackend.builds = 0
    gen_holder: dict[str, FakeGenerator] = {}
    real_resolve = registry.resolve

    def resolve(kind, ref):
        if kind == "generator":
            return gen_holder["gen"]
        if kind == "callgraph":
            return FakeBackend
        return real_resolve(kind, ref)

    monkeypatch.setattr(registry, "resolve", resolve)

    def make(script=None, **overrides):
        gen_holder["gen"] = FakeGenerator(script or {})
        cli = {
            "depth.input": str(src),
            "depth.output_dir": str(tmp_path / "runs"),
            "depth.order": "source",
            "retry.max_loops": 1,
            "tests.visible_suite": str(suites["visible"]),
            "tests.hidden_suite": str(suites["hidden"]),
            "cache.enabled": False,
            "cache.dir": str(tmp_path / "cache"),
        }
        cli.update(overrides)
        return load_config(None, None, cli, environ={"AGENT_API_BASE": "http://localhost:11434"})

    ns = types.SimpleNamespace(tmp=tmp_path, input=src, suites=suites, steps=fake, make=make, gateways=gateways)
    ns.gen = lambda: gen_holder["gen"]
    return ns


def summary_of(run: DepthRun) -> dict:
    return json.loads((run.run_dir / "summary.json").read_text())


def by_id(summary: dict) -> dict:
    return {f["id"]: f for f in summary["functions"]}


def record_of(run: DepthRun, fn_summary: dict) -> dict:
    return json.loads((run.run_dir / fn_summary["dir"] / "record.json").read_text())


# ---------------------------------------------------------------- helpers
def test_infer_language(tmp_path):
    (tmp_path / "a.c").write_text("")
    (tmp_path / "b.rs").write_text("")
    (tmp_path / "x.txt").write_text("")
    assert runner.infer_language(tmp_path / "a.c") == "c"
    assert runner.infer_language(tmp_path / "b.rs") == "rust"
    assert runner.infer_language(tmp_path / "x.txt") == ""
    cdir, rdir, empty = tmp_path / "cd", tmp_path / "rd", tmp_path / "e"
    for d in (cdir, rdir, empty):
        d.mkdir()
    (cdir / "m.c").write_text("")
    (rdir / "Cargo.toml").write_text("")
    assert runner.infer_language(cdir) == "c"
    assert runner.infer_language(rdir) == "rust"
    assert runner.infer_language(empty) == ""
    (tmp_path / "p.py").write_text("")
    assert runner.infer_language(tmp_path / "p.py") == "python"
    pdir = tmp_path / "pd"
    pdir.mkdir()
    (pdir / "m.py").write_text("")
    assert runner.infer_language(pdir) == "python"
    (pdir / "ext.c").write_text("")  # a C extension next to Python: C wins, set depth.language to override
    assert runner.infer_language(pdir) == "c"


def test_program_name_and_language_names(tmp_path):
    from src.project import Project

    assert runner.program_name(Project(tmp_path / "original", "python", "py_multi", ("toy.py", "util.py"))) == "toy"
    assert runner.program_name(Project(tmp_path / "original", "python", "py_single", ("pkg/cli.py",))) == "cli"
    assert runner.program_name(Project(tmp_path / "prog", "c", "c_single", ("a.c",))) == "prog"
    assert runner.LANGUAGE_NAMES == {"c": "C", "rust": "Rust", "python": "Python"}


def test_session_summary_and_normalized_code():
    agents = [{"api_calls": 1, "tokens": 5, "cost": 0.5, "exit_status": "a", "cache_hits": 2}, {"exit_status": "b"}]
    s = runner._session_summary(agents)
    assert s == {"api_calls": 1, "tokens": 5, "cost": 0.5, "exit_statuses": ["a", "b"], "cache_hits": 2}
    assert runner._normalized_code("int  f()\n{ }") == runner._normalized_code("int f(){}")


def test_write_json_creates_parents(tmp_path):
    runner.write_json(tmp_path / "a" / "b.json", {"p": Path("/x")})
    assert json.loads((tmp_path / "a" / "b.json").read_text()) == {"p": "/x"}


def test_git_commit_returns_string_or_none():
    value = runner.git_commit()
    assert value is None or isinstance(value, str)


# ---------------------------------------------------------------- prepare
def test_prepare_errors(env, tmp_path):
    with pytest.raises(SystemExit, match="depth.input is not set"):
        DepthRun(env.make(**{"depth.input": None})).prepare()
    with pytest.raises(SystemExit, match="input not found"):
        DepthRun(env.make(**{"depth.input": str(tmp_path / "missing")})).prepare()
    (tmp_path / "notes.txt").write_text("x")
    with pytest.raises(SystemExit, match="cannot infer language"):
        DepthRun(env.make(**{"depth.input": str(tmp_path / "notes.txt")})).prepare()


def test_prepare_rejects_suite_without_run(env, tmp_path):
    (tmp_path / "nosuite").mkdir()
    with pytest.raises(SystemExit, match="tests.hidden_suite has no executable"):
        DepthRun(env.make(**{"tests.hidden_suite": str(tmp_path / "nosuite"), "depth.output_dir": str(tmp_path / "r2")})).prepare()


def test_prepare_relative_paths_and_manifest(env, tmp_path, monkeypatch):
    monkeypatch.chdir(tmp_path)
    cfg = env.make(**{"depth.input": "input", "tests.visible_suite": "suites/visible"})
    cfg["models"]["worker"]["api_key"] = "sk-secret"
    run = DepthRun(cfg)
    run.prepare()
    assert run.input == env.input.resolve() and run.visible == env.suites["visible"].resolve()
    assert run.config["depth"]["language"] == "c"  # inferred and recorded
    assert run.run_dir.parent == tmp_path / "runs" and run.run_dir.name.endswith("-input")
    assert (run.original / "prog.c").read_text() == PROG
    manifest = json.loads((run.run_dir / "manifest.json").read_text())
    assert manifest["mode"] == "depth" and manifest["image"] == {"tag": "agent-c:latest", "id": "sha256:fakeimage"}
    assert manifest["git_commit"] == "deadbeef" and manifest["sources"] == ["prog.c"]
    assert "sk-secret" not in json.dumps(manifest)


def test_prepare_relative_output_dir_is_under_repo(env, monkeypatch):
    monkeypatch.setattr(runner, "REPO_ROOT", env.tmp / "fake-repo")
    run = DepthRun(env.make(**{"depth.output_dir": "rel/out"}))
    run.prepare()
    assert run.run_dir.parent == env.tmp / "fake-repo" / "rel" / "out"


def test_missing_image_is_reported_by_run_depth(env, monkeypatch, capsys):
    def missing(tag, *a, **k):
        raise docker.DockerError(f"image {tag} not found")

    monkeypatch.setattr(docker, "resolve_image", missing)
    assert runner.run_depth(env.make()) == 2
    assert "image agent-c:latest not found" in capsys.readouterr().err


# ---------------------------------------------------------------- baseline / dry run
@pytest.mark.parametrize("failing", ["visible", "hidden"])
def test_baseline_failure_aborts_before_callgraph(env, failing):
    env.steps.baseline_fail.add(failing)
    run = DepthRun(env.make())
    with pytest.raises(SystemExit, match=f"baseline {failing} suite failed"):
        run.run()
    assert FakeBackend.builds == 0 and env.gen().requests == []
    baseline = json.loads((run.run_dir / "baseline.json").read_text())
    assert set(baseline) == {"visible", "hidden"} and baseline[failing]["ok"] is False
    assert not (run.run_dir / "summary.json").exists()
    # baseline runs on the original program without splicing
    assert all(c["target"] is None and c["project"] == run.original for c in env.steps.calls)


def test_dry_run_stops_after_selection(env, capsys):
    run = DepthRun(env.make())
    assert run.run(dry_run=True) == 0
    assert env.steps.calls == [] and env.gen().requests == []  # no baseline, no sessions
    selection = json.loads((run.run_dir / "selection.json").read_text())
    assert [f["id"] for f in selection] == ["prog.c::f1", "prog.c::f2", "prog.c::f3"]
    graph = json.loads((run.run_dir / "callgraph.json").read_text())
    assert graph["backend"] == "fake" and len(graph["functions"]) == 4
    assert (run.scratch / "callgraph" / "raw.txt").is_file()  # raw backend output is a working file
    assert not (run.run_dir / "callgraph").exists()
    out = capsys.readouterr().out
    assert "3 function(s) selected" in out and "(entry)" in out
    assert not (run.run_dir / "summary.json").exists()


# ---------------------------------------------------------------- per-function loop
def test_cumulative_flow_accept_repair_no_progress_exhausted(env):
    script = {
        "prog.c::f1": [good("f1")],
        "prog.c::f2": [bad("f2", 7), bad("f2", 7)],  # repair session leaves the file identical
        "prog.c::f3": [bad("f3", 8), bad("f3", 9)],  # two different failures -> loop limit
    }
    run = DepthRun(env.make(script))
    assert run.run() == 0
    s = summary_of(run)
    fns = by_id(s)
    assert s["selected"] == 3 and s["accepted"] == 1 and s["accumulation"] == "cumulative" and s["parallel"] == 1
    assert fns["prog.c::f1"]["accepted"] and fns["prog.c::f1"]["stop_reason"] == "success" and fns["prog.c::f1"]["attempts"] == 1
    assert fns["prog.c::f1"]["hidden_ok"] is True
    assert fns["prog.c::f2"]["stop_reason"] == "no_progress" and fns["prog.c::f2"]["attempts"] == 2
    assert fns["prog.c::f3"]["stop_reason"] == "loop_limit" and fns["prog.c::f3"]["attempts"] == 2
    assert not fns["prog.c::f2"]["accepted"] and not fns["prog.c::f3"]["accepted"]

    # the final program carries the accepted rewrite and the original f2/f3 (reverted)
    final = (run.run_dir / "final" / "prog.c").read_text()
    assert good("f1") in final and orig("f2") in final and orig("f3") in final and "BAD" not in final
    assert s["final_program"] == "final" and s["final_visible_ok"] is True and s["final_hidden_ok"] is True
    assert (run.original / "prog.c").read_text() == PROG  # the original copy is never modified
    assert (env.input / "prog.c").read_text() == PROG  # nor is the user's input

    # later functions are diversified against the evolving (cumulative) program
    f2_first = env.gen().for_key("prog.c::f2")[0]
    assert f2_first["project"] == run.scratch / "work"

    # repair prompt: previous candidate as start text, failure summary, original definition
    f3_reqs = env.gen().for_key("prog.c::f3")
    assert f3_reqs[0]["repair"] is None and f3_reqs[0]["start_text"] == orig("f3")
    repair = f3_reqs[1]["repair"]
    assert repair["loop"] == 1 and repair["max_loops"] == 1
    assert "case_f3: wrong value" in repair["failure_summary"] and repair["original_text"] == orig("f3")
    assert f3_reqs[1]["start_text"] == bad("f3", 8)

    # outputs
    for name in ("manifest.json", "baseline.json", "callgraph.json", "selection.json", "summary.json"):
        assert (run.run_dir / name).is_file()
    rec1 = record_of(run, fns["prog.c::f1"])
    assert rec1["accepted"] and rec1["accepted_loop"] == 0 and rec1["hidden"] == {"ok": True, "passed": 3, "failed": 0}
    assert rec1["totals"] == {"api_calls": 2, "tokens": 10, "llm_cache_hits": 1}
    adir = run.run_dir / fns["prog.c::f1"]["dir"] / "attempt-0"
    assert (adir / "candidate.txt").read_text() == good("f1")
    assert json.loads((adir / "verification.json").read_text())["ok"]
    assert json.loads((adir / "hidden.json").read_text())["ok"]
    assert "spliced_project" not in rec1  # the spliced project is a working file in scratch
    assert not (adir / "spliced").exists()
    fdir1 = run.run_dir / fns["prog.c::f1"]["dir"]
    assert (fdir1 / "original.txt").read_text() == orig("f1")
    assert json.loads((fdir1 / "target.json").read_text())["name"] == "f1"
    rec2 = record_of(run, fns["prog.c::f2"])
    assert [a["verdict"] for a in rec2["attempts"]] == ["fail", "no_progress"]
    assert not (run.run_dir / "variants").exists()


def test_cumulative_bases_see_accepted_rewrites(env, monkeypatch):
    seen = {}
    real_locate = env.steps.locate

    def spying_locate(image, base, context, key, config):
        seen[key] = (Path(base) / "prog.c").read_text()
        return real_locate(image, base, context, key, config)

    monkeypatch.setattr(steps, "locate", spying_locate)
    run = DepthRun(env.make({"prog.c::f1": [good("f1")], "prog.c::f2": [good("f2")], "prog.c::f3": [good("f3")]}))
    run.run()
    assert good("f1") not in seen["prog.c::f1"]
    assert good("f1") in seen["prog.c::f2"] and good("f2") not in seen["prog.c::f2"]
    assert good("f1") in seen["prog.c::f3"] and good("f2") in seen["prog.c::f3"]
    final = (run.run_dir / "final" / "prog.c").read_text()
    assert all(good(n) in final for n in NAMES)
    assert summary_of(run)["accepted"] == 3


def test_independent_mode_always_starts_from_original(env, monkeypatch):
    seen = {}
    real_locate = env.steps.locate

    def spying_locate(image, base, context, key, config):
        seen[key] = (Path(base) / "prog.c").read_text()
        return real_locate(image, base, context, key, config)

    monkeypatch.setattr(steps, "locate", spying_locate)
    run = DepthRun(env.make({"prog.c::f1": [good("f1")], "prog.c::f2": [good("f2")], "prog.c::f3": [bad("f3")]},
                            **{"depth.accumulation": "independent", "retry.max_loops": 0}))
    assert run.run() == 0
    assert all(text == PROG for text in seen.values()) and len(seen) == 3
    assert all(r["project"] == run.original for r in env.gen().requests)
    s = summary_of(run)
    assert s["accepted"] == 2 and s["final_program"] is None
    assert s["final_visible_ok"] is None and s["final_hidden_ok"] is None
    assert not (run.run_dir / "final").exists() and not (run.scratch / "work").exists()
    variants = sorted(p.name for p in (run.run_dir / "variants").iterdir())
    assert len(variants) == 2
    texts = [(run.run_dir / "variants" / v / "prog.c").read_text() for v in variants]
    assert sum(good("f1") in t for t in texts) == 1 and sum(good("f2") in t for t in texts) == 1
    assert all(t.count("return 0 +") == 1 for t in texts)  # each variant differs in exactly one function
    assert by_id(s)["prog.c::f3"]["stop_reason"] == "loop_limit"


def test_hidden_suite_is_recorded_but_never_fed_back(env):
    # f1 passes the visible suite but breaks the hidden one; f2 needs a repair.
    hidden_breaker = "int f1(void) { return 1; } /* HIDDENBUG */"
    run = DepthRun(env.make({"prog.c::f1": [hidden_breaker], "prog.c::f2": [bad("f2"), good("f2")]}))
    assert run.run() == 0
    s = summary_of(run)
    fns = by_id(s)
    assert fns["prog.c::f1"]["accepted"] and fns["prog.c::f1"]["hidden_ok"] is False  # still accepted
    assert record_of(run, fns["prog.c::f1"])["hidden"] == {"ok": False, "passed": 0, "failed": 1}
    assert s["final_hidden_ok"] is False and s["final_visible_ok"] is True
    hidden = env.suites["hidden"]
    for req in env.gen().requests:
        assert req["suite"] == env.suites["visible"]
        blob = json.dumps(req, default=str)
        assert str(hidden) not in blob and HIDDEN_SECRET not in blob
    assert env.gen().for_key("prog.c::f2")[1]["repair"] is not None
    # verification evaluations never use the hidden suite
    assert all(c["suite"] == env.suites["visible"] for c in env.steps.evals(target=True))
    # hidden evaluations only run on spliced (accepted) projects, the original baseline or the final program
    for c in env.steps.evals(suite="hidden"):
        assert c["target"] is None


def test_unchanged_candidate_is_rejected_without_evaluation(env):
    reformatted = "int f1(void)\n{\n    return 1;\n}"  # whitespace-only change
    run = DepthRun(env.make({"prog.c::f1": [reformatted, good("f1")]}))
    run.select = lambda graph: [f for f in DepthRun.select(run, graph) if f.name == "f1"]
    run.run()
    rec = record_of(run, by_id(summary_of(run))["prog.c::f1"])
    assert rec["attempts"][0]["stage"] == "unchanged" and rec["attempts"][0]["verdict"] == "fail"
    assert rec["accepted_loop"] == 1
    assert "UNCHANGED" in env.gen().for_key("prog.c::f1")[1]["repair"]["failure_summary"]
    assert all(c["text"] != reformatted for c in env.steps.evals(target=True))


def test_empty_candidate_restarts_repair_from_original(env):
    run = DepthRun(env.make({"prog.c::f1": ["", good("f1")]}))
    run.select = lambda graph: [f for f in DepthRun.select(run, graph) if f.name == "f1"]
    run.run()
    second = env.gen().for_key("prog.c::f1")[1]
    assert second["start_text"] == orig("f1")
    assert summary_of(run)["accepted"] == 1


def test_infrastructure_failure_stops_function_and_run_continues(env):
    run = DepthRun(env.make({"prog.c::f1": [{"text": "", "infrastructure_error": True, "stderr_tail": "docker exploded"}],
                             "prog.c::f2": [good("f2")]}))
    run.select = lambda graph: [f for f in DepthRun.select(run, graph) if f.name in ("f1", "f2")]
    assert run.run() == 0
    fns = by_id(summary_of(run))
    assert fns["prog.c::f1"]["stop_reason"] == "infrastructure_failure" and fns["prog.c::f1"]["attempts"] == 1
    rec = record_of(run, fns["prog.c::f1"])
    assert rec["attempts"][0]["verdict"] == "infrastructure_failure" and rec["attempts"][0]["detail"] == "docker exploded"
    assert fns["prog.c::f2"]["accepted"]
    assert len(env.gen().for_key("prog.c::f1")) == 1  # no retry after an infrastructure failure


def test_verification_infrastructure_failure_stops_without_repair(env, monkeypatch):
    """A failed verification container is not the candidate's fault: stop, don't retry or feed it back."""
    real = env.steps.evaluate

    def broken_for_f1(image, project, context, suite, config, target=None, text=None, emit_dir=None):
        if target is not None and target["name"] == "f1":
            return {"ok": False, "stage": "infrastructure", "summary": "docker daemon unavailable"}
        return real(image, project, context, suite, config, target, text, emit_dir)

    monkeypatch.setattr(steps, "evaluate", broken_for_f1)
    run = DepthRun(env.make({"prog.c::f1": [good("f1"), good("f1", 1)], "prog.c::f2": [good("f2")]},
                            **{"retry.max_loops": 2}))
    run.select = lambda graph: [f for f in DepthRun.select(run, graph) if f.name in ("f1", "f2")]
    assert run.run() == 0
    fns = by_id(summary_of(run))
    assert fns["prog.c::f1"]["stop_reason"] == "infrastructure_failure" and fns["prog.c::f1"]["attempts"] == 1
    assert record_of(run, fns["prog.c::f1"])["attempts"][0]["verdict"] == "infrastructure_failure"
    assert len(env.gen().for_key("prog.c::f1")) == 1  # no repair session
    assert all("docker daemon" not in json.dumps(r.get("repair")) for r in env.gen().requests)
    assert fns["prog.c::f2"]["accepted"]


def test_timeout_on_last_loop_is_the_stop_reason(env):
    run = DepthRun(env.make({"prog.c::f1": [{"text": bad("f1", 1), "timed_out": True}, {"text": bad("f1", 2), "timed_out": True}]}))
    run.select = lambda graph: [f for f in DepthRun.select(run, graph) if f.name == "f1"]
    run.run()
    f = by_id(summary_of(run))["prog.c::f1"]
    assert f["stop_reason"] == "timeout" and f["attempts"] == 2
    assert record_of(run, f)["attempts"][0]["timed_out"] is True


def test_locate_failure_is_skipped(env):
    env.steps.locate_fail.add("f2")
    run = DepthRun(env.make({"prog.c::f1": [good("f1")], "prog.c::f3": [good("f3")]}))
    assert run.run() == 0
    s = summary_of(run)
    fns = by_id(s)
    assert fns["prog.c::f2"]["stop_reason"] == "locate_failed" and fns["prog.c::f2"]["attempts"] == 0
    assert fns["prog.c::f2"]["dir"] is None
    assert s["accepted"] == 2 and env.gen().for_key("prog.c::f2") == []


def test_max_loops_bounds_sessions(env):
    run = DepthRun(env.make({"prog.c::f1": [bad("f1", i) for i in range(10)]}, **{"retry.max_loops": 3}))
    run.select = lambda graph: [f for f in DepthRun.select(run, graph) if f.name == "f1"]
    run.run()
    reqs = env.gen().for_key("prog.c::f1")
    assert len(reqs) == 4 and [r["repair"]["loop"] for r in reqs[1:]] == [1, 2, 3]
    assert by_id(summary_of(run))["prog.c::f1"]["stop_reason"] == "loop_limit"


def test_session_requests_carry_prompt_vars_and_mock_outputs(env):
    cfg = env.make({"prog.c::f1": [good("f1")]}, **{"cache.enabled": True, "cache.llm": "record"})
    mock = {"prog.c::f1": [{"worker": ["x"]}]}
    run = DepthRun(cfg, mock_outputs=mock)
    run.select = lambda graph: [f for f in DepthRun.select(run, graph) if f.name == "f1"]
    run.run()
    req = env.gen().requests[0]
    pv = req["prompt_vars"]
    assert pv["language_name"] == "C" and pv["target_name"] == "f1" and pv["target_line"] == 1
    assert pv["target_depth"] == 1 and pv["parent_kind"] == "module" and pv["allow_new_helpers"] is True
    assert req["mock_outputs"] == {"worker": ["x"]} and req["image"] == "agent-c:latest"
    assert req["llm_cache"]["mode"] == "record" and req["cache_dir"] == env.tmp / "cache"


def test_mock_outputs_beyond_script_are_empty(env):
    run = DepthRun(env.make({"prog.c::f1": [bad("f1", 1), bad("f1", 2)]}), mock_outputs={"prog.c::f1": [{"worker": []}]})
    run.select = lambda graph: [f for f in DepthRun.select(run, graph) if f.name in ("f1", "f2")]
    run.run()
    assert [r["mock_outputs"] for r in env.gen().for_key("prog.c::f1")] == [{"worker": []}, {}]
    assert env.gen().for_key("prog.c::f2")[0]["mock_outputs"] is None  # no script for this key


# ---------------------------------------------------------------- parallel
def test_parallel_cumulative_wave_merges_later_candidates(env):
    script = {n_key: [good(n_key.split("::")[1])] for n_key in (f"prog.c::{n}" for n in NAMES)}
    run = DepthRun(env.make(script, **{"depth.parallel": 3}))
    assert run.run() == 0
    s = summary_of(run)
    fns = by_id(s)
    assert s["parallel"] == 3 and s["accepted"] == 3
    # all wave members started from the same snapshot (the original program)
    assert all(r["start_text"] == orig(r["target"]["name"]) for r in env.gen().requests)
    assert fns["prog.c::f1"]["merge"] is None  # first accepted is applied directly
    for n in ("f2", "f3"):
        assert fns[f"prog.c::{n}"]["merge"] == {"ok": True} and not fns[f"prog.c::{n}"]["rebased"]
        rec = record_of(run, fns[f"prog.c::{n}"])
        assert rec["merge"] == {"ok": True} and "spliced_project" not in rec
        assert (run.run_dir / fns[f"prog.c::{n}"]["dir"] / "merge" / "hidden.json").is_file()
    final = (run.run_dir / "final" / "prog.c").read_text()
    assert all(good(n) in final for n in NAMES)


def test_parallel_merge_failure_triggers_one_rebase(env):
    env.steps.merge_conflicts["CONFLICT"] = good("f1")  # f2's first candidate does not survive f1's rewrite
    script = {
        "prog.c::f1": [good("f1")],
        "prog.c::f2": ["int f2(void) { return 0 + 2; } /* CONFLICT */", "int f2(void) { return 1 + 1; }"],
    }
    run = DepthRun(env.make(script, **{"depth.parallel": 2}))
    run.select = lambda graph: [f for f in DepthRun.select(run, graph) if f.name in ("f1", "f2")]
    assert run.run() == 0
    fns = by_id(summary_of(run))
    f2 = fns["prog.c::f2"]
    assert f2["accepted"] and f2["rebased"] and f2["dir"].endswith("-rebase")
    rebase_req = env.gen().for_key("prog.c::f2")[1]
    assert rebase_req["project"] == run.scratch / "work" and rebase_req["start_text"] == orig("f2")
    final = (run.run_dir / "final" / "prog.c").read_text()
    assert good("f1") in final and "int f2(void) { return 1 + 1; }" in final and "CONFLICT" not in final


def test_rebase_record_json_contains_rebased_from(env):
    env.steps.merge_conflicts["CONFLICT"] = good("f1")
    script = {
        "prog.c::f1": [good("f1")],
        "prog.c::f2": ["int f2(void) { return 0 + 2; } /* CONFLICT */", "int f2(void) { return 1 + 1; }"],
    }
    run = DepthRun(env.make(script, **{"depth.parallel": 2}))
    run.select = lambda graph: [f for f in DepthRun.select(run, graph) if f.name in ("f1", "f2")]
    run.run()
    rec = record_of(run, by_id(summary_of(run))["prog.c::f2"])
    assert rec["rebased_from"]["merge"]["stage"] == "build"


def test_parallel_merge_locate_failure_is_recorded(env, monkeypatch):
    run = DepthRun(env.make({"prog.c::f1": [good("f1")], "prog.c::f2": [good("f2")]}, **{"depth.parallel": 2}))
    run.prepare()
    record = {"dir": "functions/x", "candidate_file": "functions/x/c.txt", "target": {"key": "prog.c::f2"}}
    (run.run_dir / "functions" / "x").mkdir(parents=True)
    (run.run_dir / "functions" / "x" / "c.txt").write_text(good("f2"))
    env.steps.locate_fail.add("f2")
    assert run.merge(record, run.original, 2) is False
    assert record["merge"]["stage"] == "locate" and "no function f2" in record["merge"]["summary"]


def test_parallel_independent(env):
    script = {f"prog.c::{n}": [good(n)] for n in NAMES}
    run = DepthRun(env.make(script, **{"depth.parallel": 3, "depth.accumulation": "independent"}))
    assert run.run() == 0
    s = summary_of(run)
    assert s["accepted"] == 3 and len(list((run.run_dir / "variants").iterdir())) == 3


# ---------------------------------------------------------------- caching
def test_evaluate_step_cache_hit_restores_emit(env):
    run = DepthRun(env.make(**{"cache.enabled": True}))
    run.prepare()
    target = run.locate(run.original, "prog.c::f1")
    first = run.evaluate(run.original, run.visible, target, good("f1"), emit_dir=env.tmp / "e1")
    n = len(env.steps.calls)
    second = run.evaluate(run.original, run.visible, target, good("f1"), emit_dir=env.tmp / "e2")
    assert len(env.steps.calls) == n and second["cache"] == "hit" and "cache" not in first
    assert good("f1") in (env.tmp / "e2" / "project" / "prog.c").read_text()
    # a different candidate is a different key
    run.evaluate(run.original, run.visible, target, good("f1", 5))
    assert len(env.steps.calls) == n + 1


def test_infrastructure_evaluations_are_not_cached(env, monkeypatch):
    calls = []

    def flaky(*a, **k):
        calls.append(1)
        return {"ok": False, "stage": "infrastructure", "summary": "no result"}

    monkeypatch.setattr(steps, "evaluate", flaky)
    run = DepthRun(env.make(**{"cache.enabled": True}))
    run.prepare()
    run.evaluate(run.original, run.visible)
    run.evaluate(run.original, run.visible)
    assert len(calls) == 2


def test_locate_is_memoized(env, monkeypatch):
    calls = []
    real = env.steps.locate
    monkeypatch.setattr(steps, "locate", lambda *a: calls.append(1) or real(*a))
    run = DepthRun(env.make(**{"cache.enabled": True}))
    run.prepare()
    assert run.locate(run.original, "prog.c::f1") == run.locate(run.original, "prog.c::f1")
    assert len(calls) == 1


def test_callgraph_cache_reused_across_runs(env):
    cfg = env.make(**{"cache.enabled": True})
    first = DepthRun(cfg)
    first.prepare()
    g1 = first.callgraph()
    second = DepthRun(env.make(**{"cache.enabled": True, "depth.output_dir": str(env.tmp / "runs2")}))
    second.prepare()
    g2 = second.callgraph()
    assert FakeBackend.builds == 1 and g1.to_json() == g2.to_json()
    assert (second.scratch / "callgraph" / "raw.txt").is_file()  # raw backend output restored from the cache
    assert json.loads((second.run_dir / "callgraph.json").read_text())["backend"] == "fake"


def test_full_run_twice_hits_step_cache(env):
    script = {"prog.c::f1": [good("f1")]}
    first = DepthRun(env.make(script, **{"cache.enabled": True}))
    first.select = lambda graph: [f for f in DepthRun.select(first, graph) if f.name == "f1"]
    first.run()
    n = len(env.steps.calls)
    second = DepthRun(env.make(script, **{"cache.enabled": True, "depth.output_dir": str(env.tmp / "runs2")}))
    second.select = lambda graph: [f for f in DepthRun.select(second, graph) if f.name == "f1"]
    second.run()
    assert len(env.steps.calls) == n  # baseline, verification, hidden and final checks all replayed
    s = summary_of(second)
    assert s["accepted"] == 1 and s["cache"]["steps"]["hits"] >= 5 and s["cache"]["llm_hits"] == 1
    assert good("f1") in (second.run_dir / "final" / "prog.c").read_text()


# ---------------------------------------------------------------- real generator: container specs
def test_agent_container_never_mounts_hidden_suite(env, monkeypatch):
    """Run the real mini-swe-agent generator with docker.run faked; inspect every spec."""
    from src.agents import minisweagent

    specs = []

    def fake_run(spec, timeout=None, include_repo=True):
        specs.append(spec)
        mounts = {m.target: Path(m.source) for m in spec.mounts}
        edit = mounts["/src/edit"]
        fname = next(edit.iterdir()).name
        (edit / fname).write_text(good("f1"))
        (mounts["/src/out"] / "agents.jsonl").write_text(json.dumps({"api_calls": 1, "tokens": 3, "exit_status": "Submitted"}) + "\n")
        return docker.RunResult(["docker"], 0, "", "", 0.1)

    monkeypatch.setattr(docker, "run", fake_run)
    real_resolve = registry.resolve
    monkeypatch.setattr(registry, "resolve",
                        lambda kind, ref: minisweagent.MiniSweAgentGenerator if kind == "generator"
                        else (FakeBackend if kind == "callgraph" else real_resolve(kind, ref)))
    cfg = env.make(**{"docker.memory": "1g", "docker.cpus": 1, "docker.pids": 64})
    run = DepthRun(cfg, mock_outputs={"prog.c::f1": [{"worker": []}]})
    run.select = lambda graph: [f for f in DepthRun.select(run, graph) if f.name == "f1"]
    assert run.run() == 0
    assert summary_of(run)["accepted"] == 1
    assert len(specs) == 1
    spec = specs[0]
    sources = [str(Path(m.source).resolve()) for m in spec.mounts]
    hidden = str(env.suites["hidden"].resolve())
    assert not any(s == hidden or s.startswith(hidden + "/") for s in sources)
    assert hidden not in " ".join(docker.build_argv(spec))
    by_target = {m.target: m for m in spec.mounts}
    assert Path(by_target["/src/suite"].source) == env.suites["visible"] and by_target["/src/suite"].read_only
    assert by_target["/work/project"].read_only and not by_target["/src/edit"].read_only
    assert spec.network == "none"  # scripted model: offline
    assert (spec.limits.cpus, spec.limits.memory, spec.limits.pids) == (1, "1g", 64)
    fdir = Path(by_id(summary_of(run))["prog.c::f1"]["dir"]).name
    session = json.loads((run.scratch / "functions" / fdir / "attempt-0" / "session" / "session" / "session.json").read_text())
    assert "hidden" not in json.dumps(session)


# ---------------------------------------------------------------- run directory collisions
def test_two_runs_in_the_same_second_get_distinct_dirs(env, monkeypatch):
    fixed = real_dt.datetime(2026, 1, 2, 3, 4, 5)

    class FixedDateTime(real_dt.datetime):
        @classmethod
        def now(cls, tz=None):
            return fixed

    monkeypatch.setattr(runner, "dt", types.SimpleNamespace(datetime=FixedDateTime))
    a, b = DepthRun(env.make()), DepthRun(env.make())
    a.prepare()
    b.prepare()
    assert a.run_dir != b.run_dir


# ---------------------------------------------------------------- LLM gateway
def test_sessions_get_the_run_gateway_and_it_is_stopped(env):
    run = DepthRun(env.make())
    assert run.run() == 0
    (gw,) = env.gateways["started"]
    assert gw.upstream == "http://host.docker.internal:11434"
    assert gw.trace_dir == run.scratch / "llm-trace"
    requests = env.gen().requests
    assert requests and all(r["llm_gateway"] == {"network": gw.network, "url": "http://llm:11434"} for r in requests)
    assert env.gateways["stopped"] == [gw.network]


def test_gateway_is_stopped_when_a_session_raises(env, monkeypatch):
    run = DepthRun(env.make())

    def boom(selection):
        raise KeyboardInterrupt

    monkeypatch.setattr(run, "_run_sessions", boom)
    with pytest.raises(KeyboardInterrupt):
        run.run()
    assert len(env.gateways["stopped"]) == 1 and run.gateway is None


def test_dry_run_starts_no_gateway(env):
    assert DepthRun(env.make()).run(dry_run=True) == 0
    assert env.gateways["started"] == []


# ---------------------------------------------------------------- unit_dir and build.sources
def test_unit_dir_content_is_part_of_the_evaluate_cache_key(env):
    unit = env.tmp / "unit"
    unit.mkdir()
    (unit / "unit.h").write_text("1")
    run = DepthRun(env.make(**{"tests.unit_dir": str(unit), "cache.enabled": True}))
    run.prepare()
    calls = lambda: len(env.steps.calls)
    run.evaluate(run.original, run.visible)
    assert run.evaluate(run.original, run.visible)["cache"] == "hit" and calls() == 1
    (unit / "unit.h").write_text("2")
    run.evaluate(run.original, run.visible)
    assert calls() == 2


def test_missing_unit_dir_is_an_error(env):
    with pytest.raises(SystemExit, match="unit_dir is not a directory"):
        DepthRun(env.make(**{"tests.unit_dir": str(env.tmp / "none")})).prepare()


def test_source_list_reaches_the_context_and_only_then(env):
    (env.input / "target").mkdir()
    (env.input / "target" / "x.c").write_text("int x;\n")
    (env.input / "other.c").write_text("int y;\n")
    (env.input / "sources.json").write_text(json.dumps([{"file": "prog.c", "flags": ["-DP"]}, {"file": "target/x.c"}]))
    plain = DepthRun(env.make())
    plain.prepare()
    assert plain.context["sources"] == ["other.c", "prog.c"] and not {"source_flags", "keep_dirs"} & set(plain.context)
    run = DepthRun(env.make(**{"build.sources": "sources.json", "build.cmd": "make"}))
    run.prepare()
    assert run.context["sources"] == ["prog.c", "target/x.c"] and run.context["source_flags"] == {"prog.c": ["-DP"], "target/x.c": []}
    assert run.context["keep_dirs"] == ["target"] and (run.original / "target/x.c").is_file()
