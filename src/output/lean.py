"""Lean run output: after a finished run, keep only results and the prompts that produced them.

`[output] keep = "lean"` (config.toml default; the built-in default is "full",
and --keep-artifacts forces "full" for one run). The runners call the prune
functions once, after the lineage script / depth loop has exited 0 and after
the LLM gateway is stopped (a non-zero exit, e.g. 4 = infrastructure, keeps
everything for diagnosis). They never run during a run (later
checkpoints are seeded from earlier stage dirs, and resuming relies on them), and
an interrupted run never reaches them. The LLM cache (runs/cache/) lives outside
the output dir and is never touched.

Lineage mode, per lineage whose lineage.json is closed out (completed/stopped):

    lineage-NNN/
      lineage.json                 unchanged
      final/<source>               only when every checkpoint passed
      prompts/<checkpoint>/
        task.md                    the stage prompt
        plan.md                    the planner's plan from the passing session
        repair.md                  only if the pass came from a repair loop

plus lineages.json and results.json at the top. "Passing" comes from the
records: stages[].success / success_loop / attempt_dir, and the shim's
agent/session-NN (one per validation loop, loop L -> session L+1).

Depth mode: final/ (or variants/<dir> per accepted function when
accumulation = "independent"), summary.json, manifest.json and, per kept
accepted function, record.json, candidate.txt and prompts/{task,plan,repair}.md.
"""

from __future__ import annotations

import json
import shutil
import sys
from pathlib import Path
from typing import Any

from src import REPO_ROOT

CLOSED_STATES = ("completed", "stopped")
STAGING = ".lean-staging"


def _warn(message: str) -> None:
    print(f"[pipeline] lean output: {message}", file=sys.stderr, flush=True)


def _read_json(path: Path) -> Any:
    try:
        return json.loads(path.read_text())
    except (OSError, json.JSONDecodeError):
        return None


def _resolve(recorded: str | None, *bases: Path) -> Path | None:
    """A path as the harness recorded it: absolute, or relative to the repo (record_path) or a run dir."""
    if not recorded:
        return None
    path = Path(recorded)
    if path.is_absolute():
        return path if path.exists() else None
    for base in (REPO_ROOT, *bases):
        if (base / path).exists():
            return base / path
    return None


def _counts(path: Path | None) -> dict[str, Any] | None:
    data = _read_json(path) if path is not None and path.is_file() else None
    return data.get("counts") if isinstance(data, dict) else None


def _remove(path: Path) -> None:
    if path.is_dir() and not path.is_symlink():
        shutil.rmtree(path)
    else:
        path.unlink(missing_ok=True)


def _tally(root: Path) -> tuple[int, int]:
    files = [p for p in root.rglob("*") if p.is_file()]
    return len(files), sum(p.stat().st_size for p in files)


def report(root: Path, kept: tuple[int, int]) -> None:
    files, size = kept
    print(f"[pipeline] lean output: kept {files} files ({size / 1e6:.1f} MB) in {root}; "
          "use --keep-artifacts to keep everything", flush=True)


# ------------------------------------------------------------------ lineage mode

def _stage_attempt(stage: dict[str, Any], lineage_dir: Path, output_dir: Path) -> Path | None:
    """The directory holding a stage's metadata, logs and agent sessions.

    Since lineage schema 4 that is the checkpoint directory itself; older runs
    nest it in <checkpoint>/temp-<slug>/attempt-NNN/.
    """
    attempt = _resolve(stage.get("attempt_dir"), output_dir, lineage_dir)
    if attempt is None:
        stage_dir = lineage_dir / str(stage.get("checkpoint_id"))
        if (stage_dir / "metadata.json").is_file():
            return stage_dir
        candidates = sorted(stage_dir.glob("temp-*/attempt-*"))
        attempt = candidates[-1] if candidates else None
    return attempt


def _passing_session(stage: dict[str, Any], attempt: Path, loop: int) -> Path | None:
    sessions = sorted(p for p in (attempt / "agent").glob("session-*") if p.is_dir())
    invocations = stage.get("llm_invocations")
    if isinstance(invocations, int) and invocations != len(sessions):
        _warn(f"{attempt}: {len(sessions)} agent sessions but llm_invocations = {invocations}; plan not kept")
        return None
    session = attempt / "agent" / f"session-{loop + 1:02d}"
    return session if session.is_dir() else None


