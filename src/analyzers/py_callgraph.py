"""Static Python call graph from the stdlib `ast` module (runs in agent-c, no dependencies).

Nodes are the targets of src/incontainer/py_lang.py ("<file>::<qualname>").
Edges come from each target's body (nested functions and lambdas included):

  f(...)            a def in this module, or one imported from a project module
  C(...)            C.__init__ when the project class C defines it (or a project base does)
  mod.f(...)        f in an imported project module
  self.m / cls.m    m in the enclosing class or its project-defined bases (base-list order)
  super().m         m in the enclosing class's project-defined bases
  C.m               m in project class C

A project function used as a value (a callback such as `op = square`) also adds
an edge, and the callee is marked `address_taken`, as SVF does for function
pointers. Calls into the standard library, builtins and third-party modules are
not edges. Every other call (an attribute of an unknown object, a local
variable, getattr, ...) is listed in `unresolved_calls` and adds no edge.

Depth is a breadth-first search from `main` in the entry script (sources[0]).
"""

from __future__ import annotations

import ast
import builtins
from collections import deque
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from src.incontainer.py_lang import classes, definitions, parse_file

BUILTINS = set(dir(builtins))


@dataclass
class Module:
    name: str
    file: str
    tree: ast.Module
    funcs: dict[str, str] = field(default_factory=dict)  # qualname -> function id
    classes: dict[str, ast.ClassDef] = field(default_factory=dict)
    bindings: dict[str, tuple[str, str]] = field(default_factory=dict)  # name -> (kind, ref)


def module_names(file: str, entry: str) -> list[str]:
    """Dotted names a file is importable as: from the project root and from the entry's directory."""
    names = []
    parts = Path(file).with_suffix("").parts
    if parts and parts[-1] == "__init__":
        parts = parts[:-1]
    if parts:
        names.append(".".join(parts))
    base = Path(entry).parent.parts
    if base and tuple(parts[: len(base)]) == base and len(parts) > len(base):
        names.append(".".join(parts[len(base):]))
    return names


def _package(mod: Module) -> str:
    return mod.name if Path(mod.file).name == "__init__.py" else mod.name.rpartition(".")[0]


