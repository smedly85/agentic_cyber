"""C adapter (src/incontainer/c_lang.py): AST walking, location, splice and checks.

clang is replaced by a tiny top-level C scanner that emits clang-shaped JSON, so
these run without a compiler. A recorded real AST (tests/fixtures/lang) covers
clang's location quirks, and a few tests use the host clang when present.
"""

from __future__ import annotations

import copy
import json
import re
import shutil
import subprocess
from pathlib import Path

import pytest

from src.incontainer import c_lang

FIXTURES = Path(__file__).resolve().parents[1] / "fixtures"
HAS_CLANG = shutil.which("clang") is not None

# ---------------------------------------------------------------- fake clang

IDENT = re.compile(r"[A-Za-z_]\w*")


def _match_close(text: str, i: int, open_ch: str, close_ch: str) -> int:
    depth = 0
    while i < len(text):
        if text[i] == open_ch:
            depth += 1
        elif text[i] == close_ch:
            depth -= 1
            if depth == 0:
                return i
        i += 1
    raise ValueError("unbalanced")


def _param_type(param: str) -> tuple[str, str]:
    param = " ".join(param.split())
    if param in ("void", "..."):
        return param, ""
    m = re.search(r"([A-Za-z_]\w*)\s*$", param)
    name = m.group(1) if m else ""
    ty = param[: m.start()].strip() if m else param
    return ty.replace(" *", " *"), name


def _scan(text: str, tu: str) -> list[dict]:
    """Top-level declarations of `text` as clang FunctionDecl/VarDecl/... nodes."""
    nodes: list[dict] = []
    i, n = 0, len(text)
    first = True
    while i < n:
        if text[i].isspace():
            i += 1
            continue
        if text[i] == "#":
            i = text.find("\n", i)
            i = n if i < 0 else i
            continue
        if text.startswith("//", i):
            i = text.find("\n", i)
            i = n if i < 0 else i
            continue
        start = i
        j = i
        node: dict = {}
        while j < n:
            ch = text[j]
            if ch == "(":
                j = _match_close(text, j, "(", ")") + 1
                continue
            if ch == "{":
                close = _match_close(text, j, "{", "}")
                header = text[start:j]
                if ")" in header and "=" not in header:
                    node = _function(header, start, j, close)
                    j = close + 1
                    break
                j = close + 1
                continue
            if ch == ";":
                node = _decl(text[start:j], start, j)
                j += 1
                break
            j += 1
        loc = {"offset": node["_b"], "line": text.count("\n", 0, node["_b"]) + 1, "tokLen": 1}
        if first:
            loc["file"] = tu
            first = False
        node["range"] = {"begin": loc, "end": {"offset": node["_e"], "tokLen": 1}}
        node.pop("_b"), node.pop("_e")
        nodes.append(node)
        i = j
    return nodes


def _function(header: str, start: int, brace: int, close: int) -> dict:
    lp = header.index("(")
    rp = _match_close(header, lp, "(", ")")
    before = header[:lp].split()
    name = before[-1].lstrip("*")
    words = [w for w in before[:-1] if w not in ("static", "inline", "extern")]
    ret = " ".join(words) + (" *" * before[-1].count("*"))
    params = [p for p in header[lp + 1 : rp].split(",") if p.strip()]
    parsed = [_param_type(p) for p in params]
    qual = f"{ret.strip()} ({', '.join(t for t, _ in parsed)})"
    node = {
        "kind": "FunctionDecl",
        "name": name,
        "type": {"qualType": qual},
        "inner": [{"kind": "ParmVarDecl", "name": nm} for t, nm in parsed if t not in ("void", "...")]
        + [{"kind": "CompoundStmt"}],
        "_b": start,
        "_e": close,
    }
    if "static" in before:
        node["storageClass"] = "static"
    if "inline" in before:
        node["inline"] = True
    return node


