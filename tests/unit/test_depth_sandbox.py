"""Sandbox layer: docker argv/specs, the run wrapper, controller steps and the call-graph extractor.

No Docker: subprocess.run / docker.run are replaced by fakes that inspect the
argv or ContainerSpec and play the container's part by writing into its mounts.
"""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

import pytest

from src import REPO_ROOT
from src.callgraph import common
from src.config import load_config
from src.project import Project
from src.sandbox import docker, steps


def cfg(**overrides):
    return load_config(None, None, overrides, environ={})


def flag(argv, name):
    return argv[argv.index(name) + 1]


def all_values(argv, name):
    return [argv[i + 1] for i, a in enumerate(argv) if a == name]


# ---------------------------------------------------------------- docker.py
def test_mount_arg(tmp_path):
    assert docker.Mount(tmp_path, "/x").arg() == f"type=bind,source={tmp_path.resolve()},target=/x,readonly"
    assert docker.Mount(tmp_path, "/y", read_only=False).arg() == f"type=bind,source={tmp_path.resolve()},target=/y"


@pytest.mark.parametrize("value,mode", [(False, "none"), (None, "none"), ("", "none"), ("none", "none"),
                                        (True, "bridge"), ("bridge", "bridge"), ("agentic-llm-ab12", "agentic-llm-ab12")])
def test_network_mode(value, mode):
    assert docker.network_mode(value) == mode


def test_network_mode_rejects_unknown():
    with pytest.raises(docker.DockerError, match="unsupported network mode"):
        docker.network_mode("container:other")


def test_network_mode_refuses_host():
    with pytest.raises(docker.DockerError, match="host networking is not allowed"):
        docker.network_mode("host")


def test_limits_from_config_and_defaults():
    lim = docker.Limits.from_config({"cpus": 0.5, "memory": "256m", "pids": 32})
    assert (lim.cpus, lim.memory, lim.pids) == (0.5, "256m", 32)
    d = docker.Limits.from_config({})
    assert (d.cpus, d.memory, d.pids) == (2, "4g", 512)


def test_build_argv_defaults_host_uid_and_repo_mount(tmp_path):
    spec = docker.ContainerSpec(image="img:1", command=["echo", "hi"], mounts=[docker.Mount(tmp_path, "/w")],
                                limits=docker.Limits(1, "1g", 10), name="c1", env={"B": "2", "A": "1"},
                                extra_args=["--add-host", "h:1.2.3.4"])
    argv = docker.build_argv(spec)
    assert argv[:4] == ["docker", "run", "--rm", "--init"]
    assert flag(argv, "--user") == f"{os.getuid()}:{os.getgid()}"
    assert flag(argv, "--network") == "none"
    assert (flag(argv, "--cpus"), flag(argv, "--memory"), flag(argv, "--pids-limit")) == ("1", "1g", "10")
    assert flag(argv, "--cap-drop") == "ALL" and flag(argv, "--security-opt") == "no-new-privileges"
    assert flag(argv, "--name") == "c1" and flag(argv, "--tmpfs") == "/tmp:rw,exec,size=1g"
    mounts = all_values(argv, "--mount")
    assert f"type=bind,source={tmp_path.resolve()},target=/w,readonly" in mounts
    assert f"type=bind,source={REPO_ROOT.resolve()},target={docker.CONTAINER_REPO},readonly" in mounts
    envs = all_values(argv, "--env")
    assert envs[0] == "HOME=/tmp" and f"PYTHONPATH={docker.CONTAINER_REPO}" in envs
    assert envs.index("A=1") < envs.index("B=2")  # sorted
    assert argv[-3:] == ["img:1", "echo", "hi"] and "--add-host" in argv
    assert argv.index("--add-host") < argv.index("img:1")


def test_build_argv_explicit_user_and_no_repo():
    spec = docker.ContainerSpec(image="i", command=["true"], user="0:0", network=True, tmpfs=())
    argv = docker.build_argv(spec, include_repo=False)
    assert flag(argv, "--user") == "0:0" and flag(argv, "--network") == "bridge"
    assert "--mount" not in argv and "--tmpfs" not in argv and "--name" not in argv
    assert not any(a.startswith("PYTHONPATH=") for a in argv)


def test_redact_env_suffixes():
    argv = ["X_API_KEY=a", "GH_TOKEN=b", "MY_SECRET=c", "PATH=/bin", "plain"]
    assert docker.redact_env(argv) == ["X_API_KEY=<redacted>", "GH_TOKEN=<redacted>", "MY_SECRET=<redacted>", "PATH=/bin", "plain"]


