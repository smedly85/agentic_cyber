"""In-container call-graph CLI: backend dispatch, entry selection, outputs.

External tools (rustc, mir-probe, pta) are replaced by a fake subprocess.run;
the SVF build/analyze steps are replaced at the svf_backend module level.
"""

from __future__ import annotations

import json
import shutil
import subprocess
from pathlib import Path

import pytest

from src.analyzers import svf_backend
from src.incontainer import callgraph as cg
from src.incontainer import rs_lang

RUPTA_TOY = Path(__file__).resolve().parents[1] / "fixtures" / "analyzers" / "rupta_toy"


def read(out, name):
    return json.loads((out / name).read_text())


@pytest.fixture
def rust_project(tmp_path, monkeypatch):
    project = tmp_path / "my-crate"
    (project / "src").mkdir(parents=True)
    (project / "src" / "main.rs").write_text("fn main() {}\n")
    seen = {}

    def fake_items(path, root, crate):
        seen.update(path=path, root=root, crate=crate)
        return [{"key": "::main", "name": "main", "file": "src/main.rs", "line": 1, "parent_kind": "module"}]
    monkeypatch.setattr(rs_lang, "list_functions", fake_items)
    return project, seen


class FakeSubprocess:
    def __init__(self, tools):
        self.tools = tools
        self.calls = []

    def __call__(self, argv, capture_output=False, text=False, check=False, env=None):
        self.calls.append((list(argv), env))
        rc, out, err = self.tools[argv[0]](list(argv), env)
        if check and rc:
            raise subprocess.CalledProcessError(rc, argv)
        return subprocess.CompletedProcess(argv, rc, out, err)


def rustc(argv, env):
    return 0, "/sysroot\n", ""


# ---------------------------------------------------------------- svf


def test_svf_dispatch_writes_graph_and_status(tmp_path, monkeypatch):
    captured = {}
    monkeypatch.setenv("AGENT_SVF_HELPER", "/opt/helper")
    monkeypatch.setattr(svf_backend, "inventory_toolchain", lambda helper=None: {"helper": helper})

    def fake_build(project, sources, outdir, compile_flags=(), inventory=None):
        captured.update(project=project, sources=sources, flags=compile_flags, inventory=inventory)
        return "BUILD"

    def fake_analyze(build, entry_point, helper=None, svf_options=()):
        captured.update(build=build, entry=entry_point, options=svf_options)
        return {"analysis_status": "success", "functions": [{"identity": "main"}], "failures": []}

    monkeypatch.setattr(svf_backend, "build_bitcode", fake_build)
    monkeypatch.setattr(svf_backend, "analyze_build", fake_analyze)
    out = tmp_path / "out"
    rc = cg.main(["svf", "--project", "/p", "--out", str(out), "--source", "a.c", "--source", "b.c", "--flag=-Iinc"])
    assert rc == 0
    assert captured["sources"] == ["a.c", "b.c"] and captured["flags"] == ["-Iinc"]
    assert captured["inventory"] == {"helper": "/opt/helper"} and captured["entry"] == "main"
    assert captured["options"][:2] == ("-stat=false", "-ff-eq-base")
    assert read(out, "graph.json")["functions"] == [{"identity": "main"}]
    assert read(out, "status.json") == {"ok": True, "analysis_status": "success", "failures": []}
    assert not (out / "items.json").exists()


def test_svf_failure_status_gives_nonzero_exit(tmp_path, monkeypatch):
    failure = svf_backend._failure_result("build_or_ir_unavailable", "main", {}, [{"stage": "clang"}])
    monkeypatch.setattr(svf_backend, "inventory_toolchain", lambda helper=None: {})
    monkeypatch.setattr(svf_backend, "build_bitcode", lambda *a, **k: None)
    monkeypatch.setattr(svf_backend, "analyze_build", lambda *a, **k: failure)
    out = tmp_path / "out"
    assert cg.main(["svf", "--project", "/p", "--out", str(out)]) == 1
    status = read(out, "status.json")
    assert status == {"ok": False, "analysis_status": "build_or_ir_unavailable", "failures": [{"stage": "clang"}]}
    assert read(out, "graph.json")["analysis_status"] == "build_or_ir_unavailable"


