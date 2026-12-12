"""Docker case adapter: what enters a candidate container and how the
candidate is run there.

Regression tests for the judge bug where only a hand-listed subset of case
fields reached the candidate container (dropping cwd, time_paths, ...) and
only the case's working directory was given to the candidate, so a case
operand such as '../copse/oak' escaped and aborted the whole judge. No Docker
or root needed: the supervisor is driven with a recording Popen and a no-op
chown. The live sandbox checks are in test_case_sandbox.py.
"""

from __future__ import annotations

import gzip
import json
import os
import sys
import types
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "src" / "harness"))

import docker_benchmark as db  # noqa: E402
import docker_benchmark_worker as worker  # noqa: E402

C_SELECTORS = ("c-cp", "c-mkdir", "c-mv", "c-sort", "c-grep")


def corpus(selector, split):
    path = REPO / "coreutils" / selector.split("-", 1)[1] / "testcases" / split / "cases.json.gz"
    return json.loads(gzip.decompress(path.read_bytes()))["cases"]


# --- field passthrough ---------------------------------------------------------

def test_case_fields_resolves_literals_loops_and_constants():
    source = '''
KEYS = ("alpha", "beta")
def f(case):
    case["args"]; case.get("cwd"); "umask" in case
    for k in ("x", "y"):
        case.get(k)
    {key: case.get(key, []) for key in KEYS}
'''
    assert db.case_fields(source) == {"args", "cwd", "umask", "x", "y", "alpha", "beta"}


def test_case_fields_refuses_an_unresolvable_key():
    with pytest.raises(db.InfrastructureError):
        db.case_fields("def f(case, k):\n    return case[k]\n")
    assert db.case_fields("def f(case, k):\n    return case[k]\n", strict=False) == set()


@pytest.mark.parametrize("selector,required", [
    ("c-mkdir", {"cwd", "time_paths", "snapshot_unreadable", "abs_targets", "faults", "env"}),
    ("c-grep", {"cwd", "mode", "stdin_path", "stdout_path", "stdout_append", "stdin_chunks",
                "unordered", "env"}),
    ("c-mv", {"xdev", "stdin_tty", "origin_paths", "link_paths", "atime_paths", "faults"}),
    ("c-cp", {"mode_paths", "time_paths", "link_paths", "alloc_paths", "atime_paths"}),
    ("c-sort", {"fixture", "stdin_path", "stdin_source", "output_file", "observe_tree", "stdin_gen"}),
])
def test_engine_inputs_are_derived_from_the_engine(selector, required):
    fields = db.engine_case_fields(selector)
    assert required <= fields
    assert not fields & db.CONTROLLER_ONLY


@pytest.mark.parametrize("selector", C_SELECTORS)
def test_every_engine_input_of_every_case_reaches_the_container(selector):
    accepted = db.engine_case_fields(selector)
    for split in ("visible", "hidden"):
        for case in corpus(selector, split):
            sent = db.input_case(case, selector)
            assert set(sent) == set(case) & accepted, case["name"]
            assert not set(sent) & db.CONTROLLER_ONLY
            for key in set(sent) - set(db.NESTED_INPUTS):
                assert sent[key] == case[key]


def test_mkdir_cwd_case_keeps_its_working_directory():
    case = next(c for c in corpus("c-mkdir", "visible") if c["name"] == "parents-cwd-subdir-p")
    sent = db.input_case(case, "c-mkdir")
    assert sent["cwd"] == case["cwd"] and sent["args"] == case["args"]
    assert any(a.startswith("../") for a in sent["args"])
    for secret in ("tree", "exit_code", "stdout_b64", "stderr_b64", "name", "tags", "flags"):
        assert secret not in sent


def test_unknown_field_is_refused_not_dropped():
    with pytest.raises(db.InfrastructureError, match="surprise"):
        db.input_case({"name": "x", "args": [], "surprise": 1}, "c-mkdir")


def test_expectations_never_enter_even_if_an_engine_read_them(monkeypatch):
    monkeypatch.setattr(db, "engine_case_fields", lambda selector: frozenset({"args"}))
    sent = db.input_case({"args": ["a"], "exit_code": 0, "stdout_b64": "", "tree": {}}, "c-mkdir")
    assert sent == {"args": ["a"]}


def test_nested_output_file_keeps_only_its_path():
    case = {"args": ["-o", "out"], "output_file": {"path": "out", "contents_b64": "c2VjcmV0"}}
    assert db.input_case(case, "c-sort")["output_file"] == {"path": "out"}


