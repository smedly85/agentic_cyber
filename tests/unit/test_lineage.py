"""Unit tests for `python -m src lineage` config, script wiring and the generator shim."""

from __future__ import annotations

import json
import os
import stat
from pathlib import Path

import pytest

from src.config import ConfigError, check_ready_for_lineage, lineage_roles, load_config
from src.lineage import runner, shim


def cfg(environ=None, **cli):
    base = {"lineage.utility": "c-sort"}
    base.update(cli)
    return load_config(None, None, base, environ=environ or {"AGENT_WORKER_MODEL": "ollama_chat/w"})


def flag(args, name):
    return args[args.index(name) + 1]


# ------------------------------------------------------------------ config

def test_lineage_defaults_and_roles():
    c = cfg()
    assert c["lineage"]["generator"] == "minisweagent"
    assert c["lineage"]["sampling"]["temperature"] == 0.0
    assert lineage_roles(c) == ("worker",)
    assert lineage_roles(cfg(**{"agent.topology": "orchestrator"})) == ("orchestrator", "worker")
    assert lineage_roles(cfg(**{"agent.topology": "planner_worker"})) == ("planner", "worker")
    assert "architect" not in c["models"] and "editor" not in c["models"]


def test_unknown_generator_is_rejected():
    with pytest.raises(ConfigError, match="must be one of"):
        cfg(**{"lineage.generator": "nonexistent"})


def test_ready_reports_missing_planner():
    c = cfg(**{"agent.topology": "planner_worker"})
    assert check_ready_for_lineage(c) == ["AGENT_PLANNER_MODEL is not set in .env"]


@pytest.mark.parametrize("override", [
    {"lineage.generator": "opencode"},
    {"lineage.lineages": 0},
    {"lineage.sampling.sampling_seed": 1, "lineage.sampling.lineage_seed_base": 1},
    {"docker.agent_network": "host"},
])
def test_lineage_validation(override):
    with pytest.raises(ConfigError):
        cfg(**override)


def test_ready_requires_utility():
    c = load_config(None, None, {}, environ={"AGENT_WORKER_MODEL": "m"})
    assert "lineage.utility is not set" in check_ready_for_lineage(c)


# ------------------------------------------------------------------ script wiring

def test_script_args_minisweagent(tmp_path):
    c = cfg(**{"lineage.sampling.top_p": 0.9, "lineage.sampling.lineage_seed_base": 7, "lineage.lineages": 3,
               "retry.max_loops": 2, "agent.topology": "planner_worker"},
            environ={"AGENT_WORKER_MODEL": "ollama_chat/w", "AGENT_PLANNER_MODEL": "ollama_chat/p"})
    args, env = runner.script_args(c, tmp_path, "agent-c:latest", "sha256:abc")
    assert env == {}
    assert flag(args, "--model") == "ollama_chat/w"
    assert "--editor-model" not in args and "--architect-think" not in args
    assert flag(args, "--top-p") == "0.9"
    assert flag(args, "--lineage-seed-base") == "7"
    assert flag(args, "--lineages") == "3"
    assert flag(args, "--max-loops") == "2"
    assert flag(args, "--output-dir") == str(tmp_path)
    assert "--sampling-seed" not in args and not any(a.startswith("--security") for a in args)
    assert "--remote-base-url" not in args  # the shim talks to the endpoint itself
    prov = json.loads(flag(args, "--model-provenance-json"))["pipeline"]
    assert prov["roles"] == {"planner": "ollama_chat/p", "worker": "ollama_chat/w"}
    assert prov["image"] == {"tag": "agent-c:latest", "id": "sha256:abc"}


def test_script_args_pass_reasoning_effort_only_when_set(tmp_path):
    env = {"AGENT_WORKER_MODEL": "ollama_chat/w"}
    assert "--reasoning-effort" not in runner.script_args(cfg(environ=env), tmp_path)[0]
    args, _ = runner.script_args(cfg(**{"lineage.sampling.reasoning_effort": "none"}, environ=env), tmp_path)
    assert flag(args, "--reasoning-effort") == "none"