def test_run_success_redacts_argv(monkeypatch):
    seen = {}

    def fake(argv, capture_output, text, timeout):
        seen.update(argv=argv, timeout=timeout)
        return subprocess.CompletedProcess(argv, 3, "out", "err")

    monkeypatch.setattr(docker.subprocess, "run", fake)
    res = docker.run(docker.ContainerSpec(image="i", command=["c"], env={"A_API_KEY": "s3"}), timeout=7)
    assert seen["timeout"] == 7 and "A_API_KEY=s3" in seen["argv"]
    assert (res.returncode, res.stdout, res.stderr, res.timed_out) == (3, "out", "err", False)
    assert "A_API_KEY=<redacted>" in res.argv and "s3" not in " ".join(res.argv)
    j = res.to_json()
    assert set(j) == {"argv", "returncode", "elapsed_s", "timed_out"} and j["returncode"] == 3


def test_run_timeout_kills_named_container(monkeypatch):
    calls = []

    def fake(argv, **kw):
        calls.append(argv)
        if argv[:2] == ["docker", "run"]:
            raise subprocess.TimeoutExpired(argv, 1, output=b"partial", stderr=None)
        return subprocess.CompletedProcess(argv, 0, "", "")

    monkeypatch.setattr(docker.subprocess, "run", fake)
    res = docker.run(docker.ContainerSpec(image="i", command=["c"], name="box"), timeout=1)
    assert res.timed_out and res.returncode == 124 and res.stdout == "partial" and res.stderr == ""
    assert calls[-1] == ["docker", "kill", "box"]


def test_run_timeout_without_name_does_not_kill(monkeypatch):
    calls = []

    def fake(argv, **kw):
        calls.append(argv)
        raise subprocess.TimeoutExpired(argv, 1, output="text out", stderr="text err")

    monkeypatch.setattr(docker.subprocess, "run", fake)
    res = docker.run(docker.ContainerSpec(image="i", command=["c"]), timeout=1)
    assert res.stdout == "text out" and res.stderr == "text err" and len(calls) == 1


def test_run_without_docker_cli(monkeypatch):
    def fake(argv, **kw):
        raise FileNotFoundError("docker")

    monkeypatch.setattr(docker.subprocess, "run", fake)
    with pytest.raises(docker.DockerError, match="docker CLI not found"):
        docker.run(docker.ContainerSpec(image="i", command=["c"]))


def test_image_id_and_require_image(monkeypatch):
    def fake(argv, capture_output, text):
        assert argv[:3] == ["docker", "image", "inspect"]
        ok = argv[3] == "present:1"
        return subprocess.CompletedProcess(argv, 0 if ok else 1, "sha256:abc\n" if ok else "", "")

    monkeypatch.setattr(docker.subprocess, "run", fake)
    assert docker.image_id("present:1") == "sha256:abc"
    assert docker.image_id("agent-c:latest") is None
    assert docker.require_image("present:1") == "sha256:abc"
    with pytest.raises(docker.DockerError, match=r"image agent-c:latest not found; build it with .*--target agent-c -t agent-c:latest"):
        docker.require_image("agent-c:latest")


# ---------------------------------------------------------------- steps.py
class FakeDocker:
    """Records specs; `behave(spec, mounts)` plays the container and returns (rc, stdout, stderr)."""

    def __init__(self, behave):
        self.behave = behave
        self.specs = []

    def __call__(self, spec, timeout=None, include_repo=True):
        self.specs.append((spec, timeout))
        mounts = {m.target: Path(m.source) for m in spec.mounts}
        # the controller's io dir must exist while the container runs
        rc, out, err = self.behave(spec, mounts)
        return docker.RunResult(list(spec.command), rc, out, err, 0.01)


def assert_controller_spec(spec, config):
    assert docker.network_mode(spec.network) == "none"
    assert spec.user is None  # build_argv substitutes the host uid:gid
    assert (spec.limits.cpus, spec.limits.memory, spec.limits.pids) == (config["docker"]["cpus"], config["docker"]["memory"], config["docker"]["pids"])
    argv = docker.build_argv(spec)
    assert flag(argv, "--network") == "none" and flag(argv, "--user") == f"{os.getuid()}:{os.getgid()}"