def test_svf_dash_leading_build_flag_reaches_the_extractor(tmp_path, monkeypatch):
    """Build flags start with a dash; the host must pass them so argparse keeps them as values."""
    from src.callgraph import svf as host_svf
    captured = {}
    monkeypatch.setattr(host_svf, "run_extractor",
                        lambda backend, project, config, extra, keep_dir=None: captured.update(extra=list(extra)) or {})
    monkeypatch.setattr(host_svf, "normalize_svf", lambda graph: graph)
    host_svf.SVFBackend().build(project=None, config={"build": {"flags": ["-Iinclude", "-DX=1"]}})
    seen = {}
    monkeypatch.setattr(svf_backend, "inventory_toolchain", lambda helper=None: {})
    monkeypatch.setattr(svf_backend, "build_bitcode",
                        lambda project, sources, outdir, compile_flags=(), inventory=None: seen.update(flags=compile_flags))
    monkeypatch.setattr(svf_backend, "analyze_build", lambda *a, **k: {"analysis_status": "success"})
    assert cg.main(["svf", "--project", "/p", "--out", str(tmp_path), *captured["extra"]]) == 0
    assert seen["flags"] == ["-Iinclude", "-DX=1"]


# ---------------------------------------------------------------- mir


MIR_RAW = {"instances": [
    {"instance_identity": "my_crate::main", "def_path": "my_crate::main", "defining_crate": "my_crate",
     "source": "src/main.rs:1:1: 1:12", "calls": [
         {"status": "resolved_instance", "target": "my_crate::f", "block": "bb0"}]},
    {"instance_identity": "my_crate::f", "def_path": "my_crate::f", "defining_crate": "my_crate",
     "source": "src/main.rs:2:1: 2:9", "calls": []},
]}


def test_mir_dispatch_runs_probe_and_writes_items(tmp_path, monkeypatch, rust_project):
    project, seen = rust_project

    def probe(argv, env):
        assert env["MIR_PROBE_TRANSITIVE"] == "1" and env["RUSTC_BOOTSTRAP"] == "1"
        Path(env["MIR_PROBE_OUTPUT"]).write_text(json.dumps(MIR_RAW))
        return 0, "", ""

    fake = FakeSubprocess({"rustc": rustc, "mir-probe": probe})
    monkeypatch.setattr(cg.subprocess, "run", fake)
    monkeypatch.setenv("AGENT_RUST_VERSION", "1.90.0")
    out = tmp_path / "out"
    assert cg.main(["mir", "--project", str(project), "--out", str(out)]) == 0
    assert fake.calls[0][0] == ["rustc", "+1.90.0", "--print", "sysroot"]
    argv = fake.calls[1][0]
    assert argv[1] == str(project / "src" / "main.rs")
    assert "--crate-name=my_crate" in argv and argv[argv.index("--sysroot") + 1] == "/sysroot"
    graph = read(out, "graph.json")
    assert {f["identity"]: f["raw_call_depth"] for f in graph["functions"]} == {"my_crate::main": 0, "my_crate::f": 1}
    assert graph["raw_instances"] == MIR_RAW["instances"]
    assert read(out, "status.json")["ok"] is True
    assert read(out, "items.json")[0]["key"] == "::main"
    assert seen == {"path": project, "root": "src/main.rs", "crate": "my_crate"}


