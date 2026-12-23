"""SVF backend: helper-output validation, BFS depth, build/analyze statuses.

No real clang/SVF: subprocess calls go through ``svf_backend._run``, which is
monkeypatched with a fake that records commands and returns canned results.
"""

from __future__ import annotations

import json
import subprocess
from pathlib import Path

import pytest

from src.analyzers import svf_backend as sb
from src.analyzers.svf_backend import SemanticCallgraphError, finalize_semantic_graph


def fn(identity, name=None, **extra):
    return {"identity": identity, "name": name or identity.split("::")[-1], **extra}


def direct(caller, callee, line=1):
    return {"caller": caller, "callee": callee, "edge_type": "direct",
            "callsite": {"source_file": "m.c", "line": line, "column": 1}}


def indirect(caller, callee, targets, line=1):
    return {"caller": caller, "callee": callee, "edge_type": "indirect_resolved",
            "callsite": {"source_file": "m.c", "line": line, "column": 1},
            "indirect_target_set": sorted(targets), "indirect_target_count": len(targets)}


def by_name(graph):
    return {f["identity"]: f for f in graph["functions"]}


# ---------------------------------------------------------------- finalize


def test_bfs_shortest_depths_unreachable_and_cycles():
    raw = {
        "functions": [fn("m.c::main", "main"), fn("m.c::a"), fn("m.c::b"), fn("m.c::c"), fn("m.c::dead")],
        "call_edges": [
            direct("m.c::main", "m.c::a", 1),
            direct("m.c::a", "m.c::b", 2),
            direct("m.c::b", "m.c::c", 3),
            direct("m.c::main", "m.c::c", 4),   # shortcut: c is depth 1, not 3
            direct("m.c::c", "m.c::main", 5),   # cycle back to entry
            direct("m.c::dead", "m.c::a", 6),   # caller unreachable
        ],
    }
    g = finalize_semantic_graph(raw, entry_point="main")
    f = by_name(g)
    assert g["analysis_status"] == "success"
    assert g["entry_point"] == {"configured": "main", "resolved_identity": "m.c::main"}
    assert {k: v["raw_call_depth"] for k, v in f.items()} == {
        "m.c::main": 0, "m.c::a": 1, "m.c::b": 2, "m.c::c": 1, "m.c::dead": None}
    assert f["m.c::dead"]["reachable_from_entry"] is False
    assert f["m.c::dead"]["semantic_status"] == "unreachable_in_semantic_graph"
    assert f["m.c::dead"]["shortest_call_path"] == {"function_identities": None, "edges": None}
    assert f["m.c::b"]["shortest_call_path"]["function_identities"] == ["m.c::main", "m.c::a", "m.c::b"]
    assert f["m.c::main"]["semantic_status"] == "resolved_direct_only"
    # direct edges get their indirect fields nulled and default analysis labels
    assert all(e["indirect_target_count"] is None and e["pointer_analysis_backend"] == "SVF" for e in g["call_edges"])
    # output is ordered independently of input order
    raw2 = dict(raw, functions=list(reversed(raw["functions"])), call_edges=list(reversed(raw["call_edges"])))
    assert sb.stable_json(finalize_semantic_graph(raw2, entry_point="main")) == sb.stable_json(g)


def test_indirect_edges_and_path_status():
    raw = {
        "functions": [fn("main"), fn("one"), fn("two"), fn("three"), fn("leaf")],
        "call_edges": [
            indirect("main", "one", ["one"], 1),
            indirect("main", "two", ["three", "two"], 2),
            indirect("main", "three", ["three", "two"], 2),
            direct("one", "leaf", 3),
        ],
    }
    f = by_name(finalize_semantic_graph(raw, entry_point="main"))
    assert f["one"]["raw_call_depth"] == 1
    assert f["one"]["semantic_status"] == "resolved_with_indirect_edges"
    assert f["two"]["semantic_status"] == "resolved_indirect_multi_target"
    assert f["leaf"]["raw_call_depth"] == 2
    assert f["leaf"]["semantic_status"] == "resolved_with_indirect_edges"