def _lineage_keep(lineage_dir: Path, output_dir: Path, record: dict[str, Any]) -> tuple[dict[str, Path], list[dict[str, Any]]]:
    """Files to keep (relative name -> source) and the per-checkpoint results."""
    keep: dict[str, Path] = {}
    results = []
    final = record.get("final_source")
    if final and (lineage_dir / final).is_file():
        keep[final] = lineage_dir / final
    for stage in record.get("stages") or []:
        checkpoint = str(stage.get("checkpoint_id"))
        attempt = _stage_attempt(stage, lineage_dir, output_dir) if stage.get("success") else None
        loop = stage.get("success_loop")
        entry: dict[str, Any] = {"checkpoint_id": checkpoint, "success": bool(stage.get("success")),
                                 "success_loop": loop, "visible": None, "hidden": None}
        results.append(entry)
        if not stage.get("success"):
            continue
        if attempt is None or not isinstance(loop, int):
            _warn(f"{lineage_dir.name} checkpoint {checkpoint}: accepted attempt not found; prompts not kept")
            continue
        entry["visible"] = _counts(attempt / f"public-validation-{loop}.json")
        entry["hidden"] = _counts(attempt / "heldout-validation.json")
        # prompt.md sits beside the attempt's files (flat layout) or one level
        # up, in temp-<slug>/ (legacy layout).
        task = attempt / "prompt.md"
        if not task.is_file():
            task = attempt.parent / "prompt.md"
        if not task.is_file():
            task = _resolve(stage.get("prompt"), output_dir, lineage_dir)
        if task is not None and task.is_file():
            keep[f"prompts/{checkpoint}/task.md"] = task
        else:
            _warn(f"{lineage_dir.name} checkpoint {checkpoint}: stage prompt not found")
        session = _passing_session(stage, attempt, loop)
        if session is not None and (session / "out" / "plan.md").is_file():
            keep[f"prompts/{checkpoint}/plan.md"] = session / "out" / "plan.md"
        if loop > 0:
            repair = attempt / f"repair-prompt-{loop}.md"
            if repair.is_file():
                keep[f"prompts/{checkpoint}/repair.md"] = repair
            else:
                _warn(f"{lineage_dir.name} checkpoint {checkpoint}: {repair.name} not found")
    return keep, results


def _replace_contents(directory: Path, keep: dict[str, Path], protect: tuple[str, ...]) -> None:
    """Stage the kept files, delete everything else (except `protect`), then move them in."""
    staging = directory / STAGING
    if staging.exists():
        shutil.rmtree(staging)
    for rel, source in keep.items():
        dest = staging / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, dest)
    for child in list(directory.iterdir()):
        if child.name not in protect and child.name != STAGING:
            _remove(child)
    if staging.exists():
        for child in list(staging.iterdir()):
            shutil.move(str(child), str(directory / child.name))
        staging.rmdir()


def prune_lineage_output(output_dir: Path) -> tuple[int, int]:
    """Prune closed-out lineages; return (files, bytes) left under output_dir."""
    output_dir = Path(output_dir)
    rows = []
    plans: list[tuple[Path, dict[str, Path]]] = []
    all_closed = True
    for lineage_dir in sorted(p for p in output_dir.glob("lineage-*") if p.is_dir()):
        record = _read_json(lineage_dir / "lineage.json")
        state = record.get("state") if isinstance(record, dict) else None
        if state not in CLOSED_STATES:
            all_closed = False
            rows.append({"lineage": lineage_dir.name, "state": state, "completed": False, "pruned": False})
            continue
        keep, checkpoints = _lineage_keep(lineage_dir, output_dir, record)
        plans.append((lineage_dir, keep))
        rows.append({
            "lineage": lineage_dir.name,
            "state": state,
            "completed": state == "completed",
            "stopping_checkpoint": record.get("failure_stage"),
            "failure_reason": record.get("failure_reason"),
            "final_source": record.get("final_source"),
            "checkpoints": checkpoints,
            "pruned": True,
        })
    if not rows:
        return _tally(output_dir)
    (output_dir / "results.json").write_text(json.dumps(rows, indent=2) + "\n")
    for lineage_dir, keep in plans:
        _replace_contents(lineage_dir, keep, protect=("lineage.json",))
    if all_closed:
        for child in list(output_dir.iterdir()):
            if child.name in ("lineages.json", "results.json") or (child.name.startswith("lineage-") and child.is_dir()):
                continue
            _remove(child)
    return _tally(output_dir)