def test_case_container_has_second_filesystem_and_descriptors(monkeypatch):
    monkeypatch.setattr(db, "settings", lambda: {"platform": "linux/amd64", "oracle_image": "o",
                                                 "compiler_image": "c"})
    case = db.command("case", "n")
    mount = db.CASE_SECOND_FS
    assert any(a.startswith(mount + ":") for a in case)
    assert case[case.index("--ulimit") + 1] == "nofile=4096:4096"
    assert ["--network", "none"] == case[case.index("--network"):case.index("--network") + 2]
    judge = db.command("judge", "n")
    assert judge[judge.index("--ulimit") + 1] == "nofile=256:256"
    assert not any(a.startswith(mount) for a in judge)
    assert worker.CASE_SECOND_FS == db.CASE_SECOND_FS


# --- candidate execution ---------------------------------------------------------

@pytest.fixture
def temp(tmp_path, monkeypatch):
    base = tmp_path / "tmp"
    base.mkdir()
    monkeypatch.setattr(worker.tempfile, "tempdir", str(base))
    return base


def test_case_root_is_the_whole_case_directory(temp):
    case = temp / "tmpcase"
    (case / "sub" / "deeper").mkdir(parents=True)
    candidate = temp / "candidate-x"
    candidate.mkdir()
    assert worker.case_root(case / "sub" / "deeper", (candidate,)) == case
    assert worker.case_root(case, (candidate,)) == case
    for bad in (temp, temp.parent, candidate, candidate / "sub", temp / "harness", temp / "xdev",
                temp / "xdev" / "mv-xdev-1"):
        bad.mkdir(parents=True, exist_ok=True)
        with pytest.raises(RuntimeError):
            worker.case_root(bad, (candidate,))
    with pytest.raises(RuntimeError):
        worker.case_root(str(case) + "/../../outside", (candidate,))
    (temp / "link").symlink_to(case)
    with pytest.raises(RuntimeError):
        worker.case_root(temp / "link", (candidate,))


def test_give_to_child_walks_trees_deeper_than_the_descriptor_limit(temp, monkeypatch):
    owned = []
    monkeypatch.setattr(worker.os, "chown", lambda p, *a, **k: owned.append(p))
    top = temp / "tmpdeep"
    top.mkdir()
    os.chdir(top)
    try:
        for _ in range(600):  # deeper than RLIMIT_NOFILE 256 and PATH_MAX/4
            os.mkdir("oak")
            os.chdir("oak")
        Path("leaf").write_text("x")
        os.symlink("../../nowhere", "link")
        os.chmod("leaf", 0o4755)
    finally:
        os.chdir(REPO)
    before = os.getcwd()
    worker.give_to_child(top)
    assert os.getcwd() == before
    assert len(owned) == 1 + 600 + 2


@pytest.fixture
def sandboxed(temp, monkeypatch):
    """sandboxed_executor with a recording Popen and no privileged calls."""
    owned = []
    monkeypatch.setattr(worker.os, "chown", lambda p, *a, **k: owned.append(os.path.abspath(p)))
    seen = {"owned": owned}

    class Recorder:
        def __init__(self, argv, **kwargs):
            seen.update(argv=argv, kwargs=kwargs)
            self.pid, self.returncode = 0, 0

        def communicate(self, *a, **k):
            return b"", b""

    monkeypatch.setattr(worker.subprocess, "Popen", Recorder)
    monkeypatch.setattr(worker.os, "killpg", lambda *a: None)
    engine = types.SimpleNamespace(subprocess=types.SimpleNamespace(PIPE=-1), _original_execute=None)
    worker.sandboxed_executor(engine, "mkdir", b"\x7fELF", "c", case_env={"TERM": "dumb"})
    return engine, seen


