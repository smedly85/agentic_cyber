"""Rust analyzers: RUPTA DOT/MIR/dynamic-call adapter and the MIR-driver graph."""

from __future__ import annotations

import shutil
from pathlib import Path

import pytest

from src.analyzers import mir_graph, rupta_adapter
from src.analyzers.svf_backend import SemanticCallgraphError
from src.callgraph.rupta import normalize_rupta

RUPTA_TOY = Path(__file__).resolve().parents[1] / "fixtures" / "analyzers" / "rupta_toy"


def depths(graph):
    return {f["identity"]: f["raw_call_depth"] for f in graph["functions"]}


# ---------------------------------------------------------------- RUPTA


@pytest.fixture
def rupta_dir(tmp_path):
    out = tmp_path / "rupta"
    shutil.copytree(RUPTA_TOY, out)
    return out


def test_rupta_parse_classifies_edges_and_inventories(rupta_dir):
    raw = rupta_adapter.parse(rupta_dir, "ander")
    edges = {(e["caller"], e["callee"]): e for e in raw["call_edges"]}
    assert edges[("rt::main", "rt::apply<Neg>")]["edge_type"] == "direct"
    ptr = edges[("rt::main", "rt::double")]
    assert ptr["edge_type"] == "indirect_resolved"
    # duplicate dynamic targets are de-duplicated and sorted
    assert ptr["indirect_target_set"] == ["rt::double", "rt::triple"] and ptr["indirect_target_count"] == 2
    assert raw["unknown_edges"] == []
    # pointer call without a DOT edge -> unresolved; static call without one -> omitted
    assert [(u["caller"], u["callsite"]["mir_location"]) for u in raw["unresolved_indirect_callsites"]] == [("rt::main", "bb3[0]")]
    omitted = [(o["caller"], o["evidence"]["operand"]) for o in raw["omitted_static_calls"]]
    assert omitted == [("rt::apply<Neg>", "core::fmt::print")]
    assert [d["mir_location"] for d in raw["drop_terminators"]] == ["bb2[0]"]
    # CTFE body appended after the runtime body is ignored
    assert set(raw["body_inventory"]["rt::apply<Neg>"]["calls"]) == {"bb0[0]", "bb1[0]"}
    fns = {f["identity"]: f for f in raw["functions"]}
    assert fns["std::extern_thing"]["body_available"] is False
    assert fns["std::extern_thing"]["present_in_dot"] is False
    assert fns["rt::main"]["body_available"] is True


def test_rupta_finalize_depths_and_status(rupta_dir):
    graph = rupta_adapter.finalize(rupta_adapter.parse(rupta_dir, "cs"), "rt::main")
    assert graph["analysis_status"] == "partial_export"
    assert graph["analysis_backend"] == "rupta_mir" and graph["pointer_analysis"] == "cs"
    assert depths(graph) == {
        "rt::main": 0, "rt::apply<Neg>": 1, "rt::double": 1, "rt::triple": 1,
        "rt::leaf": 2, "rt::unused": None, "std::extern_thing": None,
    }
    by = {f["identity"]: f for f in graph["functions"]}
    assert by["rt::triple"]["semantic_status"] == "resolved_indirect_multi_target"
    assert by["rt::leaf"]["semantic_status"] == "resolved_direct_only"
    # normalized() is deterministic JSON
    assert rupta_adapter.normalized(graph) == rupta_adapter.normalized(dict(reversed(list(graph.items()))))

    # Host-side collapse onto source items (generic instance -> source fn).
    items = [
        {"key": "::main", "name": "main", "file": "src/main.rs", "line": 20, "parent_kind": "module"},
        {"key": "::apply", "name": "apply", "file": "src/main.rs", "line": 5, "parent_kind": "module"},
        {"key": "::leaf", "name": "leaf", "file": "src/main.rs", "line": 1, "parent_kind": "module"},
        {"key": "::unused", "name": "unused", "file": "src/main.rs", "line": 9, "parent_kind": "module"},
    ]
    cg = normalize_rupta(graph, items, "rt")
    assert {f.name: f.depth for f in cg.functions} == {"main": 0, "apply": 1, "leaf": 2, "unused": None}