def _decl(chunk: str, start: int, semi: int) -> dict:
    words = chunk.split()
    if words[0] == "typedef":
        return {"kind": "TypedefDecl", "name": IDENT.findall(chunk)[-1], "_b": start, "_e": semi - 1}
    if words[0] in ("struct", "enum", "union") and "{" in chunk and "=" not in chunk:
        tag = words[1] if words[1] != "{" else None
        return {"kind": "RecordDecl" if words[0] != "enum" else "EnumDecl", "name": tag, "_b": start, "_e": semi - 1}
    head = chunk.split("=")[0]
    if "(" in head:  # prototype
        lp = head.index("(")
        return {"kind": "FunctionDecl", "name": head[:lp].split()[-1].lstrip("*"), "inner": [], "_b": start, "_e": semi - 1}
    return {"kind": "VarDecl", "name": IDENT.findall(head)[-1], "_b": start, "_e": semi - 1}


def fake_clang_ast(project: Path, tu: str, flags=()) -> dict:
    text = (project / tu).read_text()
    if "#error" in text or text.count("{") != text.count("}"):
        raise c_lang.CLangError(f"{tu}:1:1: error: fake compile error")
    ast = {"kind": "TranslationUnitDecl", "inner": [{"kind": "TypedefDecl", "isImplicit": True, "name": "__int128_t"}, *_scan(text, tu)]}
    c_lang._resolve_files(ast)
    return ast


@pytest.fixture
def fake_clang(monkeypatch):
    monkeypatch.setattr(c_lang, "clang_ast", fake_clang_ast)


SRC = """#include <stdio.h>
#include "util.h"

static int counter = 0;

int helper_before(int v) { return v + 1; }

static long compute(int count, const char *name)
{
    counter++;
    return count + helper_before(count);
}

int after(void) { return 7; }
"""

ALLOW_ALL = {"allow_new_helpers": True, "allow_new_includes": True, "allow_new_globals_types": True}


def _project(tmp_path: Path, text: str = SRC) -> Path:
    proj = tmp_path / "proj"
    proj.mkdir(parents=True)
    (proj / "prog.c").write_text(text)
    return proj


def _target(proj: Path, name: str = "compute") -> dict:
    fn = c_lang.locate(proj, ["prog.c"], [], name, None)
    return {
        "name": fn.name,
        "file": fn.file,
        "start": fn.start,
        "end": fn.end,
        "original_text": c_lang.function_text(proj, fn),
        "signature": fn.signature,
    }


# ---------------------------------------------------------------- recorded clang AST


def _recorded(tmp_path: Path) -> tuple[Path, dict]:
    proj = tmp_path / "rec"
    proj.mkdir()
    shutil.copy(FIXTURES / "lang" / "macro.c", proj / "macro.c")
    ast = json.loads((FIXTURES / "lang" / "macro_ast.json").read_text())
    c_lang._resolve_files(ast)
    return proj, ast


def test_resolve_files_propagates_file_to_every_loc(tmp_path):
    _, ast = _recorded(tmp_path)
    user = [n for n in ast["inner"] if not n.get("isImplicit")]
    for node in user:
        begin = node["range"]["begin"]
        point = begin.get("spellingLoc", begin)
        assert point["_file"] == "macro.c", node.get("name")
    # builtins before the first printed file stay unresolved
    implicit = [n for n in ast["inner"] if n.get("isImplicit") and "range" in n]
    assert all(n["range"]["begin"].get("_file") is None for n in implicit if "offset" in n["range"]["begin"])


def test_function_definitions_from_recorded_ast(tmp_path):
    proj, ast = _recorded(tmp_path)
    defs = {d.name: d for d in c_lang.function_definitions(ast, proj)}
    assert set(defs) == {"made", "add", "va"}  # prototype `proto` has no body
    text = (proj / "macro.c").read_bytes()
    add = defs["add"]
    assert text[add.start : add.end].decode() == "static inline int add(int a, int b) { return a + b; }"
    assert add.line == 5 and not add.macro and add.file == "macro.c"
    assert add.signature == {
        "name": "add",
        "type": "int (int, int)",
        "param_names": ["a", "b"],
        "storage_class": "static",
        "inline": True,
        "variadic": False,
        "attributes": [],
    }
    va = defs["va"].signature
    assert va["variadic"] is True and va["param_names"] == ["fmt"]
    assert va["attributes"] and va["attributes"][0][0] == "NoInlineAttr"
    assert defs["made"].macro is True