class Resolver:
    def __init__(self, project: Path, sources: list[str]):
        self.entry_file = sources[0]
        self.modules: dict[str, Module] = {}
        self.by_file: dict[str, Module] = {}
        for file in sources:
            _, tree = parse_file(project / file)
            names = module_names(file, self.entry_file)
            mod = Module(names[0] if names else Path(file).stem, file, tree)
            for d in definitions(tree):
                mod.funcs[d.qualname] = f"{file}::{d.qualname}"
            mod.classes = classes(tree)
            self.by_file[file] = mod
            for name in names:
                self.modules.setdefault(name, mod)
        for mod in self.by_file.values():
            self._bind(mod)
        self.unresolved: list[dict[str, Any]] = []

    # ---------------------------------------------------------- module scope
    def _bind(self, mod: Module) -> None:
        for stmt in ast.walk(mod.tree):
            if isinstance(stmt, ast.Import):
                for alias in stmt.names:
                    if alias.asname:
                        if alias.name in self.modules:
                            mod.bindings[alias.asname] = ("module", alias.name)
                    else:
                        top = alias.name.split(".")[0]
                        if top in self.modules or alias.name in self.modules:
                            mod.bindings[top] = ("module", top)
            elif isinstance(stmt, ast.ImportFrom):
                base = stmt.module or ""
                if stmt.level:
                    pkg = _package(mod).split(".") if _package(mod) else []
                    pkg = pkg[: len(pkg) - (stmt.level - 1)] if stmt.level > 1 else pkg
                    base = ".".join([*pkg, base] if base else pkg)
                for alias in stmt.names:
                    local = alias.asname or alias.name
                    sub = f"{base}.{alias.name}" if base else alias.name
                    if sub in self.modules:
                        mod.bindings[local] = ("module", sub)
                    elif base in self.modules:
                        mod.bindings[local] = ("from", f"{base}:{alias.name}")
        for qual, cls in mod.classes.items():
            if "." not in qual:
                mod.bindings[qual] = ("class", f"{mod.file}::{qual}")
        for qual, fid in mod.funcs.items():
            if "." not in qual:
                mod.bindings[qual] = ("func", fid)

    def lookup(self, mod: Module, name: str, seen: frozenset = frozenset()) -> tuple[str, str] | None:
        """What a module-level name refers to: ("func", id) | ("class", file::qual) | ("module", name)."""
        binding = mod.bindings.get(name)
        if binding is None or binding[0] != "from":
            return binding
        base, _, attr = binding[1].partition(":")
        key = (base, attr)
        if key in seen:
            return None
        return self.lookup(self.modules[base], attr, seen | {key})

    def _class(self, ref: str) -> tuple[Module, str, ast.ClassDef]:
        file, _, qual = ref.partition("::")
        mod = self.by_file[file]
        return mod, qual, mod.classes[qual]

    def method(self, class_ref: str, name: str, skip_self: bool = False, seen: frozenset = frozenset()) -> str | None:
        """Find method `name` on a project class or its project bases (left to right, depth first)."""
        if class_ref in seen:
            return None
        mod, qual, cls = self._class(class_ref)
        if not skip_self and f"{qual}.{name}" in mod.funcs:
            return mod.funcs[f"{qual}.{name}"]
        for base in cls.bases:
            ref = self.expr_ref(mod, base, {}, None)
            if ref and ref[0] == "class":
                hit = self.method(ref[1], name, seen=seen | {class_ref})
                if hit:
                    return hit
        return None

    # ---------------------------------------------------------- expressions
    def expr_ref(self, mod: Module, node: ast.expr, local: dict[str, Any], cls: str | None) -> tuple[str, str] | None:
        """Resolve a Name/Attribute expression to a project func/class/module, or None."""
        if isinstance(node, ast.Name):
            if node.id in local:
                return local[node.id]
            return self.lookup(mod, node.id)
        if isinstance(node, ast.Attribute):
            if isinstance(node.value, ast.Call) and isinstance(node.value.func, ast.Name) and node.value.func.id == "super" and cls:
                fid = self.method(cls, node.attr, skip_self=True)
                return ("func", fid) if fid else None
            base = self.expr_ref(mod, node.value, local, cls)
            if base is None:
                return None
            kind, ref = base
            if kind == "module":
                target = self.modules.get(ref)
                if target is None:
                    return None
                sub = f"{ref}.{node.attr}"
                if sub in self.modules:
                    return ("module", sub)
                return self.lookup(target, node.attr)
            if kind == "external":
                return None
            if kind in ("class", "instance"):
                fid = self.method(ref, node.attr)
                if fid:
                    return ("func", fid)
                cmod, qual, _ = self._class(ref)
                inner = f"{qual}.{node.attr}"
                if kind == "class" and inner in cmod.classes:
                    return ("class", f"{cmod.file}::{inner}")
        return None

    def edges_of(self, mod: Module, qual: str, fn: ast.FunctionDef | ast.AsyncFunctionDef) -> list[tuple[str, str]]:
        """[(callee id, "call"|"ref")] for one target."""
        cls_qual = qual.rpartition(".")[0]
        cls_ref = f"{mod.file}::{cls_qual}" if cls_qual in mod.classes else None
        local: dict[str, Any] = {}
        shadowed: set[str] = set()
        params = [a.arg for a in (*fn.args.posonlyargs, *fn.args.args, *fn.args.kwonlyargs)]
        params += [a.arg for a in (fn.args.vararg, fn.args.kwarg) if a is not None]
        shadowed.update(params)
        if cls_ref and params and not any(isinstance(d, ast.Name) and d.id == "staticmethod" for d in fn.decorator_list):
            is_cls = any(isinstance(d, ast.Name) and d.id == "classmethod" for d in fn.decorator_list)
            local[params[0]] = ("class" if is_cls else "instance", cls_ref)
        body = [n for stmt in fn.body for n in ast.walk(stmt)]  # decorators/defaults run at definition time
        for node in body:
            if isinstance(node, ast.Name) and isinstance(node.ctx, (ast.Store, ast.Del)):
                shadowed.add(node.id)
            elif isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)):
                shadowed.add(node.name)
            elif isinstance(node, (ast.Global, ast.Nonlocal)):
                shadowed.difference_update(node.names)
        # Local types: a parameter or variable annotated with a project class, or assigned
        # only from calls to one project class, is an instance of it; one annotated with a
        # builtin type (str, list, ...) or a non-project import is external.
        kinds: dict[str, set] = {}

        def note(name: str, kind: tuple[str, str] | None) -> None:
            kinds.setdefault(name, set()).add(kind)

        def annotated(ann: ast.expr | None) -> tuple[str, str] | None:
            if ann is None:
                return None
            ref = self.expr_ref(mod, ann, {}, None)
            if ref and ref[0] == "class":
                return ("instance", ref[1])
            root = ann.value if isinstance(ann, ast.Subscript) else ann
            if isinstance(root, ast.Name) and (root.id in BUILTINS or self._imported_externally(mod, root.id)):
                return ("external", root.id)
            return None

        for arg in (*fn.args.posonlyargs, *fn.args.args, *fn.args.kwonlyargs):
            if arg.arg not in local:
                note(arg.arg, annotated(arg.annotation))
        typed: set[int] = set()  # Name targets whose binding was classified above
        for node in body:
            if isinstance(node, ast.AnnAssign) and isinstance(node.target, ast.Name):
                note(node.target.id, annotated(node.annotation))
                typed.add(id(node.target))
            elif isinstance(node, ast.Assign):
                for tgt in node.targets:
                    if isinstance(tgt, ast.Name):
                        ref = self.expr_ref(mod, node.value.func, {}, None) if isinstance(node.value, ast.Call) else None
                        note(tgt.id, ("instance", ref[1]) if ref and ref[0] == "class" else None)
                        typed.add(id(tgt))
        for node in body:
            if isinstance(node, ast.Name) and isinstance(node.ctx, (ast.Store, ast.Del)) and id(node) not in typed:
                note(node.id, None)  # for/with/augmented/tuple targets: type unknown
        for name in shadowed:
            if name not in local:
                seen = kinds.get(name, {None})
                # One known kind and nothing else; otherwise a plain local (never a module binding).
                local[name] = next(iter(seen)) if len(seen) == 1 else None

        def resolve(expr: ast.expr):
            return self.expr_ref(mod, expr, local, cls_ref)

        out: list[tuple[str, str]] = []
        called: set[int] = set()
        for node in body:
            if not isinstance(node, ast.Call):
                continue
            called.add(id(node.func))
            ref = resolve(node.func)
            if ref is None:
                if self._external(mod, node.func, local):
                    continue
                self.unresolved.append({"caller": f"{mod.file}::{qual}", "callee": ast.unparse(node.func), "file": mod.file, "line": node.lineno})
                continue
            kind, target = ref
            if kind == "func":
                out.append((target, "call"))
            elif kind == "class":
                init = self.method(target, "__init__")
                if init:
                    out.append((init, "call"))
        for node in body:
            if isinstance(node, (ast.Name, ast.Attribute)) and isinstance(node.ctx, ast.Load) and id(node) not in called:
                ref = resolve(node)
                if ref and ref[0] == "func":
                    out.append((ref[1], "ref"))
        return out

    def _external(self, mod: Module, func: ast.expr, local: dict[str, Any]) -> bool:
        """True for calls that leave the project: builtins, stdlib/third-party imports, super()."""
        root = func
        while isinstance(root, ast.Attribute):
            root = root.value
        if isinstance(root, ast.Call):
            return isinstance(root.func, ast.Name) and root.func.id == "super" and func is not root
        if not isinstance(root, ast.Name):
            return False
        if root.id in local:
            return bool(local[root.id]) and local[root.id][0] == "external"
        if root.id in mod.bindings:
            return False  # a project name whose attribute did not resolve
        if root.id in BUILTINS:
            return True
        return self._imported_externally(mod, root.id)

    def _imported_externally(self, mod: Module, name: str) -> bool:
        for stmt in ast.walk(mod.tree):
            if isinstance(stmt, (ast.Import, ast.ImportFrom)):
                for alias in stmt.names:
                    local = alias.asname or (alias.name.split(".")[0] if isinstance(stmt, ast.Import) else alias.name)
                    if local == name:
                        return True
        return False


