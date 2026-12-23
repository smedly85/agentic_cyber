"""`agent-test` (src/incontainer/run_tests.py): build command, build, evaluate, CLI."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import types
from pathlib import Path

import pytest

from src.incontainer import run_tests
from src.incontainer.c_lang import SpliceOutcome

FIXTURES = Path(__file__).resolve().parents[1] / "fixtures"

# ---------------------------------------------------------------- build_command


def test_build_command_explicit_override(tmp_path):
    (tmp_path / "Makefile").write_text("all:\n")
    assert run_tests.build_command(tmp_path, {"language": "c", "build_cmd": "make -j4 prog", "sources": []}) == "make -j4 prog"


@pytest.mark.parametrize("name", ["Makefile", "makefile"])
def test_build_command_c_makefile(tmp_path, name):
    (tmp_path / name).write_text("all:\n")
    assert run_tests.build_command(tmp_path, {"language": "c", "sources": ["a.c", "b.c"]}) == ["make"]


def test_build_command_c_single_file(tmp_path):
    cmd = run_tests.build_command(tmp_path, {"language": "c", "sources": ["src/tool.c"], "flags": ["-Iinc", "-DX"]})
    assert cmd == ["clang", "-std=gnu11", "-O0", "-g", "-Iinc", "-DX", "src/tool.c", "-o", "tool"]


def test_build_command_c_multi_file(tmp_path):
    proj = tmp_path / "myprog"
    proj.mkdir()
    cmd = run_tests.build_command(proj, {"language": "c", "sources": ["a.c", "b.c"]})
    assert cmd[-2:] == ["-o", "myprog"] and cmd[-4:-2] == ["a.c", "b.c"]
    cmd = run_tests.build_command(proj, {"language": "c", "sources": ["a.c", "b.c"], "program_name": "toy"})
    assert cmd[-1] == "toy"


def test_build_command_rust(tmp_path):
    ctx = {"language": "rust", "crate_root": "prog.rs", "crate_name": "prog"}
    assert run_tests.build_command(tmp_path, ctx) == ["rustc", "-g", "--edition=2021", "prog.rs", "-o", "prog"]
    (tmp_path / "Cargo.toml").write_text("[package]\nname='x'\n")
    assert run_tests.build_command(tmp_path, ctx) == ["cargo", "build", "--offline", "--quiet"]


# ---------------------------------------------------------------- run_build


def test_run_build_success_and_failure(tmp_path):
    ok = run_tests.run_build(tmp_path, {"language": "c", "build_cmd": "echo built; echo warn >&2"}, timeout=10)
    assert ok["ok"] and ok["exit_code"] == 0 and ok["command"] == "echo built; echo warn >&2"
    assert "built" in ok["output_tail"] and "warn" in ok["output_tail"]
    bad = run_tests.run_build(tmp_path, {"language": "c", "build_cmd": "echo oops >&2; exit 3"}, timeout=10)
    assert not bad["ok"] and bad["exit_code"] == 3 and "oops" in bad["output_tail"]


def test_run_build_runs_in_project_with_env(monkeypatch, tmp_path):
    seen = {}

    def run(cmd, **kw):
        seen.update(kw, cmd=cmd)
        return subprocess.CompletedProcess(cmd, 0, "x" * 7000, "")

    monkeypatch.setattr(run_tests.subprocess, "run", run)
    monkeypatch.delenv("CC", raising=False)
    monkeypatch.delenv("CARGO_HOME", raising=False)
    (tmp_path / "Makefile").write_text("")
    res = run_tests.run_build(tmp_path, {"language": "c", "sources": ["a.c"]}, timeout=5)
    assert seen["cmd"] == ["make"] and seen["shell"] is False and seen["cwd"] == tmp_path and seen["timeout"] == 5
    assert seen["env"]["CC"] == "clang" and seen["env"]["CARGO_HOME"] == "/tmp/cargo-home"
    assert res["command"] == "make" and len(res["output_tail"]) == 6000


def test_run_build_timeout(tmp_path):
    res = run_tests.run_build(tmp_path, {"language": "c", "build_cmd": "sleep 5"}, timeout=0.2)
    assert res == {**res, "ok": False, "exit_code": 124, "output_tail": "build timed out"}
    assert res["elapsed_s"] < 3


# ---------------------------------------------------------------- evaluate

PASS_SUITE = """#!/bin/sh
# usage: run <project> --report <report>
test -f "$1/built" || { echo '{"passed":0,"failed":1,"cases":[{"name":"bin","status":"fail","detail":"not built"}]}' > "$3"; exit 1; }
if grep -q BROKEN "$1/prog.c"; then
  echo '{"passed":1,"failed":1,"cases":[{"name":"a","status":"pass"},{"name":"b","status":"fail","detail":"wrong output"}]}' > "$3"; exit 1