def test_entry_matched_by_identity_and_extra_sections_sorted():
    raw = {
        "functions": [fn("m.c::main#llvm=main", "main"), fn("x")],
        "call_edges": [],
        "external_calls": [{"caller": "m.c::main#llvm=main", "callee_name": "puts"},
                           {"caller": "m.c::main#llvm=main", "callee_name": "printf"}],
        "unresolved_indirect_callsites": [{"caller": "x", "callsite": {"line": 9}},
                                          {"caller": "x", "callsite": {"line": 2}}],
    }
    g = finalize_semantic_graph(raw, entry_point="m.c::main#llvm=main")
    assert g["entry_point"]["resolved_identity"] == "m.c::main#llvm=main"
    assert [r["callee_name"] for r in g["external_calls"]] == ["printf", "puts"]
    assert [r["callsite"]["line"] for r in g["unresolved_indirect_callsites"]] == [2, 9]
    assert by_name(g)["x"]["reachable_from_entry"] is False


@pytest.mark.parametrize(
    "raw,match",
    [
        ({}, "unique nonempty"),
        ({"functions": [fn("main"), fn("main")]}, "unique nonempty"),
        ({"functions": [{"identity": "", "name": "main"}]}, "unique nonempty"),
        ({"functions": [fn("f")]}, "not_found"),
        ({"functions": [fn("a.c::main", "main"), fn("b.c::main", "main")]}, "ambiguous"),
        ({"functions": [fn("main"), fn("f")],
          "call_edges": [{"caller": "main", "callee": "f", "edge_type": "syntactic"}]}, "invalid edge type"),
        ({"functions": [fn("main")], "call_edges": [direct("main", "ghost")]}, "unknown function"),
        ({"functions": [fn("main"), fn("f")],
          "call_edges": [dict(indirect("main", "f", ["f"]), indirect_target_count=0)]}, "positive"),
        ({"functions": [fn("main"), fn("f")],
          "call_edges": [dict(indirect("main", "f", ["f"]), indirect_target_set=None)]}, "structured"),
        ({"functions": [fn("main"), fn("f"), fn("g")],
          "call_edges": [dict(indirect("main", "f", ["f", "g"]), indirect_target_set=["g", "f"])]}, "sorted"),
        ({"functions": [fn("main"), fn("f"), fn("g")],
          "call_edges": [dict(indirect("main", "f", ["f", "g"]), indirect_target_count=3)]}, "cardinality"),
        ({"functions": [fn("main"), fn("f"), fn("g")],
          "call_edges": [indirect("main", "f", ["g"])]}, "absent"),
    ],
)
def test_malformed_helper_output_is_rejected(raw, match):
    with pytest.raises(SemanticCallgraphError, match=match):
        finalize_semantic_graph(raw, entry_point="main")


def test_definition_inventory_detects_dropped_definitions():
    ir = "\n".join([
        'define dso_local i32 @main() #0 !dbg !10 {',
        'define internal void @"helper.1"(ptr %0) #0 !dbg !20 {',
        'define void @no_debug() #0 {',          # no debug info: ignored
        'declare i32 @puts(ptr)',
    ])
    ok = sb.validate_definition_inventory(ir, {"functions": [{"llvm_symbol": "main"}, {"llvm_symbol": "helper.1"}]})
    assert ok["expected_debug_definitions"] == 2 and ok["missing"] == []
    with pytest.raises(SemanticCallgraphError, match="helper.1"):
        sb.validate_definition_inventory(ir, {"functions": [{"llvm_symbol": "main"}]})


# ---------------------------------------------------------------- fake tools


class FakeRun:
    """Stand-in for svf_backend._run; dispatches on the command's tool name."""

    def __init__(self, handlers):
        self.handlers = handlers
        self.calls = []

    def __call__(self, command, *, cwd=None):
        command = list(command)
        self.calls.append(command)
        tool = Path(command[0]).name
        rc, out, err = self.handlers.get(tool, (0, "", ""))(command) if callable(self.handlers.get(tool)) \
            else self.handlers.get(tool, (0, "", ""))
        return subprocess.CompletedProcess(command, rc, out, err)