def test_macro_definition_span_covers_whole_invocation(tmp_path):
    proj, ast = _recorded(tmp_path)
    made = next(d for d in c_lang.function_definitions(ast, proj) if d.name == "made")
    assert c_lang.function_text(proj, made) == "MKFN(made)"


def test_top_level_decls_from_recorded_ast(tmp_path):
    proj, ast = _recorded(tmp_path)
    decls = {(d["kind"], d["name"]): d for d in c_lang.top_level_decls(ast, proj)}
    assert ("RecordDecl", "S") in decls and ("VarDecl", "g") in decls
    assert decls[("FunctionDecl", "proto")]["has_body"] is False
    assert decls[("FunctionDecl", "add")]["has_body"] is True
    src = (proj / "macro.c").read_bytes()
    g = decls[("VarDecl", "g")]
    assert src[g["start"] : g["end"]] == b"static int g = 3"


def test_function_definitions_skip_system_headers(tmp_path):
    proj = tmp_path / "p"
    proj.mkdir()
    ast = {
        "inner": [
            {
                "kind": "FunctionDecl",
                "name": "sys_fn",
                "range": {"begin": {"offset": 0, "file": "/usr/include/x.h", "tokLen": 1}, "end": {"offset": 5, "tokLen": 1}},
                "inner": [{"kind": "CompoundStmt"}],
            },
            {
                "kind": "FunctionDecl",
                "name": "mine",
                "range": {"begin": {"offset": 0, "file": "a.c", "tokLen": 3}, "end": {"offset": 9, "tokLen": 1}},
                "inner": [{"kind": "CompoundStmt"}],
            },
            {"kind": "FunctionDecl", "name": "nolocation", "range": {}, "inner": [{"kind": "CompoundStmt"}]},
        ]
    }
    c_lang._resolve_files(ast)
    assert [d.name for d in c_lang.function_definitions(ast, proj)] == ["mine"]
    assert [d["name"] for d in c_lang.top_level_decls(ast, proj)] == ["mine"]


def test_function_definitions_sibling_dir_with_same_prefix(tmp_path):
    proj = tmp_path / "proj"
    proj.mkdir()
    (tmp_path / "proj_extra").mkdir()
    ast = {
        "inner": [
            {
                "kind": "FunctionDecl",
                "name": "outside",
                "range": {"begin": {"offset": 0, "file": "../proj_extra/h.h", "tokLen": 1}, "end": {"offset": 5, "tokLen": 1}},
                "inner": [{"kind": "CompoundStmt"}],
            }
        ]
    }
    c_lang._resolve_files(ast)
    assert c_lang.function_definitions(ast, proj) == []


# ---------------------------------------------------------------- clang_ast / locate


def test_clang_ast_reports_first_errors(monkeypatch, tmp_path):
    stderr = "In file included from a.c:1:\na.c:3:5: error: use of undeclared identifier 'x'\n    x = 1;\nnote: blah\n"
    calls = []

    def run(argv, **kw):
        calls.append((argv, kw))
        return subprocess.CompletedProcess(argv, 1, "", stderr)

    monkeypatch.setattr(c_lang.subprocess, "run", run)
    with pytest.raises(c_lang.CLangError) as exc:
        c_lang.clang_ast(tmp_path, "a.c", ["-DX=1"])
    assert "undeclared identifier" in str(exc.value) and "    x = 1;" in str(exc.value)
    assert "note: blah" not in str(exc.value)
    argv, kw = calls[0]
    assert argv[0] == "clang" and argv[-2:] == ["-DX=1", "a.c"] and kw["cwd"] == tmp_path