def test_locate_passes_key_and_returns_data(tmp_path, monkeypatch):
    config = cfg(**{"docker.cpus": 3, "docker.memory": "2g", "docker.pids": 99})

    def behave(spec, mounts):
        io = mounts["/src/io"]
        assert json.loads((io / "context.json").read_text()) == {"language": "c"}
        (io / "out.json").write_text(json.dumps({"name": "f", "original_text": "int f;"}))
        return 0, "", ""

    fake = FakeDocker(behave)
    monkeypatch.setattr(docker, "run", fake)
    data = steps.locate("img", tmp_path, {"language": "c"}, "a.c::f", config)
    assert data == {"name": "f", "original_text": "int f;"}
    spec, timeout = fake.specs[0]
    assert timeout == 1800 and spec.image == "img" and spec.workdir == "/tmp"
    assert spec.command[:4] == ["python3", "-m", "src.incontainer.lang", "locate"]
    assert spec.command[-2:] == ["--key", "a.c::f"]
    by_target = {m.target: m for m in spec.mounts}
    assert by_target["/work/project"].read_only and Path(by_target["/work/project"].source) == tmp_path
    assert not by_target["/src/io"].read_only
    assert spec.env == {"CARGO_HOME": "/tmp/cargo-home"}
    assert_controller_spec(spec, config)
    assert not Path(by_target["/src/io"].source).exists()  # temp io dir cleaned up


def test_list_functions_has_no_key(tmp_path, monkeypatch):
    def behave(spec, mounts):
        (mounts["/src/io"] / "out.json").write_text(json.dumps([{"name": "a"}]))
        return 0, "", ""

    fake = FakeDocker(behave)
    monkeypatch.setattr(docker, "run", fake)
    assert steps.list_functions("img", tmp_path, {}, cfg()) == [{"name": "a"}]
    assert "--key" not in fake.specs[0][0].command and "list" in fake.specs[0][0].command


def test_locate_error_payload_raises(tmp_path, monkeypatch):
    def behave(spec, mounts):
        (mounts["/src/io"] / "out.json").write_text(json.dumps({"error": "function g not found"}))
        return 0, "", ""

    monkeypatch.setattr(docker, "run", FakeDocker(behave))
    with pytest.raises(steps.StepError, match="function g not found"):
        steps.locate("img", tmp_path, {}, "g", cfg())


def test_locate_crash_without_output_raises_stderr(tmp_path, monkeypatch):
    monkeypatch.setattr(docker, "run", FakeDocker(lambda spec, mounts: (1, "", "Traceback: kaboom")))
    with pytest.raises(steps.StepError, match="kaboom"):
        steps.locate("img", tmp_path, {}, "g", cfg())
    monkeypatch.setattr(docker, "run", FakeDocker(lambda spec, mounts: (137, "", "")))
    with pytest.raises(steps.StepError, match="exit 137"):
        steps.locate("img", tmp_path, {}, "g", cfg())


def test_locate_nonzero_exit_with_list_output_raises(tmp_path, monkeypatch):
    def behave(spec, mounts):
        (mounts["/src/io"] / "out.json").write_text("[]")
        return 2, "", "bad exit"

    monkeypatch.setattr(docker, "run", FakeDocker(behave))
    with pytest.raises(steps.StepError, match="bad exit"):
        steps.list_functions("img", tmp_path, {}, cfg())


def test_evaluate_without_target_is_no_splice(tmp_path, monkeypatch):
    project, suite = tmp_path / "p", tmp_path / "visible"
    project.mkdir()
    suite.mkdir()
    config = cfg(**{"tests.feedback": {"max_failures": 3, "max_detail_chars": 9}})

    def behave(spec, mounts):
        io = mounts["/src/io"]
        assert json.loads((io / "session.json").read_text()) == {"feedback": {"max_failures": 3, "max_detail_chars": 9}}
        assert not (io / "target.json").exists()
        (io / "result.json").write_text(json.dumps({"ok": True, "stage": "done"}))
        return 0, "", ""

    fake = FakeDocker(behave)
    monkeypatch.setattr(docker, "run", fake)
    res = steps.evaluate("img", project, {"language": "c"}, suite, config)
    assert res["ok"] and res["container"]["returncode"] == 0
    spec, timeout = fake.specs[0]
    assert timeout == 3600 and "--no-splice" in spec.command and "--target" not in spec.command
    assert "--emit-dir" not in spec.command
    by_target = {m.target: m for m in spec.mounts}
    assert set(by_target) == {"/work/project", "/src/suite", "/src/io"}
    assert by_target["/work/project"].read_only and by_target["/src/suite"].read_only
    assert Path(by_target["/src/suite"].source) == suite
    assert_controller_spec(spec, config)