def test_candidate_runs_in_place_on_its_whole_case_directory(temp, sandboxed):
    engine, seen = sandboxed
    executable = Path(engine.EXECUTABLE_PATH)
    assert executable.parent.parent == temp and executable.read_bytes() == b"\x7fELF"
    assert oct(executable.stat().st_mode & 0o7777) == "0o555"
    assert oct(executable.parent.stat().st_mode & 0o7777) == "0o755"
    assert engine.EXECUTION_UID == 1000
    root = temp / "tmpcase"
    (root / "sub").mkdir(parents=True)
    (root / "copse").mkdir()
    proc = engine.subprocess.Popen(
        ["mkdir", "-p", "../copse/oak"], cwd=str(root / "sub"),
        env={"LC_ALL": "C", "TERM": "dumb", "SECRET_TOKEN": "x", "PATH": "/usr/bin", "LD_PRELOAD": "x"},
        stdout=-1, stderr=-1)
    kwargs = seen["kwargs"]
    # No chroot and no move: the child runs on the case directory itself, and
    # exactly that directory (and nothing else) was given to it.
    assert kwargs["cwd"] == str(root / "sub")
    # The case tree, plus the candidate's private HOME: an empty directory
    # outside the case tree, so nothing a runtime writes under $HOME (Rosetta's
    # .cache/rosetta) can appear in an observed tree.
    home = Path(kwargs["env"]["HOME"])
    assert home.name.startswith("candidate-home-") and root not in home.parents
    assert sorted(seen["owned"]) == sorted(map(str, (root, root / "sub", root / "copse", home)))
    assert kwargs["close_fds"] is True and kwargs["start_new_session"] is True
    assert kwargs["executable"] == str(executable)
    assert kwargs["stdin"] == worker.subprocess.DEVNULL  # never the request channel
    assert seen["argv"] == ["mkdir", "-p", "../copse/oak"]
    assert kwargs["env"]["TERM"] == "dumb" and kwargs["env"]["LC_ALL"] == "C"
    assert "SECRET_TOKEN" not in kwargs["env"] and "LD_PRELOAD" not in kwargs["env"]
    assert kwargs["env"]["PATH"] == "/nonexistent" and home.is_dir()
    assert callable(kwargs["preexec_fn"])
    proc.communicate()
    assert root.is_dir() and sorted(p.name for p in root.iterdir()) == ["copse", "sub"]
    assert not home.exists()  # removed once the candidate has finished


def test_candidate_refuses_a_working_directory_outside_any_case(temp, sandboxed):
    engine, seen = sandboxed
    popen = engine.subprocess.Popen
    with pytest.raises(RuntimeError):
        popen(["mkdir", "x"], cwd=str(temp), env={})
    with pytest.raises(RuntimeError):
        popen(["mkdir", "x"], cwd=str(Path(engine.EXECUTABLE_PATH).parent), env={})
    assert not seen["owned"]


def test_preexec_drops_privileges_then_limits_then_engine_hook(temp, sandboxed, monkeypatch):
    engine, seen = sandboxed
    root = temp / "tmpcase2"
    root.mkdir()
    calls = []
    engine.subprocess.Popen(["mkdir", "x"], cwd=str(root), env={},
                            preexec_fn=lambda: calls.append(("engine", ())))
    for name in ("setgroups", "setresgid", "setresuid"):
        monkeypatch.setattr(worker.os, name, lambda *a, _n=name: calls.append((_n, a)))
    monkeypatch.setattr(worker, "_prctl", lambda *a: calls.append(("prctl", a)) or 0)
    monkeypatch.setattr(worker, "check_dropped", lambda: calls.append(("check", ())))
    monkeypatch.setattr(worker, "set_child_limits", lambda: calls.append(("limits", ())))
    for forbidden in ("chroot", "chdir"):
        monkeypatch.setattr(worker.os, forbidden, lambda *a, _n=forbidden: calls.append((_n, a)))
    seen["kwargs"]["preexec_fn"]()
    assert calls == [("setgroups", ([],)), ("setresgid", (1000, 1000, 1000)),
                     ("setresuid", (1000, 1000, 1000)), ("prctl", (38, 1, 0, 0, 0)),
                     ("check", ()), ("limits", ()), ("engine", ())]


def test_drop_refuses_when_no_new_privs_cannot_be_set(monkeypatch):
    for name in ("setgroups", "setresgid", "setresuid"):
        monkeypatch.setattr(worker.os, name, lambda *a: None)
    monkeypatch.setattr(worker, "_prctl", lambda *a: -1)
    with pytest.raises(RuntimeError, match="no_new_privs"):
        worker.drop_privileges()


@pytest.mark.parametrize("utility", ("cp", "mkdir", "mv", "sort", "grep"))
def test_non_root_cases_are_judged_by_the_candidate_uid(utility, monkeypatch):
    """The case supervisor is root and runs the candidate as uid 1000
    (EXECUTION_UID); a needs_non_root case must run, not be skipped as root."""
    import importlib.util
    path = REPO / "coreutils" / utility / "testcases/harness/engine.py"
    spec = importlib.util.spec_from_file_location(f"engine_uid_{utility}", path)
    engine = importlib.util.module_from_spec(spec)
    monkeypatch.setitem(sys.modules, spec.name, engine)
    spec.loader.exec_module(engine)
    monkeypatch.setattr(os, "geteuid", lambda: 0)
    engine.EXECUTION_UID = worker.CHILD_UID
    if utility == "grep":
        assert not engine.is_root()
    else:
        source = path.read_text()
        assert 'globals().get("EXECUTION_UID", os.geteuid())' in source
