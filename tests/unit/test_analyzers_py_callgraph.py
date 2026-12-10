"""Python call graph (src/analyzers/py_callgraph.py) and its host plugin (src/callgraph/pyast.py)."""

from __future__ import annotations

import textwrap
from pathlib import Path

import pytest

from src.analyzers.py_callgraph import build, module_names
from src.callgraph.pyast import normalize_pyast
from src.callgraph.common import CallGraphError

FIXTURES = Path(__file__).resolve().parents[1] / "fixtures"


def project(root: Path, files: dict[str, str]) -> Path:
    for name, text in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(textwrap.dedent(text).lstrip("\n"))
    return root


def depths(graph) -> dict[str, int | None]:
    return {f["id"]: f["depth"] for f in graph["functions"]}


def edges(graph) -> set[tuple[str, str]]:
    return {(e["caller"], e["callee"]) for e in graph["call_edges"]}


def test_py_toy_depths_references_and_unresolved():
    g = build(FIXTURES / "py_toy", ["toy.py", "util.py"])
    assert g["entry"] == "toy.py::main"
    assert depths(g) == {
        "toy.py::main": 0,
        "toy.py::sum_all": 1,
        "util.py::apply": 1,
        "util.py::square": 1,  # referenced by main (op = square): a function-pointer edge
        "util.py::negate": 1,
        "toy.py::Accumulator.__init__": 2,  # Accumulator() -> __init__
        "toy.py::Accumulator.add_all": 2,  # acc = Accumulator(); acc.add_all(...)
        "toy.py::Accumulator.add": 3,  # self.add(...)
        "util.py::parse_number": 3,  # imported with from util import ...
        "util.py::is_digit_char": 4,
        "toy.py::unused_debug": None,
    }
    taken = {f["id"] for f in g["functions"] if f["address_taken"]}
    assert taken == {"util.py::square", "util.py::negate"}
    # op(value) on an unannotated parameter cannot be resolved statically
    assert [(u["caller"], u["callee"]) for u in g["unresolved_calls"]] == [("util.py::apply", "op")]


def test_module_imports_relative_imports_and_reexports(tmp_path):
    root = project(tmp_path, {
        "app.py": """
            import pkg.tools
            import pkg.tools as tl
            from pkg import helpers
            from pkg import reexported
            def main():
                pkg.tools.one()
                tl.two()
                helpers.three()
                reexported()
        """,
        "pkg/__init__.py": "from .helpers import four as reexported\n",
        "pkg/tools.py": """
            def one(): pass
            def two(): pass
        """,
        "pkg/helpers.py": """
            from . import tools
            from .tools import one
            def three():
                tools.two()
            def four():
                one()
        """,
    })
    g = build(root, ["app.py", "pkg/__init__.py", "pkg/tools.py", "pkg/helpers.py"])
    assert edges(g) == {
        ("app.py::main", "pkg/tools.py::one"),
        ("app.py::main", "pkg/tools.py::two"),
        ("app.py::main", "pkg/helpers.py::three"),
        ("app.py::main", "pkg/helpers.py::four"),
        ("pkg/helpers.py::three", "pkg/tools.py::two"),
        ("pkg/helpers.py::four", "pkg/tools.py::one"),
    }


def test_methods_bases_super_classmethods_and_annotations(tmp_path):
    root = project(tmp_path, {
        "m.py": """
            class Base:
                def shared(self): pass
                def hook(self): pass
            class Child(Base):
                def __init__(self):
                    super().hook()
                def run(self):
                    self.shared()
                    self.missing()
                @classmethod
                def make(cls):
                    return cls.build()
                @classmethod
                def build(cls): pass
                @staticmethod
                def util(self):
                    self.shared()
            def use(c: Child, s: str, items: list[int]):
                c.run()
                s.upper()
                items.append(1)
                Child.make()
            def main():
                use(Child(), "x", [])
        """,
    })
    g = build(root, ["m.py"])
    e = edges(g)
    assert ("m.py::Child.__init__", "m.py::Base.hook") in e
    assert ("m.py::Child.run", "m.py::Base.shared") in e
    assert ("m.py::Child.make", "m.py::Child.build") in e
    assert ("m.py::use", "m.py::Child.run") in e and ("m.py::use", "m.py::Child.make") in e
    assert ("m.py::main", "m.py::Child.__init__") in e
    assert not any(caller == "m.py::Child.util" for caller, _ in e)  # staticmethod: `self` is just a parameter
    unresolved = {u["callee"] for u in g["unresolved_calls"]}
    assert "self.missing" in unresolved and "self.shared" in unresolved  # the second from util()
    assert not {"s.upper", "items.append"} & unresolved  # annotated with builtin types: external
    assert depths(g)["m.py::Base.hook"] == 2  # main -> Child() -> super().hook()


