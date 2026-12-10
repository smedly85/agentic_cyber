"""Python call graph via the stdlib-ast resolver (src/analyzers/py_callgraph.py), BFS from main."""

from __future__ import annotations

from pathlib import Path
from typing import Any, Mapping

from src.callgraph.common import CallGraphError, run_extractor
from src.model import CallGraph, CGFunction
from src.project import Project


def normalize_pyast(graph: Mapping[str, Any]) -> CallGraph:
    if graph.get("analysis_status") != "success":
        raise CallGraphError(f"ast analysis status {graph.get('analysis_status')!r}")
    entry = graph["entry"]
    functions = [
        CGFunction(
            id=fn["id"],
            name=fn["name"],
            file=fn["file"],
            def_line=fn["line"],
            depth=fn["depth"],
            instances=(fn["id"],),
            is_entry=fn["id"] == entry,
            is_local=True,
            attributes={"address_taken": fn["address_taken"], "parent_kind": fn["parent_kind"]},
        )
        for fn in sorted(graph["functions"], key=lambda f: f["id"])
    ]
    known = {f.id for f in functions}
    edges = sorted({(e["caller"], e["callee"]) for e in graph.get("call_edges", []) if e["caller"] in known and e["callee"] in known})
    return CallGraph("ast", entry, functions, edges, raw=dict(graph))


class PyAstBackend:
    name = "ast"

    def build(self, project: Project, config: Mapping[str, Any], keep_dir: Path | None = None) -> CallGraph:
        return normalize_pyast(run_extractor("pyast", project, config, keep_dir=keep_dir))
