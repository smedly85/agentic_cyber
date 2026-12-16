#!/usr/bin/env python3
"""The one record of a lineage run: <output-dir>/lineages.json.

    {
      "schema_version": 2, "created_at", "updated_at", "repository_commit",
      "utility", "model", "sampling": {...}, "agent": {...},
      "max_loops", "session_timeout_s", "judging": {...},
      "build_command", "heldout_command", "source_path",
      "checkpoints": [{id, name, prompt, flags, judge_command}],
      "config_fingerprint", "planned_lineage_ids",
      "lineages": {
        "lineage-001": {
          "state", "started_at", "finished_at",
          "checkpoints_completed", "failure_stage", "failure_reason", "final_source",
          "stages": [{checkpoint_id, success, stop_reason, sessions, success_session,
                      visible: [{passed, total}, ...], held_out: {passed, total},
                      candidate_sha256}]
        }
      }
    }

Every field appears once: the run's settings at the top, each lineage's outcome
under `lineages`. A lineage is written as `running` before checkpoint 000, so a
controller that dies mid-walk still leaves a countable lineage, and every stage
is written as it finishes.

Parallel lineages write the same file, so every update is a read-modify-write
under an exclusive lock (--lock, a file in the run's scratch folder) and lands
through an atomic replace.

Used from src/harness/run_lineage_experiment.sh:

    lineage_state.py --path P --lock L run --plan-json J --judging-json J ...
    lineage_state.py --path P --lock L init --lineage-id lineage-001
    lineage_state.py --path P --lock L stage --lineage-id ... --checkpoint-dir D ...
    lineage_state.py --path P --lock L finish --lineage-id ... --completed true
"""

from __future__ import annotations

import argparse
import contextlib
import datetime as dt
import fcntl
import hashlib
import json
import os
import re
import sys
import tempfile
from pathlib import Path
from typing import Any, Iterator

SCHEMA_VERSION = 2

STATE_RUNNING = "running"
STATE_STOPPED = "stopped"
STATE_COMPLETED = "completed"


class StateError(SystemExit):
    def __init__(self, message: str) -> None:
        super().__init__(f"lineage_state: {message}")


def now() -> str:
    return dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def write_atomic(path: Path, payload: Any) -> None:
    """Replace `path` with `payload` as JSON: a killed writer leaves the old or the new file."""
    path.parent.mkdir(parents=True, exist_ok=True)
    handle = tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=str(path.parent),
                                         prefix=f".{path.name}.", suffix=".tmp", delete=False)
    temporary = Path(handle.name)
    try:
        with handle:
            json.dump(payload, handle, indent=2)
            handle.write("\n")
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(temporary, path)
    except BaseException:
        temporary.unlink(missing_ok=True)
        raise


def read_json(path: Path) -> dict[str, Any]:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError:
        return {}
    except (OSError, UnicodeError, json.JSONDecodeError) as error:
        raise StateError(f"cannot read {path}: {error}") from error
    if not isinstance(data, dict):
        raise StateError(f"{path} does not contain a JSON object")
    return data


@contextlib.contextmanager
def locked(lock: Path | None) -> Iterator[None]:
    if lock is None:
        yield
        return
    lock.parent.mkdir(parents=True, exist_ok=True)
    with lock.open("a") as handle:
        fcntl.flock(handle, fcntl.LOCK_EX)
        try:
            yield
        finally:
            fcntl.flock(handle, fcntl.LOCK_UN)


def sha256(path: Path) -> str | None:
    if not path.is_file():
        return None
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def judging(condition: dict[str, Any], utility: str) -> dict[str, Any]:
    """The judging images and profile, without other utilities', other languages'
    or distribution details."""
    docker = dict(condition.get("docker") or {})
    language = utility.split("-", 1)[0]
    docker = {k: v for k, v in docker.items()
              if (utility.endswith("grep") or not k.startswith("grep_"))
              and (language == "rust" or not k.startswith("rust"))
              and (language == "py" or k != "python")
              and not k.endswith("_manifest") and k not in ("schema_version", "grep_distribution", "oracle_distribution")}
    profile = condition.get("execution_profile") or {}
    if profile:
        docker["execution_profile"] = profile.get("mode")
    return docker


def run_record(record: dict[str, Any], args: argparse.Namespace) -> dict[str, Any]:
    plan = json.loads(args.plan_json)
    provenance = dict(plan.get("model_provenance") or {})
    agent = provenance.pop("pipeline", None)
    top = {
        "schema_version": SCHEMA_VERSION,
        "created_at": record.get("created_at") or now(),
        "updated_at": now(),
        "repository_commit": args.repository_commit or None,
        "utility": plan["utility"],
        "model": plan["model"],
        "sampling": plan["sampling"],
        **({"sampling_seed_schedule": plan["sampling_seed_schedule"]} if "sampling_seed_schedule" in plan else {}),
        "agent": agent,
        **({"model_provenance": provenance} if provenance else {}),
        "max_loops": plan["max_loops"],
        "session_timeout_s": plan["timeout_seconds"],
        "judging": judging(json.loads(args.judging_json or "{}"), plan["utility"]),
        "build_command": plan["build_command"],
        "heldout_command": plan.get("extra_test_command") or None,
        "source_path": plan["source_path"],
        "checkpoints": [
            {"id": c["id"], "name": c["name"], "prompt": c["prompt"],
             "flags": c["implemented_flags"], "judge_command": c["feature_test_command"]}
            for c in plan["checkpoints"]
        ],
        "config_fingerprint": plan["config_fingerprint"],
        "planned_lineage_ids": sorted(set(record.get("planned_lineage_ids") or [])
                                      | {i for i in args.lineage_ids.split(",") if i}),
        "lineages": record.get("lineages") or {},
    }
    return top