def compile_ok(command):
    if "-dumpmachine" in command:
        return 0, "x86_64-pc-linux-gnu\n", ""
    out = Path(command[command.index("-o") + 1])
    out.write_bytes(b"BC" + command[command.index("-c") + 1].encode())
    return 0, "", ""


def link_ok(command):
    Path(command[command.index("-o") + 1]).write_bytes(b"LINKED")
    return 0, "", ""


INVENTORY = {"tools": {
    "clang": {"path": "/usr/bin/clang", "version": "clang version 18.1.3"},
    "llvm-link": {"path": "/usr/bin/llvm-link", "version": "LLVM version 18.1.3"},
    "semantic-callgraph-svf": {"path": "/opt/helper", "version": "SVF 3.0"},
}}


@pytest.fixture
def csrc(tmp_path):
    root = tmp_path / "proj"
    (root / "sub").mkdir(parents=True)
    (root / "main.c").write_text("int main(void){return 0;}\n")
    (root / "sub" / "util.c").write_text("void u(void){}\n")
    (root / "notes.txt").write_text("x")
    return root


def test_build_bitcode_compiles_links_and_scrubs_paths(csrc, tmp_path, monkeypatch):
    fake = FakeRun({"clang": compile_ok, "llvm-link": link_ok})
    monkeypatch.setattr(sb, "_run", fake)
    out = tmp_path / "bc"
    res = sb.build_bitcode(csrc, ["main.c", "sub\\util.c"], out, compile_flags=["-DX=1"], inventory=INVENTORY)
    assert res.status == "success"
    assert res.linked_bitcode == out / "linked.bc" and res.linked_bitcode.read_bytes() == b"LINKED"
    assert [s["path"] for s in res.source_files] == ["main.c", "sub/util.c"]
    assert [b["path"] for b in res.bitcode_files] == ["tu-0000.bc", "tu-0001.bc", "linked.bc"]
    assert res.target_triple == "x86_64-pc-linux-gnu"
    first = res.build_commands[0]
    assert "-std=gnu11" in first and "-DX=1" in first
    assert "$SOURCE_ROOT/main.c" in first and "$OUTPUT_ROOT/tu-0000.bc" in first
    assert not any(str(csrc) in arg or str(out) in arg for cmd in res.build_commands for arg in cmd)
    assert res.build_commands[-1][0] == "/usr/bin/llvm-link"


def test_build_bitcode_single_tu_copies_module(csrc, tmp_path, monkeypatch):
    monkeypatch.setattr(sb, "_run", FakeRun({"clang": compile_ok}))
    inv = {"tools": {"clang": INVENTORY["tools"]["clang"]}}  # no llvm-link needed for one TU
    res = sb.build_bitcode(csrc, ["main.c"], tmp_path / "bc", inventory=inv)
    assert res.status == "success" and res.linked_bitcode.read_bytes() == b"BC" + str(csrc / "main.c").encode()
    assert len(res.build_commands) == 1


@pytest.mark.parametrize("bad", ["../escape.c", "/etc/passwd.c", "C:\\x.c", "notes.txt", "missing.c", ""])
def test_build_bitcode_rejects_unsafe_or_non_c_sources(csrc, tmp_path, bad):
    (tmp_path / "escape.c").write_text("")
    with pytest.raises(SemanticCallgraphError):
        sb.build_bitcode(csrc, [bad], tmp_path / "bc", inventory=INVENTORY)


def test_build_bitcode_requires_a_source(csrc, tmp_path):
    with pytest.raises(SemanticCallgraphError, match="at least one"):
        sb.build_bitcode(csrc, [], tmp_path / "bc", inventory=INVENTORY)