def build(project: Path, sources: list[str]) -> dict[str, Any]:
    project = Path(project)
    res = Resolver(project, sources)
    functions: dict[str, dict[str, Any]] = {}
    nodes: dict[str, tuple[Module, str, Any]] = {}
    for mod in res.by_file.values():
        for d in definitions(mod.tree):
            fid = mod.funcs[d.qualname]
            functions[fid] = {"id": fid, "name": d.qualname, "file": mod.file, "line": d.node.lineno,
                              "parent_kind": d.parent_kind, "address_taken": False, "depth": None}
            nodes[fid] = (mod, d.qualname, d.node)
    edges: set[tuple[str, str]] = set()
    for fid, (mod, qual, node) in nodes.items():
        for callee, how in res.edges_of(mod, qual, node):
            if callee not in functions:
                continue
            edges.add((fid, callee))
            if how == "ref":
                functions[callee]["address_taken"] = True
    entry = res.by_file[res.entry_file]
    mains = [fid for fid in functions if fid == f"{entry.file}::main"]
    if len(mains) != 1:
        raise SystemExit(f"cannot identify unique main: {entry.file} must define a module-level main() (found {len(mains)})")
    adjacency: dict[str, list[str]] = {}
    for caller, callee in sorted(edges):
        adjacency.setdefault(caller, []).append(callee)
    functions[mains[0]]["depth"] = 0
    queue = deque([mains[0]])
    while queue:
        cur = queue.popleft()
        for nxt in adjacency.get(cur, []):
            if functions[nxt]["depth"] is None:
                functions[nxt]["depth"] = functions[cur]["depth"] + 1
                queue.append(nxt)
    return {
        "analysis_status": "success",
        "backend": "ast",
        "entry": mains[0],
        "functions": sorted(functions.values(), key=lambda f: (f["file"], f["line"])),
        "call_edges": [{"caller": a, "callee": b} for a, b in sorted(edges)],
        "unresolved_calls": res.unresolved,
    }