def report_counts(path: Path) -> dict[str, int] | None:
    """{passed, total} from a judge report; None when the judge wrote none."""
    data = read_json(path) if path.is_file() else {}
    counts = data.get("counts")
    if not isinstance(counts, dict):
        return None
    return {"passed": int(counts.get("PASS", 0)), "total": int(sum(counts.values()))}


def stage_record(args: argparse.Namespace) -> dict[str, Any]:
    checkpoint = Path(args.checkpoint_dir)
    result = read_json(Path(args.result)) if args.result else {}
    candidate_sha = sha256(checkpoint / "candidate" / args.source_basename)

    reports = []
    for path in checkpoint.glob("public-validation-*.json"):
        match = re.fullmatch(r"public-validation-(\d+)\.json", path.name)
        if match:
            reports.append((int(match.group(1)), path))
    visible = [report_counts(path) for _, path in sorted(reports)]

    if not result:
        stop = "stage_runner_failure" if args.runner_exit != "0" else "stage_run_incomplete"
    else:
        stop = str(result.get("stop_reason") or "validation_failed")
    if stop == "success" and candidate_sha is None:
        stop = "candidate_missing"
    if stop == "success" and args.gate_failure:
        stop = args.gate_failure
    return {
        "checkpoint_id": args.checkpoint_id,
        "success": stop == "success",
        "stop_reason": stop,
        "sessions": result.get("sessions"),
        "success_session": result.get("success_session"),
        "visible": visible,
        "held_out": report_counts(checkpoint / "heldout-validation.json"),
        "candidate_sha256": candidate_sha,
    }


def lineage_entry(record: dict[str, Any], lineage_id: str) -> dict[str, Any]:
    entry = (record.get("lineages") or {}).get(lineage_id)
    if entry is None:
        raise StateError(f"{lineage_id} was not initialized")
    return entry


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--path", required=True, type=Path)
    parser.add_argument("--lock", type=Path)
    sub = parser.add_subparsers(dest="action", required=True)

    run = sub.add_parser("run")
    run.add_argument("--plan-json", required=True)
    run.add_argument("--judging-json", default="")
    run.add_argument("--lineage-ids", default="")
    run.add_argument("--repository-commit", default="")

    init = sub.add_parser("init")
    init.add_argument("--lineage-id", required=True)
    init.add_argument("--sampling-seed", default="")

    stage = sub.add_parser("stage")
    stage.add_argument("--lineage-id", required=True)
    stage.add_argument("--checkpoint-id", required=True)
    stage.add_argument("--checkpoint-dir", required=True)
    stage.add_argument("--result", default="")
    stage.add_argument("--source-basename", required=True)
    stage.add_argument("--runner-exit", default="0")
    stage.add_argument("--gate-failure", default="")

    finish = sub.add_parser("finish")
    finish.add_argument("--lineage-id", required=True)
    finish.add_argument("--completed", choices=("true", "false"), required=True)
    finish.add_argument("--final-source", default="")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    with locked(args.lock):
        record = read_json(args.path)
        if args.action == "run":
            record = run_record(record, args)
        elif args.action == "init":
            entry = {"state": STATE_RUNNING, "started_at": now(), "finished_at": None}
            if args.sampling_seed:
                entry["sampling_seed"] = int(args.sampling_seed)
            entry.update({"checkpoints_completed": 0, "failure_stage": None, "failure_reason": None,
                          "final_source": None, "stages": []})
            record.setdefault("lineages", {})[args.lineage_id] = entry
        elif args.action == "stage":
            entry = lineage_entry(record, args.lineage_id)
            stage = stage_record(args)
            entry["stages"] = [s for s in entry["stages"] if s["checkpoint_id"] != stage["checkpoint_id"]] + [stage]
            entry["checkpoints_completed"] = sum(1 for s in entry["stages"] if s["success"])
            if not stage["success"]:
                entry["failure_stage"] = stage["checkpoint_id"]
                entry["failure_reason"] = stage["stop_reason"]
            # The controller reads this line to decide whether the lineage goes on.
            print(stage["stop_reason"])
        else:
            entry = lineage_entry(record, args.lineage_id)
            completed = args.completed == "true"
            entry["state"] = STATE_COMPLETED if completed else STATE_STOPPED
            entry["final_source"] = (args.final_source or None) if completed else None
            entry["finished_at"] = now()
        record["updated_at"] = now()
        record["lineages"] = dict(sorted((record.get("lineages") or {}).items()))
        write_atomic(args.path, record)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except StateError as error:
        print(error, file=sys.stderr)
        raise SystemExit(2) from error