def test_clang_ast_parses_and_resolves(monkeypatch, tmp_path):
    raw = (FIXTURES / "lang" / "macro_ast.json").read_text()
    monkeypatch.setattr(c_lang.subprocess, "run", lambda argv, **kw: subprocess.CompletedProcess(argv, 0, raw, ""))
    ast = c_lang.clang_ast(tmp_path, "macro.c")
    add = next(n for n in ast["inner"] if n.get("name") == "add")
    assert add["range"]["begin"]["_file"] == "macro.c"


def test_clang_ast_empty_output_is_error(monkeypatch, tmp_path):
    monkeypatch.setattr(c_lang.subprocess, "run", lambda argv, **kw: subprocess.CompletedProcess(argv, 0, "  ", "weird"))
    with pytest.raises(c_lang.CLangError, match="weird"):
        c_lang.clang_ast(tmp_path, "a.c")


def test_locate_unique_missing_and_duplicate(fake_clang, tmp_path):
    proj = tmp_path / "p"
    proj.mkdir()
    (proj / "a.c").write_text("int f(int x) { return x; }\nstatic int g(void) { return 1; }\n")
    (proj / "b.c").write_text("static int g(void) { return 2; }\n")
    (proj / "bad.c").write_text("#error nope\n")
    fn = c_lang.locate(proj, ["a.c", "b.c"], [], "f", None)
    assert fn.file == "a.c" and fn.signature["param_names"] == ["x"]
    assert c_lang.locate(proj, ["a.c", "b.c"], [], "g", "./b.c").file == "b.c"
    with pytest.raises(c_lang.CLangError, match="multiple definitions"):
        c_lang.locate(proj, ["a.c", "b.c"], [], "g", None)
    with pytest.raises(c_lang.CLangError, match=r"not found \(bad.c: .*fake compile error"):
        c_lang.locate(proj, ["a.c", "bad.c"], [], "missing", None)


def test_list_definitions_dedups_and_sorts(fake_clang, tmp_path):
    proj = tmp_path / "p"
    proj.mkdir()
    (proj / "a.c").write_text("int z(void) { return 0; }\nint a(void) { return 0; }\n")
    (proj / "b.c").write_text("int m(void) { return 0; }\n")
    defs = c_lang.list_definitions(proj, ["b.c", "a.c", "a.c"], [])
    assert [(d.file, d.name) for d in defs] == [("a.c", "z"), ("a.c", "a"), ("b.c", "m")]
    assert defs[0].to_json()["name"] == "z"


def test_tu_for_and_same_file():
    assert c_lang.tu_for(Path("."), ["a.c", "b.c"], "a.c") == ["a.c"]
    assert c_lang.tu_for(Path("."), ["a.c", "b.c"], "inc/x.h") == ["a.c", "b.c"]
    assert c_lang._same_file("./src/a.c", "src/a.c")
    assert not c_lang._same_file("src/a.c", "a.c")
    assert c_lang.translation_units(Path("."), ["x.c"]) == ["x.c"]


# ---------------------------------------------------------------- splice


def test_splice_replaces_only_target_span(fake_clang, tmp_path):
    proj = _project(tmp_path)
    target = _target(proj)
    assert target["original_text"].startswith("static long compute(") and target["original_text"].endswith("}")
    edited = "static long compute(int count, const char *name)\n{\n    return count * 2;\n}\n"
    out = c_lang.splice(proj, ["prog.c"], [], target, edited, ALLOW_ALL)
    assert out.ok and out.stage == "spliced"
    assert out.additions == {"helpers": [], "includes": [], "globals_types": []}
    new = (proj / "prog.c").read_text()
    assert new == SRC[: target["start"]] + edited.rstrip("\n") + "\n" + SRC[target["end"] :]
    assert new.endswith("\n\nint after(void) { return 7; }\n")


def test_splice_detects_changed_bytes(fake_clang, tmp_path):
    proj = _project(tmp_path)
    target = dict(_target(proj), original_text="something else")
    out = c_lang.splice(proj, ["prog.c"], [], target, "x", ALLOW_ALL)
    assert not out.ok and out.stage == "splice"
    assert (proj / "prog.c").read_text() == SRC  # untouched


