"""In-container session runner (src/incontainer/agent_session.py) with a fake mini-swe-agent."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

from test_agents_fakes import (FakeLitellmModel, FakeLocalEnvironment, LimitsExceeded, Submitted, have_jinja2,
                               install, reply)

REPO_PROMPTS = Path(__file__).resolve().parents[2] / "src" / "prompts"
KEY = "sk-test-SECRET-123"


@pytest.fixture(scope="module")
def mods(tmp_path_factory):
    llm_cache, agent_session, undo = install(tmp_path_factory.mktemp("msa"))
    yield llm_cache, agent_session
    undo()


@pytest.fixture
def ag(mods, tmp_path, monkeypatch):
    llm_cache, agent_session = mods
    out, sess = tmp_path / "out", tmp_path / "session"
    out.mkdir()
    sess.mkdir()
    monkeypatch.setattr(agent_session, "OUT", out)
    monkeypatch.setattr(agent_session, "SESSION", sess / "session.json")
    monkeypatch.setattr(llm_cache, "CACHE_ROOT", tmp_path / "cache")
    monkeypatch.setattr(llm_cache, "STATS", out / "llm-cache.jsonl")
    monkeypatch.setattr(agent_session, "_KIND", [])
    for role in ("WORKER", "PLANNER", "ORCHESTRATOR"):
        monkeypatch.delenv(f"AGENT_{role}_API_KEY", raising=False)
    monkeypatch.setattr(FakeLitellmModel, "script", [])
    monkeypatch.setattr(FakeLitellmModel, "instances", [])
    return agent_session


@pytest.fixture
def renders(ag, monkeypatch):
    """Replace Jinja2 rendering with a recorder: '<name>' + the values passed."""
    calls = []

    def fake(name, **values):
        calls.append((name, values))
        return f"<{name}>"

    monkeypatch.setattr(ag, "render", fake)
    return calls


def session_doc(**over):
    doc = {
        "topology": "single",
        "model_class": "litellm",
        "models": {
            "worker": {"model": "openai/w", "api_base": "http://w:1"},
            "planner": {"model": "openai/p", "api_base": None},
            "orchestrator": {"model": "openai/o", "api_base": "http://o:1"},
        },
        "sampling": {"worker": {"temperature": 0.2, "top_p": None, "seed": 7, "max_tokens": None, "num_ctx": "8192"}, "planner": {}},
        "step_limit": 5,
        "wall_time_s": 60,
        "command_timeout_s": 30,
        "token_budget": {"enabled": False, "limit": 0},
        "prompt_vars": {"target_name": "f"},
        "repair": None,
        "llm_cache": None,
    }
    doc.update(over)
    return doc


def write_session(ag, **over):
    doc = session_doc(**over)
    ag.SESSION.write_text(json.dumps(doc))
    return doc


def records(ag):
    return [json.loads(l) for l in (ag.OUT / "agents.jsonl").read_text().splitlines()]


# ------------------------------------------------------------------ config / models

@pytest.mark.parametrize(
    "model_class, expected",
    [("litellm", "mini.yaml"), ("litellm_textbased", "default.yaml"), ("mock", "default.yaml"), ("litellm_response", "mini.yaml")],
)
def test_mini_config_choice(ag, model_class, expected):
    assert ag.mini_config(model_class)["agent"]["system_template"] == expected


def test_make_model_passes_sampling_endpoint_and_env_key(ag, monkeypatch):
    monkeypatch.setenv("AGENT_WORKER_API_KEY", KEY)
    model = ag.make_model(session_doc(), "worker")
    assert model.model_name == "openai/w"
    assert model.model_kwargs == {
        "drop_params": True,  # mini-swe-agent defaults are kept...
        "temperature": 0.2,  # ...but sampling overrides them
        "seed": 7,
        "num_ctx": 8192,  # coerced to int; None values are dropped
        "api_base": "http://w:1",
        "api_key": KEY,
    }
    assert model.extra == {"observation_template": "OBS {{output.output}}", "format_error_template": "FMT"}
    assert model.cost_tracking == "ignore_errors"
    assert FakeLitellmModel.requested == ("openai/w", "litellm")


def test_make_model_passes_reasoning_effort_to_litellm(ag):
    doc = session_doc(sampling={"worker": {"reasoning_effort": "none"}, "planner": {}})
    assert ag.make_model(doc, "worker").model_kwargs["reasoning_effort"] == "none"


def _ollama_doc(effort="low"):
    return session_doc(models={"worker": {"model": "ollama_chat/m:1", "api_base": "http://gw:11434"}},
                       sampling={"worker": {"reasoning_effort": effort}})


@pytest.fixture
def show(ag, monkeypatch):
    """Fake Ollama /api/show: set show.capabilities (None = request fails)."""
    class Show:
        capabilities: list | None = []
        requests: list = []

    class Response:
        def __init__(self, body): self.body = body
        def __enter__(self): return self
        def __exit__(self, *exc): return False
        def read(self): return self.body

    def urlopen(request, timeout):
        Show.requests.append((request.full_url, json.loads(request.data)))
        if Show.capabilities is None:
            raise OSError("connection refused")
        return Response(json.dumps({"capabilities": Show.capabilities}).encode())

    monkeypatch.setattr(ag.urllib.request, "urlopen", urlopen)
    Show.requests = []
    return Show


def test_reasoning_effort_kept_for_an_ollama_model_that_thinks(ag, show):
    show.capabilities = ["completion", "tools", "thinking"]
    model = ag.make_model(_ollama_doc(), "worker")
    assert model.model_kwargs["reasoning_effort"] == "low" and model.reasoning_effort_dropped is False
    assert show.requests == [("http://gw:11434/api/show", {"model": "m:1"})]


def test_reasoning_effort_dropped_for_an_ollama_model_without_thinking(ag, show):
    show.capabilities = ["completion", "tools"]
    model = ag.make_model(_ollama_doc(), "worker")
    assert "reasoning_effort" not in model.model_kwargs and model.reasoning_effort_dropped is True


def test_reasoning_effort_kept_when_capabilities_cannot_be_read(ag, show):
    show.capabilities = None
    model = ag.make_model(_ollama_doc(), "worker")
    assert model.model_kwargs["reasoning_effort"] == "low" and model.reasoning_effort_dropped is False


def test_no_capability_check_without_the_setting_or_for_other_providers(ag, show):
    assert ag.make_model(_ollama_doc(effort=None), "worker").reasoning_effort_dropped is False
    doc = session_doc(sampling={"worker": {"reasoning_effort": "low"}, "planner": {}})  # openai/w
    assert ag.make_model(doc, "worker").model_kwargs["reasoning_effort"] == "low"
    assert show.requests == []


def test_make_model_per_role_key_and_no_endpoint(ag, monkeypatch):
    monkeypatch.setenv("AGENT_WORKER_API_KEY", KEY)
    planner = ag.make_model(session_doc(), "planner")
    assert planner.model_name == "openai/p"
    assert "api_key" not in planner.model_kwargs and "api_base" not in planner.model_kwargs
    assert planner.model_kwargs["temperature"] == 0.7  # no per-role sampling: config default
    monkeypatch.setenv("AGENT_PLANNER_API_KEY", "planner-key")
    assert ag.make_model(session_doc(), "planner").model_kwargs["api_key"] == "planner-key"


def test_mock_model_continues_script_across_nested_workers(ag):
    outputs = [reply("a"), reply("b"), reply("c")]
    doc = session_doc(model_class="mock", mock_outputs={"worker": outputs})
    first = ag.make_agent(doc, "worker", "worker-1")
    first.query()
    first.query()
    assert (ag.OUT / ".mock-worker.idx").read_text() == "2"
    second = ag.make_agent(doc, "worker", "worker-2")  # e.g. the next `agent-worker` call
    assert second.query()["content"] == "c"
    assert (ag.OUT / ".mock-worker.idx").read_text() == "3"
    assert ag.make_model(doc, "planner").outputs == []  # unscripted role: any real call fails


# ------------------------------------------------------------------ agents

def test_make_agent_limits_and_environment(ag):
    doc = session_doc(cwd="/work/x", token_budget={"enabled": True, "limit": 99})
    agent = ag.make_agent(doc, "worker", "worker")
    assert agent.config["step_limit"] == 5 and agent.config["cost_limit"] == 0
    assert agent.config["wall_time_limit_seconds"] == 60
    assert agent.config["output_path"] == ag.OUT / "trajectory-worker.json"
    assert agent.config["system_template"] == "mini.yaml"  # rest of the mini-swe-agent agent config kept
    assert (agent.env.cwd, agent.env.timeout, agent.env.env) == ("/work/x", 30, {"PAGER": "cat"})
    assert agent.token_limit == 99
    assert ag.make_agent(session_doc(token_budget={"enabled": False, "limit": 99}), "worker", "w").token_limit == 0
    assert ag.make_agent(session_doc(token_budget={}), "worker", "w").token_limit == 0


def test_make_agent_wraps_model_in_cache_only_when_enabled(ag):
    plain = ag.make_agent(session_doc(), "worker", "worker")
    assert isinstance(plain.model, FakeLitellmModel)
    cached = ag.make_agent(session_doc(llm_cache={"mode": "record", "match": "exact", "scope": "s"}), "worker", "worker-3")
    assert type(cached.model).__name__ == "CachedModel" and cached.model._label == "worker-3"


def test_token_budget_stops_agent(ag):
    FakeLitellmModel.script = [reply("one", 60), reply("two", 60), reply("SUBMIT", 1)]
    agent = ag.make_agent(session_doc(token_budget={"enabled": True, "limit": 100}, step_limit=0), "worker", "worker")
    result = agent.run("task")
    assert result["exit_status"] == "TokenBudgetExceeded"
    assert agent.tokens == 120 and agent.n_calls == 2


def test_token_budget_raises_limits_exceeded(ag):
    agent = ag.make_agent(session_doc(token_budget={"enabled": True, "limit": 1}), "worker", "worker")
    agent.tokens = 1
    with pytest.raises(LimitsExceeded):
        agent.query()


def test_step_limit_reaches_agent(ag):
    FakeLitellmModel.script = [reply("x")] * 10
    record = ag.run_role(session_doc(step_limit=3), "worker", "worker", "task")
    assert record["exit_status"] == "LimitsExceeded" and record["api_calls"] == 3


def test_planner_step_limit_caps_only_the_planner(ag):
    doc = session_doc(step_limit=5, planner_step_limit=2)
    assert ag.make_agent(doc, "planner", "planner").config["step_limit"] == 2
    assert ag.make_agent(doc, "worker", "worker").config["step_limit"] == 5
    assert ag.make_agent(session_doc(step_limit=5), "planner", "planner").config["step_limit"] == 5  # unset: step_limit


@pytest.fixture
def shell_env(monkeypatch):
    """Give the fake LocalEnvironment a real shell, like mini-swe-agent's (submit included)."""
    import subprocess

    def execute(self, action, cwd="", *, timeout=None):
        done = subprocess.run(action["command"], shell=True, text=True, cwd=cwd or self.cwd,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if done.stdout.lstrip().startswith("COMPLETE_TASK_AND_SUBMIT_FINAL_OUTPUT") and done.returncode == 0:
            raise Submitted({"role": "exit", "content": "", "extra": {"exit_status": "Submitted"}})
        return {"output": done.stdout, "returncode": done.returncode, "exception_info": ""}

    monkeypatch.setattr(FakeLocalEnvironment, "execute", execute, raising=False)


def test_planner_source_edits_are_undone_after_each_command(ag, shell_env, tmp_path):
    work = tmp_path / "work"
    (work / "src").mkdir(parents=True)
    source = work / "src" / "x.c"
    source.write_text("good\n")
    doc = session_doc(cwd=str(work), source_path="src/x.c")
    planner = ag.make_agent(doc, "planner", "planner")
    out = planner.env.execute({"command": "echo edit > src/x.c && cat src/x.c"})
    assert out["output"].startswith("edit\n") and "was undone" in out["output"]
    assert source.read_text() == "good\n"
    out = planner.env.execute({"command": "rm src/x.c; mkdir src/x.c"})  # replaced by a directory
    assert "was undone" in out["output"] and source.read_text() == "good\n"
    out = planner.env.execute({"command": "cat src/x.c"})  # reading is untouched
    assert out["output"] == "good\n" and planner.env.undone == 2
    with pytest.raises(Submitted):  # the edit is undone when the planner submits, too
        planner.env.execute({"command": "echo x >> src/x.c; echo COMPLETE_TASK_AND_SUBMIT_FINAL_OUTPUT"})
    assert source.read_text() == "good\n" and planner.env.undone == 3
    assert type(ag.make_agent(doc, "worker", "worker").env) is FakeLocalEnvironment  # the worker edits freely


def test_planner_guard_removes_a_source_it_creates_and_records_undone_edits(ag, shell_env, tmp_path):
    source = tmp_path / "new.c"
    FakeLitellmModel.script = [reply("SUBMIT")]
    planner = ag.make_agent(session_doc(function_file=str(source), cwd=str(tmp_path)), "planner", "planner")
    planner.env.execute({"command": f"echo code > {source}"})
    assert not source.exists()
    record = ag.agent_record(planner, {"exit_status": "Submitted"}, "planner", 0.0)
    assert record["source_edits_undone"] == 1
    assert "source_edits_undone" not in ag.agent_record(ag.make_agent(session_doc(), "worker", "worker"), {}, "worker", 0.0)


def test_run_role_record_and_error_capture(ag):
    FakeLitellmModel.script = [reply("thinking", 10), reply("SUBMIT done", 5)]
    rec = ag.run_role(session_doc(), "worker", "worker", "task")
    assert rec["label"] == "worker" and rec["exit_status"] == "Submitted"
    assert rec["submission"] == "SUBMIT done" and rec["api_calls"] == 2 and rec["tokens"] == 15
    assert rec["cache_hits"] == 0 and rec["cache_misses"] == 0
    FakeLitellmModel.script = []  # IndexError inside the model
    rec = ag.run_role(session_doc(), "worker", "worker", "task")
    assert rec["exit_status"] == "error:IndexError"


def test_run_role_counts_cache_hits_and_replay_miss_is_an_exit_status(ag):
    FakeLitellmModel.script = [reply("a"), reply("SUBMIT")]
    rec = ag.run_role(session_doc(llm_cache={"mode": "record", "match": "sequence", "scope": "s"}), "worker", "worker", "t")
    assert rec["cache_misses"] == 2
    FakeLitellmModel.script, FakeLitellmModel.instances = [], []
    replay = session_doc(llm_cache={"mode": "replay", "match": "sequence", "scope": "s"})
    rec = ag.run_role(replay, "worker", "worker", "t")
    assert rec["exit_status"] == "Submitted" and rec["cache_hits"] == 2
    assert not any(m.calls for m in FakeLitellmModel.instances)  # replay never called a model
    rec = ag.run_role(replay, "worker", "worker-2", "t")  # nothing recorded for this label
    assert rec["exit_status"] == "error:CacheMiss" and "worker-2 call 0" in rec["submission"]


def test_records_and_cache_files_never_contain_api_key(ag, renders, monkeypatch):
    monkeypatch.setenv("AGENT_WORKER_API_KEY", KEY)
    FakeLitellmModel.script = [reply("SUBMIT")]
    write_session(ag, llm_cache={"mode": "record", "match": "exact", "scope": "s"})
    assert ag.main(["run"]) == 0
    assert FakeLitellmModel.instances[0].model_kwargs["api_key"] == KEY  # the key did reach the model
    for path in [*ag.OUT.rglob("*"), *ag.SESSION.parent.rglob("*"), *(ag.OUT.parent / "cache").rglob("*")]:
        if path.is_file():
            assert KEY not in path.read_text(errors="replace"), path


# ------------------------------------------------------------------ tasks and topologies

def test_base_task_depth_and_repair(ag, renders):
    assert ag.base_task(session_doc()) == "<task.md>"
    assert renders == [("task.md", {"target_name": "f"})]
    renders.clear()
    repair = {"loop": 1, "max_loops": 3, "failure_summary": "boom", "original_text": "int f(){}"}
    assert ag.base_task(session_doc(repair=repair)) == "<repair.md>"
    assert renders[1] == ("repair.md", {"task": "<task.md>", "target_name": "f", **repair})


def test_base_task_lineage_ignores_repair(ag, renders):
    assert ag.base_task(session_doc(kind="lineage", repair={"loop": 1})) == "<task.md>"
    assert [n for n, _ in renders] == ["task.md"]


def test_prompt_prefix_follows_session_kind(ag, monkeypatch, tmp_path):
    (tmp_path / "p" / "lineage").mkdir(parents=True)
    monkeypatch.setattr(ag, "PROMPTS", tmp_path / "p")
    write_session(ag, kind="lineage")
    ag.main(["nonsense"])  # main() reads the kind before dispatching
    assert ag._prompt_prefix() == "lineage"
    ag._KIND[:] = ["depth"]
    assert ag._prompt_prefix() == ""


def test_cmd_run_single(ag, renders):
    FakeLitellmModel.script = [reply("SUBMIT")]
    write_session(ag)
    assert ag.main(["run"]) == 0
    assert (ag.OUT / "task.md").read_text() == "<task.md>"
    assert [r["label"] for r in records(ag)] == ["worker"]
    assert FakeLitellmModel.instances[0].calls[0][0]["content"] == "<task.md>"


def test_cmd_run_planner_worker_passes_plan(ag, renders, monkeypatch, tmp_path):
    plan = tmp_path / "plan.md"
    monkeypatch.setattr(ag, "Path", lambda p: plan if p == "/src/session/plan.md" else Path(p))
    FakeLitellmModel.script = [reply("SUBMIT")]
    write_session(ag, topology="planner_worker")
    real_run_role = ag.run_role

    def run_role(session, role, label, task):
        if role == "planner":
            plan.write_text("1. do it")
        return real_run_role(session, role, label, task)

    monkeypatch.setattr(ag, "run_role", run_role)
    assert ag.main(["run"]) == 0
    assert [r["label"] for r in records(ag)] == ["planner", "worker"]
    assert [m.model_name for m in FakeLitellmModel.instances] == ["openai/p", "openai/w"]
    assert (ag.OUT / "plan.md").read_text() == "1. do it"
    names = [n for n, _ in renders]
    assert names == ["task.md", "planner.md", "worker_with_plan.md"]
    assert renders[2][1] == {"task": "<task.md>", "plan": "1. do it", "target_name": "f"}  # + prompt vars
    assert renders[1][1]["task"] == "<task.md>" and renders[1][1]["target_name"] == "f"


def test_cmd_run_planner_without_plan(ag, renders, monkeypatch, tmp_path):
    monkeypatch.setattr(ag, "Path", lambda p: tmp_path / "absent.md" if p == "/src/session/plan.md" else Path(p))
    FakeLitellmModel.script = [reply("SUBMIT")]
    write_session(ag, topology="planner_worker")
    ag.main(["run"])
    assert renders[-1][1]["plan"] == "(the planner produced no plan)"


def test_cmd_run_orchestrator_and_unknown(ag, renders, capsys):
    FakeLitellmModel.script = [reply("SUBMIT")]
    write_session(ag, topology="orchestrator")
    assert ag.main(["run"]) == 0
    assert [r["label"] for r in records(ag)] == ["orchestrator"]
    assert FakeLitellmModel.instances[0].model_name == "openai/o"
    assert [n for n, _ in renders] == ["task.md", "orchestrator.md"]
    write_session(ag, topology="swarm")
    assert ag.main(["run"]) == 2 and "unknown topology swarm" in capsys.readouterr().err


def test_cmd_worker_numbers_workers_and_runs_check(ag, renders, monkeypatch, capsys):
    ran = []

    class Proc:
        stdout, stderr = "TESTS: PASS\n", ""

    def fake_run(argv, **kw):
        ran.append((argv, kw.get("cwd")))
        return Proc()

    monkeypatch.setattr(ag.subprocess, "run", fake_run)
    FakeLitellmModel.script = [reply("SUBMIT")]
    write_session(ag, topology="orchestrator")
    assert ag.main(["worker", "fix", "the", "loop"]) == 0
    FakeLitellmModel.script = [reply("SUBMIT")]
    write_session(ag, topology="orchestrator", check_command="agent-build", cwd="/work")
    assert ag.main(["worker", "again"]) == 0
    assert [r["label"] for r in records(ag)] == ["worker-1", "worker-2"]
    assert renders[1] == ("worker_delegated.md", {"task": "<task.md>", "instructions": "fix the loop"})
    assert ran == [(["agent-test"], "/src/edit"), (["agent-build"], "/work")]
    out = capsys.readouterr().out
    assert "WORKER 1 finished: exit_status=Submitted" in out and "Latest agent-test:\nTESTS: PASS" in out


def test_main_usage(ag, capsys):
    assert ag.main([]) == 2
    assert "usage" in capsys.readouterr().err


# ------------------------------------------------------------------ real prompts

DEPTH_VARS = {
    "language": "c",
    "language_name": "C",
    "target_name": "sum_all",
    "target_file": "main.c",
    "target_line": 10,
    "target_depth": 2,
    "function_file": "/src/edit/sum_all.c",
    "allow_new_helpers": True,
    "allow_new_includes": False,
    "allow_new_globals_types": True,
    "parent_kind": "module",
}


def test_real_depth_prompts_render(ag, monkeypatch):
    if not have_jinja2():
        pytest.skip("jinja2 not installed (it is only in the agent image)")
    monkeypatch.setattr(ag, "PROMPTS", REPO_PROMPTS)
    task = ag.render("task.md", **DEPTH_VARS)
    assert "`sum_all`" in task and "/src/edit/sum_all.c" in task and "agent-test" in task
    assert "Do NOT add `#include` directives" in task and "{{" not in task
    repair = ag.render("repair.md", task=task, loop=1, max_loops=3, failure_summary="FAIL x", original_text="int f(){}", **DEPTH_VARS)
    assert repair.startswith(task.strip()) and "FAIL x" in repair
    for name, extra in (
        ("planner.md", {"task": task, **DEPTH_VARS}),  # the values cmd_run / cmd_worker pass
        ("orchestrator.md", {"task": task, **DEPTH_VARS}),
        ("worker_with_plan.md", {"task": task, "plan": "PLAN", **DEPTH_VARS}),
        ("worker_delegated.md", {"task": task, "instructions": "INSTR"}),
    ):
        try:
            text = ag.render(name, **extra)
        except Exception as exc:  # StrictUndefined: a variable the prompt needs is not supplied
            pytest.fail(f"{name}: {exc}")
        assert "{{" not in text and text.endswith("\n")
        if name == "planner.md":
            assert "numbered list" in text and "no code" in text and "agent-test" in text
        if name == "worker_with_plan.md":
            assert "Edit only `/src/edit/sum_all.c`" in text and "Run `agent-test`" in text


LINEAGE_VARS = {
    "message": "Write src/x.c.",
    "source_path": "src/x.c",
    "source_exists": True,
    "read_files": ["tests/spec.md"],
    "check_command": "agent-build",
    "time_limit_minutes": 118,
}


def test_real_lineage_plan_prompts_render(ag, monkeypatch):
    if not have_jinja2():
        pytest.skip("jinja2 not installed (it is only in the agent image)")
    monkeypatch.setattr(ag, "PROMPTS", REPO_PROMPTS)
    monkeypatch.setattr(ag, "_KIND", ["lineage"])
    task = ag.render("task.md", **LINEAGE_VARS)
    planner = ag.render("planner.md", task=task, **LINEAGE_VARS)
    assert "numbered list" in planner and "no code" in planner and "`agent-build`" in planner
    worker = ag.render("worker_with_plan.md", task=task, plan="1. step", **LINEAGE_VARS)
    assert "Edit only `src/x.c`" in worker and "Run `agent-build`" in worker and "1. step" in worker
    for text in (planner, worker):
        assert "{{" not in text and "{%" not in text


# ------------------------------------------------------------------ context window

def _conversation(steps: int, output_chars: int = 3000) -> list[dict]:
    messages = [{"role": "system", "content": "system prompt"}, {"role": "user", "content": "the task"}]
    for i in range(steps):
        messages.append({"role": "assistant", "content": f"step {i}: run something"})
        messages.append({"role": "user", "content": f"<returncode>{i % 3}</returncode>\n<output>\n" + "x" * output_chars + "\n</output>"})
    return messages


def test_fit_masks_old_outputs_and_keeps_the_rest(ag):
    messages = _conversation(15)
    original = json.loads(json.dumps(messages))
    sent, trimmed = ag.fit(messages, budget_tokens=10**9, keep_recent=10)
    assert trimmed and messages == original                      # the agent's own history is untouched
    assert len(sent) == len(messages)                            # masking drops nothing
    assert sent[:2] == messages[:2]                              # system prompt and task kept
    assert [m for m in sent if m["role"] == "assistant"] == [m for m in messages if m["role"] == "assistant"]
    outputs = [m["content"] for m in sent if m["role"] == "user"][1:]
    assert all("output omitted" in o for o in outputs[:5])       # the 5 oldest steps are masked
    assert all("output omitted" not in o for o in outputs[5:])   # the last 10 are whole
    assert outputs[0].startswith("<returncode>0</returncode>") and "3" in outputs[0]  # return code kept


def test_fit_drops_oldest_steps_over_budget_but_never_the_task_or_last_step(ag):
    messages = _conversation(30, output_chars=20000)
    sent, trimmed = ag.fit(messages, budget_tokens=20000, keep_recent=10)
    assert trimmed and ag.estimate_tokens(sent) <= 20000
    assert sent[:2] == messages[:2]
    assert sent[2]["role"] == "user" and "earlier steps were removed" in sent[2]["content"]
    assert sent[-2:] == messages[-2:]                            # the latest step survives whole
    sent, trimmed = ag.fit(messages, budget_tokens=1, keep_recent=10)
    assert sent[:2] == messages[:2] and sent[-2:] == messages[-2:]
    assert sum(m["role"] == "assistant" for m in sent) == 1


def _tool_call_conversation(steps: int, command_chars: int = 9000) -> list[dict]:
    """Native tool calls: the commands (here whole-file heredocs) are in tool_calls, not content."""
    messages = [{"role": "system", "content": "system prompt"}, {"role": "user", "content": "the task"}]
    for i in range(steps):
        call = {"id": f"c{i}", "type": "function",
                "function": {"name": "bash", "arguments": json.dumps({"command": "cat > f.c <<'EOF'\n" + "y" * command_chars})}}
        messages.append({"role": "assistant", "content": "", "reasoning_content": "z" * 300, "tool_calls": [call]})
        messages.append({"role": "tool", "tool_call_id": f"c{i}", "content": '{"returncode": 0, "output": ""}'})
    return messages


def test_estimate_counts_tool_calls_and_reasoning(ag):
    message = _tool_call_conversation(1)[2]
    assert ag.estimate_tokens([message]) >= (9000 + 300) // 3


def test_fit_trims_a_tool_call_conversation_and_keeps_calls_paired(ag):
    messages = _tool_call_conversation(40)                       # ~120K tokens, nearly all in tool_calls
    sent, trimmed = ag.fit(messages, budget_tokens=20000, keep_recent=10)
    assert trimmed and ag.estimate_tokens(sent) <= 20000
    assert sent[:2] == messages[:2] and sent[-2:] == messages[-2:]
    assert "earlier steps were removed" in sent[2]["content"]
    open_ids: set = set()
    for m in sent[3:]:                                           # every tool result follows its call
        if m["role"] == "assistant":
            open_ids = {c["id"] for c in m["tool_calls"]}
        else:
            assert m["tool_call_id"] in open_ids


def test_fit_with_no_budget_changes_nothing(ag):
    messages = _conversation(20)
    sent, trimmed = ag.fit(messages, budget_tokens=0)
    assert sent is messages and not trimmed
    short = _conversation(3)
    sent, trimmed = ag.fit(short, budget_tokens=10**9)
    assert sent == short and not trimmed                         # nothing old enough to mask


class _Recorder:
    def __init__(self):
        self.requests = []

    def query(self, messages, **kwargs):
        self.requests.append(messages)
        return {"role": "assistant", "content": "ok"}


def test_context_window_cuts_in_steps_and_otherwise_only_appends(ag):
    inner = _Recorder()
    window = ag.ContextWindow(inner, budget_tokens=20000, keep_recent=10)
    full = _conversation(80, output_chars=3000)                  # ~80K tokens in all
    for n in range(4, len(full) + 1, 2):                          # one call per step, as the agent makes them
        window.query(full[:n])
    sizes = [ag.estimate_tokens(r) for r in inner.requests]
    assert max(sizes) <= 20000
    cut_calls = [i for i, (a, b) in enumerate(zip(inner.requests, inner.requests[1:]), 1) if b[:len(a)] != a]
    assert len(cut_calls) == window.cuts and 1 <= window.cuts <= 8   # a few cuts, not one per call
    for i in cut_calls:                                           # each cut goes down to about 60% of the budget
        assert sizes[i] <= 12000
    for request in inner.requests:
        assert request[:2] == full[:2]                            # system prompt and task always sent
    assert window.trimmed_calls >= len(inner.requests) - cut_calls[0] - 1


def test_context_window_under_budget_sends_everything_unchanged(ag):
    inner = _Recorder()
    window = ag.ContextWindow(inner, budget_tokens=10**9)
    messages = _conversation(30)
    window.query(messages)
    assert inner.requests[-1] == messages and window.cuts == 0 and window.trimmed_calls == 0
    window.query(_conversation(2))                                # a new, shorter conversation starts uncut
    assert inner.requests[-1] == _conversation(2)


class _Counting(_Recorder):
    """Reports a real prompt size of `ratio` times the estimate, like a server would."""

    def __init__(self, ag, ratio):
        super().__init__()
        self.ag, self.ratio = ag, ratio

    def query(self, messages, **kwargs):
        self.requests.append(messages)
        real = int(self.ag.estimate_tokens(messages) * self.ratio)
        return {"role": "assistant", "content": "ok", "extra": {"response": {"usage": {"prompt_tokens": real}}}}


def test_context_window_scales_its_estimate_by_the_real_token_count(ag):
    inner = _Counting(ag, ratio=1.3)                              # token-dense content: 30% more than estimated
    window = ag.ContextWindow(inner, budget_tokens=20000, keep_recent=10)
    full = _conversation(80, output_chars=3000)
    for n in range(4, len(full) + 1, 2):
        window.query(full[:n])
    assert window.scale == pytest.approx(1.3, abs=0.01) and window.max_scale == pytest.approx(1.3, abs=0.01)
    real = [ag.estimate_tokens(r) * 1.3 for r in inner.requests[1:]]  # the first call is before any count
    assert max(real) <= 20000                                     # the real size stays inside the budget
    unscaled = ag.ContextWindow(_Recorder(), budget_tokens=20000, keep_recent=10)
    for n in range(4, len(full) + 1, 2):
        unscaled.query(full[:n])
    assert max(ag.estimate_tokens(r) * 1.3 for r in unscaled.__dict__["_inner"].requests) > 20000
    loose = ag.ContextWindow(_Counting(ag, ratio=0.5), budget_tokens=20000)
    loose.query(full[:10])
    assert loose.scale == 1.0                                     # never trusts the estimate less than as is


def test_context_tokens_trims_requests_and_is_recorded(ag):
    FakeLitellmModel.script = [reply("a" * 300), reply("b" * 300), reply("SUBMIT done")]
    rec = ag.run_role(session_doc(context_tokens=50), "worker", "worker", "task")
    assert rec["exit_status"] == "Submitted"
    assert rec["context_tokens"] == 50 and rec["trimmed_calls"] >= 1 and rec["context_cuts"] >= 1
    assert rec["context_scale"] >= 1.0
    last_request = FakeLitellmModel.instances[-1].calls[-1]
    assert last_request[0]["content"] == "task"                  # the task is always sent
    assert any("earlier steps were removed" in m["content"] for m in last_request)
    FakeLitellmModel.script = [reply("SUBMIT done")]
    rec = ag.run_role(session_doc(), "worker", "worker", "task")
    assert rec["context_tokens"] == 0 and rec["trimmed_calls"] == 0


OPEN = "THOUGHT: look.\n\n```mswea_bash_command\n"


@pytest.mark.parametrize("close", ["</function>", "</parameter>\n</invoke>", "  </tool_call>  "])
def test_lenient_actions_accepts_a_block_closed_by_a_tool_tag(ag, close):
    content = OPEN + "cd /work && ls\nagent-build\n" + close + "\n\n</function>\n"
    assert ag.lenient_actions(content) == [{"command": "cd /work && ls\nagent-build"}]


@pytest.mark.parametrize("content", [
    OPEN + "cat > src/c_cp/c_cp.c <<'EOF'\nint main(void) {\n    if",   # cut off: no closing line
    OPEN + "ls\n</function>\n" + OPEN + "pwd\n</function>",           # two openers
    "<tool_call>\nls\n</function>",                                   # no opener
    OPEN + "</function>",                                             # empty command
    OPEN + "ls\n```\nmore\n</function>",                              # a fence inside
])
def test_lenient_actions_rejects_everything_else(ag, content):
    assert ag.lenient_actions(content) is None


class _Strict:
    """A text model whose own parser accepts only ```-closed blocks."""

    def __init__(self, format_error):
        self.format_error = format_error

    def _parse_actions(self, response):
        content = response.choices[0].message.content
        if content.rstrip().endswith("\n```"):
            return [{"command": "strict"}]
        raise self.format_error({"role": "user", "content": "Format error"})


def _response(content):
    from types import SimpleNamespace as NS
    return NS(choices=[NS(message=NS(content=content), finish_reason="stop")])


def test_lenient_parsing_falls_back_and_counts(ag):
    model = ag.lenient_parsing(_Strict(ag.FormatError))
    assert model._parse_actions(_response(OPEN + "ls\n```")) == [{"command": "strict"}]
    assert model.lenient_parses == 0
    assert model._parse_actions(_response(OPEN + "ls\n</function>")) == [{"command": "ls"}]
    assert model.lenient_parses == 1
    with pytest.raises(ag.FormatError):
        model._parse_actions(_response(OPEN + "cat <<EOF\nhalf"))
    assert model.lenient_parses == 1


def test_lenient_parsing_only_with_the_setting_on_a_text_model(ag, monkeypatch):
    wrapped = []
    monkeypatch.setattr(ag, "lenient_parsing", wrapped.append)
    monkeypatch.setattr(FakeLitellmModel, "_parse_actions", lambda self, r: [], raising=False)
    ag.make_model(session_doc(model_class="litellm_textbased", lenient_actions=True), "worker")
    ag.make_model(session_doc(model_class="litellm_textbased"), "worker")
    ag.make_model(session_doc(model_class="litellm", lenient_actions=True), "worker")
    assert len(wrapped) == 1


def test_lenient_parses_is_recorded(ag):
    FakeLitellmModel.script = [reply("SUBMIT done")]
    rec = ag.run_role(session_doc(), "worker", "worker", "task")
    assert rec["lenient_parses"] == 0
