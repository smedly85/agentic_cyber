"""Uniform language adapter + CLI (src/incontainer/lang.py)."""

from __future__ import annotations

import json
import sys
import types
from pathlib import Path

import pytest

from src.incontainer import c_lang, lang, rs_lang


def _fn(name="f", file="a.c", start=0, end=24):
    return c_lang.FnDef(name=name, file=file, start=start, end=end, line=1, macro=False, signature={"name": name})


@pytest.fixture
def c_project(tmp_path):
    (tmp_path / "a.c").write_text("int f(void) { return 0; }\nint g(void) { return 1; }\n")
    return tmp_path


def test_describe_c(c_project):
    d = lang.describe_c(c_project, _fn(end=25))
    assert d == {
        "language": "c", "key": "a.c::f", "name": "f", "file": "a.c", "start": 0, "end": 25, "line": 1,
        "macro": False, "original_text": "int f(void) { return 0; }", "signature": {"name": "f"},
    }


def test_c_dispatch_list_locate_splice(monkeypatch, c_project):
    calls = {}

    def list_definitions(project, sources, flags):
        calls["list"] = (sources, flags)
        return [_fn(end=25)]

    def locate(project, sources, flags, name, file):
        calls["locate"] = (name, file)
        return _fn(end=25)

    def splice(project, sources, flags, target, edited, allow):
        calls["splice"] = (target, edited, allow)
        return "outcome"

    monkeypatch.setattr(c_lang, "list_definitions", list_definitions)
    monkeypatch.setattr(c_lang, "locate", locate)
    monkeypatch.setattr(c_lang, "splice", splice)
    ctx = {"language": "c", "sources": ["a.c"], "flags": ["-DX"], "allow": {"allow_new_helpers": False}}
    assert [d["key"] for d in lang.list_functions(c_project, ctx)] == ["a.c::f"]
    assert calls["list"] == (["a.c"], ["-DX"])
    lang.locate(c_project, ctx, "src/x.c::f")
    assert calls["locate"] == ("f", "src/x.c")
    lang.locate(c_project, {"language": "c", "sources": ["a.c"]}, "f")  # no file part, no flags
    assert calls["locate"] == ("f", None)
    assert lang.splice(c_project, ctx, {"t": 1}, "edited") == "outcome"
    assert calls["splice"] == ({"t": 1}, "edited", {"allow_new_helpers": False})
    lang.splice(c_project, {"language": "c", "sources": ["a.c"]}, {}, "")
    assert calls["splice"][2] == {}


def test_rust_dispatch(monkeypatch, tmp_path):
    calls = {}
    monkeypatch.setattr(rs_lang, "list_functions", lambda p, root, name: calls.setdefault("list", (root, name)) and ["L"])
    monkeypatch.setattr(rs_lang, "locate", lambda p, root, name, key: calls.setdefault("locate", key))
    monkeypatch.setattr(rs_lang, "splice", lambda p, root, name, t, e, allow: ("S", allow))
    ctx = {"language": "rust", "crate_root": "src/main.rs", "crate_name": "toy", "allow": {"x": True}}
    assert lang.list_functions(tmp_path, ctx) == ["L"] and calls["list"] == ("src/main.rs", "toy")
    assert lang.locate(tmp_path, ctx, "::parse") == "::parse"
    assert lang.splice(tmp_path, ctx, {}, "e") == ("S", {"x": True})


def test_custom_lang_module(monkeypatch, tmp_path):
    mod = types.ModuleType("fake_lang_plugin_for_tests")
    mod.list_functions = lambda project, ctx: ["custom-list"]
    mod.locate = lambda project, ctx, key: {"key": key}
    mod.splice = lambda project, ctx, target, edited: ("custom", edited)
    monkeypatch.setitem(sys.modules, "fake_lang_plugin_for_tests", mod)
    ctx = {"language": "c", "lang_module": "fake_lang_plugin_for_tests"}
    assert lang.list_functions(tmp_path, ctx) == ["custom-list"]
    assert lang.locate(tmp_path, ctx, "k") == {"key": "k"}
    assert lang.splice(tmp_path, ctx, {}, "body") == ("custom", "body")


def _write_ctx(tmp_path: Path, ctx: dict) -> Path:
    path = tmp_path / "ctx.json"
    path.write_text(json.dumps(ctx))
    return path


def test_cli_list_and_locate(monkeypatch, tmp_path):
    monkeypatch.setattr(lang, "list_functions", lambda project, ctx: [{"key": "a.c::f", "project": str(project)}])
    monkeypatch.setattr(lang, "locate", lambda project, ctx, key: {"key": key, "lang": ctx["language"]})
    ctx = _write_ctx(tmp_path, {"language": "c", "sources": ["a.c"]})
    out = tmp_path / "out.json"
    assert lang.main(["list", "--project", str(tmp_path), "--context", str(ctx), "--out", str(out)]) == 0
    assert json.loads(out.read_text()) == [{"key": "a.c::f", "project": str(tmp_path)}]
    assert lang.main(["locate", "--project", str(tmp_path), "--context", str(ctx), "--key", "a.c::f", "--out", str(out)]) == 0
    assert json.loads(out.read_text()) == {"key": "a.c::f", "lang": "c"}


def test_cli_reports_errors_as_json(monkeypatch, tmp_path, capsys):
    def boom(project, ctx, key):
        raise c_lang.CLangError("definition of 'f' not found")

    monkeypatch.setattr(lang, "locate", boom)
    ctx = _write_ctx(tmp_path, {"language": "c", "sources": []})
    out = tmp_path / "out.json"
    code = lang.main(["locate", "--project", str(tmp_path), "--context", str(ctx), "--key", "f", "--out", str(out)])
    assert code == 1
    assert json.loads(out.read_text()) == {"error": "CLangError: definition of 'f' not found"}
    assert "not found" in capsys.readouterr().err


def test_cli_rejects_unknown_command(tmp_path):
    with pytest.raises(SystemExit):
        lang.main(["splice", "--project", ".", "--context", "c", "--out", "o"])