def test_splice_classifies_helpers_includes_globals(fake_clang, tmp_path):
    proj = _project(tmp_path)
    target = _target(proj)
    edited = (
        "#include <string.h>\n"
        "#include <stdio.h>\n"
        "struct pair { int a; int b; };\n"
        "static int table[4];\n"
        "static int twice(int v) { return 2 * v; }\n"
        "static long compute(int count, const char *name)\n{\n    return twice(count) + (long)strlen(name);\n}\n"
    )
    out = c_lang.splice(proj, ["prog.c"], [], target, edited, ALLOW_ALL)
    assert out.ok, out.message
    assert out.additions["helpers"] == ["twice"]
    assert out.additions["includes"] == ["#include <string.h>", "#include <stdio.h>"]
    assert out.additions["globals_types"] == ["RecordDecl:pair", "VarDecl:table"]
    new = (proj / "prog.c").read_text()
    # new include hoisted after the existing ones, the duplicate is not repeated
    assert new.startswith('#include <stdio.h>\n#include "util.h"\n#include <string.h>\n')
    assert new.count("#include <stdio.h>") == 1
    # helpers stay where the agent put them: in place of the target, after helper_before
    assert new.index("helper_before") < new.index("struct pair") < new.index("twice") < new.index("long compute")
    assert new.index("long compute") < new.index("int after")


def test_splice_existing_globals_outside_region_are_not_additions(fake_clang, tmp_path):
    proj = _project(tmp_path)
    out = c_lang.splice(proj, ["prog.c"], [], _target(proj), _target(proj)["original_text"], ALLOW_ALL)
    assert out.ok and out.additions["globals_types"] == [] and out.additions["helpers"] == []


@pytest.mark.parametrize(
    "toggle, edited, needle",
    [
        ("allow_new_helpers", "static int h(void) { return 1; }\n", "new helper functions are not allowed: h"),
        ("allow_new_includes", "#include <string.h>\n", "new #include directives are not allowed"),
        ("allow_new_globals_types", "typedef int myint;\n", "new globals/types are not allowed: TypedefDecl:myint"),
    ],
)
def test_splice_toggles_enforced(fake_clang, tmp_path, toggle, edited, needle):
    body = "static long compute(int count, const char *name)\n{\n    return count;\n}\n"
    proj = _project(tmp_path)
    out = c_lang.splice(proj, ["prog.c"], [], _target(proj), edited + body, dict(ALLOW_ALL, **{toggle: False}))
    assert not out.ok and out.stage == "additions" and needle in out.message
    # the same edit passes with the toggle on
    proj2 = _project(tmp_path / "again")
    assert c_lang.splice(proj2, ["prog.c"], [], _target(proj2), edited + body, ALLOW_ALL).ok


def test_splice_multiple_violations_joined(fake_clang, tmp_path):
    proj = _project(tmp_path)
    edited = "#include <string.h>\nint glob;\nstatic int h(void) { return 1; }\nstatic long compute(int count, const char *name) { return 0; }\n"
    out = c_lang.splice(proj, ["prog.c"], [], _target(proj), edited, {k: False for k in ALLOW_ALL})
    assert out.message.count(";") == 2 and "VarDecl:glob" in out.message


def test_splice_toggles_default_to_allowed(fake_clang, tmp_path):
    proj = _project(tmp_path)
    edited = "static int h(void) { return 1; }\nstatic long compute(int count, const char *name) { return h(); }\n"
    assert c_lang.splice(proj, ["prog.c"], [], _target(proj), edited, {}).ok


