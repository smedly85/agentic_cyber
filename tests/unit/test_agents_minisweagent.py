"""Host-side generator (src/agents/minisweagent.py) and plugin Protocols, with docker.run faked."""

from __future__ import annotations

import json
import os
import stat
from pathlib import Path

import pytest

from src import interfaces
from src.agents import minisweagent as msa
from src.config import load_config
from src.sandbox import docker

KEY = "sk-host-SECRET-456"
GATEWAY = {"network": "agentic-llm-abcd1234", "url": "http://llm:11434"}


def make_config(cli=None, environ=None):
    env = {"AGENT_WORKER_MODEL": "openai/w", "AGENT_API_BASE": "https://api.example.com/v1", "AGENT_API_KEY": KEY}
    env.update(environ or {})
    return load_config(None, None, cli or {}, environ=env)


@pytest.fixture
def fake_docker(monkeypatch):
    """Capture the ContainerSpec; optionally simulate what the container writes."""
    state = {"specs": [], "effect": None, "returncode": 0, "timed_out": False}

    def run(spec, timeout=None, include_repo=True):
        state["specs"].append(spec)
        state["timeout"] = timeout
        if state["effect"]:
            mounts = {m.target: Path(m.source) for m in spec.mounts}
            state["effect"](mounts)
        return docker.RunResult(argv=["docker", "run"], returncode=state["returncode"], stdout="out", stderr="err" * 2000, elapsed_s=1.0, timed_out=state["timed_out"])

    monkeypatch.setattr(docker, "run", run)
    return state


def request(tmp_path, **over):
    (tmp_path / "project").mkdir(exist_ok=True)
    (tmp_path / "suite").mkdir(exist_ok=True)
    req = {
        "image": "agent-c:latest",
        "project": str(tmp_path / "project"),
        "suite": str(tmp_path / "suite"),
        "context": {"language": "c"},
        "target": {"name": "sum_all", "language": "c", "key": "main.c::sum_all"},
        "start_text": "long sum_all(void) { return 0; }\n",
        "prompt_vars": {"target_name": "sum_all"},
        "repair": None,
        "session_dir": str(tmp_path / "sess"),
        "llm_gateway": GATEWAY,
    }
    req.update(over)
    return req


def run(tmp_path, cfg=None, **over):
    gen = msa.MiniSweAgentGenerator(cfg or make_config())
    result = gen.run_session(request(tmp_path, **over))
    doc = json.loads((tmp_path / "sess" / "session" / "session.json").read_text())
    return result, doc


# ------------------------------------------------------------------ session document

def test_session_doc_contents(tmp_path, fake_docker):
    cfg = make_config({"agent.step_limit": 40, "retry.token_budget.enabled": True, "retry.token_budget.limit": 5000, "retry.session_timeout_s": 120.5})
    cfg["agent"]["sampling"]["worker"].update(temperature=0.3, seed=11)
    result, doc = run(tmp_path, cfg, repair={"loop": 1}, llm_cache={"mode": "record", "match": "exact", "scope": "abc"})
    assert doc["topology"] == "single" and doc["model_class"] == "litellm"
    assert doc["models"] == {"worker": {"model": "openai/w", "api_base": "http://llm:11434"}}  # isolated: via the gateway
    assert doc["sampling"]["worker"]["temperature"] == 0.3 and doc["sampling"]["worker"]["seed"] == 11
    assert doc["step_limit"] == 40
    assert doc["token_budget"] == {"enabled": True, "limit": 5000}
    assert doc["wall_time_s"] == 120 and doc["command_timeout_s"] == 900
    assert fake_docker["timeout"] == 120.5 + 300
    assert doc["function_file"] == "/src/edit/sum_all.c"
    assert doc["prompt_vars"] == {"target_name": "sum_all", "function_file": "/src/edit/sum_all.c"}
    assert doc["repair"] == {"loop": 1} and doc["llm_cache"]["scope"] == "abc"
    assert doc["feedback"] == cfg["tests"]["feedback"]
    assert "mock_outputs" not in doc
    sess = tmp_path / "sess"
    assert (sess / "edit" / "sum_all.c").read_text() == request(tmp_path)["start_text"]
    assert json.loads((sess / "session" / "target.json").read_text())["key"] == "main.c::sum_all"
    assert json.loads((sess / "session" / "context.json").read_text()) == {"language": "c"}