def _rewrite(path, old, new):
    path.write_text(path.read_text().replace(old, new))


@pytest.mark.parametrize(
    "file,old,new,match",
    [
        ("graph.dot", '    5 [ label = "rt::leaf" ]', '    5 [ label = "rt::leaf" ]\n    5 [ label = "rt::x" ]', "duplicate DOT node"),
        ("graph.dot", '    5 [ label = "rt::leaf" ]', '    5 [ label = "rt::main" ]', "colliding DOT"),
        ("graph.dot", "}", "garbage\n}", "unparsed DOT"),
        ("mir.txt", '[FuncId(5) - "rt::leaf"]', '[FuncId(5) - "rt::main"]', "colliding MIR"),
        ("dynamic.txt", "bb1[1], callee:", "bb1, callee:", "unparsed dynamic callsite"),
        ("dynamic.txt", '\t\t"rt::triple"\n', '\t\t"rt::triple"\n\t\t"rt::leaf"\n', "differs from DOT"),
        ("dynamic.txt", '\t\t"rt::triple"\n', "", "absent from dynamic"),
        ("dynamic.txt", "#FnPtr callsites:\n", "#FnPtr callsites:\nstray\n", "unparsed dynamic output"),
        ("dynamic.txt", "#FnPtr callsites:\n\tcallsite", "#FnPtr callsites:\n\t\t\"x\"\n\tcallsite", "target without callsite"),
    ],
)
def test_rupta_parse_rejects_malformed_exports(rupta_dir, file, old, new, match):
    _rewrite(rupta_dir / file, old, new)
    with pytest.raises(ValueError, match=match):
        rupta_adapter.parse(rupta_dir, "ander")


def test_rupta_duplicate_dynamic_callsite_rejected():
    text = '#FnPtr:\n\tcallsite: "a", bb0[0], callee:\n\tcallsite: "a", bb0[0], callee:\n'
    with pytest.raises(ValueError, match="duplicate dynamic"):
        rupta_adapter.read_dynamic(text)


def test_rupta_unknown_edge_blocks_finalization(rupta_dir):
    # DOT edge at a location that is neither a static call in the MIR nor a
    # dynamic callsite: kind stays "unknown" rather than becoming direct.
    _rewrite(rupta_dir / "graph.dot", "}", '    0 -> 4 [ label = "bb9[9]" ]\n}')
    raw = rupta_adapter.parse(rupta_dir, "ander")
    assert [(e["caller"], e["callee"]) for e in raw["unknown_edges"]] == [("rt::main", "rt::unused")]
    with pytest.raises(ValueError, match="unknown edge kinds"):
        rupta_adapter.finalize(raw, "rt::main")


# ---------------------------------------------------------------- MIR driver graph


def inst(identity, calls=(), crate="toy", line=1, **extra):
    return {"instance_identity": identity, "def_path": identity.split("<")[0], "defining_crate": crate,
            "source": f"src/main.rs:{line}:1: {line}:9", "body_availability": "available",
            "calls": list(calls), **extra}


def call(status, target=None, block="bb0", **extra):
    row = {"status": status, "block": block, **extra}
    if target is not None:
        row["target"] = target
    return row


MIR_RAW = {"instances": [
    inst("toy::main", [
        call("resolved_instance", "toy::apply::<A>", "bb0"),
        call("resolved_instance", "toy::apply::<B>", "bb1"),
        call("unresolved_function_pointer", block="bb2", callee_value={"function": "toy::cb"}),
        call("unresolved_function_pointer", block="bb3", callee_value={"local": "_4"}, dyn_candidates=["a", "b"]),
        call("drop_instance", "core::ptr::drop_in_place::<Vec<u8>>", "bb4"),
    ], line=30),
    inst("toy::apply::<A>", [call("resolved_instance", "toy::leaf", "bb0")], line=10),
    inst("toy::apply::<B>", [], line=10),
    inst("toy::leaf", [], line=3),
    inst("toy::cb", [], line=5),
    inst("toy::dead", [call("resolved_instance", "toy::leaf")], line=7),
    inst("core::ptr::drop_in_place::<Vec<u8>>", [], crate="core", body_availability="external body"),
]}