# ------------------------------------------------------------------ depth mode

def prune_depth_output(run_dir: Path) -> tuple[int, int]:
    """Prune a finished depth run; a run dir without summary.json is left untouched."""
    run_dir = Path(run_dir)
    summary = _read_json(run_dir / "summary.json")
    if not isinstance(summary, dict):
        return (0, 0)
    records: dict[str, dict[str, Any]] = {}
    for path in sorted((run_dir / "functions").glob("*/record.json")):
        record = _read_json(path)
        if isinstance(record, dict):
            records[path.parent.name] = record
    superseded = {Path(r["rebased_from"]["dir"]).name for r in records.values()
                  if isinstance(r.get("rebased_from"), dict) and r["rebased_from"].get("dir")}
    kept_functions = [name for name, r in records.items() if r.get("accepted") and name not in superseded]

    keep: dict[str, Path] = {}
    for name in ("summary.json", "manifest.json"):
        if (run_dir / name).is_file():
            keep[name] = run_dir / name
    keep_dirs = {"final"} if (run_dir / "final").is_dir() else set()
    independent = summary.get("final_program") is None
    variant_keep = []
    for name in kept_functions:
        record = records[name]
        fdir = run_dir / "functions" / name
        loop = record.get("accepted_loop")
        if not isinstance(loop, int):
            _warn(f"{name}: record has no accepted_loop; kept the record only")
            loop = None
        attempt = fdir / f"attempt-{loop}" if loop is not None else None
        rel = f"functions/{name}"
        if attempt is not None:
            if (attempt / "candidate.txt").is_file():
                keep[f"{rel}/candidate.txt"] = attempt / "candidate.txt"
                record["candidate_file"] = f"{rel}/candidate.txt"
            task = fdir / "attempt-0" / "out" / "task.md"
            if task.is_file():
                keep[f"{rel}/prompts/task.md"] = task
            if (attempt / "out" / "plan.md").is_file():
                keep[f"{rel}/prompts/plan.md"] = attempt / "out" / "plan.md"
            if loop > 0 and (attempt / "out" / "task.md").is_file():
                keep[f"{rel}/prompts/repair.md"] = attempt / "out" / "task.md"
        record["spliced_project"] = None
        record["pruned"] = True
        staged_record = run_dir / STAGING / ".records" / name / "record.json"
        staged_record.parent.mkdir(parents=True, exist_ok=True)
        staged_record.write_text(json.dumps(record, indent=2, default=str) + "\n")
        keep[f"{rel}/record.json"] = staged_record
        if independent and (run_dir / "variants" / name).is_dir():
            variant_keep.append(name)

    staging = run_dir / STAGING
    # Stage files (the rewritten records already live under staging/.records).
    for rel, source in keep.items():
        dest = staging / rel
        if dest.resolve() == source.resolve():
            continue
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, dest)
    variants = run_dir / "variants"
    for child in list(run_dir.iterdir()):
        if child.name == STAGING or child.name in keep_dirs or (child.name == "variants" and variant_keep):
            continue
        _remove(child)
    if variant_keep:
        for child in list(variants.iterdir()):
            if child.name not in variant_keep:
                _remove(child)
    shutil.rmtree(staging / ".records", ignore_errors=True)
    for child in list(staging.iterdir()) if staging.exists() else []:
        shutil.move(str(child), str(run_dir / child.name))
    shutil.rmtree(staging, ignore_errors=True)
    return _tally(run_dir)