def test_api_keys_go_to_env_never_to_files(tmp_path, fake_docker):
    cfg = make_config({"agent.topology": "planner_worker"}, {"AGENT_PLANNER_MODEL": "openai/p", "AGENT_PLANNER_API_KEY": "planner-key"})
    run(tmp_path, cfg)
    env = fake_docker["specs"][0].env
    assert env["AGENT_WORKER_API_KEY"] == KEY  # AGENT_API_KEY fallback
    assert env["AGENT_PLANNER_API_KEY"] == "planner-key"  # per-role override
    assert "AGENT_ORCHESTRATOR_API_KEY" not in env  # role not in this topology
    for path in (tmp_path / "sess").rglob("*"):
        if path.is_file():
            text = path.read_text(errors="replace")
            assert KEY not in text and "planner-key" not in text, path
    assert KEY not in " ".join(docker.redact_env(docker.build_argv(fake_docker["specs"][0])))


def test_keys_written_by_the_container_are_scrubbed(tmp_path, fake_docker):
    """mini-swe-agent copies model_kwargs (including api_key) into trajectory-*.json."""
    def effect(mounts):
        out = mounts["/src/out"]
        (out / "trajectory-worker.json").write_text(json.dumps({"config": {"model": {"model_kwargs": {"api_key": KEY}}}}))
        (out / "agents.jsonl").write_text(json.dumps({"label": "worker", "exit_status": "Submitted"}) + "\n")

    fake_docker["effect"] = effect
    result, _ = run(tmp_path)
    for path in (tmp_path / "sess").rglob("*"):
        if path.is_file():
            assert KEY not in path.read_text(errors="replace"), path
    traj = json.loads((tmp_path / "sess" / "out" / "trajectory-worker.json").read_text())
    assert traj["config"]["model"]["model_kwargs"]["api_key"] == "***"
    assert KEY not in result["stderr_tail"]


def test_scrub_secrets_and_text(tmp_path):
    (tmp_path / "d").mkdir()
    (tmp_path / "d" / "a.json").write_text(f'{{"k": "{KEY}"}}')
    (tmp_path / "b.bin").write_bytes(b"\x00" + KEY.encode() + b"\xff")
    (tmp_path / "c.txt").write_text("nothing here")
    assert docker.scrub_secrets(tmp_path, [KEY, "", "ab"]) == 2
    assert (tmp_path / "d" / "a.json").read_text() == '{"k": "***"}'
    assert (tmp_path / "b.bin").read_bytes() == b"\x00***\xff"
    assert docker.scrub_secrets(tmp_path, []) == 0
    assert docker.scrub_text(f"x{KEY}y", [KEY]) == "x***y"


def test_no_key_no_env_entry(tmp_path, fake_docker):
    cfg = make_config(environ={"AGENT_API_KEY": ""})
    run(tmp_path, cfg)
    assert not any(k.endswith("_API_KEY") for k in fake_docker["specs"][0].env)