def test_evaluate_with_target_and_emit(tmp_path, monkeypatch):
    project, suite, emit = tmp_path / "p", tmp_path / "s", tmp_path / "attempt" / "spliced"
    project.mkdir()
    suite.mkdir()
    target = {"name": "f", "original_text": "int f;"}

    def behave(spec, mounts):
        io = mounts["/src/io"]
        assert json.loads((io / "target.json").read_text()) == target
        assert (io / "function.txt").read_text() == "int f = 1;"
        (mounts["/src/emit"] / "project").mkdir()
        (io / "result.json").write_text(json.dumps({"ok": False, "stage": "build", "summary": "error"}))
        return 1, "", ""

    fake = FakeDocker(behave)
    monkeypatch.setattr(docker, "run", fake)
    res = steps.evaluate("img", project, {}, suite, cfg(), target, "int f = 1;", emit_dir=emit)
    assert res["stage"] == "build" and res["container"]["returncode"] == 1
    assert (emit / "project").is_dir()
    spec = fake.specs[0][0]
    cmd = spec.command
    assert cmd[cmd.index("--target") + 1] == "/src/io/target.json" and cmd[cmd.index("--function-file") + 1] == "/src/io/function.txt"
    assert cmd[cmd.index("--emit-dir") + 1] == "/src/emit/project" and "--no-splice" not in cmd
    by_target = {m.target: m for m in spec.mounts}
    assert not by_target["/src/emit"].read_only and Path(by_target["/src/emit"].source) == emit


def test_evaluate_none_text_writes_empty_function(tmp_path, monkeypatch):
    def behave(spec, mounts):
        assert (mounts["/src/io"] / "function.txt").read_text() == ""
        (mounts["/src/io"] / "result.json").write_text("{}")
        return 0, "", ""

    monkeypatch.setattr(docker, "run", FakeDocker(behave))
    steps.evaluate("img", tmp_path, {}, tmp_path, cfg(), {"name": "f"}, None)


def test_evaluate_without_result_is_infrastructure(tmp_path, monkeypatch):
    monkeypatch.setattr(docker, "run", FakeDocker(lambda spec, mounts: (125, "", "docker: daemon down")))
    res = steps.evaluate("img", tmp_path, {}, tmp_path, cfg())
    assert res["ok"] is False and res["stage"] == "infrastructure"
    assert "exit 125" in res["summary"] and "daemon down" in res["summary"]


# ---------------------------------------------------------------- temp base for mounted scratch dirs
def test_temp_base_defaults_to_runs_tmp_and_creates_it(tmp_path, monkeypatch):
    base = tmp_path / "runs" / "tmp"
    monkeypatch.setattr(docker, "DEFAULT_TEMP_BASE", base)
    assert docker.temp_base({}) == base.resolve() and base.is_dir()


def test_temp_base_ignores_the_platform_default_tmpdir(tmp_path, monkeypatch):
    system = tmp_path / "var-folders-T"
    system.mkdir()
    monkeypatch.setattr(docker, "DEFAULT_TEMP_BASE", tmp_path / "runs-tmp")
    monkeypatch.setattr(docker, "_platform_default_tmpdir", lambda: str(system) + "/")
    assert docker.temp_base({"TMPDIR": str(system) + "/"}) == (tmp_path / "runs-tmp").resolve()


def test_temp_base_explicit_tmpdir_wins(tmp_path, monkeypatch):
    monkeypatch.setattr(docker, "DEFAULT_TEMP_BASE", tmp_path / "runs-tmp")
    monkeypatch.setattr(docker, "_platform_default_tmpdir", lambda: "/var/folders/xx/T/")
    mine = tmp_path / "mine"
    assert docker.temp_base({"TMPDIR": str(mine)}) == mine.resolve() and mine.is_dir()
    assert not (tmp_path / "runs-tmp").exists()


@pytest.mark.parametrize("call", ["evaluate", "locate"])
def test_steps_scratch_dirs_live_under_temp_base(tmp_path, monkeypatch, call):
    base = tmp_path / "scratch-base"
    monkeypatch.setattr(docker, "temp_base", lambda environ=None: (base.mkdir(exist_ok=True), base)[1])
    seen = []

    def behave(spec, mounts):
        seen.append(mounts["/src/io"])
        (mounts["/src/io"] / ("result.json" if call == "evaluate" else "out.json")).write_text("{}")
        return 0, "", ""

    monkeypatch.setattr(docker, "run", FakeDocker(behave))
    if call == "evaluate":
        steps.evaluate("img", tmp_path, {}, tmp_path, cfg())
    else:
        steps.locate("img", tmp_path, {}, "f", cfg())
    assert seen and seen[0].parent == base