def test_build_bitcode_failure_statuses(csrc, tmp_path, monkeypatch):
    # missing tools
    res = sb.build_bitcode(csrc, ["main.c", "sub/util.c"], tmp_path / "a",
                           inventory={"tools": {"clang": INVENTORY["tools"]["clang"]}})
    assert res.status == "build_or_ir_unavailable" and res.diagnostics[0]["missing_tools"] == ["llvm-link"]
    res = sb.build_bitcode(csrc, ["main.c"], tmp_path / "b", inventory={"tools": {}})
    assert res.diagnostics[0]["missing_tools"] == ["clang"] and res.linked_bitcode is None

    # clang compile error stops at the failing TU
    def clang_fail(command):
        if "-dumpmachine" in command:
            return 0, "triple\n", ""
        return 1, "", "main.c:1: error: boom"
    monkeypatch.setattr(sb, "_run", FakeRun({"clang": clang_fail}))
    res = sb.build_bitcode(csrc, ["main.c", "sub/util.c"], tmp_path / "c", inventory=INVENTORY)
    assert res.status == "build_or_ir_unavailable" and res.linked_bitcode is None
    assert res.diagnostics[0]["stage"] == "clang" and res.diagnostics[0]["source_file"] == "main.c"
    assert len(res.build_commands) == 1

    # link error
    monkeypatch.setattr(sb, "_run", FakeRun({"clang": compile_ok, "llvm-link": (1, "", "link boom")}))
    res = sb.build_bitcode(csrc, ["main.c", "sub/util.c"], tmp_path / "d", inventory=INVENTORY)
    assert res.status == "build_or_ir_unavailable"
    assert res.diagnostics[0]["stage"] == "llvm-link"
    assert [b["path"] for b in res.bitcode_files] == ["tu-0000.bc", "tu-0001.bc"]


# ---------------------------------------------------------------- analyze_build


HELPER_OUTPUT = {
    "functions": [fn("main.c::main", "main"), fn("main.c::f"), fn("main.c::g")],
    "call_edges": [direct("main.c::main", "main.c::f"), direct("main.c::f", "main.c::g")],
}


def _build(tmp_path, status="success"):
    linked = tmp_path / "linked.bc"
    linked.write_bytes(b"")
    return sb.BuildResult(status, linked if status == "success" else None,
                          ({"path": "main.c", "sha256": "0"},), (("clang", "-c"),), (),
                          ({"stage": "clang"},) if status != "success" else (), "triple")


@pytest.fixture
def no_git(monkeypatch):
    monkeypatch.setattr(sb, "_repository_state", lambda: {"commit": None})


def test_analyze_build_success_runs_helper_with_options(tmp_path, monkeypatch, no_git):
    fake = FakeRun({"helper": (0, json.dumps(HELPER_OUTPUT), "")})
    monkeypatch.setattr(sb, "_run", fake)
    g = sb.analyze_build(_build(tmp_path), entry_point="main", inventory=INVENTORY,
                         svf_options=("-stat=false", "-extapi=/x"))
    assert fake.calls == [["/opt/helper", "-stat=false", "-extapi=/x", str(tmp_path / "linked.bc")]]
    assert g["analysis_status"] == "success"
    assert {f["identity"]: f["raw_call_depth"] for f in g["functions"]} == {
        "main.c::f": 1, "main.c::g": 2, "main.c::main": 0}
    assert g["clang_version"] == "clang version 18.1.3"
    assert g["llvm_version"] == "LLVM version 18.1.3" and g["svf_version"] == "SVF 3.0"
    assert g["source_files"] == [{"path": "main.c", "sha256": "0"}]
    assert g["build_commands"] == [["clang", "-c"]]