def test_locals_shadow_module_names_and_rebinding_loses_the_type(tmp_path):
    root = project(tmp_path, {
        "m.py": """
            import os
            class A:
                def go(self): pass
            def helper(): pass
            def main():
                helper = print
                helper()
                a = A()
                a.go()
                b = A()
                for b in range(3):
                    b.go()
                os.getcwd()
                len("x")
                str.join("", [])
        """,
    })
    g = build(root, ["m.py"])
    assert edges(g) == {("m.py::main", "m.py::A.go")}
    unresolved = {u["callee"] for u in g["unresolved_calls"]}
    assert unresolved == {"helper", "b.go"}


def test_decorators_and_defaults_are_not_edges_of_the_function(tmp_path):
    root = project(tmp_path, {
        "m.py": """
            def deco(f): return f
            def default(): return 1
            @deco
            def target(x=default()):
                return x
            def main():
                target()
        """,
    })
    g = build(root, ["m.py"])
    assert edges(g) == {("m.py::main", "m.py::target")}
    assert depths(g)["m.py::deco"] is None


def test_nested_function_calls_belong_to_the_enclosing_target(tmp_path):
    root = project(tmp_path, {
        "m.py": """
            def leaf(): pass
            def main():
                def inner():
                    leaf()
                return inner
        """,
    })
    g = build(root, ["m.py"])
    assert ("m.py::main", "m.py::leaf") in edges(g)
    assert [f["id"] for f in g["functions"]] == ["m.py::leaf", "m.py::main"]


def test_missing_main_and_main_in_another_module(tmp_path):
    root = project(tmp_path, {"app.py": "def run(): pass\n", "lib.py": "def main(): pass\n"})
    with pytest.raises(SystemExit, match="cannot identify unique main"):
        build(root, ["app.py", "lib.py"])


def test_module_names_from_root_and_entry_directory():
    assert module_names("pkg/__init__.py", "main.py") == ["pkg"]
    assert module_names("src/app/util.py", "src/app/main.py") == ["src.app.util", "util"]
    assert module_names("toy.py", "toy.py") == ["toy"]


def test_entry_in_subdirectory_imports_siblings(tmp_path):
    root = project(tmp_path, {
        "src/main.py": "from util import f\ndef main():\n    f()\n",
        "src/util.py": "def f(): pass\n",
    })
    g = build(root, ["src/main.py", "src/util.py"])
    assert edges(g) == {("src/main.py::main", "src/util.py::f")}


def test_normalize_pyast_into_call_graph():
    g = build(FIXTURES / "py_toy", ["toy.py", "util.py"])
    cg = normalize_pyast(g)
    assert cg.backend == "ast" and cg.entry == "toy.py::main"
    by_id = {f.id: f for f in cg.functions}
    assert by_id["toy.py::main"].is_entry and not by_id["toy.py::sum_all"].is_entry
    assert by_id["util.py::square"].attributes == {"address_taken": True, "parent_kind": "module"}
    assert by_id["toy.py::Accumulator.add"].attributes["parent_kind"] == "class"
    assert by_id["toy.py::Accumulator.add"].def_line == 22
    assert ("toy.py::main", "toy.py::sum_all") in cg.edges
    with pytest.raises(CallGraphError):
        normalize_pyast({"analysis_status": "failed"})