@pytest.mark.parametrize(
    "header, field",
    [
        ("static int compute(int count, const char *name)", "type"),  # return type
        ("static long compute(int count, char *name)", "type"),  # parameter type / qualifier
        ("static long compute(int n, const char *name)", "param_names"),  # parameter name
        ("long compute(int count, const char *name)", "storage_class"),  # dropped static
        ("static inline long compute(int count, const char *name)", "inline"),
        ("static long compute(int count, const char *name, ...)", "variadic"),
        ("static long compute(int count)", "type"),  # dropped parameter
    ],
)
def test_splice_signature_violations(fake_clang, tmp_path, header, field):
    proj = _project(tmp_path)
    out = c_lang.splice(proj, ["prog.c"], [], _target(proj), header + "\n{\n    return 0;\n}\n", ALLOW_ALL)
    assert not out.ok and out.stage == "signature"
    assert f"{field}: expected" in out.message


def test_splice_rejects_missing_or_renamed_target(fake_clang, tmp_path):
    proj = _project(tmp_path)
    out = c_lang.splice(proj, ["prog.c"], [], _target(proj), "static long compute2(int count, const char *name) { return 0; }\n", ALLOW_ALL)
    assert not out.ok and out.stage == "signature" and "no longer defines `compute`" in out.message
    proj2 = _project(tmp_path / "b")
    out = c_lang.splice(proj2, ["prog.c"], [], _target(proj2), "static long compute(int count, const char *name);\n", ALLOW_ALL)
    assert not out.ok and "no longer defines" in out.message


def test_splice_compile_error_is_build_stage(fake_clang, tmp_path):
    proj = _project(tmp_path)
    out = c_lang.splice(proj, ["prog.c"], [], _target(proj), "static long compute(int count, const char *name) {\n", ALLOW_ALL)
    assert not out.ok and out.stage == "build" and "compilation failed after splicing" in out.message
    assert "fake compile error" in out.message


def test_splice_header_target_checks_every_tu(fake_clang, tmp_path, monkeypatch):
    proj = tmp_path / "p"
    proj.mkdir()
    (proj / "a.c").write_text("int a(void) { return 0; }\n")
    (proj / "b.c").write_text("int b(void) { return 0; }\n")
    (proj / "inc.h").write_text("static int hf(int x) { return x; }\n")
    seen = []
    real = fake_clang_ast

    def ast(project, tu, flags=()):
        seen.append(tu)
        out = real(project, tu, flags)
        # every TU sees the header's definition
        out["inner"].extend(_scan((project / "inc.h").read_text(), "inc.h"))
        c_lang._resolve_files(out)
        return out

    monkeypatch.setattr(c_lang, "clang_ast", ast)
    fn = c_lang.locate(proj, ["a.c", "b.c"], [], "hf", "inc.h")
    target = {"name": "hf", "file": "inc.h", "start": fn.start, "end": fn.end, "original_text": c_lang.function_text(proj, fn), "signature": fn.signature}
    seen.clear()
    out = c_lang.splice(proj, ["a.c", "b.c"], [], target, "static int hf(int x) { return x + 1; }", ALLOW_ALL)
    assert out.ok and seen == ["a.c", "b.c"]
    assert (proj / "inc.h").read_text() == "static int hf(int x) { return x + 1; }\n\n"


def test_hoist_includes_without_existing_includes():
    out = c_lang._hoist_includes(b"int x;\n", ["#include <a.h>"])
    assert out == b"#include <a.h>\nint x;\n"
    same = b"#include <a.h>\nint x;\n"
    assert c_lang._hoist_includes(same, ["  #include <a.h>"]) == same


def test_signature_diff_attributes_and_identity():
    want = {"name": "f", "type": "int (void)", "param_names": [], "storage_class": "none", "inline": False, "variadic": False, "attributes": []}
    assert c_lang.signature_diff(want, copy.deepcopy(want)) == []
    got = dict(want, attributes=[["NoInlineAttr", "{}"]])
    assert c_lang.signature_diff(want, got) == ["attributes: expected [], got [['NoInlineAttr', '{}']]"]


# ---------------------------------------------------------------- real clang (optional)

needs_clang = pytest.mark.skipif(not HAS_CLANG, reason="clang not installed")


def _toy(tmp_path: Path) -> Path:
    proj = tmp_path / "c_toy"
    shutil.copytree(FIXTURES / "c_toy", proj)
    return proj