@pytest.mark.parametrize(
    "build_status,inventory,helper_result,status,check",
    [
        ("failed", INVENTORY, None, "build_or_ir_unavailable", lambda f: f[0]["stage"] == "clang"),
        ("success", {"tools": {"clang": {"path": "c"}}}, None, "analysis_failure",
         lambda f: f[0]["reason"] == "svf_unavailable"),
        ("success", INVENTORY, (139, "", "segfault"), "analysis_failure",
         lambda f: f[0]["returncode"] == 139 and f[0]["stderr"] == "segfault"),
        ("success", INVENTORY, (0, "not json{", ""), "analysis_failure",
         lambda f: f[0]["reason"] == "invalid_helper_json"),
    ],
)
def test_analyze_build_failure_statuses(tmp_path, monkeypatch, no_git, build_status, inventory, helper_result, status, check):
    monkeypatch.setattr(sb, "_run", FakeRun({"helper": helper_result or (0, "", "")}))
    g = sb.analyze_build(_build(tmp_path, build_status), entry_point="main", inventory=inventory)
    assert g["analysis_status"] == status
    assert g["functions"] == [] and g["call_edges"] == []
    assert g["entry_point"] == {"configured": "main", "resolved_identity": None}
    assert check(g["failures"])


def test_analyze_build_raises_on_valid_json_without_main(tmp_path, monkeypatch, no_git):
    # Documented current behaviour: structurally-invalid helper output (here: no
    # main) raises instead of becoming an "analysis_failure" status document.
    raw = {"functions": [fn("main.c::f")], "call_edges": []}
    monkeypatch.setattr(sb, "_run", FakeRun({"helper": (0, json.dumps(raw), "")}))
    with pytest.raises(SemanticCallgraphError, match="not_found"):
        sb.analyze_build(_build(tmp_path), entry_point="main", inventory=INVENTORY)


# ---------------------------------------------------------------- toolchain inventory


def test_inventory_toolchain_finds_versioned_siblings(tmp_path, monkeypatch):
    bindir = tmp_path / "bin"
    bindir.mkdir()
    for name in ("clang-18", "llvm-link-18", "llvm-dis-18", "opt-18", "helper"):
        p = bindir / name
        p.write_text("#!/bin/sh\n")
        p.chmod(0o755)
    which = {"clang": str(bindir / "clang-18")}
    monkeypatch.setattr(sb.shutil, "which", lambda name: which.get(name))

    def versions(command):
        tool = Path(command[0]).name
        if tool == "helper":
            return 1, "", "unknown option"
        if tool.startswith("clang"):
            return 0, "Ubuntu clang version 18.1.3\n", ""
        return 0, "LLVM version 18.1.8\n", ""
    monkeypatch.setattr(sb, "_run", FakeRun({n: versions for n in ("clang-18", "llvm-link-18", "llvm-dis-18", "opt-18", "helper")}))
    monkeypatch.setattr(sb, "_repository_local_svf_version", lambda path: None)

    inv = sb.inventory_toolchain(helper=bindir / "helper")
    tools = inv["tools"]
    assert tools["llvm-link"]["path"] == str(bindir / "llvm-link-18")
    assert tools["opt"]["available"] and tools["SVF"]["available"] is False
    assert tools["semantic-callgraph-svf"]["path"] == str(bindir / "helper")
    assert tools["semantic-callgraph-svf"]["version"] is None
    assert inv["clang_llvm_major_compatible"] is True
    assert inv["svf_available"] is True

    # Mismatched LLVM major is flagged as incompatible.
    monkeypatch.setattr(sb, "_run", FakeRun({n: (0, "LLVM version 17.0.0", "") for n in ("llvm-link-18", "llvm-dis-18", "opt-18")}
                                            | {"clang-18": (0, "clang version 18.1.3", "")}))
    assert sb.inventory_toolchain(helper=bindir / "helper")["clang_llvm_major_compatible"] is False


def test_inventory_toolchain_without_tools(monkeypatch):
    monkeypatch.setattr(sb.shutil, "which", lambda name: None)
    inv = sb.inventory_toolchain()
    assert inv["svf_available"] is False
    assert inv["svf_compatibility"] == "not_testable_svf_unavailable"
    assert inv["clang_llvm_major_compatible"] is False
    assert all(t["path"] is None for t in inv["tools"].values())


