"""Python function location, splicing and checks (runs in agent-c, stdlib only).

Locations and signatures come from the `ast` module. A target is a module-level
or class-level `def`/`async def` (also under top-level `if`/`try`/`with`);
nested functions and lambdas belong to their enclosing target.

A target's span starts at the beginning of the line of its first decorator (or
`def`), so it carries its own indentation, and ends at the end of its last
statement. Methods are never re-indented: that would change the contents of
triple-quoted strings. The agent edits the method at its current indentation.
"""

from __future__ import annotations

import ast
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Iterator

FUNCS = (ast.FunctionDef, ast.AsyncFunctionDef)
WRAPPER = "class __agent_class_body__:\n"


class PyLangError(RuntimeError):
    pass


# ---------------------------------------------------------------- definitions

@dataclass
class PyDef:
    qualname: str
    node: ast.FunctionDef | ast.AsyncFunctionDef
    parent_kind: str  # "module" | "class"
    container: str  # qualname of the enclosing class, "" at module level


def _container_bodies(stmts: list[ast.stmt]) -> Iterator[ast.stmt]:
    """Statements of a module or class body, flattening top-level if/try/with blocks."""
    for stmt in stmts:
        yield stmt
        if isinstance(stmt, ast.If):
            yield from _container_bodies(stmt.body)
            yield from _container_bodies(stmt.orelse)
        elif isinstance(stmt, (ast.Try, getattr(ast, "TryStar", ast.Try))):
            yield from _container_bodies(stmt.body)
            for handler in stmt.handlers:
                yield from _container_bodies(handler.body)
            yield from _container_bodies(stmt.orelse)
            yield from _container_bodies(stmt.finalbody)
        elif isinstance(stmt, (ast.With, ast.AsyncWith)):
            yield from _container_bodies(stmt.body)


def definitions(tree: ast.Module) -> list[PyDef]:
    """Every target definition in a parsed module, in source order."""
    out: list[PyDef] = []

    def visit(stmts: list[ast.stmt], prefix: str, kind: str) -> None:
        for stmt in _container_bodies(stmts):
            if isinstance(stmt, FUNCS):
                out.append(PyDef(prefix + stmt.name, stmt, kind, prefix.rstrip(".")))
            elif isinstance(stmt, ast.ClassDef):
                visit(stmt.body, f"{prefix}{stmt.name}.", "class")

    visit(tree.body, "", "module")
    return out


def classes(tree: ast.Module) -> dict[str, ast.ClassDef]:
    """qualname -> ClassDef for every class reachable through module/class bodies."""
    out: dict[str, ast.ClassDef] = {}

    def visit(stmts: list[ast.stmt], prefix: str) -> None:
        for stmt in _container_bodies(stmts):
            if isinstance(stmt, ast.ClassDef):
                out[prefix + stmt.name] = stmt
                visit(stmt.body, f"{prefix}{stmt.name}.")

    visit(tree.body, "")
    return out


def parse_file(path: Path) -> tuple[bytes, ast.Module]:
    data = path.read_bytes()
    try:
        tree = ast.parse(data, filename=str(path))
    except SyntaxError as exc:
        raise PyLangError(f"{path.name}:{exc.lineno}: {exc.msg}") from exc
    return data, tree


def line_starts(data: bytes) -> list[int]:
    starts = [0]
    for m in re.finditer(rb"\n", data):
        starts.append(m.end())
    return starts


def span(data: bytes, node: ast.stmt, starts: list[int] | None = None) -> tuple[int, int]:
    """Byte span: start of the first decorator's (or def's) line .. end of the last statement."""
    starts = starts or line_starts(data)
    first = min([d.lineno for d in getattr(node, "decorator_list", [])] + [node.lineno])
    start = starts[first - 1]
    end = starts[node.end_lineno - 1] + node.end_col_offset  # ast columns are UTF-8 byte offsets
    return start, end


def signature(node: ast.FunctionDef | ast.AsyncFunctionDef) -> dict[str, Any]:
    a = node.args

    def ann(x: ast.arg | None) -> str | None:
        return ast.unparse(x.annotation) if x is not None and x.annotation is not None else None

    def names(args: list[ast.arg]) -> list[list[Any]]:
        return [[x.arg, ann(x)] for x in args]

    return {
        "name": node.name,
        "async": isinstance(node, ast.AsyncFunctionDef),
        "posonly": names(a.posonlyargs),
        "args": names(a.args),
        "vararg": [a.vararg.arg, ann(a.vararg)] if a.vararg else None,
        "kwonly": names(a.kwonlyargs),
        "kwarg": [a.kwarg.arg, ann(a.kwarg)] if a.kwarg else None,
        "defaults": [ast.unparse(d) for d in a.defaults],
        "kw_defaults": [ast.unparse(d) if d is not None else None for d in a.kw_defaults],
        "returns": ast.unparse(node.returns) if node.returns is not None else None,
        "decorators": [ast.unparse(d) for d in node.decorator_list],
        "type_params": [ast.unparse(t) for t in getattr(node, "type_params", [])],
    }