# ---------------------------------------------------------------- callgraph/common.py
def project_for(tmp_path, crate=None, language="c"):
    root = tmp_path / "proj"
    root.mkdir(exist_ok=True)
    return Project(root, language, "c_multi", ("a.c", "b.c"), crate)


def test_image_for():
    config = cfg()
    assert common.image_for("c", config) == "agent-c:latest" and common.image_for("rust", config) == "agent-rust:latest"


def test_run_extractor_success_keep_dir(tmp_path, monkeypatch):
    config = cfg(**{"callgraph.options": {"timeout_s": 42}, "docker.memory": "3g"})

    def behave(spec, mounts):
        (mounts["/out"] / "graph.json").write_text(json.dumps({"functions": []}))
        return 0, "stdout-x", "stderr-y"

    fake = FakeDocker(behave)
    monkeypatch.setattr(docker, "run", fake)
    keep = tmp_path / "keep"
    graph = common.run_extractor("svf", project_for(tmp_path, crate="krate"), config, extra_args=["--opt"], keep_dir=keep)
    assert graph == {"functions": []}
    spec, timeout = fake.specs[0]
    assert timeout == 42 and spec.image == "agent-c:latest" and spec.limits.memory == "3g"
    cmd = spec.command
    assert cmd[:4] == ["python3", "-m", "src.incontainer.callgraph", "svf"]
    assert all_values(cmd, "--source") == ["a.c", "b.c"] and flag(cmd, "--crate-name") == "krate" and cmd[-1] == "--opt"
    by_target = {m.target: m for m in spec.mounts}
    assert by_target["/work/project"].read_only and not by_target["/out"].read_only
    assert docker.network_mode(spec.network) == "none"
    log = (keep / "extractor.log").read_text()
    assert "stdout-x" in log and "--- stderr ---" in log and "stderr-y" in log


def test_run_extractor_with_dir_and_temp_dir(tmp_path, monkeypatch):
    def behave(spec, mounts):
        (mounts["/out"] / "graph.json").write_text("{}")
        return 0, "", ""

    monkeypatch.setattr(docker, "run", FakeDocker(behave))
    graph, out_dir = common.run_extractor("mir", project_for(tmp_path), cfg(), with_dir=True)
    try:
        assert graph == {} and out_dir.name.startswith("agent-cg-mir-") and (out_dir / "extractor.log").is_file()
    finally:
        import shutil
        shutil.rmtree(out_dir, ignore_errors=True)


def test_run_extractor_default_timeout_and_no_crate(tmp_path, monkeypatch):
    def behave(spec, mounts):
        (mounts["/out"] / "graph.json").write_text("{}")
        return 0, "", ""

    fake = FakeDocker(behave)
    monkeypatch.setattr(docker, "run", fake)
    common.run_extractor("svf", project_for(tmp_path), cfg(), keep_dir=tmp_path / "k")
    spec, timeout = fake.specs[0]
    assert timeout == 1800 and "--crate-name" not in spec.command


@pytest.mark.parametrize("write_graph,rc", [(False, 0), (True, 2)])
def test_run_extractor_failure(tmp_path, monkeypatch, write_graph, rc):
    def behave(spec, mounts):
        if write_graph:
            (mounts["/out"] / "graph.json").write_text("{}")
        return rc, "", "opt: segfault"

    monkeypatch.setattr(docker, "run", FakeDocker(behave))
    keep = tmp_path / "keep"
    with pytest.raises(common.CallGraphError, match=rf"svf extraction failed \(exit {rc}\)[\s\S]*opt: segfault"):
        common.run_extractor("svf", project_for(tmp_path), cfg(), keep_dir=keep)
    assert "opt: segfault" in (keep / "extractor.log").read_text()


@pytest.mark.parametrize("set_it", [False, True])
def test_evaluate_mounts_the_unit_dir_only_when_set(tmp_path, monkeypatch, set_it):
    monkeypatch.setattr(docker, "temp_base", lambda environ=None: tmp_path)
    specs = []
    monkeypatch.setattr(docker, "run", lambda spec, timeout=None: specs.append(spec) or docker.RunResult([], 1, "", "x", 0.0))
    config = cfg(**({"tests.unit_dir": str(tmp_path)} if set_it else {}))
    steps.evaluate("img", tmp_path, {}, tmp_path, config)
    unit = [m for m in specs[0].mounts if m.target == "/src/unit"]
    assert [m.read_only for m in unit] == ([True] if set_it else [])