def test_mir_probe_failure_writes_error_status(tmp_path, monkeypatch, rust_project):
    project, _ = rust_project
    monkeypatch.setattr(cg.subprocess, "run", FakeSubprocess({"rustc": rustc, "mir-probe": lambda a, e: (101, "", "ICE here")}))
    out = tmp_path / "out"
    assert cg.main(["mir", "--project", str(project), "--out", str(out)]) == 1
    status = read(out, "status.json")
    assert status["ok"] is False and "mir-probe failed (101)" in status["error"] and "ICE here" in status["error"]
    assert not (out / "graph.json").exists()


@pytest.mark.parametrize(
    "instances,expected",
    [
        ([{"instance_identity": "i1", "def_path": "c::main"}, {"instance_identity": "i2", "def_path": "c::f"}], "i1"),
        ([{"instance_identity": "i1", "def_path": "main"}], "i1"),
        # a crate-local fn reached through a module path also counts
        ([{"instance_identity": "i1", "def_path": "c::bin::main", "defining_crate": "c"},
          {"instance_identity": "i2", "def_path": "dep::main", "defining_crate": "dep"}], "i1"),
    ],
)
def test_mir_entry_selection(instances, expected):
    assert cg._mir_entry({"instances": instances}, "c") == expected


def test_mir_entry_prefers_crate_root_main_over_submodule_main():
    instances = [{"instance_identity": "i1", "def_path": "c::main"},
                 {"instance_identity": "i2", "def_path": "c::cli::main", "defining_crate": "c"}]
    assert cg._mir_entry({"instances": instances}, "c") == "i1"


@pytest.mark.parametrize("instances", [
    [],
    [{"instance_identity": "i1", "def_path": "c::a::main", "defining_crate": "c"},
     {"instance_identity": "i2", "def_path": "c::cli::main", "defining_crate": "c"}],
])
def test_mir_entry_requires_unique_main(instances):
    with pytest.raises(SystemExit, match="unique main"):
        cg._mir_entry({"instances": instances}, "c")


# ---------------------------------------------------------------- rupta


def test_rupta_dispatch_parses_exports(tmp_path, monkeypatch, rust_project):
    project, _ = rust_project

    def pta(argv, env):
        assert env["RUSTUP_TOOLCHAIN"] == "nightly-2024-02-03" and env["LD_LIBRARY_PATH"] == "/sysroot/lib"
        assert argv[argv.index("--pta-type") + 1] == "cs"
        assert argv[argv.index("--context-depth") + 1] == "1"
        for name in ("graph.dot", "mir.txt", "dynamic.txt"):
            flag = {"graph.dot": "--dump-call-graph", "mir.txt": "--dump-mir", "dynamic.txt": "--dump-dyn-calls"}[name]
            shutil.copyfile(RUPTA_TOY / name, argv[argv.index(flag) + 1])
        return 0, "", ""

    monkeypatch.setattr(cg.subprocess, "run", FakeSubprocess({"rustc": rustc, "pta": pta}))
    out = tmp_path / "out"
    assert cg.main(["rupta", "--project", str(project), "--out", str(out), "--pta-type", "cs",
                    "--source", "src/main.rs", "--crate-name", "rt"]) == 0
    graph = read(out, "graph.json")
    assert graph["analysis_status"] == "partial_export" and graph["pointer_analysis"] == "cs"
    assert graph["entry_point"]["resolved_identity"] == "rt::main"
    assert read(out, "status.json") == {"ok": True, "analysis_status": "partial_export", "failures": []}


def test_rupta_pta_failure(tmp_path, monkeypatch, rust_project):
    project, _ = rust_project
    fake = FakeSubprocess({"rustc": rustc, "pta": lambda a, e: (0, "", "no graph written")})
    monkeypatch.setattr(cg.subprocess, "run", fake)
    out = tmp_path / "out"
    assert cg.main(["rupta", "--project", str(project), "--out", str(out)]) == 1
    assert "pta failed (0)" in read(out, "status.json")["error"]
    assert "--context-depth" not in fake.calls[1][0]  # default ander mode