def test_script_args_never_pass_an_endpoint_or_key(tmp_path):
    c = cfg(environ={"AGENT_WORKER_MODEL": "ollama_chat/w", "AGENT_API_BASE": "http://h:11434", "AGENT_API_KEY": "sekret"})
    args, env = runner.script_args(c, tmp_path)
    assert env == {} and "--remote-base-url" not in args and "--remote-api-key-env" not in args
    assert "sekret" not in " ".join(args)
    prov = json.loads(flag(args, "--model-provenance-json"))["pipeline"]
    assert prov["agent_network"] == "isolated"


def test_shim_config_carries_the_gateway(tmp_path):
    c = cfg()
    assert runner.shim_config(c)["llm_gateway"] is None
    gw = {"network": "agentic-llm-x", "url": "http://llm:11434"}
    assert runner.shim_config(c, gw)["llm_gateway"] == gw and runner.shim_config(c)["agent_network"] == "isolated"


def test_default_output_dir_and_manifest():
    c = cfg(**{"lineage.sampling.temperature": 0.2})
    out = runner.default_output_dir(c)
    assert out.parts[-3:] == ("c-sort", "msa-single-ollama_chat-w", "temp-0p2")
    assert runner.source_language(runner.load_manifest("rust-sort")) == "rust"
    assert runner.image_language("python") == "c"
    with pytest.raises(ConfigError):
        runner.load_manifest("no-such-utility")


# ------------------------------------------------------------------ benchmark layout (every root, every target)

from src import REPO_ROOT  # noqa: E402
from src.harness import linux_utilities_catalog as catalog  # noqa: E402

SCHEMA_KEYS = {"build_command", "checkpoints", "executable_path", "extra_test_command", "judge",
               "program", "schema_version", "source_path", "test_dir", "utility"}
SUFFIX = {"c": ".c", "rust": ".rs", "py": ".py"}


def _manifests():
    for root, utilities in catalog.BENCHMARK_ROOTS.items():
        for utility in utilities:
            for path in sorted((REPO_ROOT / root / utility / "lineage" / "manifests").glob("*.json")):
                yield pytest.param(f"{path.stem}-{utility}", path, id=f"{path.stem}-{utility}")


def test_every_benchmark_root_has_manifests():
    found = {selector.split("-", 1)[1] for selector, _ in (p.values for p in _manifests())}
    assert found == set(catalog.ALL_UTILITIES)


@pytest.mark.parametrize("selector,path", list(_manifests()))
def test_manifest_follows_the_standard_layout(selector, path):
    """Every target, coreutils or 5G, is laid out and wired the same way."""
    language, _, utility = selector.partition("-")
    manifest = json.loads(path.read_text())
    assert SCHEMA_KEYS <= set(manifest) and manifest["schema_version"] == 1
    assert path == catalog.manifest_path(REPO_ROOT, selector)
    assert manifest["utility"] == selector and manifest["program"] == f"{language}_{utility}"
    assert manifest["source_path"] == f"src/{language}_{utility}/{language}_{utility}{SUFFIX[language]}"
    assert manifest["test_dir"] == f"tests/{selector}-test-suite"
    assert manifest["judge"] == f"tests/{selector}-test-suite/judge_candidate.sh"
    assert f"--utility {selector}" in manifest["build_command"]
    assert f"--utility {selector}" in manifest["extra_test_command"]

    checkpoints = manifest["checkpoints"]
    assert [c["id"] for c in checkpoints] == [f"{i:03d}" for i in range(len(checkpoints))]
    assert [c["source_mode"] for c in checkpoints] == ["new"] + ["existing"] * (len(checkpoints) - 1)
    previous: list[str] = []
    for checkpoint in checkpoints:
        flags = checkpoint["implemented_flags"]
        assert flags[: len(previous)] == previous, "implemented_flags must be cumulative"
        previous = flags
        prompt = REPO_ROOT / checkpoint["prompt"]
        assert prompt.is_file()
        assert prompt.parent == catalog.lineage_root(REPO_ROOT, selector) / "prompts" / language
        command = " ".join(["bash", manifest["judge"], manifest["executable_path"], *flags]) + "`"
        assert command in prompt.read_text(), f"{prompt.name} must give its exact judge command"

    judge = catalog.judge_path(REPO_ROOT, selector)
    assert f"--utility {selector} " in judge.read_text()


