"""Python adapter (src/incontainer/py_lang.py): definitions, location, splice and checks."""

from __future__ import annotations

import shutil
import textwrap
from pathlib import Path

import pytest

from src.incontainer import lang, py_lang

FIXTURES = Path(__file__).resolve().parents[1] / "fixtures"


def write(root: Path, name: str, text: str) -> Path:
    path = root / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(textwrap.dedent(text).lstrip("\n"))
    return path


def splice(root: Path, key: str, edited: str, sources=("m.py",), **allow):
    target = py_lang.locate(root, list(sources), key)
    return py_lang.splice(root, list(sources), target, edited, allow), target


MODULE = '''
"""Doc."""
from __future__ import annotations

import os


def plain(a, b=2, *rest, key: int = 3, **kw) -> int:
    return a + b


@staticmethod
@decorate(1)
def decorated(x):
    return x


async def coro(x):
    return x


class Outer:
    def method(self, x):
        """Doc with
    a line at another indentation."""
        return x

    class Inner:
        def deep(self):
            return 1


if os.name:
    def conditional():
        return 1


def enclosing():
    def nested():
        return 1
    return nested()
'''


# ---------------------------------------------------------------- definitions / locate

def test_definitions_cover_module_class_conditional_but_not_nested(tmp_path):
    write(tmp_path, "m.py", MODULE)
    names = [t["name"] for t in py_lang.list_functions(tmp_path, ["m.py"])]
    assert names == ["plain", "decorated", "coro", "Outer.method", "Outer.Inner.deep", "conditional", "enclosing"]


def test_locate_span_starts_at_first_decorator_line_and_keeps_indent(tmp_path):
    write(tmp_path, "m.py", MODULE)
    t = py_lang.locate(tmp_path, ["m.py"], "m.py::decorated")
    assert t["original_text"].startswith("@staticmethod\n@decorate(1)\ndef decorated(x):")
    assert t["original_text"].endswith("return x")
    m = py_lang.locate(tmp_path, ["m.py"], "m.py::Outer.method")
    assert m["original_text"].startswith("    def method(self, x):")
    assert m["parent_kind"] == "class" and m["container"] == "Outer"
    assert py_lang.locate(tmp_path, ["m.py"], "m.py::Outer.Inner.deep")["container"] == "Outer.Inner"


def test_locate_uses_byte_offsets_after_non_ascii_text(tmp_path):
    write(tmp_path, "m.py", '''
    S = "ünïcödé → ✓"


    def f(x):  # é
        return "ç" + x
    ''')
    t = py_lang.locate(tmp_path, ["m.py"], "m.py::f")
    data = (tmp_path / "m.py").read_bytes()
    assert data[t["start"]:t["end"]].decode() == t["original_text"] == 'def f(x):  # é\n    return "ç" + x'


def test_signature_fields(tmp_path):
    write(tmp_path, "m.py", MODULE)
    sig = py_lang.locate(tmp_path, ["m.py"], "m.py::plain")["signature"]
    assert sig["args"] == [["a", None], ["b", None]]
    assert sig["vararg"] == ["rest", None] and sig["kwonly"] == [["key", "int"]] and sig["kwarg"] == ["kw", None]
    assert sig["defaults"] == ["2"] and sig["kw_defaults"] == ["3"] and sig["returns"] == "int"
    assert py_lang.locate(tmp_path, ["m.py"], "m.py::coro")["signature"]["async"] is True
    assert py_lang.locate(tmp_path, ["m.py"], "m.py::decorated")["signature"]["decorators"] == ["staticmethod", "decorate(1)"]


def test_locate_errors(tmp_path):
    write(tmp_path, "m.py", "def f():\n    pass\n\n\ndef f():\n    return 1\n")
    with pytest.raises(py_lang.PyLangError, match="multiple definitions of 'f'"):
        py_lang.locate(tmp_path, ["m.py"], "m.py::f")
    with pytest.raises(py_lang.PyLangError, match="not found"):
        py_lang.locate(tmp_path, ["m.py"], "m.py::g")
    with pytest.raises(py_lang.PyLangError, match="bad key"):
        py_lang.locate(tmp_path, ["m.py"], "other.py::f")
    write(tmp_path, "bad.py", "def (:\n")
    with pytest.raises(py_lang.PyLangError, match="bad.py:1"):
        py_lang.list_functions(tmp_path, ["bad.py"])