@needs_clang
def test_real_clang_locate_and_splice(tmp_path):
    proj = _toy(tmp_path)
    fn = c_lang.locate(proj, ["main.c", "util.c"], [], "parse_number", None)
    assert fn.file == "util.c" and fn.signature["param_names"] == ["text", "out"]
    assert fn.signature["type"] == "int (const char *, long *)"
    target = {"name": fn.name, "file": fn.file, "start": fn.start, "end": fn.end,
              "original_text": c_lang.function_text(proj, fn), "signature": fn.signature}
    assert target["original_text"].startswith("int parse_number(const char *text, long *out)\n{")
    edited = (
        "#include <stdlib.h>\n"
        "static int is_sign(char c) { return c == '-'; }\n"
        "int parse_number(const char *text, long *out)\n{\n    char *end;\n    (void)is_sign;\n"
        "    *out = strtol(text, &end, 10);\n    return *end ? -1 : 0;\n}\n"
    )
    out = c_lang.splice(proj, ["main.c", "util.c"], [], target, edited, ALLOW_ALL)
    assert out.ok, out.message
    assert out.additions == {"helpers": ["is_sign"], "includes": ["#include <stdlib.h>"], "globals_types": []}
    text = (proj / "util.c").read_text()
    assert text.startswith('#include "util.h"\n#include <stdlib.h>\n')
    assert "long apply(long (*op)(long), long value) { return op(value); }" in text


@needs_clang
def test_real_clang_signature_change_detected(tmp_path):
    proj = _toy(tmp_path)
    fn = c_lang.locate(proj, ["main.c", "util.c"], [], "parse_number", "util.c")
    target = {"name": fn.name, "file": fn.file, "start": fn.start, "end": fn.end,
              "original_text": c_lang.function_text(proj, fn), "signature": fn.signature}
    edited = "int parse_number(char *text, long *out)\n{\n    *out = 0; return text[0];\n}\n"
    # the header still declares the old prototype -> conflicting types is a compile error
    out = c_lang.splice(proj, ["main.c", "util.c"], [], target, edited, ALLOW_ALL)
    assert not out.ok and out.stage in ("build", "signature")
    proj2 = _toy(tmp_path / "b")
    fn = c_lang.locate(proj2, ["main.c", "util.c"], [], "sum_all", None)
    target = {"name": fn.name, "file": fn.file, "start": fn.start, "end": fn.end,
              "original_text": c_lang.function_text(proj2, fn), "signature": fn.signature}
    edited = target["original_text"].replace("int *ok", "int *flag").replace("*ok", "*flag")
    out = c_lang.splice(proj2, ["main.c", "util.c"], [], target, edited, ALLOW_ALL)
    assert not out.ok and out.stage == "signature" and "param_names" in out.message


# ---------------------------------------------------------------- build.sources flags
def test_source_flags_apply_per_file_and_locate_parses_only_the_named_file(monkeypatch, tmp_path):
    seen = []

    def ast(project, tu, flags=()):
        seen.append((tu, list(flags)))
        return fake_clang_ast(project, tu, flags)

    monkeypatch.setattr(c_lang, "clang_ast", ast)
    (tmp_path / "a.c").write_text("int f(void) { return 1; }\n")
    (tmp_path / "b.c").write_text("int g(void) { return 2; }\n")
    own = {"a.c": ["-DA"], "b.c": ["-DB"]}
    assert c_lang.locate(tmp_path, ["a.c", "b.c"], ["-DALL"], "g", "b.c", own).name == "g"
    assert seen == [("b.c", ["-DALL", "-DB"])]
    seen.clear()
    c_lang.locate(tmp_path, ["a.c", "b.c"], ["-DALL"], "g", "b.c")
    assert seen == [("a.c", ["-DALL"]), ("b.c", ["-DALL"])]  # unset: every file, shared flags only
    seen.clear()
    assert [d.name for d in c_lang.list_definitions(tmp_path, ["a.c", "b.c"], [], own)] == ["f", "g"]
    assert seen == [("a.c", ["-DA"]), ("b.c", ["-DB"])]
