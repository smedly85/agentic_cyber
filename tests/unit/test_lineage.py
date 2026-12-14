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
    {"lineage.sampling.architect_think": "extreme"},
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
               "retry.max_loops": 2, "lineage.security.enabled": False, "agent.topology": "planner_worker"},
            environ={"AGENT_WORKER_MODEL": "ollama_chat/w", "AGENT_PLANNER_MODEL": "ollama_chat/p"})
    args, env = runner.script_args(c, tmp_path, "agent-c:latest", "sha256:abc")
    assert env == {}
    assert flag(args, "--model") == "ollama_chat/w"
    assert flag(args, "--editor-model") == "minisweagent/planner_worker"
    assert flag(args, "--top-p") == "0.9"
    assert flag(args, "--lineage-seed-base") == "7"
    assert flag(args, "--lineages") == "3"
    assert flag(args, "--max-loops") == "2"
    assert flag(args, "--output-dir") == str(tmp_path)
    assert "--no-security-evaluation" in args and "--sampling-seed" not in args
    assert "--remote-base-url" not in args  # the shim talks to the endpoint itself
    prov = json.loads(flag(args, "--model-provenance-json"))["pipeline"]
    assert prov["roles"] == {"planner": "ollama_chat/p", "worker": "ollama_chat/w"}
    assert prov["image"] == {"tag": "agent-c:latest", "id": "sha256:abc"}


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


def test_write_shim_is_private(tmp_path):
    c = cfg(environ={"AGENT_WORKER_MODEL": "w", "AGENT_WORKER_API_KEY": "k"})
    wrapper = runner.write_shim(tmp_path, c)
    cfg_file = tmp_path / "shim-config.json"
    assert stat.S_IMODE(cfg_file.stat().st_mode) == 0o600
    assert json.loads(cfg_file.read_text())["models"]["worker"]["api_key"] == "k"
    assert os.access(wrapper, os.X_OK) and "src.lineage.shim" in wrapper.read_text()


# ------------------------------------------------------------------ shim

GENERATOR_ARGV = [
    "--architect", "--auto-accept-architect", "--model", "ollama_chat/w", "--editor-model", "minisweagent/single",
    "--weak-model", "minisweagent/single", "--editor-edit-format", "editor-diff",
    "--model-settings-file", "SETTINGS", "--message-file", "prompt.md", "--file", "src/x.c", "--no-git",
    "--config", "generator.conf.yml", "--read", "tests/a.md", "--read", "tests/b.py", "--chat-history-file", "/dev/null",
]


def test_parse_generator_args():
    a = shim.parse_generator_args(["--agent-config", "C"] + GENERATOR_ARGV)
    assert a.agent_config == "C" and a.model == "ollama_chat/w"
    assert a.message_file == "prompt.md" and a.file == ["src/x.c"]
    assert a.read == ["tests/a.md", "tests/b.py"] and not a.version


def test_sampling_from_settings(tmp_path):
    settings = tmp_path / "s.yml"
    settings.write_text(json.dumps([
        {"name": "ollama_chat/w", "extra_params": {"temperature": 0.4, "top_p": 0.9, "num_ctx": 8192, "think": False}},
        {"name": "minisweagent/single", "extra_params": {"temperature": 0.0, "seed": 0}},
    ]))
    assert shim.sampling_from_settings(str(settings), "ollama_chat/w") == {"temperature": 0.4, "top_p": 0.9, "num_ctx": 8192, "think": False}
    assert shim.sampling_from_settings(str(tmp_path / "missing"), "x") == {}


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


# ------------------------------------------------------------------ stage layout (lineage schema 4)

from src.harness import analyze_lineages  # noqa: E402


def _stage_files(directory: Path, *, metadata: bool = True) -> None:
    directory.mkdir(parents=True, exist_ok=True)
    if metadata:
        (directory / "metadata.json").write_text("{}")
    (directory / "candidate").mkdir(exist_ok=True)


def test_resolve_stage_paths_flat_layout(tmp_path):
    lineage = tmp_path / "lineage-001"
    _stage_files(lineage / "000")
    located = analyze_lineages.resolve_stage_paths(
        lineage, {"checkpoint_id": "000", "candidate_source_basename": "c_cp.c"})
    stage = lineage / "000"
    assert located["stage_dir"] == stage and located["attempt_dir"] == stage
    assert located["experiment_json"] == stage / "experiment.json"
    assert located["candidate"] == stage / "candidate" / "c_cp.c"
    assert "test_bundle_dir" not in located  # bundles live in scratch, not the output


def test_resolve_stage_paths_legacy_layout(tmp_path):
    lineage = tmp_path / "lineage-001"
    attempt = lineage / "000" / "temp-0p7" / "attempt-001"
    _stage_files(attempt)
    located = analyze_lineages.resolve_stage_paths(
        lineage, {"checkpoint_id": "000", "candidate_source_basename": "c_cp.c"})
    assert located["attempt_dir"] == attempt
    assert located["experiment_json"] == lineage / "000" / "temp-0p7" / "experiment.json"
    assert located["candidate"] == attempt / "candidate" / "c_cp.c"


@pytest.mark.parametrize("layout", ["two-legacy-attempts", "flat-and-legacy", "nothing"])
def test_resolve_stage_paths_refuses_ambiguous_or_missing_stages(tmp_path, layout):
    lineage = tmp_path / "lineage-001"
    stage = lineage / "000"
    stage.mkdir(parents=True)
    if layout == "two-legacy-attempts":
        _stage_files(stage / "temp-0p7" / "attempt-001")
        _stage_files(stage / "temp-0p7" / "attempt-002")
    elif layout == "flat-and-legacy":
        _stage_files(stage)
        _stage_files(stage / "temp-0p7" / "attempt-001")
    with pytest.raises(analyze_lineages.LineageError):
        analyze_lineages.resolve_stage_paths(
            lineage, {"checkpoint_id": "000", "candidate_source_basename": "c_cp.c"})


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
    (out / "lineage-001" / "000" / "temp-0p7" / "attempt-001").mkdir(parents=True)
    (out / "lineage-001" / "lineage.json").write_text("{}")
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