def test_runner_lists_exactly_the_registered_selectors():
    assert runner.available_utilities() == sorted(catalog.available_selectors(REPO_ROOT))
    assert set(runner.available_utilities()) <= set(catalog.SELECTORS)
    assert runner.manifest_path("c-cp") == REPO_ROOT / "coreutils" / "cp" / "lineage" / "manifests" / "c.json"


def test_5g_lives_next_to_coreutils_but_is_not_registered_yet():
    assert catalog.benchmark_root("cp") == "coreutils"
    assert catalog.benchmark_root("5gc") == "5g"
    assert catalog.manifest_path(REPO_ROOT, "rust-5gc") == REPO_ROOT / "5g/5gc/lineage/manifests/rust.json"
    assert not any(s.endswith("-5gc") for s in catalog.SELECTORS)
    with pytest.raises(ConfigError):
        runner.load_manifest("c-5gc")
    with pytest.raises(ValueError):
        catalog.utility_root(REPO_ROOT, "c-nosuch")


def test_5g_prompts_name_no_later_checkpoint():
    """The 5G counterpart of test_prompt_coverage's "names no later option" rule, until
    5gc has visible cases: a prompt names no configuration key a later checkpoint adds."""
    later_keys = {"001": ["subscriber_file", "state_dir", "integrity", "ciphering"],
                  "003": ["n4_addr", "peer_node_id", "ipv4_pool", "five_qi", "n3_addr", "role=upf"],
                  "004": ["n6_fd", "mtu"]}
    for language in ("c", "rust", "py"):
        manifest = json.loads(catalog.manifest_path(REPO_ROOT, f"{language}-5gc").read_text())
        for checkpoint in manifest["checkpoints"]:
            text = (REPO_ROOT / checkpoint["prompt"]).read_text()
            for introduced_at, keys in later_keys.items():
                for key in keys:
                    named = f"`{key}`" in text
                    assert named == (checkpoint["id"] >= introduced_at), (checkpoint["prompt"], key)


def test_5g_files_carry_nothing_from_the_superseded_proposal():
    stale = ("aider", "asnfuzz", "experiments/", "prompts/5g-core", "--project", "design_version")
    for path in (REPO_ROOT / "5g").rglob("*"):
        if path.is_file() and path.suffix in {".md", ".json", ".sh"}:
            text = path.read_text().lower()
            if path.name == "benchmark.md":  # names the superseded proposal once, to say it is replaced
                text = text.split("## scope", 1)[1]
            assert not [word for word in stale if word in text], path


def test_write_shim_is_private(tmp_path):
    c = cfg(environ={"AGENT_WORKER_MODEL": "w", "AGENT_WORKER_API_KEY": "k"})
    wrapper = runner.write_shim(tmp_path, c)
    cfg_file = tmp_path / "shim-config.json"
    assert stat.S_IMODE(cfg_file.stat().st_mode) == 0o600
    assert json.loads(cfg_file.read_text())["models"]["worker"]["api_key"] == "k"
    assert os.access(wrapper, os.X_OK) and "src.lineage.shim" in wrapper.read_text()


# ------------------------------------------------------------------ shim

GENERATOR_ARGV = [
    "--model", "ollama_chat/w", "--sampling-json", '{"temperature": 0.4, "top_p": 0.9, "num_ctx": 8192, "seed": null}',
    "--message-file", "prompt.md", "--file", "src/x.c", "--read", "tests/a.md", "--read", "tests/b.py",
]


def test_parse_generator_args():
    a = shim.parse_generator_args(["--agent-config", "C"] + GENERATOR_ARGV)
    assert a.agent_config == "C" and a.model == "ollama_chat/w"
    assert a.message_file == "prompt.md" and a.file == ["src/x.c"]
    assert a.read == ["tests/a.md", "tests/b.py"] and not a.version
    # Unset values are left to the server.
    assert shim.sampling_from_json(a.sampling_json) == {"temperature": 0.4, "top_p": 0.9, "num_ctx": 8192}
    assert shim.sampling_from_json(None) == {}
    assert shim.sampling_from_json('{"reasoning_effort": "none"}') == {"reasoning_effort": "none"}


def test_parse_generator_args_rejects_unknown_flags():
    with pytest.raises(SystemExit):
        shim.parse_generator_args(["--architect", "--model", "m"])