@pytest.mark.parametrize(
    "topology, roles",
    [("single", ["worker"]), ("planner_worker", ["planner", "worker"]), ("orchestrator", ["orchestrator", "worker"])],
)
def test_models_per_topology_with_endpoint_fallback(tmp_path, fake_docker, topology, roles):
    environ = {"AGENT_PLANNER_MODEL": "openai/p", "AGENT_ORCHESTRATOR_MODEL": "openai/o", "AGENT_ORCHESTRATOR_API_BASE": "https://orch.example.com"}
    _, doc = run(tmp_path, make_config({"agent.topology": topology}, environ))
    assert sorted(doc["models"]) == sorted(roles) and doc["topology"] == topology
    assert all(m["api_base"] == "http://llm:11434" for m in doc["models"].values())  # every role via the gateway
    if "orchestrator" in roles:
        assert doc["models"]["orchestrator"]["model"] == "openai/o"
    if "planner" in roles:
        assert doc["models"]["planner"]["model"] == "openai/p"


def test_bridge_keeps_per_role_endpoints(tmp_path, fake_docker, capsys):
    environ = {"AGENT_ORCHESTRATOR_MODEL": "openai/o", "AGENT_ORCHESTRATOR_API_BASE": "https://orch.example.com"}
    _, doc = run(tmp_path, make_config({"agent.topology": "orchestrator", "docker.agent_network": "bridge"}, environ))
    assert doc["models"]["worker"]["api_base"] == "https://api.example.com/v1"
    assert doc["models"]["orchestrator"] == {"model": "openai/o", "api_base": "https://orch.example.com"}


def test_replay_without_model_uses_placeholder_and_no_network(tmp_path, fake_docker):
    cfg = make_config({"cache.llm": "replay"}, {"AGENT_WORKER_MODEL": ""})
    _, doc = run(tmp_path, cfg, llm_cache={"mode": "replay", "match": "sequence", "scope": "s"}, cache_dir=str(tmp_path / "cache"),
                 llm_gateway=None)  # offline: no gateway needed
    assert doc["models"]["worker"]["model"] == msa.REPLAY_MODEL
    spec = fake_docker["specs"][0]
    assert spec.network == "none"
    cache_mount = [m for m in spec.mounts if m.target == "/src/cache"]
    assert len(cache_mount) == 1 and not cache_mount[0].read_only
    assert Path(cache_mount[0].source) == tmp_path / "cache" / "llm" and Path(cache_mount[0].source).is_dir()


def test_mock_outputs_force_mock_model_offline(tmp_path, fake_docker):
    _, doc = run(tmp_path, mock_outputs={"worker": [{"content": "x"}]}, model_class="litellm_textbased", llm_gateway=None)
    assert doc["model_class"] == "mock" and doc["mock_outputs"] == {"worker": [{"content": "x"}]}
    assert fake_docker["specs"][0].network == "none" and not fake_docker["specs"][0].extra_args


def test_request_model_class_overrides_config(tmp_path, fake_docker):
    _, doc = run(tmp_path, model_class="litellm_textbased")
    assert doc["model_class"] == "litellm_textbased"


# ------------------------------------------------------------------ container spec

def test_wrapper_scripts_invoke_the_right_modules(tmp_path, fake_docker):
    run(tmp_path)
    bin_dir = tmp_path / "sess" / "session" / "bin"
    test = (bin_dir / "agent-test").read_text()
    worker = (bin_dir / "agent-worker").read_text()
    assert test.startswith("#!/bin/sh\n") and 'exec python3 -m src.incontainer.run_tests "$@"' in test
    assert 'exec /opt/agent/bin/python -m src.incontainer.agent_session worker "$@"' in worker
    for f in (bin_dir / "agent-test", bin_dir / "agent-worker"):
        assert os.stat(f).st_mode & stat.S_IXUSR
    spec = fake_docker["specs"][0]
    assert list(spec.command) == ["/opt/agent/bin/python", "-m", "src.incontainer.agent_session", "run"]
    assert spec.env["PATH"].startswith("/src/session/bin:")  # agent-test / agent-worker resolvable
    assert spec.workdir == "/src/edit" and spec.image == "agent-c:latest"