def test_lang_dispatches_python(tmp_path):
    write(tmp_path, "m.py", MODULE)
    ctx = {"language": "python", "sources": ["m.py"]}
    assert lang.locate(tmp_path, ctx, "m.py::plain")["language"] == "python"
    assert len(lang.list_functions(tmp_path, ctx)) == 7
    t = lang.locate(tmp_path, ctx, "m.py::plain")
    assert lang.splice(tmp_path, ctx, t, t["original_text"]).ok


# ---------------------------------------------------------------- splice

def test_splice_rewrite_ok_and_unchanged_signature(tmp_path):
    write(tmp_path, "m.py", MODULE)
    out, _ = splice(tmp_path, "m.py::plain", "def plain(a, b=2, *rest, key: int = 3, **kw) -> int:\n    return sum((a, b))\n")
    assert out.ok, out.message
    assert out.additions == {"helpers": [], "includes": [], "globals_types": []}
    assert "return sum((a, b))" in (tmp_path / "m.py").read_text()


@pytest.mark.parametrize("header,field", [
    ("def plain(a, b=3, *rest, key: int = 3, **kw) -> int:", "defaults"),
    ("def plain(a, b=2, *rest, key: str = 3, **kw) -> int:", "kwonly"),
    ("def plain(a, b=2, *rest, key: int = 3, **kw):", "returns"),
    ("def plain(a, c=2, *rest, key: int = 3, **kw) -> int:", "args"),
    ("async def plain(a, b=2, *rest, key: int = 3, **kw) -> int:", "async"),
    ("@cache\ndef plain(a, b=2, *rest, key: int = 3, **kw) -> int:", "decorators"),
])
def test_splice_rejects_signature_changes(tmp_path, header, field):
    write(tmp_path, "m.py", MODULE)
    out, _ = splice(tmp_path, "m.py::plain", header + "\n    return a + b\n")
    assert not out.ok and out.stage == "signature" and f"{field}:" in out.message


def test_splice_missing_target_and_syntax_errors(tmp_path):
    write(tmp_path, "m.py", MODULE)
    shutil.copy(tmp_path / "m.py", tmp_path / "m.bak")
    out, _ = splice(tmp_path, "m.py::plain", "def other(a):\n    return a\n")
    assert out.stage == "signature" and "no longer defines `plain`" in out.message
    shutil.copy(tmp_path / "m.bak", tmp_path / "m.py")
    out, _ = splice(tmp_path, "m.py::plain", "def plain(a, b=2:\n    return a\n")
    assert out.stage == "build" and "syntax error in the function file, line 1" in out.message
    shutil.copy(tmp_path / "m.bak", tmp_path / "m.py")
    out, _ = splice(tmp_path, "m.py::plain", "def plain(a, b=2, *rest, key: int = 3, **kw) -> int:\n    yield from 1\n    return\nawait x\n")
    assert out.stage == "build"


def test_splice_method_keeps_indentation_and_reports_method_helpers(tmp_path):
    write(tmp_path, "m.py", MODULE)
    edited = (
        "    def method(self, x):\n"
        '        """Doc with\n'
        '    a line at another indentation."""\n'
        "        return self._ident(x)\n"
        "\n"
        "    def _ident(self, x):\n"
        "        return x\n"
    )
    out, _ = splice(tmp_path, "m.py::Outer.method", edited)
    assert out.ok, out.message
    assert out.additions["helpers"] == ["Outer._ident"]
    text = (tmp_path / "m.py").read_text()
    assert '        """Doc with\n    a line at another indentation."""\n' in text  # string contents untouched
    assert "    class Inner:" in text


def test_splice_dedented_method_is_a_build_error_with_hint(tmp_path):
    write(tmp_path, "m.py", MODULE)
    out, _ = splice(tmp_path, "m.py::Outer.method", "def method(self, x):\n    return x\n")
    assert out.stage == "build" and "keep the method's indentation" in out.message