def test_version_and_changed_files(tmp_path, capsys):
    assert shim.main(["--version"]) == 0
    assert capsys.readouterr().out.startswith("minisweagent-shim ")
    before, after = tmp_path / "b", tmp_path / "a"
    for d in (before, after):
        (d / "src").mkdir(parents=True)
        (d / "same").write_text("1")
    (before / "src" / "x.c").write_text("old")
    (after / "src" / "x.c").write_text("new")
    (before / "gone").write_text("x")
    (after / "new").write_text("x")
    assert shim.changed_files(before, after) == ["new", "src/x.c", "gone (deleted)"]


# ------------------------------------------------------------------ the run record (lineages.json)

import subprocess  # noqa: E402
import sys  # noqa: E402

from src import REPO_ROOT  # noqa: E402
from src.harness import analyze_lineages  # noqa: E402

STATE = REPO_ROOT / "src" / "harness" / "lineage_state.py"
PLAN = REPO_ROOT / "src" / "harness" / "lineage_plan.py"


def state(record: Path, *args: str) -> str:
    out = subprocess.run([sys.executable, str(STATE), "--path", str(record), "--lock", str(record.parent / "lock"),
                          *args], check=True, capture_output=True, text=True)
    return out.stdout.strip()


def plan_json(**extra: str) -> str:
    argv = [sys.executable, str(PLAN), "--repo", str(REPO_ROOT), "--utility", "c-cp", "--model", "m/w",
            "--temperature", "0.7", "--model-provenance-json", json.dumps({"pipeline": {"topology": "single"}})]
    for key, value in extra.items():
        argv += [f"--{key.replace('_', '-')}", value]
    return subprocess.run(argv, check=True, capture_output=True, text=True).stdout


def checkpoint(directory: Path, passed: list[int], held_out: tuple[int, int] | None, source: str = "int main;") -> None:
    (directory / "candidate").mkdir(parents=True)
    (directory / "candidate" / "c_cp.c").write_text(source)
    for n, count in enumerate(passed):
        (directory / f"public-validation-{n}.json").write_text(json.dumps({"counts": {"PASS": count, "FAIL": 10 - count}}))
    if held_out:
        (directory / "heldout-validation.json").write_text(
            json.dumps({"counts": {"PASS": held_out[0], "FAIL": held_out[1] - held_out[0]}}))


def test_run_record_has_one_copy_of_every_field(tmp_path):
    record = tmp_path / "out" / "lineages.json"
    state(record, "run", "--plan-json", plan_json(), "--lineage-ids", "lineage-001,",
          "--judging-json", json.dumps({"docker": {"platform": "linux/amd64", "grep_version": "3.12",
                                                   "oracle_amd64_manifest": "sha256:x"},
                                        "execution_profile": {"mode": "emulated-8g"}}))
    state(record, "init", "--lineage-id", "lineage-001")
    stage_dir = tmp_path / "out" / "lineage-001" / "000"
    checkpoint(stage_dir, [3, 10], (9, 10))
    result = tmp_path / "result.json"
    result.write_text(json.dumps({"stop_reason": "success", "sessions": 2, "success_session": 1}))
    assert state(record, "stage", "--lineage-id", "lineage-001", "--checkpoint-id", "000", "--checkpoint-dir",
                 str(stage_dir), "--result", str(result), "--source-basename", "c_cp.c") == "success"
    data = json.loads(record.read_text())
    assert data["sampling"]["temperature"] == 0.7 and data["agent"] == {"topology": "single"}
    # Only what applies to this utility: no grep fields, no manifests.
    assert data["judging"] == {"platform": "linux/amd64", "execution_profile": "emulated-8g"}
    assert [c["id"] for c in data["checkpoints"]] == ["000", "001", "002", "003"]
    lineage = data["lineages"]["lineage-001"]
    stage = lineage["stages"][0]
    assert stage["visible"] == [{"passed": 3, "total": 10}, {"passed": 10, "total": 10}]
    assert stage["held_out"] == {"passed": 9, "total": 10} and stage["success"] and stage["success_session"] == 1
    for key in lineage:
        assert key not in data or key == "lineages", key
    for key in stage:
        assert key not in data and key not in lineage, key
    for gone in ("architect_think", "editor_model", "editor_edit_format", "remote_base_url", "ollama_trace_enabled"):
        assert gone not in json.dumps(data)