def test_mounts_read_only_where_it_matters(tmp_path, fake_docker):
    run(tmp_path)
    mounts = {m.target: m for m in fake_docker["specs"][0].mounts}
    assert set(mounts) == {"/work/project", "/src/suite", "/src/session", "/src/edit", "/src/out"}  # no cache, no hidden suite
    assert mounts["/work/project"].read_only and mounts["/src/suite"].read_only
    assert not any(mounts[t].read_only for t in ("/src/session", "/src/edit", "/src/out"))
    assert Path(mounts["/src/suite"].source) == tmp_path / "suite"


def test_llm_cache_mounts_helper(tmp_path):
    assert msa.llm_cache_mounts(None, tmp_path) == []
    assert msa.llm_cache_mounts({"mode": "record"}, None) == []
    (mount,) = msa.llm_cache_mounts({"mode": "record"}, tmp_path)
    assert mount.target == "/src/cache" and (tmp_path / "llm").is_dir()


def test_isolated_rewrites_every_role_to_the_gateway(tmp_path, fake_docker):
    cfg = make_config({"agent.topology": "planner_worker"},
                      {"AGENT_API_BASE": "http://localhost:11434", "AGENT_PLANNER_MODEL": "ollama_chat/p"})
    _, doc = run(tmp_path, cfg)
    spec = fake_docker["specs"][0]
    assert {r: m["api_base"] for r, m in doc["models"].items()} == {"planner": "http://llm:11434", "worker": "http://llm:11434"}
    assert spec.network == "agentic-llm-abcd1234"
    assert list(spec.extra_args) == []  # no --add-host on agent containers; only the gateway gets one
    argv = docker.build_argv(spec)
    assert argv[argv.index("--network") + 1] == "agentic-llm-abcd1234" and "--add-host" not in argv


def test_auto_means_isolated(tmp_path, fake_docker):
    _, doc = run(tmp_path, make_config({"docker.agent_network": "auto"}, {"AGENT_API_BASE": "http://127.0.0.1:11434"}))
    assert fake_docker["specs"][0].network == GATEWAY["network"] and doc["models"]["worker"]["api_base"] == GATEWAY["url"]


@pytest.mark.parametrize("mode, base", [("isolated", "http://localhost:11434"), ("auto", "http://127.0.0.1:11434"),
                                        ("bridge", "http://localhost:11434"), ("bridge", "https://api.example.com/v1")])
def test_argv_never_uses_host_networking(tmp_path, fake_docker, mode, base):
    run(tmp_path, make_config({"docker.agent_network": mode}, {"AGENT_API_BASE": base}))
    argv = docker.build_argv(fake_docker["specs"][0])
    assert argv[argv.index("--network") + 1] != "host"
    assert "--network=host" not in argv and "--net=host" not in argv


def test_isolated_without_gateway_fails(tmp_path, fake_docker):
    with pytest.raises(ValueError, match="no LLM gateway"):
        run(tmp_path, llm_gateway=None)


def test_network_bridge_rewrites_local_endpoint_and_warns(tmp_path, fake_docker, capsys):
    cfg = make_config({"docker.agent_network": "bridge"}, {"AGENT_API_BASE": "http://localhost:11434/v1"})
    _, doc = run(tmp_path, cfg)
    spec = fake_docker["specs"][0]
    assert doc["models"]["worker"]["api_base"] == "http://host.docker.internal:11434/v1"
    assert spec.network == "bridge" and spec.extra_args == ["--add-host", "host.docker.internal:host-gateway"]
    assert "internet access" in capsys.readouterr().err


def test_network_helpers():
    assert msa.is_host_local("http://[::1]:8000") and msa.is_host_local("http://0.0.0.0")
    assert not msa.is_host_local(None) and not msa.is_host_local("https://localhost.example.com")
    assert msa.agent_network("isolated", ["https://x", None], GATEWAY) == (
        GATEWAY["network"], {"https://x": GATEWAY["url"], None: GATEWAY["url"]}, [])
    assert msa.agent_network("bridge", [None, "https://x"]) == ("bridge", {}, [])
    assert msa.agent_network("bridge", ["http://localhost"]) == (
        "bridge", {"http://localhost": "http://host.docker.internal"}, ["--add-host", "host.docker.internal:host-gateway"])
    with pytest.raises(ValueError, match="unsupported"):
        msa.agent_network("host", ["http://localhost:11434"], GATEWAY)
    with pytest.raises(ValueError):
        msa.agent_network("isolated", ["http://localhost:11434"], None)