SIG_FIELDS = ("name", "async", "posonly", "args", "vararg", "kwonly", "kwarg", "defaults", "kw_defaults", "returns", "decorators", "type_params")


def signature_diff(want: dict[str, Any], got: dict[str, Any]) -> list[str]:
    return [f"{k}: expected {want.get(k)!r}, got {got.get(k)!r}" for k in SIG_FIELDS if want.get(k) != got.get(k)]


def describe(project: Path, file: str, data: bytes, d: PyDef) -> dict[str, Any]:
    start, end = span(data, d.node)
    return {
        "language": "python",
        "key": f"{file}::{d.qualname}",
        "name": d.qualname,
        "file": file,
        "start": start,
        "end": end,
        "line": d.node.lineno,
        "parent_kind": d.parent_kind,
        "container": d.container,
        "indent": d.node.col_offset,
        "original_text": data[start:end].decode(),
        "signature": signature(d.node),
    }


def list_functions(project: Path, sources: list[str]) -> list[dict[str, Any]]:
    out = []
    for file in sources:
        data, tree = parse_file(project / file)
        out.extend(describe(project, file, data, d) for d in definitions(tree))
    return out


def locate(project: Path, sources: list[str], key: str) -> dict[str, Any]:
    file, sep, qualname = key.rpartition("::")
    if not sep or file not in sources:
        raise PyLangError(f"bad key {key!r}: expected <file>::<qualname> with a file among {sources}")
    data, tree = parse_file(project / file)
    hits = [d for d in definitions(tree) if d.qualname == qualname]
    if not hits:
        raise PyLangError(f"definition of {qualname!r} not found in {file}")
    if len(hits) > 1:
        lines = [h.node.lineno for h in hits]
        raise PyLangError(f"multiple definitions of {qualname!r} in {file} (lines {lines})")
    return describe(project, file, data, hits[0])


# ---------------------------------------------------------------- splice + checks

@dataclass
class SpliceOutcome:
    ok: bool
    stage: str
    message: str
    additions: dict[str, list[str]] = field(default_factory=dict)


def _parse_edited(edited: str, parent_kind: str) -> tuple[list[ast.stmt], int]:
    """Top-level statements of the function file and the line offset of the parse."""
    if parent_kind == "class":
        tree = ast.parse(WRAPPER + edited)
        return tree.body[0].body, 1
    return ast.parse(edited).body, 0


def _split_imports(edited: str, parent_kind: str) -> tuple[list[str], str]:
    """Move the function file's top-level import statements out of it."""
    body, offset = _parse_edited(edited, parent_kind)
    lines = edited.splitlines(keepends=True)
    drop: set[int] = set()
    imports = []
    for stmt in body:
        if isinstance(stmt, (ast.Import, ast.ImportFrom)):
            rows = range(stmt.lineno - 1 - offset, stmt.end_lineno - offset)
            imports.append("".join(lines[i] for i in rows).strip())
            drop.update(rows)
    kept = "".join(line for i, line in enumerate(lines) if i not in drop)
    return imports, kept


def _insertion_points(data: bytes, tree: ast.Module, before: int) -> tuple[int, int]:
    """(future_pos, import_pos): byte offsets for new __future__ and ordinary imports."""
    starts = line_starts(data)
    future = 0
    body = tree.body
    i = 0
    if body and isinstance(body[0], ast.Expr) and isinstance(body[0].value, ast.Constant) and isinstance(body[0].value.value, str):
        future = starts[body[0].end_lineno] if body[0].end_lineno < len(starts) else len(data)
        i = 1
    while i < len(body) and isinstance(body[i], ast.ImportFrom) and body[i].module == "__future__":
        future = starts[body[i].end_lineno] if body[i].end_lineno < len(starts) else len(data)
        i += 1
    imports = future
    for stmt in body:
        if isinstance(stmt, (ast.Import, ast.ImportFrom)):
            end = starts[stmt.end_lineno] if stmt.end_lineno < len(starts) else len(data)
            if end <= before:
                imports = max(imports, end)
    return future, imports


def _container_stmts(tree: ast.Module, container: str) -> list[ast.stmt]:
    if not container:
        return list(_container_bodies(tree.body))
    cls = classes(tree).get(container)
    return list(_container_bodies(cls.body)) if cls is not None else []