def test_repository_local_svf_version(tmp_path, monkeypatch):
    root = tmp_path / "SVF"
    (root / ".git").mkdir(parents=True)
    (root / "CMakeLists.txt").write_text("project(SVF VERSION 3.1 LANGUAGES CXX)\n")
    helper = root / "build" / "bin" / "helper"
    helper.parent.mkdir(parents=True)
    helper.write_text("")
    monkeypatch.setattr(sb, "_run", FakeRun({"git": (0, "abc123\n", "")}))
    assert sb._repository_local_svf_version(str(helper)) == "SVF 3.1 (commit abc123)"
    assert sb._repository_local_svf_version(None) is None


# ---------------------------------------------------------------- declared edges, padding, per-file flags
def test_declared_edges_reach_a_thread_entry_and_are_labelled():
    raw = {"functions": [fn("main"), fn("spawn"), fn("task"), fn("work")], "call_edges": [direct("main", "spawn"), direct("task", "work")]}
    before = by_name(sb.finalize_semantic_graph(raw, entry_point="main"))
    assert before["task"]["raw_call_depth"] is None
    raw["call_edges"] += sb.declared_edges(raw, [["spawn", "task"]])
    after = by_name(sb.finalize_semantic_graph(raw, entry_point="main"))
    assert (after["task"]["raw_call_depth"], after["work"]["raw_call_depth"]) == (2, 3)
    assert after["work"]["semantic_status"] == "includes_declared_edges" and after["spawn"]["semantic_status"] == "resolved_direct_only"


def test_declared_edge_to_an_unknown_function_is_an_error():
    with pytest.raises(sb.SemanticCallgraphError, match="'gone' matches 0 functions"):
        sb.declared_edges({"functions": [fn("main")]}, [["main", "gone"]])


def test_unpad_ir_drops_only_matched_alignment_padding():
    padded = '@G = dso_local constant { ptr, i32, [4 x i8], ptr } { ptr @f, i32 1, [4 x i8] zeroinitializer, ptr @g }, align 8\n'
    text = '@S = constant { i8, [4 x i8], ptr } { i8 1, [4 x i8] c"abcd", ptr @g }, align 8\n'  # a real char array
    mixed = '@M = constant { i32, [4 x i8], ptr, [4 x i8] } { i32 1, [4 x i8] zeroinitializer, ptr @g, [4 x i8] c"abcd" }\n'
    named = "@N = constant %struct.T { ptr @f, i32 1, ptr @g }, align 8\n"
    out, changed = sb.unpad_ir(padded + text + mixed + named)
    assert changed == 1
    assert out == '@G = dso_local constant { ptr, i32, ptr } { ptr @f, i32 1, ptr @g }, align 8\n' + text + mixed + named


def test_unpad_ir_handles_an_array_of_structs_with_a_zero_last_element():
    # The element type is spelled once more than there are padded values (a NULL-terminated table).
    table = ('@T = constant [2 x { i32, [4 x i8], ptr }] [{ i32, [4 x i8], ptr } { i32 1, [4 x i8] zeroinitializer, ptr @f }, '
             '{ i32, [4 x i8], ptr } zeroinitializer], align 8\n')
    assert sb.unpad_ir(table) == ('@T = constant [2 x { i32, ptr }] [{ i32, ptr } { i32 1, ptr @f }, { i32, ptr } zeroinitializer], align 8\n', 1)


def test_build_bitcode_adds_each_files_own_flags(csrc, tmp_path, monkeypatch):
    commands = []

    def run(command, cwd=None):
        commands.append(list(command))
        if "-o" in command:
            Path(command[command.index("-o") + 1]).write_bytes(b"BC")
        return subprocess.CompletedProcess(command, 0, "", "")

    monkeypatch.setattr(sb, "_run", run)
    names = ["main.c", "sub/util.c"]
    tools = {"tools": {n: {"path": f"/bin/{n}", "version": None} for n in ("clang", "llvm-link")}}
    build = sb.build_bitcode(csrc, names, tmp_path / "bc", compile_flags=["-DALL"], inventory=tools, source_flags={names[0]: ("-DONE",)})
    first, second = [c for c in commands if "-c" in c]
    assert build.status == "success" and "-DONE" in first and "-DONE" not in second and "-DALL" in first and "-DALL" in second