# ------------------------------------------------------------------ harvesting

def test_harvest_final_text_and_agent_records(tmp_path, fake_docker):
    def effect(m):
        (m["/src/edit"] / "sum_all.c").write_text("long sum_all(void) { return 1 - 1; }\n")
        (m["/src/out"] / "agents.jsonl").write_text('{"label": "worker", "exit_status": "Submitted"}\n\n{"label": "worker-2"}\n')

    fake_docker["effect"] = effect
    result, _ = run(tmp_path)
    assert result["final_text"] == "long sum_all(void) { return 1 - 1; }\n"
    assert result["function_file"] == "sum_all.c"
    assert [a["label"] for a in result["agents"]] == ["worker", "worker-2"]
    assert result["infrastructure_error"] is False and result["timed_out"] is False
    assert result["container"]["returncode"] == 0
    assert len(result["stderr_tail"]) == 3000
    log = (tmp_path / "sess" / "out" / "container.log").read_text()
    assert log.startswith("out\n--- stderr ---\nerr")


def test_infrastructure_error_only_without_agent_records(tmp_path, fake_docker):
    fake_docker["returncode"] = 125
    result, _ = run(tmp_path)
    assert result["infrastructure_error"] is True and result["agents"] == []

    fake_docker["effect"] = lambda m: (m["/src/out"] / "agents.jsonl").write_text('{"label": "worker"}\n')
    result, _ = run(tmp_path)
    assert result["infrastructure_error"] is False  # the agent ran; a non-zero exit is the controller's call


def test_deleted_function_file_and_timeout(tmp_path, fake_docker):
    fake_docker["effect"] = lambda m: (m["/src/edit"] / "sum_all.c").unlink()
    fake_docker["timed_out"] = True
    result, _ = run(tmp_path)
    assert result["final_text"] == "" and result["timed_out"] is True


def test_session_dir_is_recreated(tmp_path, fake_docker):
    run(tmp_path)
    stale = tmp_path / "sess" / "out" / "agents.jsonl"
    stale.write_text('{"label": "old"}\n')
    result, _ = run(tmp_path)
    assert result["agents"] == [] and not stale.exists()


def test_rust_target_file_name(tmp_path, fake_docker):
    _, doc = run(tmp_path, target={"name": "<S as T>::f", "language": "rust"})
    assert doc["function_file"] == "/src/edit/S_as_T_f.rs"
    assert (tmp_path / "sess" / "edit" / "S_as_T_f.rs").is_file()


# ------------------------------------------------------------------ Protocols

def test_generator_satisfies_protocol():
    gen = msa.MiniSweAgentGenerator({})
    assert isinstance(gen, interfaces.Generator) and gen.name == "minisweagent"


def test_runtime_protocols_are_structural(tmp_path):
    class Sel:
        def select(self, graph, config):
            return []

    class Runner:
        def run(self, suite, project, report):
            return {}

    class Fmt:
        def format(self, result):
            return ""

    class Backend:
        name = "b"

        def build(self, project, config, keep_dir=None):
            return None

    assert isinstance(Sel(), interfaces.Selector) and not isinstance(Sel(), interfaces.TestRunner)
    assert isinstance(Runner(), interfaces.TestRunner)
    assert isinstance(Fmt(), interfaces.FeedbackFormatter)
    assert isinstance(Backend(), interfaces.CallGraphBackend) and not isinstance(object(), interfaces.CallGraphBackend)