def _label(stmt: ast.stmt) -> str:
    if isinstance(stmt, ast.ClassDef):
        return f"ClassDef:{stmt.name}"
    if isinstance(stmt, ast.Assign):
        return "Assign:" + ", ".join(ast.unparse(t) for t in stmt.targets)
    if isinstance(stmt, (ast.AnnAssign, ast.AugAssign)):
        return f"{type(stmt).__name__}:{ast.unparse(stmt.target)}"
    if isinstance(stmt, ast.Expr) and isinstance(stmt.value, ast.Constant) and isinstance(stmt.value.value, str):
        return "Docstring:<string>"
    return f"{type(stmt).__name__}:<statement>"


def splice(project: Path, sources: list[str], target: dict[str, Any], edited: str, allow: dict[str, bool]) -> SpliceOutcome:
    """Replace target bytes in `project` (a scratch copy) with `edited` and check it."""
    path = project / target["file"]
    original = path.read_bytes()
    start, end = target["start"], target["end"]
    if original[start:end].decode(errors="replace") != target["original_text"]:
        return SpliceOutcome(False, "splice", "internal: target bytes changed underneath the splice")
    kind = target.get("parent_kind", "module")
    try:
        imports, body = _split_imports(edited, kind)
    except SyntaxError as exc:
        line = (exc.lineno or 1) - (1 if kind == "class" else 0)
        hint = " (the file is placed inside the class body: keep the method's indentation)" if kind == "class" else ""
        return SpliceOutcome(False, "build", f"syntax error in the function file, line {line}: {exc.msg}{hint}")
    body = body.strip("\n")

    try:
        orig_tree = ast.parse(original)
    except SyntaxError as exc:
        return SpliceOutcome(False, "build", f"internal: {target['file']} does not parse: {exc}")
    existing = {ast.unparse(s) for s in orig_tree.body if isinstance(s, (ast.Import, ast.ImportFrom))}
    new_imports = []
    for text in imports:
        try:
            norm = ast.unparse(ast.parse(text).body[0])
        except SyntaxError:
            norm = text
        if norm not in existing and norm not in new_imports:
            new_imports.append(norm)
    futures = [i for i in new_imports if i.startswith("from __future__ ")]
    plain = [i for i in new_imports if not i.startswith("from __future__ ")]

    # Both insertion points lie at or before the target, so build the head first:
    # the target region then starts right after the (grown) head.
    future_pos, import_pos = _insertion_points(original, orig_tree, start)
    head = original[:start]
    for pos, block in sorted(((import_pos, plain), (future_pos, futures)), key=lambda x: x[0], reverse=True):
        if block:
            head = head[:pos] + ("\n".join(block) + "\n").encode() + head[pos:]
    new = head + body.encode() + original[end:]
    region = (len(head), len(head) + len(body.encode()))
    path.write_bytes(new)

    try:
        tree = ast.parse(new, filename=target["file"])
        compile(tree, target["file"], "exec", dont_inherit=True)
    except SyntaxError as exc:
        return SpliceOutcome(False, "build", f"{target['file']}:{exc.lineno}: SyntaxError: {exc.msg} (after splicing the function file)")

    starts = line_starts(new)
    def stmt_start(s: ast.stmt) -> int:
        return starts[min([d.lineno for d in getattr(s, "decorator_list", [])] + [s.lineno]) - 1]

    in_region = [s for s in _container_stmts(tree, target.get("container", "")) if region[0] <= stmt_start(s) < region[1]]
    prefix = f"{target['container']}." if target.get("container") else ""
    defs = [s for s in in_region if isinstance(s, FUNCS)]
    if not any(prefix + d.name == target["name"] for d in defs):
        return SpliceOutcome(False, "signature", f"the function file no longer defines `{target['signature']['name']}`")
    helpers = sorted({prefix + d.name for d in defs if prefix + d.name != target["name"]})
    globals_types = sorted({_label(s) for s in in_region if not isinstance(s, FUNCS)})
    additions = {"helpers": helpers, "includes": imports, "globals_types": globals_types}

    violations = []
    if helpers and not allow.get("allow_new_helpers", True):
        violations.append(f"new helper functions are not allowed: {', '.join(helpers)}")
    if imports and not allow.get("allow_new_includes", True):
        violations.append("new import statements are not allowed")
    if globals_types and not allow.get("allow_new_globals_types", True):
        violations.append(f"new globals/types are not allowed: {', '.join(globals_types)}")
    if violations:
        return SpliceOutcome(False, "additions", "; ".join(violations), additions)

    for d in defs:
        if prefix + d.name == target["name"]:
            diff = signature_diff(target["signature"], signature(d))
            if diff:
                return SpliceOutcome(False, "signature", "signature changed: " + "; ".join(diff), additions)
    return SpliceOutcome(True, "spliced", "ok", additions)