def test_parallel_writers_keep_every_lineage(tmp_path):
    record = tmp_path / "lineages.json"
    state(record, "run", "--plan-json", plan_json(), "--lineage-ids", "lineage-001,lineage-002,")
    procs = []
    for n in range(1, 9):
        lineage = f"lineage-{n:03d}"
        argv = [sys.executable, str(STATE), "--path", str(record), "--lock", str(tmp_path / "lock")]
        procs.append(subprocess.Popen([*argv, "init", "--lineage-id", lineage]))
    assert all(p.wait() == 0 for p in procs)
    assert sorted(json.loads(record.read_text())["lineages"]) == [f"lineage-{n:03d}" for n in range(1, 9)]


def test_stage_stops_on_a_failed_checkpoint_or_the_boundary_gate(tmp_path):
    record = tmp_path / "lineages.json"
    state(record, "run", "--plan-json", plan_json())
    state(record, "init", "--lineage-id", "lineage-001")
    stage_dir = tmp_path / "lineage-001" / "000"
    checkpoint(stage_dir, [4], (2, 10))
    result = tmp_path / "result.json"
    result.write_text(json.dumps({"stop_reason": "success", "sessions": 1, "success_session": 0}))
    stop = state(record, "stage", "--lineage-id", "lineage-001", "--checkpoint-id", "000", "--checkpoint-dir",
                 str(stage_dir), "--result", str(result), "--source-basename", "c_cp.c",
                 "--gate-failure", "premature_feature_implementation")
    assert stop == "premature_feature_implementation"
    state(record, "finish", "--lineage-id", "lineage-001", "--completed", "false")
    lineage = json.loads(record.read_text())["lineages"]["lineage-001"]
    assert lineage["state"] == "stopped" and lineage["failure_stage"] == "000"
    assert lineage["failure_reason"] == "premature_feature_implementation" and lineage["final_source"] is None
    # A checkpoint whose runner left no result is incomplete, not a model failure.
    assert state(record, "stage", "--lineage-id", "lineage-001", "--checkpoint-id", "001", "--checkpoint-dir",
                 str(tmp_path / "lineage-001" / "001"), "--source-basename", "c_cp.c", "--runner-exit", "2"
                 ) == "stage_runner_failure"


def test_analysis_reads_the_run_record(tmp_path):
    record = tmp_path / "lineages.json"
    state(record, "run", "--plan-json", plan_json(), "--lineage-ids", "lineage-001,lineage-002,")
    state(record, "init", "--lineage-id", "lineage-001")
    stage_dir = tmp_path / "lineage-001" / "000"
    checkpoint(stage_dir, [10], (10, 10))
    result = tmp_path / "result.json"
    result.write_text(json.dumps({"stop_reason": "success", "sessions": 1, "success_session": 0}))
    state(record, "stage", "--lineage-id", "lineage-001", "--checkpoint-id", "000", "--checkpoint-dir",
          str(stage_dir), "--result", str(result), "--source-basename", "c_cp.c")
    run, lineages, never_started = analyze_lineages.load_run(tmp_path)
    assert run["temperature"] == 0.7 and run["source_basename"] == "c_cp.c"
    assert never_started == ["lineage-002"]
    stage = lineages[0]["stages"][0]
    assert stage["initial_success"] and stage["extra_test_exit_code"] == 0
    assert stage["implemented_flags"] == [] and stage["source_mode"] == "new"
    located = analyze_lineages.resolve_stage_paths(lineages[0]["_dir"], stage)
    assert located["candidate"] == stage_dir / "candidate" / "c_cp.c" and located["candidate"].is_file()