def test_mir_graph_build_depths_and_boundaries():
    graph = mir_graph.build(MIR_RAW, "toy::main")
    assert graph["analysis_backend"] == mir_graph.IDENTITY and graph["pointer_analysis"] == "none"
    assert depths(graph) == {
        "toy::main": 0, "toy::apply::<A>": 1, "toy::apply::<B>": 1, "toy::cb": 1,
        "toy::leaf": 2, "toy::dead": None, "core::ptr::drop_in_place::<Vec<u8>>": 1,
    }
    edges = {(e["caller"], e["callee"]): e for e in graph["call_edges"]}
    cb = edges[("toy::main", "toy::cb")]
    assert cb["edge_type"] == "indirect_resolved" and cb["indirect_target_set"] == ["toy::cb"]
    assert cb["resolution_evidence"] == "concrete_function_constant_operand"
    assert edges[("toy::main", "toy::apply::<A>")]["edge_type"] == "direct"
    # the dyn-pointer call is unresolved; candidates are counted, not used
    (unres,) = graph["reachable_unresolved_callsites"]
    assert unres["callsite"]["mir_block"] == "bb3" and unres["compiler_candidate_count_not_used"] == 2
    (boundary,) = graph["reachable_body_boundaries"]
    assert boundary["callee"] == "core::ptr::drop_in_place::<Vec<u8>>"
    assert graph["coverage"] == "incomplete_known_edge_graph"
    assert len(graph["callsites"]) == 7


def test_mir_graph_adds_missing_targets_and_clean_coverage():
    raw = {"instances": [inst("toy::main", [call("resolved_instance", "std::io::stdout")])]}
    graph = mir_graph.build(raw, "toy::main")
    node = {f["identity"]: f for f in graph["functions"]}["std::io::stdout"]
    assert node["compiler_inventory_present"] is False and node["raw_call_depth"] == 1
    assert graph["reachable_body_boundaries"][0]["body_availability"] == "body not exported"

    clean = mir_graph.build({"instances": [inst("toy::main", [call("resolved_instance", "toy::f")]), inst("toy::f")]}, "toy::main")
    assert clean["coverage"] == "no_observed_reachable_boundary"
    # an unresolved call in an unreachable instance does not degrade coverage
    raw = {"instances": [inst("toy::main"), inst("toy::dead", [call("unresolved_function_pointer", callee_value={})])]}
    assert mir_graph.build(raw, "toy::main")["coverage"] == "no_observed_reachable_boundary"


@pytest.mark.parametrize(
    "raw,entry,exc,match",
    [
        ({"instances": [inst("toy::main"), inst("toy::main")]}, "toy::main", ValueError, "Duplicate"),
        ({"instances": [inst("toy::f")]}, "toy::main", ValueError, "Entry missing"),
        ({"instances": [inst("toy::main", [call("resolved_instance", "")])]}, "toy::main", ValueError, "concrete Instance"),
        ({"instances": [inst("toy::main", [call("drop_instance")])]}, "toy::main", ValueError, "concrete Instance"),
    ],
)
def test_mir_graph_rejects_malformed_driver_output(raw, entry, exc, match):
    with pytest.raises(exc, match=match):
        mir_graph.build(raw, entry)


def test_mir_target_of_only_trusts_compiler_evidence():
    assert mir_graph.target_of({"status": "resolved_instance", "target": "t"}) == ("t", "rustc_resolved_instance")
    assert mir_graph.target_of({"status": "unresolved_function_pointer", "callee_value": {"function": "f"}}) == (
        "f", "concrete_function_constant_operand")
    # extra keys besides "function" mean the operand is not a bare constant
    assert mir_graph.target_of({"status": "unresolved_function_pointer",
                                "callee_value": {"function": "f", "local": "_1"}}) == (None, None)
    assert mir_graph.target_of({"status": "virtual", "callee_value": {"function": "f"}}) == (None, None)
    assert issubclass(SemanticCallgraphError, ValueError)