def test_rupta_entry_selection():
    fns = lambda *names: {"functions": [{"identity": n} for n in names]}
    assert cg._rupta_entry(fns("rt::main", "rt::domain", "rt::f")) == "rt::main"
    with pytest.raises(SystemExit, match="unique main"):
        cg._rupta_entry(fns("rt::f"))
    with pytest.raises(SystemExit, match="unique main"):
        cg._rupta_entry(fns("rt::main", "dep::main"))
    assert cg._rupta_entry(fns("rt::main", "rt::cli::main")) == "rt::main"


def test_rust_sources_resolution(tmp_path):
    class Args:
        source, crate_name = [], None
    project = tmp_path / "my-crate"
    (project / "src").mkdir(parents=True)
    Args.project = str(project)
    with pytest.raises(SystemExit, match="src/main.rs"):
        cg._rust_sources(Args)
    (project / "src" / "main.rs").write_text("")
    assert cg._rust_sources(Args) == (project / "src" / "main.rs", "my_crate")
    Args.source, Args.crate_name = ["bin/tool.rs"], "explicit"
    assert cg._rust_sources(Args) == (project / "bin" / "tool.rs", "explicit")


def test_missing_rust_main_reported_in_status(tmp_path):
    project = tmp_path / "empty"
    project.mkdir()
    out = tmp_path / "out"
    assert cg.main(["mir", "--project", str(project), "--out", str(out)]) == 1
    assert read(out, "status.json") == {"ok": False, "error": "cannot find src/main.rs; pass --source"}


def test_analyzer_exception_still_writes_status(tmp_path, monkeypatch):
    """An analyzer rejecting its own output (e.g. no `main` in the SVF graph) must not crash without a status."""
    monkeypatch.setattr(svf_backend, "inventory_toolchain", lambda helper=None: {})
    monkeypatch.setattr(svf_backend, "build_bitcode", lambda *a, **k: None)

    def reject(*a, **k):
        raise svf_backend.SemanticCallgraphError("helper graph has no main")

    monkeypatch.setattr(svf_backend, "analyze_build", reject)
    out = tmp_path / "out"
    assert cg.main(["svf", "--project", "/p", "--out", str(out)]) == 1
    status = read(out, "status.json")
    assert status["ok"] is False and "SemanticCallgraphError: helper graph has no main" in status["error"]
    assert not (out / "graph.json").exists()


def test_svf_large_program_options_reach_the_analyzer(tmp_path, monkeypatch):
    from src.callgraph import svf as host_svf
    (tmp_path / "a.c").write_text("")
    (tmp_path / "sources.json").write_text('[{"file": "a.c", "flags": ["-Iinc"]}]')
    captured, seen = {}, {}
    monkeypatch.setattr(host_svf, "run_extractor",
                        lambda backend, project, config, extra, keep_dir=None: captured.update(extra=list(extra)) or {})
    monkeypatch.setattr(host_svf, "normalize_svf", lambda graph: graph)
    host_svf.SVFBackend().build(project=None, config={
        "build": {"sources": "sources.json"},
        "callgraph": {"options": {"unpad_globals": True, "extra_edges": [["a.c::f", "a.c::g"]]}}})
    monkeypatch.setattr(svf_backend, "inventory_toolchain", lambda helper=None: {})
    monkeypatch.setattr(svf_backend, "build_bitcode", lambda *a, **k: seen.update(k) or "built")
    monkeypatch.setattr(svf_backend, "unpad_globals", lambda build, inventory: build + "+unpadded")
    monkeypatch.setattr(svf_backend, "analyze_build", lambda build, **k: seen.update(k, build=build) or {"analysis_status": "success"})
    assert cg.main(["svf", "--project", str(tmp_path), "--out", str(tmp_path / "o"), *captured["extra"]]) == 0
    assert seen["source_flags"] == {"a.c": ("-Iinc",)} and seen["build"] == "built+unpadded"
    assert seen["extra_edges"] == [["a.c::f", "a.c::g"]]