def test_session_scope_names_the_checkpoint_and_separates_sampling(tmp_path):
    config = {"llm_cache": {"mode": "auto", "match": "sequence", "namespace": "ns"},
              "utility": "c-cp", "topology": "single"}
    workdir = tmp_path / "lineage-001" / "000" / "workdir"
    cold = shim.session_scope(config, workdir, "session-01", {"worker": {"temperature": 0.2}})
    warm = shim.session_scope(config, workdir, "session-01", {"worker": {"temperature": 0.7}})
    again = shim.session_scope(config, workdir, "session-01", {"worker": {"temperature": 0.2}})
    other_checkpoint = shim.session_scope(config, tmp_path / "lineage-001" / "001" / "workdir",
                                          "session-01", {"worker": {"temperature": 0.2}})
    other_lineage = shim.session_scope(config, tmp_path / "lineage-002" / "000" / "workdir",
                                       "session-01", {"worker": {"temperature": 0.2}})
    # Sequence-matched entries are keyed by the scope alone, so it must differ
    # wherever a replay must not reuse responses -- and be stable otherwise.
    assert cold["scope"] == again["scope"]
    assert len({cold["scope"], warm["scope"], other_checkpoint["scope"], other_lineage["scope"]}) == 4
    # Independent of where the run root sits on disk.
    moved = shim.session_scope(config, tmp_path / "copy" / "lineage-001" / "000" / "workdir",
                               "session-01", {"worker": {"temperature": 0.2}})
    assert moved["scope"] == cold["scope"]
    assert shim.session_scope({"llm_cache": None}, workdir, "session-01", {}) is None


def test_clear_output_dir_empties_a_lineage_folder(tmp_path):
    out = tmp_path / "run"
    (out / "lineage-001" / "000" / "candidate").mkdir(parents=True)
    (out / "lineages.json").write_text("{}")
    runner.clear_output_dir(out, "unused-image")
    assert out.is_dir() and not any(out.iterdir())
    runner.clear_output_dir(tmp_path / "missing", "unused-image")  # nothing there: fine


def test_clear_output_dir_refuses_a_folder_that_is_not_a_lineage_output(tmp_path):
    out = tmp_path / "notes"
    out.mkdir()
    (out / "thesis.txt").write_text("keep me")
    with pytest.raises(ConfigError, match="not a lineage output folder"):
        runner.clear_output_dir(out, "unused-image")
    assert (out / "thesis.txt").read_text() == "keep me"



def test_run_container_retries_only_an_unseen_mount(tmp_path, monkeypatch):
    from src.sandbox import docker
    spec = docker.ContainerSpec(image="x", command=["true"], mounts=[docker.Mount(tmp_path, "/w", False)])
    unseen = docker.RunResult([], 125, "", "docker: Error response from daemon: invalid mount config for type "
                              "\"bind\": bind source path does not exist: /host_mnt/x", 0.1)
    ok = docker.RunResult([], 0, "done", "", 1.0)
    other = docker.RunResult([], 125, "", "docker: no such image", 0.1)
    calls = []

    def fake(results):
        def run(spec, timeout=None):
            calls.append(1)
            return results.pop(0)
        return run

    monkeypatch.setattr(docker, "run", fake([unseen, ok]))
    assert shim.run_container(spec, 10, wait_s=0) is ok and len(calls) == 2
    calls.clear()
    monkeypatch.setattr(docker, "run", fake([other, ok]))
    assert shim.run_container(spec, 10, wait_s=0) is other and len(calls) == 1
    calls.clear()
    monkeypatch.setattr(docker, "run", fake([unseen, unseen, unseen, ok]))
    assert shim.run_container(spec, 10, wait_s=0).returncode == 125 and len(calls) == 3


def test_keys_are_removed_from_kept_copies_even_when_the_original_is_read_only(tmp_path):
    from src.sandbox import docker
    original = tmp_path / "trajectory-worker.json"
    original.write_text('{"api_key": "sk-secret-123", "msg": "hi"}')
    original.chmod(0o444)  # as on a host where the container's user owns it
    assert docker.scrub_secrets(tmp_path, ["sk-secret-123"]) == 0  # skipped, no crash
    kept = tmp_path / "kept.json"
    docker.copy_scrubbed(original, kept, ["sk-secret-123"])
    assert "sk-secret-123" not in kept.read_text() and '"msg": "hi"' in kept.read_text()


def test_plan_records_reasoning_effort():
    assert json.loads(plan_json())["sampling"]["reasoning_effort"] is None
    assert json.loads(plan_json(reasoning_effort="none"))["sampling"]["reasoning_effort"] == "none"
    with pytest.raises(subprocess.CalledProcessError):
        plan_json(reasoning_effort="off")
