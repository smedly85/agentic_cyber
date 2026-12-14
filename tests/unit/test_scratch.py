"""Scratch folders: a run's working files live outside its output and are removed."""
from __future__ import annotations

from contextlib import contextmanager

import pytest

from src.config import load_config
from src.lineage import runner as lineage_runner
from src.output import scratch
from src.sandbox import docker, llm_gateway


def test_remove_tree_deletes_a_folder_and_a_missing_path_is_fine(tmp_path):
    tree = tmp_path / "work"
    (tree / "a" / "b").mkdir(parents=True)
    (tree / "a" / "b" / "f.txt").write_text("x")
    assert scratch.remove_tree(tree) and not tree.exists()
    assert scratch.remove_tree(tmp_path / "missing")


def test_run_scratch_is_removed_even_when_the_run_fails(tmp_path, monkeypatch):
    monkeypatch.setattr(docker, "temp_base", lambda environ=None: tmp_path)
    seen = {}
    with pytest.raises(RuntimeError):
        with scratch.run_scratch("lineage") as work:
            (work / "file").write_text("x")
            seen["work"] = work
            raise RuntimeError("boom")
    assert seen["work"].parent == tmp_path and not seen["work"].exists()


def test_lineage_runner_keeps_working_files_in_scratch(tmp_path, monkeypatch):
    """The shim's private dir, the script's TMPDIR and --scratch-dir sit in one
    scratch folder under docker.temp_base(), removed after the run; the output
    dir is not used for any of them."""
    base = tmp_path / "temp-base"
    base.mkdir()
    out = tmp_path / "out"
    monkeypatch.setattr(docker, "temp_base", lambda environ=None: base)
    monkeypatch.setattr(docker, "resolve_image", lambda *a, **k: "sha256:img")
    monkeypatch.setattr(lineage_runner, "summarize", lambda out: None)
    traces = {}

    @contextmanager
    def fake_gateway(config, trace_dir, *, mock=False, dry_run=False):
        traces["dir"] = trace_dir
        yield None

    monkeypatch.setattr(llm_gateway, "gateway_for_run", fake_gateway)
    seen = {}

    def fake_script(config, mode, args, env, private, *rest):
        seen.update(tmpdir=env["TMPDIR"], private=private, existed=private.is_dir(),
                    scratch_dir=args[args.index("--scratch-dir") + 1])
        return 0

    monkeypatch.setattr(lineage_runner, "_run_script", fake_script)
    cfg = load_config(None, None, {"lineage.utility": "c-mkdir", "lineage.output_dir": str(out)},
                      environ={"AGENT_WORKER_MODEL": "w", "AGENT_API_BASE": "http://localhost:11434"})
    assert lineage_runner.run_lineage(cfg) == 0
    work = seen["private"].parent
    assert work.parent == base and seen["existed"]
    assert seen["tmpdir"] == str(work / "tmp") and seen["scratch_dir"] == str(work / "stages")
    assert traces["dir"].parent == work
    assert not work.exists()  # removed after the run
    assert not (out / "pipeline" / "llm-trace").exists()