fi
echo '{"passed":2,"failed":0,"cases":[{"name":"a","status":"pass"},{"name":"b","status":"pass"}]}' > "$3"
"""


@pytest.fixture
def setup(tmp_path, monkeypatch):
    """A C-like project, a shell suite, and a fake lang plugin that does a plain byte splice."""
    proj = tmp_path / "project"
    proj.mkdir()
    (proj / "prog.c").write_text("int f(void) { return 0; }\n")
    (proj / ".git").mkdir()
    (proj / ".git" / "HEAD").write_text("ref")
    suite = tmp_path / "suite"
    suite.mkdir()
    (suite / "run").write_text(PASS_SUITE)
    (suite / "run").chmod(0o755)

    work_root = tmp_path / "work"
    work_root.mkdir()
    counter = iter(range(1000))

    def mkdtemp(prefix=""):
        path = work_root / f"{prefix}{next(counter)}"
        path.mkdir()
        return str(path)

    monkeypatch.setattr(run_tests.tempfile, "mkdtemp", mkdtemp)

    mod = types.ModuleType("fake_splice_lang_for_tests")

    def splice(project, ctx, target, edited):
        if "BADSIG" in edited:
            return SpliceOutcome(False, "signature", "signature changed: type", {"helpers": ["h"]})
        path = project / target["file"]
        data = path.read_text()
        path.write_text(data[: target["start"]] + edited + data[target["end"] :])
        return SpliceOutcome(True, "spliced", "ok", {"helpers": [], "includes": [], "globals_types": []})

    mod.splice = splice
    monkeypatch.setitem(sys.modules, "fake_splice_lang_for_tests", mod)
    ctx = {"language": "c", "sources": ["prog.c"], "build_cmd": "touch built", "lang_module": "fake_splice_lang_for_tests"}
    target = {"file": "prog.c", "start": 0, "end": 25, "name": "f"}
    return proj, suite, ctx, target


def test_evaluate_pass_with_splice_and_emit(setup, tmp_path):
    proj, suite, ctx, target = setup
    emit = tmp_path / "emit"
    emit.mkdir()
    (emit / "stale").write_text("old")
    res = run_tests.evaluate(proj, ctx, suite, target, "int f(void) { return 1; }", emit_dir=emit)
    assert res["ok"] and res["stage"] == "done" and res["message"] == "ok"
    assert res["summary"].splitlines()[:3] == ["SIGNATURE: OK", "BUILD: OK", "TESTS: PASS (2/2 passed)"]
    assert res["tests"]["passed"] == 2 and res["build"]["ok"]
    # emitted tree is the spliced project, without .git or stale files, before the build ran
    assert (emit / "prog.c").read_text() == "int f(void) { return 1; }\n"
    assert not (emit / "stale").exists() and not (emit / ".git").exists() and not (emit / "built").exists()
    # the input project is never modified
    assert (proj / "prog.c").read_text() == "int f(void) { return 0; }\n" and not (proj / "built").exists()


def test_evaluate_test_failure(setup):
    proj, suite, ctx, target = setup
    res = run_tests.evaluate(proj, ctx, suite, target, "int f(void) { return BROKEN; }")
    assert not res["ok"] and res["stage"] == "tests" and res["message"] == "tests failed"
    assert "TESTS: FAIL (1/2 passed)" in res["summary"] and "FAIL b: wrong output" in res["summary"]


def test_evaluate_build_error(setup):
    proj, suite, ctx, target = setup
    ctx = dict(ctx, build_cmd="echo 'prog.c:1: error: boom' >&2; exit 2")
    res = run_tests.evaluate(proj, ctx, suite, target, "int f(void) { return 1; }")
    assert not res["ok"] and res["stage"] == "build" and res["message"] == "build failed"
    assert res["summary"].startswith("BUILD: FAIL (echo") and "error: boom" in res["summary"]
    assert "tests" not in res


def test_evaluate_build_timeout(setup):
    proj, suite, ctx, target = setup
    res = run_tests.evaluate(proj, dict(ctx, build_cmd="sleep 5"), suite, None, None, build_timeout=0.2)
    assert res["stage"] == "build" and res["build"]["exit_code"] == 124 and "build timed out" in res["summary"]


def test_evaluate_splice_failure_stops_early(setup, tmp_path):
    proj, suite, ctx, target = setup
    emit = tmp_path / "emit"
    res = run_tests.evaluate(proj, ctx, suite, target, "BADSIG", emit_dir=emit)
    assert not res["ok"] and res["stage"] == "signature"
    assert res["summary"] == "SIGNATURE: FAIL\nsignature changed: type"
    assert res["additions"] == {"helpers": ["h"]} and "build" not in res and not emit.exists()


def test_evaluate_removes_work_dir_after_tests(setup, tmp_path):
    proj, suite, ctx, target = setup
    run_tests.evaluate(proj, ctx, suite, target, "int f(void) { return BROKEN; }")
    assert list((tmp_path / "work").iterdir()) == []


def test_evaluate_removes_work_dir_after_build_failure(setup, tmp_path):
    proj, suite, ctx, target = setup
    run_tests.evaluate(proj, dict(ctx, build_cmd="exit 1"), suite, target, "int f(void) { return 1; }")
    assert list((tmp_path / "work").iterdir()) == []


def test_evaluate_no_splice_baseline(setup):
    proj, suite, ctx, _ = setup
    res = run_tests.evaluate(proj, ctx, suite, None, None)
    assert res["ok"] and res["additions"] == {}
    assert not res["summary"].startswith("SIGNATURE") and res["summary"].startswith("BUILD: OK")


def test_evaluate_missing_suite_runner(setup, tmp_path):
    proj, _, ctx, _ = setup
    empty = tmp_path / "nosuite"
    empty.mkdir()
    res = run_tests.evaluate(proj, ctx, empty, None, None)
    assert not res["ok"] and res["stage"] == "tests" and "suite has no executable `run`" in res["summary"]


def test_evaluate_feedback_and_plugins(setup, monkeypatch):
    proj, suite, ctx, target = setup
    res = run_tests.evaluate(proj, ctx, suite, target, "int f(void) { return BROKEN; }", feedback={"max_failures": 0})
    assert "1 more failing cases omitted" in res["summary"]

    mod = types.ModuleType("fake_test_plugins_for_tests")

    class Runner:
        def run(self, suite, project, report):
            return {"ok": True, "passed": 9, "failed": 0, "cases": []}

    class Fmt:
        def format(self, result):
            return f"CUSTOM {result['passed']}"

    mod.Runner, mod.Fmt = Runner, Fmt
    monkeypatch.setitem(sys.modules, "fake_test_plugins_for_tests", mod)
    ctx = dict(ctx, test_runner_class="fake_test_plugins_for_tests:Runner", feedback_class="fake_test_plugins_for_tests:Fmt")
    res = run_tests.evaluate(proj, ctx, suite, None, None)
    assert res["ok"] and res["summary"] == "BUILD: OK\nCUSTOM 9"


# ---------------------------------------------------------------- CLI


def test_main_with_explicit_args(setup, tmp_path, monkeypatch, capsys):
    proj, suite, ctx, target = setup
    monkeypatch.setattr(run_tests, "SESSION_FILE", tmp_path / "missing.json")
    (tmp_path / "ctx.json").write_text(json.dumps(ctx))
    (tmp_path / "target.json").write_text(json.dumps(target))
    (tmp_path / "fn.c").write_text("int f(void) { return 1; }")
    result = tmp_path / "result.json"
    argv = ["--project", str(proj), "--context", str(tmp_path / "ctx.json"), "--target", str(tmp_path / "target.json"),
            "--function-file", str(tmp_path / "fn.c"), "--suite", str(suite), "--result", str(result)]
    assert run_tests.main(argv) == 0
    assert json.loads(result.read_text())["stage"] == "done"
    assert "TESTS: PASS (2/2 passed)" in capsys.readouterr().out
    (tmp_path / "fn.c").write_text("BADSIG")
    assert run_tests.main(argv) == 1
    assert json.loads(result.read_text())["stage"] == "signature"


def test_main_session_defaults_and_log(setup, tmp_path, monkeypatch, capsys):
    proj, suite, ctx, target = setup
    sess = tmp_path / "session"
    sess.mkdir()
    logs = tmp_path / "logs"
    logs.mkdir()
    (sess / "ctx.json").write_text(json.dumps(dict(ctx, build_cmd="sleep 5")))
    session = {"project": str(proj), "context": str(sess / "ctx.json"), "suite": str(suite),
               "log_dir": str(logs), "build_timeout_s": 0.2}
    (sess / "session.json").write_text(json.dumps(session))
    monkeypatch.setattr(run_tests, "SESSION_FILE", sess / "session.json")
    assert run_tests.main(["--no-splice"]) == 1
    assert "BUILD: FAIL" in capsys.readouterr().out
    entries = [json.loads(l) for l in (logs / "agent-test.jsonl").read_text().splitlines()]
    assert len(entries) == 1 and entries[0]["stage"] == "build" and "build timed out" in entries[0]["summary"]


# ---------------------------------------------------------------- real toolchain (optional)


def test_build_command_python_compiles_and_writes_launcher():
    cmd = run_tests.build_command(Path("."), {"language": "python", "sources": ["toy.py", "util.py"], "program_name": "toy"})
    assert cmd.startswith("python3 -m py_compile toy.py util.py && ")
    assert '> toy && chmod +x toy' in cmd and 'exec python3 "$(dirname "$0")/toy.py" "$@"' in cmd
    assert run_tests.build_command(Path("."), {"language": "python", "sources": ["a.py"], "build_cmd": "make"}) == "make"


def test_python_launcher_refuses_a_directory_with_its_name(tmp_path):
    (tmp_path / "toy.py").write_text("print(1)\n")
    (tmp_path / "toy").mkdir()
    build = run_tests.run_build(tmp_path, {"language": "python", "sources": ["toy.py"], "program_name": "toy"}, 60)
    assert not build["ok"] and "a directory has that name" in build["output_tail"]


@pytest.mark.skipif(sys.version_info < (3, 10), reason="the toy suites need python3 >= 3.10 on PATH")
def _use_pytest_python(monkeypatch):
    """The toy suite (`#!/usr/bin/env python3`) and the Python launcher (`exec python3`)
    run whatever `python3` is first on PATH; make that the interpreter running pytest."""
    monkeypatch.setenv("PATH", str(Path(sys.executable).parent) + os.pathsep + os.environ.get("PATH", ""))


def test_real_py_toy_pass_and_fail(tmp_path, monkeypatch):
    import tempfile

    _use_pytest_python(monkeypatch)

    real_mkdtemp = tempfile.mkdtemp
    monkeypatch.setattr(tempfile, "mkdtemp", lambda prefix="": real_mkdtemp(prefix=prefix, dir=tmp_path))
    proj = tmp_path / "py_toy"
    shutil.copytree(FIXTURES / "py_toy", proj)
    ctx = {"language": "python", "sources": ["toy.py", "util.py"], "program_name": "toy"}
    suite = FIXTURES / "suites" / "toy-visible"
    from src.incontainer import py_lang

    target = py_lang.locate(proj, ctx["sources"], "util.py::negate")
    good = run_tests.evaluate(proj, ctx, suite, target, "def negate(value):\n    return 0 - value\n", build_timeout=60, suite_timeout=60)
    assert good["ok"], good["summary"]
    bad = run_tests.evaluate(proj, ctx, suite, target, "def negate(value):\n    return value\n", build_timeout=60, suite_timeout=60)
    assert bad["stage"] == "tests" and "FAIL negate" in bad["summary"]
    broken = run_tests.evaluate(proj, ctx, suite, target, "def negate(value):\n    return value +\n", build_timeout=60, suite_timeout=60)
    assert broken["stage"] == "build" and "syntax error" in broken["summary"]
    method = py_lang.locate(proj, ctx["sources"], "toy.py::Accumulator.add")
    ok = run_tests.evaluate(proj, ctx, suite, method, "    def add(self, value):\n        self.total = self.total + value\n", build_timeout=60, suite_timeout=60)
    assert ok["ok"], ok["summary"]


@pytest.mark.skipif(shutil.which("clang") is None or shutil.which("make") is None, reason="clang/make not installed")
def test_real_c_toy_pass_and_fail(tmp_path, monkeypatch):
    import tempfile

    _use_pytest_python(monkeypatch)

    real_mkdtemp = tempfile.mkdtemp
    monkeypatch.setattr(tempfile, "mkdtemp", lambda prefix="": real_mkdtemp(prefix=prefix, dir=tmp_path))
    proj = tmp_path / "c_toy"
    shutil.copytree(FIXTURES / "c_toy", proj)
    ctx = {"language": "c", "sources": ["main.c", "util.c"]}
    suite = FIXTURES / "suites" / "toy-visible"
    from src.incontainer import c_lang

    fn = c_lang.locate(proj, ctx["sources"], [], "negate", None)
    target = {"name": fn.name, "file": fn.file, "start": fn.start, "end": fn.end,
              "original_text": c_lang.function_text(proj, fn), "signature": fn.signature}
    good = run_tests.evaluate(proj, ctx, suite, target, "long negate(long value) { return 0 - value; }", build_timeout=60, suite_timeout=60)
    assert good["ok"], good["summary"]
    bad = run_tests.evaluate(proj, ctx, suite, target, "long negate(long value) { return value; }", build_timeout=60, suite_timeout=60)
    assert bad["stage"] == "tests" and "FAIL negate" in bad["summary"]
    broken = run_tests.evaluate(proj, ctx, suite, target, "long negate(long value) { return value }", build_timeout=60, suite_timeout=60)
    assert broken["stage"] == "build" and "compilation failed after splicing" in broken["summary"]


def test_ignore_keeps_directories_that_hold_listed_sources(tmp_path):
    names = [".git", "target", "__pycache__", "src"]
    assert run_tests._ignore({})(str(tmp_path), names) == {".git", "target", "__pycache__"}
    assert run_tests._ignore({"keep_dirs": ["target"]})(str(tmp_path), names) == {".git", "__pycache__"}