def test_splice_hoists_imports_after_existing_imports_and_futures_after_docstring(tmp_path):
    write(tmp_path, "m.py", MODULE)
    edited = (
        "from __future__ import annotations\n"
        "from __future__ import generator_stop\n"
        "import os\n"
        "import functools\n"
        "def plain(a, b=2, *rest, key: int = 3, **kw) -> int:\n"
        "    return functools.reduce(lambda p, q: p + q, (a, b))\n"
    )
    out, _ = splice(tmp_path, "m.py::plain", edited)
    assert out.ok, out.message
    assert out.additions["includes"] == ["from __future__ import annotations", "from __future__ import generator_stop", "import os", "import functools"]
    text = (tmp_path / "m.py").read_text()
    assert text.startswith('"""Doc."""\nfrom __future__ import annotations\nfrom __future__ import generator_stop\n\nimport os\nimport functools\n')
    assert text.count("import os") == 1


def test_splice_inserts_imports_at_top_of_a_module_without_any(tmp_path):
    write(tmp_path, "m.py", "def f(x):\n    return x\n")
    out, _ = splice(tmp_path, "m.py::f", "import math\ndef f(x):\n    return math.floor(x)\n")
    assert out.ok
    assert (tmp_path / "m.py").read_text() == "import math\ndef f(x):\n    return math.floor(x)\n"


def test_splice_method_imports_are_hoisted_to_module_level(tmp_path):
    write(tmp_path, "m.py", MODULE)
    edited = '    import json\n    def method(self, x):\n        """Doc with\n    a line at another indentation."""\n        return json.loads(json.dumps(x))\n'
    out, _ = splice(tmp_path, "m.py::Outer.method", edited)
    assert out.ok, out.message
    text = (tmp_path / "m.py").read_text()
    assert "import os\nimport json\n" in text and "    import json" not in text


def test_splice_globals_types_and_toggles(tmp_path):
    write(tmp_path, "m.py", MODULE)
    shutil.copy(tmp_path / "m.py", tmp_path / "m.bak")
    edited = (
        "LIMIT = 10\n"
        "class Box:\n    pass\n"
        "def helper(v):\n    return v\n"
        "def plain(a, b=2, *rest, key: int = 3, **kw) -> int:\n    return helper(a) + b\n"
    )
    out, _ = splice(tmp_path, "m.py::plain", edited)
    assert out.ok
    assert out.additions["helpers"] == ["helper"]
    assert out.additions["globals_types"] == ["Assign:LIMIT", "ClassDef:Box"]
    shutil.copy(tmp_path / "m.bak", tmp_path / "m.py")
    out, _ = splice(tmp_path, "m.py::plain", edited, allow_new_helpers=False, allow_new_globals_types=False)
    assert out.stage == "additions"
    assert "new helper functions are not allowed: helper" in out.message and "new globals/types are not allowed" in out.message
    shutil.copy(tmp_path / "m.bak", tmp_path / "m.py")
    out, _ = splice(tmp_path, "m.py::plain", "import sys\ndef plain(a, b=2, *rest, key: int = 3, **kw) -> int:\n    return a+b\n", allow_new_includes=False)
    assert out.stage == "additions" and "import statements are not allowed" in out.message


def test_splice_guard_against_changed_bytes(tmp_path):
    write(tmp_path, "m.py", MODULE)
    target = py_lang.locate(tmp_path, ["m.py"], "m.py::plain")
    (tmp_path / "m.py").write_text("# shifted\n" + (tmp_path / "m.py").read_text())
    out = py_lang.splice(tmp_path, ["m.py"], target, target["original_text"], {})
    assert out.stage == "splice" and "changed underneath" in out.message


def test_py_toy_fixture_round_trips_every_function(tmp_path):
    proj = tmp_path / "py_toy"
    shutil.copytree(FIXTURES / "py_toy", proj)
    sources = ["toy.py", "util.py"]
    for t in py_lang.list_functions(proj, sources):
        work = tmp_path / "w"
        shutil.rmtree(work, ignore_errors=True)
        shutil.copytree(proj, work)
        out = py_lang.splice(work, sources, py_lang.locate(work, sources, t["key"]), t["original_text"], {})
        assert out.ok, (t["key"], out.message)
        assert (work / t["file"]).read_bytes() == (proj / t["file"]).read_bytes()
