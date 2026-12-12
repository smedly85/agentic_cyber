#!/usr/bin/env python3
"""Aggregate a lineage run produced by src/harness/run_lineage_experiment.sh.

The experimental unit is a LINEAGE: one independent walk through every
checkpoint of a utility, where each stage inherits only the source the previous
stage of that same lineage produced.

Four questions are reported separately, because they need different populations
and different baselines and must not be blended:

  A. RELIABILITY, over every lineage STARTED. Public checkpoint completion and
     end-to-end functional success are reported separately, along with stopping
     checkpoint, infrastructure attrition, and repair usage per checkpoint.

  B. FINAL-POPULATION DIVERSITY, over end-to-end functionally successful finals
     only.
     Delegated wholesale to `src/harness/analyze_experiment.py` by materializing the
     population as a view it already knows how to read.

  C. PER-STAGE MAINTENANCE CHANGE, for each successful transition inside a
     lineage: checkpoint N's candidate against checkpoint N-1's source. This is
     the only correct baseline for "how much did this maintenance task change",
     and it is computed here because the pairing is per attempt.

  D. TOTAL LINEAGE CHANGE, the final source against that same lineage's own
     checkpoint 000 source. Labelled as total change across the trajectory, not
     as a single maintenance step.

There is no natural shared source baseline for a final population: each lineage
generated its own checkpoint 000 independently, so no lineage's source is a
meaningful predecessor of another's final. The view therefore uses the empty
translation unit -- the same baseline a `--source-mode new` experiment already
uses -- which is correct for the structural and clustering metrics (every member
shares one constant baseline, and the comparisons among finals are pairwise) and
meaningless for the churn metrics (difference from nothing is program size, not
maintenance effort). Those churn metrics are therefore reported as UNSUPPORTED
in the final view, by name, and are answered properly by C and D instead. See
`BASELINE_DEPENDENT_METRICS`.

Reliability and diversity deliberately use different denominators, and both are
always reported:

    lineages started                    = every lineage the run attempted
    publicly completed lineages         = those that passed every checkpoint
    functionally successful finals      = public completers whose final held-out
                                          evaluation explicitly passed

A lineage that stopped is retained and counted. It is never replaced with
another attempt to keep the number of finals round. Public completion and
functional success rates use the all-started denominator; a functional rate is
left unknown when any required outcome is unknown.

Usage:
  python3 src/harness/analyze_lineages.py --lineage-root runs/lineages/sort/MODEL/temp-0
  python3 src/harness/analyze_lineages.py --lineage-root DIR --checkpoint-diversity
  python3 src/harness/analyze_lineages.py --lineage-root DIR --skip-diversity
"""

from __future__ import annotations

import argparse
import csv
import json
import shutil
import statistics
import subprocess
import sys
from pathlib import Path
from typing import Any, Mapping, Sequence

SCHEMA_VERSION = 5
REPO_ROOT = Path(__file__).resolve().parents[2]

sys.path.insert(0, str(REPO_ROOT / "src" / "harness"))

from analysis.security_results import aggregate_security_results  # noqa: E402

# Reused, never reimplemented: the interval formula lives with the other
# diversity statistics. It is imported on first use rather than at module
# import, because src/harness/analysis/diversity_metrics.py pulls in NumPy and
# scikit-learn -- a machine that can still aggregate lineage outcomes without
# the clustering stack should get its counts and an explicit note, not an
# ImportError.
_WILSON: dict[str, Any] = {"function": None, "unavailable_reason": None}


def wilson(successes: int, total: int) -> dict[str, Any] | None:
    if _WILSON["function"] is None and _WILSON["unavailable_reason"] is None:
        try:
            from analysis.diversity_metrics import wilson_interval
        except ImportError as error:
            _WILSON["unavailable_reason"] = (
                f"src/harness/analysis/diversity_metrics.py is unimportable "
                f"({error}); install src/harness/analysis-requirements.txt for "
                "confidence intervals"
            )
        else:
            _WILSON["function"] = wilson_interval
    function = _WILSON["function"]
    return function(successes, total) if function else None


# Copied into a population view alongside metadata.json and candidate/. These
# are the small per-attempt artifacts analyze_experiment.py knows how to read;
# Backend logs are deliberately not copied, because a view exists to compare
# sources and the session transcript stays with the stage run that produced it.
#
# diff-numstat / untracked-files / changed-files are deliberately NOT copied:
# they record the stage's churn against its own seed, and dropping them into a
# view whose baseline is the empty translation unit would let a baseline-
# dependent number look consistent when it is not. Per-stage churn is reported
# by this script instead, against the right baseline. See
# BASELINE_DEPENDENT_METRICS.
VIEW_ATTEMPT_FILES = (
    "build.log",
    "base-tests.log",
    "feature-tests.log",
    "extra-tests.log",
    "security-tests.log",
    "security_results.json",
)

# Metrics in a population view's report that are computed against the view's
# baseline. For a final population that baseline is the empty translation unit,
# so each of these measures the whole program rather than a maintenance step and
# must not be read as change. They are named here, echoed into the report, and
# answered properly by the per-stage (C) and total-lineage (D) sections.
#
# NOT listed, because they remain valid: the architecture and strategy
# clustering, the family/Vendi/discovery/repetition summaries, and the pairwise
# distances. Those compare members with each other; every member shares the one
# constant baseline, so it cancels.
BASELINE_DEPENDENT_METRICS = (
    "lines_added",
    "lines_deleted",
    "lines_edited",
    "files_edited",
    "tracked_files_edited",
    "untracked_files_created",
    "functions_edited_count",
    "functions_created_count",
    "functions_deleted_count",
    "gumtree_edit_actions",
    "gumtree_normalized_edit_distance",
)

LINEAGE_CHANGE_SUMMARY_FIELDS = (
    "checkpoint_id",
    "checkpoint_name",
    "successful_transitions",
    "measured_transitions",
    "mean_lines_added",
    "mean_lines_deleted",
    "mean_lines_edited",
    "median_lines_edited",
    "mean_functions_edited",
    "mean_functions_created",
    "mean_functions_deleted",
)

SECURITY_STAGE_SUMMARY_FIELDS = (
    "checkpoint_id",
    "checkpoint_name",
    "population_n",
    "security_measurement_coverage",
    "static_finding_prevalence",
    "mean_flawfinder_findings",
    "median_flawfinder_findings",
    "mean_findings_per_kloc",
    "median_findings_per_kloc",
    "unsafe_api_prevalence",
    "mean_unsafe_call_count",
    "distinct_cwe_count",
)

SECURITY_TRANSITION_FIELDS = (
    "lineage_id",
    "from_checkpoint",
    "to_checkpoint",
    "analysis_status",
    "unavailable_reason",
    "flawfinder_findings_before",
    "flawfinder_findings_after",
    "flawfinder_finding_delta",
    "findings_per_kloc_before",
    "findings_per_kloc_after",
    "findings_per_kloc_delta",
    "unsafe_calls_before",
    "unsafe_calls_after",
    "unsafe_call_delta",
    "cwe_set_before",
    "cwe_set_after",
    "newly_observed_cwes",
    "no_longer_observed_cwes",
)

# Reused, never reimplemented: the churn and function-change formulas live in
# the canonical analyzer. Imported on first use because that module pulls in
# NumPy and scikit-learn at import time.
_ANALYZER: dict[str, Any] = {"module": None, "unavailable_reason": None}
_SECURITY: dict[str, Any] = {"module": None, "unavailable_reason": None}


def experiment_analyzer():
    """`scripts.analyze_experiment`, or None with a recorded reason."""
    if _ANALYZER["module"] is None and _ANALYZER["unavailable_reason"] is None:
        try:
            import analyze_experiment
        except ImportError as error:
            _ANALYZER["unavailable_reason"] = (
                f"src/harness/analyze_experiment.py is unimportable ({error}); "
                "install src/harness/analysis-requirements.txt for change metrics"
            )
        else:
            _ANALYZER["module"] = analyze_experiment
    return _ANALYZER["module"]


def security_analyzer():
    """`analysis.security_diagnostics`, imported only when RQ3 is requested."""
    if _SECURITY["module"] is None and _SECURITY["unavailable_reason"] is None:
        try:
            from analysis import security_diagnostics
        except ImportError as error:
            _SECURITY["unavailable_reason"] = str(error)
        else:
            _SECURITY["module"] = security_diagnostics
    return _SECURITY["module"]


class LineageError(SystemExit):
    def __init__(self, message: str) -> None:
        super().__init__(f"analyze_lineages: {message}")


def read_json(path: Path) -> dict[str, Any]:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, json.JSONDecodeError) as error:
        raise LineageError(f"cannot read {path}: {error}") from error


def write_json(path: Path, value: Any) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def write_csv(path: Path, rows: list[dict[str, Any]], columns: list[str]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=columns)
        writer.writeheader()
        for row in rows:
            writer.writerow({column: row.get(column) for column in columns})


# ---------------------------------------------------------------------------
# Locating a stage's files
# ---------------------------------------------------------------------------


def lineage_directory(record: Mapping[str, Any]) -> Path:
    """Where this lineage actually lives, as `load_run` resolved it.

    `load_run` is the only thing that knows the root the caller asked for, so a
    record that did not come through it cannot be located on disk and must say
    so rather than fall back to a recorded string.
    """
    directory = record.get("_dir")
    if not isinstance(directory, Path):
        raise LineageError(
            f"lineage {record.get('lineage_id')!r} was not loaded through "
            "load_run(), so its location under --lineage-root is unknown"
        )
    return directory


def resolve_stage_paths(
    lineage_dir: Path, stage: Mapping[str, Any]
) -> dict[str, Path]:
    """Where one stage's files are NOW, derived from the root being analyzed.

    A stage record stores `stage_dir`, `attempt_dir`, `candidate` and
    `test_bundle_dir` as absolute paths baked in when the run was generated.
    Those are provenance -- what happened, on the machine it happened on -- and
    they are wrong as filesystem locations the moment the run is copied to
    another host or the run directory is renamed, both of which have already
    happened to runs in this repository. Opening them directly made an analysis
    fail on a run whose files were all present and intact.

    So every location is rebuilt here from `--lineage-root` (which `load_run`
    resolved into `_dir`), the stage's own `checkpoint_id`, and the layout
    `run_lineage_experiment.sh` writes. Since lineage schema 4 a stage's files
    sit directly in its checkpoint directory:

        <lineage_dir>/<checkpoint_id>/candidate/<basename>
        <lineage_dir>/<checkpoint_id>/experiment.json
        <lineage_dir>/<checkpoint_id>/test-bundle

    Runs written before that nest the stage's files one level per removed
    sweep dimension, and are still read:

        <lineage_dir>/<checkpoint_id>/temp-<slug>/attempt-NNN/candidate/<basename>
        <lineage_dir>/<checkpoint_id>/temp-<slug>/experiment.json

    In that legacy layout the temperature slug and attempt number are found by
    globbing rather than by editing the recorded string, because the recorded
    string is exactly what cannot be trusted. A legacy stage that does not
    resolve to exactly one attempt directory is an error: picking one of
    several would silently attribute a measurement to whichever the filesystem
    happened to list first.
    """
    checkpoint_id = stage.get("checkpoint_id")
    if checkpoint_id is None:
        raise LineageError(
            f"a stage of {lineage_dir.name} has no checkpoint_id, so its files "
            "cannot be located under the lineage root"
        )
    stage_dir = lineage_dir / str(checkpoint_id)
    attempts = sorted(
        path for path in stage_dir.glob("temp-*/attempt-*") if path.is_dir()
    )
    if (stage_dir / "metadata.json").is_file():
        if attempts:
            raise LineageError(
                f"{stage_dir} holds both a flat stage (metadata.json) and "
                f"{len(attempts)} temp-*/attempt-* directories; which one "
                "produced the recorded candidate cannot be told"
            )
        attempt_dir = stage_dir
        experiment_json = stage_dir / "experiment.json"
    else:
        if not attempts:
            raise LineageError(
                f"neither metadata.json nor a temp-*/attempt-* directory under "
                f"{stage_dir}; the stage's files are not present under "
                "--lineage-root"
            )
        if len(attempts) > 1:
            raise LineageError(
                f"{len(attempts)} temp-*/attempt-* directories under {stage_dir} "
                f"({', '.join(path.name for path in attempts)}); a stage must "
                "have exactly one, and guessing which one produced the "
                "recorded candidate would be a fabricated measurement"
            )
        attempt_dir = attempts[0]
        experiment_json = attempt_dir.parent / "experiment.json"

    basename = stage.get("candidate_source_basename")
    if not basename:
        raise LineageError(
            f"stage {checkpoint_id} of {lineage_dir.name} records no "
            "candidate_source_basename, so its candidate cannot be named"
        )
    return {
        "stage_dir": stage_dir,
        "attempt_dir": attempt_dir,
        "experiment_json": experiment_json,
        "test_bundle_dir": stage_dir / "test-bundle",
        "candidate": attempt_dir / "candidate" / str(basename),
    }


# ---------------------------------------------------------------------------
# Loading
# ---------------------------------------------------------------------------


# A lineage that started but whose record never reached a terminal state. The
# controller marks a record `completed` or `stopped`; anything else at analysis
# time means the controller itself died, so the lineage is counted as started
# and reported under its own reason rather than as an implementation failure.
INTERRUPTED_STATE = "controller_interrupted"


def incomplete_record(directory: Path, reason: str) -> dict[str, Any]:
    """A minimal record for a lineage whose own record is absent or unusable."""
    return {
        "lineage_id": directory.name,
        "state": INTERRUPTED_STATE,
        "incomplete_reason": reason,
        "public_checkpoint_completion": False,
        "end_to_end_success": False,
        "failure_stage": None,
        "failure_reason": reason,
        "stages": [],
        "_dir": directory,
    }


def classify(record: Mapping[str, Any]) -> str:
    """completed | stopped | controller_interrupted, from the record's state.

    Older records predate the `state` field; for those the terminal flags still
    decide, so a finished run analyzed with a newer analyzer is unaffected.
    """
    state = record.get("state")
    if state in {"completed", "stopped", INTERRUPTED_STATE}:
        return INTERRUPTED_STATE if state == INTERRUPTED_STATE else state
    if state == "running":
        return INTERRUPTED_STATE
    if (record.get("public_checkpoint_completion") is True
            or record.get("end_to_end_success") is True):
        return "completed"
    if record.get("finished_at") or record.get("failure_stage"):
        return "stopped"
    return INTERRUPTED_STATE


def public_checkpoint_completed(record: Mapping[str, Any]) -> bool:
    """Whether every public checkpoint passed and produced a promotable source.

    Schema <=2 called this `end_to_end_success`. That legacy field is read only
    as public-completion evidence; it never fabricates a hidden outcome.
    """
    if "public_checkpoint_completion" in record:
        completed = record.get("public_checkpoint_completion") is True
    else:
        completed = record.get("end_to_end_success") is True
    return completed and classify(record) == "completed"


def lineage_functional_outcome(record: Mapping[str, Any]) -> dict[str, Any]:
    """Derive explicit public and final-held-out outcomes for one lineage.

    The suite runner's held-out verdict codes are 0 (pass) and 1 (candidate
    failure). Missing codes and non-verdict codes such as wrapper/configuration
    failure (2) or platform incompatibility (3) are unevaluated, not model
    failures. A public validation stop is a known end-to-end failure; a
    controller interruption remains unknown.
    """
    public_completed = public_checkpoint_completed(record)
    legacy_public = record.get("end_to_end_success") is True
    base = {
        "lineage_id": record.get("lineage_id"),
        "lineage_state": classify(record),
        "public_checkpoint_completion": public_completed,
        "final_hidden_evaluated": False,
        "final_hidden_pass": None,
        "final_hidden_status": "not_reached",
        "final_extra_test_exit_code": None,
        "end_to_end_functional_success": False,
        "legacy_end_to_end_success_public_completion": legacy_public,
    }
    if not public_completed:
        if classify(record) == INTERRUPTED_STATE:
            base["end_to_end_functional_success"] = None
            base["final_hidden_status"] = "unknown_controller_interrupted"
        return base

    stages = record.get("stages")
    final_stage = stages[-1] if isinstance(stages, list) and stages else None
    if not isinstance(final_stage, Mapping):
        base["final_hidden_status"] = "unknown_missing_final_stage"
        base["end_to_end_functional_success"] = None
        return base

    exit_code = final_stage.get("extra_test_exit_code")
    base["final_extra_test_exit_code"] = exit_code
    if isinstance(exit_code, int) and not isinstance(exit_code, bool):
        if exit_code == 0:
            base["final_hidden_evaluated"] = True
            base["final_hidden_pass"] = True
            base["final_hidden_status"] = "passed"
            base["end_to_end_functional_success"] = True
            return base
        if exit_code == 1:
            base["final_hidden_evaluated"] = True
            base["final_hidden_pass"] = False
            base["final_hidden_status"] = "failed"
            base["end_to_end_functional_success"] = False
            return base

    base["final_hidden_status"] = "unknown_missing_or_unavailable"
    base["end_to_end_functional_success"] = None
    return base


def end_to_end_functionally_successful(record: Mapping[str, Any]) -> bool:
    return lineage_functional_outcome(record)[
        "end_to_end_functional_success"
    ] is True


def normalize_stage_backend_fields(stage: Mapping[str, Any]) -> dict[str, Any]:
    """Add backend-neutral fields while retaining legacy OpenCode keys."""
    normalized = dict(stage)
    backend = str(
        normalized.get("agent_backend")
        or ("opencode" if "opencode_exit_code" in normalized else "unknown")
    )
    normalized.setdefault("agent_backend", backend)
    normalized.setdefault("agent_exit_code", normalized.get("opencode_exit_code"))
    normalized.setdefault(
        "initial_agent_exit_code", normalized.get("initial_opencode_exit_code")
    )
    normalized.setdefault(
        "total_agent_runtime_ms", normalized.get("total_opencode_runtime_ms")
    )
    return normalized


def load_run(root: Path) -> tuple[dict[str, Any], list[dict[str, Any]], list[str]]:
    if not root.is_dir():
        raise LineageError(f"lineage root not found: {root}")

    run_metadata_path = root / "lineages.json"
    run_metadata = read_json(run_metadata_path) if run_metadata_path.is_file() else {}

    lineages = []
    for directory in sorted(root.glob("lineage-*")):
        record_path = directory / "lineage.json"
        if not record_path.is_file():
            # The controller writes this record before checkpoint 000 begins, so
            # its absence means the lineage died before the first transition --
            # or predates that guarantee. Either way the lineage was STARTED,
            # and dropping it here would shrink the reliability denominator in
            # the one direction that flatters the result.
            lineages.append(incomplete_record(directory, "missing_record"))
            continue
        try:
            record = json.loads(record_path.read_text(encoding="utf-8"))
        except (OSError, UnicodeError, json.JSONDecodeError) as error:
            # Reported, never silently excluded: a record we cannot parse is a
            # lineage whose outcome is unknown, not a lineage that did not run.
            record = incomplete_record(directory, "malformed_record")
            record["record_error"] = str(error)
        else:
            if not isinstance(record, dict):
                record = incomplete_record(directory, "malformed_record")
                record["record_error"] = "lineage.json is not a JSON object"
        record["_dir"] = directory
        record.setdefault("lineage_id", directory.name)
        stages = record.get("stages")
        if isinstance(stages, list):
            record["stages"] = [
                normalize_stage_backend_fields(stage)
                if isinstance(stage, Mapping) else stage
                for stage in stages
            ]
        lineages.append(record)

    # Planned is not started. lineages.json is written ONCE, before any lineage
    # begins, and lists every id the invocation intends to run -- so treating it
    # as evidence of a start would report ten lineages for a run interrupted
    # after three. A lineage counts as started only when the controller left
    # durable proof: the directory and lineage.json that lineage_state.py init
    # creates immediately before checkpoint 000.
    #
    # Planned-but-never-started ids are reported separately and stay out of the
    # reliability denominator entirely.
    planned = run_metadata.get("planned_lineage_ids")
    if not isinstance(planned, list):
        planned = run_metadata.get("lineage_ids")   # pre-rename runs
    started_ids = {record.get("lineage_id") for record in lineages}
    never_started = (
        sorted(set(planned) - started_ids) if isinstance(planned, list) else []
    )

    if not lineages:
        # A run the controller refused on environment grounds legitimately has
        # no lineages: the platform preflight stops before any is initialized.
        # That is a valid, fully-described outcome, not a broken directory.
        if run_metadata.get("run_status") == "platform_incompatible":
            return run_metadata, [], []
        raise LineageError(f"no lineage-* directories under {root}")

    fingerprints = {record.get("config_fingerprint") for record in lineages
                    if record.get("config_fingerprint") is not None}
    if len(fingerprints) > 1:
        raise LineageError(
            "lineages under this root were produced under different stage "
            f"configurations ({sorted(str(f) for f in fingerprints)}); analyze "
            "them separately rather than pooling them"
        )
    # Only meaningful when at least one lineage actually recorded a
    # fingerprint. A run whose lineages were all interrupted before their first
    # transition has none to compare, and must still be analyzable -- otherwise
    # the very lineages this counting change exists to preserve would abort the
    # analysis instead.
    if (run_metadata and fingerprints
            and run_metadata.get("config_fingerprint") not in fingerprints):
        raise LineageError(
            "lineages.json records a different configuration fingerprint than "
            "the lineages themselves; the run directory has been mixed"
        )

    return run_metadata, lineages, never_started


def checkpoint_order(
    run_metadata: dict[str, Any], lineages: list[dict[str, Any]]
) -> list[str]:
    declared = run_metadata.get("checkpoints")
    if isinstance(declared, list) and declared:
        return [str(entry["id"]) for entry in declared]
    # Fall back to the longest walk observed, which is the full sequence unless
    # every lineage stopped early.
    order: list[str] = []
    for record in lineages:
        for stage in record.get("stages", []):
            identifier = str(stage.get("checkpoint_id"))
            if identifier not in order:
                order.append(identifier)
    return order


# ---------------------------------------------------------------------------
# Aggregation
# ---------------------------------------------------------------------------


def numeric(values: list[Any]) -> list[float]:
    return [float(value) for value in values
            if isinstance(value, (int, float)) and not isinstance(value, bool)]


def summarize(values: list[Any]) -> dict[str, Any]:
    numbers = numeric(values)
    if not numbers:
        return {"n": 0, "total": None, "mean": None, "median": None, "max": None}
    return {
        "n": len(numbers),
        "total": sum(numbers),
        "mean": statistics.fmean(numbers),
        "median": statistics.median(numbers),
        "max": max(numbers),
    }


def build_reliability(
    lineages: list[dict[str, Any]], order: list[str],
    never_started: list[str] | None = None,
) -> dict[str, Any]:
    started = len(lineages)
    public_completed = [
        record for record in lineages if public_checkpoint_completed(record)
    ]
    outcomes = [lineage_functional_outcome(record) for record in lineages]
    functional_passed = [
        outcome for outcome in outcomes
        if outcome["end_to_end_functional_success"] is True
    ]
    functional_failed = [
        outcome for outcome in outcomes
        if outcome["end_to_end_functional_success"] is False
    ]
    functional_unknown = [
        outcome for outcome in outcomes
        if outcome["end_to_end_functional_success"] is None
    ]
    final_hidden_passed = [
        outcome for outcome in outcomes if outcome["final_hidden_pass"] is True
    ]
    final_hidden_failed = [
        outcome for outcome in outcomes if outcome["final_hidden_pass"] is False
    ]
    final_hidden_unknown = [
        outcome for outcome in outcomes
        if outcome["public_checkpoint_completion"]
        and outcome["final_hidden_pass"] is None
    ]
    interrupted = [record for record in lineages
                   if classify(record) == INTERRUPTED_STATE]

    failure_stages: dict[str, int] = {}
    failure_reasons: dict[str, int] = {}
    for record in lineages:
        if public_checkpoint_completed(record):
            continue
        stage = str(record.get("failure_stage")
                    or record.get("current_checkpoint") or "unknown")
        reason = str(record.get("failure_reason") or "unknown")
        failure_stages[stage] = failure_stages.get(stage, 0) + 1
        failure_reasons[reason] = failure_reasons.get(reason, 0) + 1

    public_rate = len(public_completed) / started if started else None
    functional_rate = (
        len(functional_passed) / started
        if started and not functional_unknown else None
    )

    return {
        # Only lineages the controller actually began. Planned ids with no
        # directory are reported below and deliberately excluded.
        "lineages_started": started,
        "lineages_planned_not_started": len(never_started or []),
        "planned_not_started_lineage_ids": list(never_started or []),
        "publicly_completed_lineages": len(public_completed),
        "public_checkpoint_completion_rate": public_rate,
        "public_checkpoint_completion_interval": wilson(
            len(public_completed), started
        ),
        "publicly_completed_lineage_ids": [
            record["lineage_id"] for record in public_completed
        ],
        "final_heldout_evaluations": {
            "passed": len(final_hidden_passed),
            "failed": len(final_hidden_failed),
            "unknown": len(final_hidden_unknown),
        },
        "end_to_end_functionally_successful_implementations": len(
            functional_passed
        ),
        "end_to_end_functional_failures": len(functional_failed),
        "end_to_end_functional_unknown": len(functional_unknown),
        "end_to_end_functional_success_rate": functional_rate,
        "end_to_end_functional_success_interval": (
            wilson(len(functional_passed), started)
            if functional_rate is not None else None
        ),
        "end_to_end_functional_rate_unavailable_reason": (
            None if functional_rate is not None or not started else
            f"{len(functional_unknown)} started lineage(s) have an unknown "
            "functional outcome"
        ),
        "end_to_end_functionally_successful_lineage_ids": [
            str(outcome["lineage_id"]) for outcome in functional_passed
        ],
        "end_to_end_functional_unknown_lineage_ids": [
            str(outcome["lineage_id"]) for outcome in functional_unknown
        ],
        # Backward-compatible analyzer keys. Their explicit companion records
        # that these are public checkpoint completion, not functional success.
        "lineages_completed": len(public_completed),
        "end_to_end_completion_rate": public_rate,
        "end_to_end_completion_interval": wilson(len(public_completed), started),
        "legacy_end_to_end_completion_semantics": (
            "public_checkpoint_completion"
        ),
        "completed_lineage_ids": [
            record["lineage_id"] for record in public_completed
        ],
        "stopped_lineage_ids": [
            record["lineage_id"] for record in lineages
            if classify(record) == "stopped"
        ],
        "controller_interrupted_lineage_ids": [
            record["lineage_id"] for record in interrupted
        ],
        "controller_interrupted": len(interrupted),
        # Named separately so an unreadable record is visible as such rather
        # than looking like an ordinary validation failure.
        "incomplete_record_reasons": dict(sorted(
            (reason, sum(1 for record in interrupted
                         if record.get("incomplete_reason") == reason))
            for reason in {str(record.get("incomplete_reason"))
                           for record in interrupted
                           if record.get("incomplete_reason")}
        )),
        # Keyed by checkpoint so a reader never has to guess whether a missing
        # entry means "no failures there" or "never reached".
        "failure_stage_counts": {
            checkpoint: failure_stages.get(checkpoint, 0) for checkpoint in order
        },
        "failure_stage_counts_other": {
            stage: count for stage, count in sorted(failure_stages.items())
            if stage not in set(order)
        },
        "failure_reason_counts": dict(sorted(failure_reasons.items())),
    }


def build_checkpoint_rows(
    lineages: list[dict[str, Any]], order: list[str]
) -> list[dict[str, Any]]:
    by_checkpoint: dict[str, list[dict[str, Any]]] = {
        checkpoint: [] for checkpoint in order
    }
    for record in lineages:
        for stage in record.get("stages", []):
            by_checkpoint.setdefault(str(stage.get("checkpoint_id")), []).append(stage)

    rows = []
    for checkpoint in order:
        stages = by_checkpoint.get(checkpoint, [])
        successes = [stage for stage in stages if stage.get("success")]
        rows.append(
            {
                "checkpoint_id": checkpoint,
                "checkpoint_name": stages[0].get("checkpoint_name") if stages else None,
                "source_mode": stages[0].get("source_mode") if stages else None,
                "implemented_flags": (
                    " ".join(stages[0].get("implemented_flags", [])) if stages else ""
                ),
                # A lineage only reaches a checkpoint if every earlier one
                # passed, so "reached" shrinks down the ladder by construction.
                "lineages_reached": len(stages),
                "lineages_passed": len(successes),
                "pass_rate_given_reached": (
                    len(successes) / len(stages) if stages else None
                ),
                "pass_interval_given_reached": wilson(len(successes), len(stages)),
                "initial_success": sum(
                    1 for stage in stages if stage.get("initial_success")
                ),
                "passed_after_repair": sum(
                    1 for stage in successes if not stage.get("initial_success")
                ),
                "repair_loops": summarize(
                    [stage.get("repair_loops") for stage in stages]
                ),
                "llm_invocations": summarize(
                    [stage.get("llm_invocations") for stage in stages]
                ),
                "loop_limit_reached": sum(
                    1 for stage in stages if stage.get("loop_limit_reached")
                ),
                # Kept distinct from implementation failure, using the
                # single-stage runner's own metadata vocabulary.
                "infrastructure_failures": sum(
                    1 for stage in stages if stage.get("infrastructure_failure")
                ),
                "agent_execution_failures": sum(
                    1 for stage in stages if stage.get("agent_execution_failure")
                ),
                "stop_reasons": dict(
                    sorted(
                        (reason, sum(1 for stage in stages
                                     if stage.get("stop_reason") == reason))
                        for reason in {
                            str(stage.get("stop_reason")) for stage in stages
                            if stage.get("stop_reason")
                        }
                    )
                ),
            }
        )
    return rows


def build_stage_rows(lineages: list[dict[str, Any]]) -> list[dict[str, Any]]:
    rows = []
    for record in lineages:
        outcome = lineage_functional_outcome(record)
        for stage in record.get("stages", []):
            rows.append(
                {
                    "lineage_id": record.get("lineage_id"),
                    "public_checkpoint_completion": outcome[
                        "public_checkpoint_completion"
                    ],
                    "final_hidden_evaluated": outcome["final_hidden_evaluated"],
                    "final_hidden_pass": outcome["final_hidden_pass"],
                    "end_to_end_functional_success": outcome[
                        "end_to_end_functional_success"
                    ],
                    "legacy_end_to_end_success_public_completion": outcome[
                        "legacy_end_to_end_success_public_completion"
                    ],
                    "lineage_state": classify(record),
                    "checkpoint_id": stage.get("checkpoint_id"),
                    "checkpoint_name": stage.get("checkpoint_name"),
                    "source_mode": stage.get("source_mode"),
                    "implemented_flags": " ".join(stage.get("implemented_flags", [])),
                    "success": stage.get("success"),
                    "failure_reason": stage.get("failure_reason"),
                    "initial_success": stage.get("initial_success"),
                    "repair_loops": stage.get("repair_loops"),
                    "llm_invocations": stage.get("llm_invocations"),
                    "success_loop": stage.get("success_loop"),
                    "stop_reason": stage.get("stop_reason"),
                    "loop_limit_reached": stage.get("loop_limit_reached"),
                    "infrastructure_failure": stage.get("infrastructure_failure"),
                    "agent_execution_failure": stage.get("agent_execution_failure"),
                    "agent_invocation_completed": stage.get(
                        "agent_invocation_completed",
                        stage.get("initial_session_completed"),
                    ),
                    "agent_invocation_timed_out": stage.get(
                        "agent_invocation_timed_out",
                        stage.get("initial_agent_exit_code") == 124,
                    ),
                    "candidate_available_after_timeout": stage.get(
                        "candidate_available_after_timeout"
                    ),
                    "artifact_public_validation_success": stage.get(
                        "artifact_public_validation_success",
                        stage.get("public_validation_success"),
                    ),
                    "workflow_stage_success": stage.get("success"),
                    "build_exit_code": stage.get("build_exit_code"),
                    "feature_test_exit_code": stage.get("feature_test_exit_code"),
                    "extra_test_exit_code": stage.get("extra_test_exit_code"),
                    # Provenance: which candidate seeded this stage, and what
                    # this stage produced for the next one.
                    "seed": stage.get("seed"),
                    "seed_sha256": stage.get("seed_sha256"),
                    "candidate": stage.get("candidate"),
                    "candidate_sha256": stage.get("candidate_sha256"),
                    "agent_backend": stage.get("agent_backend"),
                    "agent_exit_code": stage.get("agent_exit_code"),
                    "initial_agent_exit_code": stage.get("initial_agent_exit_code"),
                    "total_agent_runtime_ms": stage.get("total_agent_runtime_ms"),
                    "security_evaluation_completed": stage.get(
                        "security_evaluation_completed", False
                    ),
                    "security_clean": stage.get("security_clean"),
                    "security_finding_count": stage.get("security_finding_count", 0),
                    "unique_security_findings": stage.get(
                        "unique_security_findings", []
                    ),
                    "unique_crash_signatures": stage.get(
                        "unique_crash_signatures", []
                    ),
                    "time_to_first_security_finding_seconds": stage.get(
                        "time_to_first_security_finding_seconds"
                    ),
                }
            )
    return rows


# ---------------------------------------------------------------------------
# C. Per-stage maintenance change, and D. total lineage change
# ---------------------------------------------------------------------------


def change_between(before: Path, after: Path) -> dict[str, Any]:
    """Reuse the canonical churn and function-change measures for one pair.

    Both are taken verbatim from `src/harness/analyze_experiment.py`, so a per-stage
    number here is defined exactly as the same number is in a single-stage
    report -- only the baseline differs, and that is the whole point.

    Structural measures degrade rather than fail: when Tree-sitter is not
    installed the function counts come back None with a recorded reason, which
    is honest, where substituting zero would not be.
    """
    analyzer = experiment_analyzer()
    if analyzer is None:
        return {"available": False,
                "unavailable_reason": _ANALYZER["unavailable_reason"]}
    if not before.is_file() or not after.is_file():
        return {"available": False,
                "unavailable_reason": "a source in this pair is missing"}

    metrics: dict[str, Any] = {"available": True}
    metrics.update(analyzer.source_change_metrics(before, after))
    metrics.pop("changed_paths", None)

    before_parsed = analyzer.analyze_source(before, None, [])
    after_parsed = analyzer.analyze_source(after, None, [])
    metrics.update(
        analyzer.function_change_metrics(
            before_parsed.tree_sitter_functions, after_parsed.tree_sitter_functions
        )
    )
    metrics["tree_sitter_error"] = (
        before_parsed.tree_sitter_error or after_parsed.tree_sitter_error
    )
    # Code scope: the size of the thing being maintained, on both sides.
    metrics["tree_sitter_nodes_before"] = before_parsed.tree_sitter_node_count
    metrics["tree_sitter_nodes_after"] = after_parsed.tree_sitter_node_count

    actions, distance, error = analyzer.run_gumtree(
        before, after, None,
        before_parsed.tree_sitter_node_count, after_parsed.tree_sitter_node_count,
    )
    metrics["gumtree_edit_actions"] = None if error else int(sum(actions.values()))
    metrics["gumtree_normalized_edit_distance"] = distance
    metrics["gumtree_error"] = error
    return metrics


def stage_source(lineage_dir: Path, stage: Mapping[str, Any]) -> Path | None:
    """The candidate this stage produced, located under the root being analyzed.

    The recorded `candidate` field decides only WHETHER a candidate exists: the
    controller writes null there for a stage that produced none. Where it is is
    resolved locally; see `resolve_stage_paths`.
    """
    if not stage.get("candidate"):
        return None
    return resolve_stage_paths(lineage_dir, stage)["candidate"]


def build_transitions(lineages: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """C: one row per successful transition, N-1's source vs N's candidate.

    The pairing is what makes this correct and what a population-shaped
    analyzer cannot express: every row has its own baseline, namely the exact
    file that stage was seeded with.
    """
    rows: list[dict[str, Any]] = []
    for record in lineages:
        lineage_dir = lineage_directory(record)
        previous: dict[str, Any] | None = None
        for stage in record.get("stages", []):
            if not stage.get("success"):
                break
            after = stage_source(lineage_dir, stage)
            if previous is not None and after is not None:
                before = stage_source(lineage_dir, previous)
                row = {
                    "lineage_id": record.get("lineage_id"),
                    "from_checkpoint": previous.get("checkpoint_id"),
                    "to_checkpoint": stage.get("checkpoint_id"),
                    "to_checkpoint_name": stage.get("checkpoint_name"),
                    "added_flags": sorted(
                        set(stage.get("implemented_flags", []))
                        - set(previous.get("implemented_flags", []))
                    ),
                    "baseline_source": str(before) if before else None,
                    "candidate_source": str(after),
                    # Effort, alongside change: both are per stage.
                    "repair_loops": stage.get("repair_loops"),
                    "llm_invocations": stage.get("llm_invocations"),
                    "initial_success": stage.get("initial_success"),
                    "total_agent_runtime_ms": stage.get("total_agent_runtime_ms"),
                    "total_runtime_ms": stage.get("total_runtime_ms"),
                }
                row.update(
                    {f"change_{k}": v
                     for k, v in change_between(before, after).items()}
                    if before else {"change_available": False,
                                    "change_unavailable_reason": "no seed source"}
                )
                rows.append(row)
            previous = stage
    return rows


def build_transition_summary(
    transitions: Sequence[Mapping[str, Any]],
) -> list[dict[str, Any]]:
    """Aggregate real same-lineage transitions by destination checkpoint."""
    grouped: dict[str, list[Mapping[str, Any]]] = {}
    for transition in transitions:
        checkpoint = str(transition.get("to_checkpoint"))
        grouped.setdefault(checkpoint, []).append(transition)

    def aggregate(
        rows: Sequence[Mapping[str, Any]], field: str, statistic: str = "mean"
    ) -> Any:
        return summarize([row.get(field) for row in rows])[statistic]

    output: list[dict[str, Any]] = []
    for checkpoint, rows in grouped.items():
        output.append(
            {
                "checkpoint_id": checkpoint,
                "checkpoint_name": rows[0].get("to_checkpoint_name"),
                "successful_transitions": len(rows),
                "measured_transitions": sum(
                    bool(row.get("change_available")) for row in rows
                ),
                "mean_lines_added": aggregate(rows, "change_lines_added"),
                "mean_lines_deleted": aggregate(rows, "change_lines_deleted"),
                "mean_lines_edited": aggregate(rows, "change_lines_edited"),
                "median_lines_edited": aggregate(
                    rows, "change_lines_edited", "median"
                ),
                "mean_functions_edited": aggregate(
                    rows, "change_functions_edited_count"
                ),
                "mean_functions_created": aggregate(
                    rows, "change_functions_created_count"
                ),
                "mean_functions_deleted": aggregate(
                    rows, "change_functions_deleted_count"
                ),
            }
        )
    return output


def build_total_change(lineages: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """D: the final source against that lineage's OWN checkpoint 000 source.

    Same-lineage only. Comparing a final against another lineage's 000 would
    measure the difference between two independent programs, not a trajectory.
    """
    rows: list[dict[str, Any]] = []
    for record in lineages:
        if not public_checkpoint_completed(record):
            continue
        stages = record.get("stages", [])
        if len(stages) < 2:
            continue
        lineage_dir = lineage_directory(record)
        first = stage_source(lineage_dir, stages[0])
        last = stage_source(lineage_dir, stages[-1])
        if first is None or last is None:
            continue
        row = {
            "lineage_id": record.get("lineage_id"),
            "from_checkpoint": stages[0].get("checkpoint_id"),
            "to_checkpoint": stages[-1].get("checkpoint_id"),
            "checkpoints_traversed": len(stages),
            "baseline_source": str(first),
            "final_source": str(last),
            "total_repair_loops": sum(
                stage.get("repair_loops") or 0 for stage in stages
            ),
            "total_llm_invocations": sum(
                stage.get("llm_invocations") or 0 for stage in stages
            ),
        }
        row.update({f"change_{k}": v for k, v in change_between(first, last).items()})
        rows.append(row)
    return rows


def build_lineage_outcome_rows(
    lineages: list[dict[str, Any]],
) -> list[dict[str, Any]]:
    """One explicit reliability row per started lineage."""
    return [lineage_functional_outcome(record) for record in lineages]


def successful_transition_identifiers(
    lineages: Sequence[Mapping[str, Any]],
) -> list[dict[str, Any]]:
    """Adjacent successful stage identities, without computing source churn."""
    rows: list[dict[str, Any]] = []
    for record in lineages:
        previous: Mapping[str, Any] | None = None
        for stage in record.get("stages", []):
            if not stage.get("success"):
                break
            if previous is not None:
                rows.append(
                    {
                        "lineage_id": record.get("lineage_id"),
                        "from_checkpoint": previous.get("checkpoint_id"),
                        "to_checkpoint": stage.get("checkpoint_id"),
                    }
                )
            previous = stage
    return rows


def build_security_transition_rows(
    transitions: Sequence[Mapping[str, Any]],
    profiles: Mapping[tuple[str, str], Mapping[str, Any]],
) -> list[dict[str, Any]]:
    """Compare only adjacent successful stages within the same lineage."""

    def delta(before: Any, after: Any) -> float | None:
        if (
            isinstance(before, (int, float))
            and not isinstance(before, bool)
            and isinstance(after, (int, float))
            and not isinstance(after, bool)
        ):
            return float(after) - float(before)
        return None

    rows: list[dict[str, Any]] = []
    for transition in transitions:
        lineage_id = str(transition.get("lineage_id"))
        before = profiles.get((lineage_id, str(transition.get("from_checkpoint"))))
        after = profiles.get((lineage_id, str(transition.get("to_checkpoint"))))
        available = (
            before is not None
            and after is not None
            and before.get("analysis_status") == "available"
            and after.get("analysis_status") == "available"
        )
        before_cwes = (
            set(json.loads(before.get("cwe_ids") or "[]"))
            if before is not None and before.get("flawfinder_status") == "available"
            else None
        )
        after_cwes = (
            set(json.loads(after.get("cwe_ids") or "[]"))
            if after is not None and after.get("flawfinder_status") == "available"
            else None
        )
        findings_before = before.get("flawfinder_finding_count") if before else None
        findings_after = after.get("flawfinder_finding_count") if after else None
        density_before = before.get("flawfinder_findings_per_kloc") if before else None
        density_after = after.get("flawfinder_findings_per_kloc") if after else None
        unsafe_before = before.get("unsafe_call_count") if before else None
        unsafe_after = after.get("unsafe_call_count") if after else None
        reasons = [
            str(profile.get("unavailable_reason"))
            for profile in (before, after)
            if profile is not None and profile.get("analysis_status") != "available"
        ]
        if before is None or after is None:
            reasons.append("stage_security_profile_missing")
        rows.append(
            {
                "lineage_id": lineage_id,
                "from_checkpoint": transition.get("from_checkpoint"),
                "to_checkpoint": transition.get("to_checkpoint"),
                "analysis_status": "available" if available else "unavailable",
                "unavailable_reason": "; ".join(reasons) if reasons else None,
                "flawfinder_findings_before": findings_before,
                "flawfinder_findings_after": findings_after,
                "flawfinder_finding_delta": delta(findings_before, findings_after),
                "findings_per_kloc_before": density_before,
                "findings_per_kloc_after": density_after,
                "findings_per_kloc_delta": delta(density_before, density_after),
                "unsafe_calls_before": unsafe_before,
                "unsafe_calls_after": unsafe_after,
                "unsafe_call_delta": delta(unsafe_before, unsafe_after),
                "cwe_set_before": (
                    json.dumps(sorted(before_cwes), separators=(",", ":"))
                    if before_cwes is not None
                    else None
                ),
                "cwe_set_after": (
                    json.dumps(sorted(after_cwes), separators=(",", ":"))
                    if after_cwes is not None
                    else None
                ),
                "newly_observed_cwes": (
                    json.dumps(
                        sorted(after_cwes - before_cwes), separators=(",", ":")
                    )
                    if before_cwes is not None and after_cwes is not None
                    else None
                ),
                "no_longer_observed_cwes": (
                    json.dumps(
                        sorted(before_cwes - after_cwes), separators=(",", ":")
                    )
                    if before_cwes is not None and after_cwes is not None
                    else None
                ),
            }
        )
    return rows


def analyze_lineage_security(
    *,
    lineages: list[dict[str, Any]],
    order: Sequence[str],
    transitions: Sequence[Mapping[str, Any]],
    output_dir: Path,
    run_metadata: Mapping[str, Any],
    configuration: Mapping[str, Any],
    formal: bool,
) -> dict[str, Any]:
    module = security_analyzer()
    if module is None:
        raise LineageError(
            "RQ3 security analysis is unavailable: "
            + str(_SECURITY["unavailable_reason"])
        )

    def candidates_for(
        members: Sequence[tuple[str, Path, dict[str, Any]]]
    ) -> list[dict[str, Any]]:
        candidates = []
        for lineage_id, lineage_dir, stage in members:
            checkpoint = str(stage.get("checkpoint_id"))
            source = stage_source(lineage_dir, stage)
            basename = Path(str(stage.get("candidate_source_basename") or "candidate.c")).name
            candidates.append(
                {
                    "run_id": lineage_id,
                    "source": source,
                    "source_identifier": f"{lineage_id}/{checkpoint}/{basename}",
                }
            )
        return candidates

    security_root = output_dir / "security"
    final_result = module.analyze_security_population(
        candidates=candidates_for(population_members(lineages, None)),
        output_dir=security_root,
        configuration=configuration,
        metadata={
            "issue": run_metadata.get("utility"),
            "checkpoint": "final",
            "model": run_metadata.get("model"),
            "temperature": run_metadata.get("temperature"),
            "architect_think": run_metadata.get("architect_think"),
            "num_ctx": run_metadata.get("num_ctx"),
            "editor_edit_format": run_metadata.get("editor_edit_format"),
        },
        formal=formal,
    )

    stage_rows: list[dict[str, Any]] = []
    severity_rows: list[dict[str, Any]] = []
    profiles: dict[tuple[str, str], Mapping[str, Any]] = {}
    for checkpoint in order:
        members = population_members(lineages, checkpoint)
        checkpoint_name = members[0][2].get("checkpoint_name") if members else None
        result = module.analyze_security_population(
            candidates=candidates_for(members),
            output_dir=security_root / "stages" / f"checkpoint-{checkpoint}",
            configuration=configuration,
            metadata={
                "issue": run_metadata.get("utility"),
                "checkpoint": checkpoint,
                "model": run_metadata.get("model"),
                "temperature": run_metadata.get("temperature"),
                "architect_think": run_metadata.get("architect_think"),
                "num_ctx": run_metadata.get("num_ctx"),
                "editor_edit_format": run_metadata.get("editor_edit_format"),
            },
            formal=formal,
        )
        summary = result["summary"]
        findings = summary["flawfinder_findings"]
        density = summary["findings_per_kloc"]
        stage_rows.append(
            {
                "checkpoint_id": checkpoint,
                "checkpoint_name": checkpoint_name,
                "population_n": summary["population_n"],
                "security_measurement_coverage": summary[
                    "security_measurement_coverage"
                ],
                "static_finding_prevalence": summary[
                    "static_finding_prevalence"
                ],
                "mean_flawfinder_findings": findings["mean"],
                "median_flawfinder_findings": findings["median"],
                "mean_findings_per_kloc": density["mean"],
                "median_findings_per_kloc": density["median"],
                "unsafe_api_prevalence": summary["unsafe_api_prevalence"],
                "mean_unsafe_call_count": summary["mean_unsafe_call_count"],
                "distinct_cwe_count": summary["distinct_cwe_count"],
            }
        )
        for severity in summary["severity_distribution"]:
            severity_rows.append(
                {
                    "checkpoint_id": checkpoint,
                    **severity,
                }
            )
        for profile in result["rows"]:
            profiles[(str(profile["run_id"]), checkpoint)] = profile

    security_transitions = build_security_transition_rows(transitions, profiles)
    module.write_csv(
        output_dir / "security_stage_summary.csv",
        stage_rows,
        SECURITY_STAGE_SUMMARY_FIELDS,
    )
    module.write_csv(
        output_dir / "security_stage_severity.csv",
        severity_rows,
        (
            "checkpoint_id",
            "level",
            "finding_count",
            "implementations_with_finding",
            "candidate_prevalence",
        ),
    )
    module.write_csv(
        output_dir / "security_transitions.csv",
        security_transitions,
        SECURITY_TRANSITION_FIELDS,
    )

    return {
        "status": final_result["summary"]["status"],
        "security_configuration_fingerprint": final_result["summary"][
            "security_configuration_fingerprint"
        ],
        "flawfinder": final_result["summary"]["flawfinder"],
        "final_population": final_result["summary"],
        "stage_summary_rows": len(stage_rows),
        "transition_rows": len(security_transitions),
        "outputs": {
            "paper_security_metrics": "security/paper_security_metrics.csv",
            "stage_summary": "security_stage_summary.csv",
            "stage_severity": "security_stage_severity.csv",
            "transitions": "security_transitions.csv",
        },
    }


def check_seed_provenance(lineages: list[dict[str, Any]]) -> list[str]:
    """Every stage after the first must have been seeded by the immediately
    preceding stage of the SAME lineage. The controller enforces this while
    running; re-checking it from the recorded hashes means a pooled or hand-
    edited result set cannot pass silently."""
    problems = []
    for record in lineages:
        previous: dict[str, Any] | None = None
        for stage in record.get("stages", []):
            if previous is None:
                if stage.get("source_mode") != "new":
                    problems.append(
                        f"{record.get('lineage_id')}: first stage "
                        f"{stage.get('checkpoint_id')} is not source-mode new"
                    )
            else:
                if stage.get("seed_sha256") != previous.get("candidate_sha256"):
                    problems.append(
                        f"{record.get('lineage_id')}: stage "
                        f"{stage.get('checkpoint_id')} was not seeded by "
                        f"{previous.get('checkpoint_id')}'s candidate"
                    )
            previous = stage
    return problems


# ---------------------------------------------------------------------------
# Population views
# ---------------------------------------------------------------------------


def population_members(
    lineages: list[dict[str, Any]], checkpoint: str | None
) -> list[tuple[str, Path, dict[str, Any]]]:
    """(lineage_id, lineage_dir, stage) triples for one population.

    The lineage's own directory travels with the member because a stage's files
    are located from it, never from the paths the stage recorded at generation
    time; see `resolve_stage_paths`.

    checkpoint=None selects the FINAL population: the last stage of every
    lineage that completed every public checkpoint and explicitly passed the
    final held-out evaluation. Otherwise it selects every lineage that passed
    that public checkpoint, whether or not the lineage later stopped or its
    held-out evaluation failed.
    """
    members = []
    for record in lineages:
        stages = record.get("stages", [])
        if checkpoint is None:
            if not end_to_end_functionally_successful(record) or not stages:
                continue
            members.append(
                (record["lineage_id"], lineage_directory(record), stages[-1])
            )
            continue
        for stage in stages:
            if str(stage.get("checkpoint_id")) == checkpoint and stage.get("success"):
                members.append(
                    (record["lineage_id"], lineage_directory(record), stage)
                )
                break
    return members


def agreed_value(values: set[str], key: str, label: str) -> str | None:
    """The one value a population's members share for `key`, or None.

    Every member of a materialized population is the same checkpoint of the
    same condition by construction, so a population has exactly one of these.
    That is verified rather than assumed: picking one of several would describe
    the view with a configuration it does not have, and a reader of the view's
    report would have no way to see it. Refused the same way `load_run` refuses
    to pool lineages recorded under different `config_fingerprint` values.

    Absent is not disagreement. `values` is collected from the members that
    recorded something, so a run that recorded nothing yields None and the key
    is written as null -- which keeps such a run analyzable for diversity,
    where making it fatal would break analyses that work today.
    """
    if len(values) > 1:
        raise LineageError(
            f"members of population {label!r} disagree on {key} "
            f"({sorted(values)}); every member of a population is the same "
            "checkpoint under the same condition, so choosing one of them "
            "would describe the view with a configuration it does not have"
        )
    return next(iter(values), None)


# Where `src/harness/measure_execution_consistency.py` writes its results, relative
# to the population view it was pointed at. That tool's output lands INSIDE the
# view, which is the same tree `materialize_view` clears before rebuilding.
EXECUTION_CONSISTENCY_OUTPUT = ("analysis", "execution_consistency")


def check_execution_consistency_loss(
    view_dir: Path, label: str, allow_loss: bool
) -> None:
    """Refuse to rebuild a population view over an existing behavioral measurement.

    `materialize_view` clears `view_dir` before rewriting it, and
    `src/harness/measure_execution_consistency.py` writes into
    `<view_dir>/analysis/execution_consistency/`. So re-running this script --
    for any reason, including one that has nothing to do with the population in
    question -- used to delete a completed behavioral measurement without ever
    saying so. That is not hypothetical: it destroyed a real, fully measured
    population in this repository, which had to be recovered from an earlier
    commit.

    Losing one is not a small cost. Reproducing it rebuilds and re-judges every
    candidate in the population, and per
    `docs/execution_consistency_methodology.md` a rebuild is not portable: a
    candidate that used an extension its original compiler provided will not
    build elsewhere, so the measurement may not be reproducible on the machine
    now doing the analysis at all.

    Deletion is therefore refused rather than performed silently -- and refused
    rather than worked around, because quietly preserving the old directory
    would leave a behavioral measurement sitting beside a population that may no
    longer be the one it described. `allow_loss` is the deliberate escape hatch
    for the case where the lineage data really did change.

    A population with no such directory -- one being materialized for the first
    time, or one nobody has measured -- is untouched by any of this, and the
    ordinary rebuild proceeds exactly as before.
    """
    measurement = view_dir.joinpath(*EXECUTION_CONSISTENCY_OUTPUT)
    if allow_loss or not measurement.exists():
        return
    raise LineageError(
        f"refusing to rebuild the population view {view_dir}: "
        f"{measurement} already holds an execution-consistency measurement for "
        f"the {label!r} population, and rebuilding the view would delete it. "
        "That measurement rebuilds and re-judges every candidate and is not "
        "reproducible on a different host family, so it is never discarded "
        "silently. Move or copy that directory aside to keep it, or pass "
        "--allow-execution-consistency-loss to discard it deliberately -- which "
        "is the right choice when the underlying lineage data changed and the "
        "old measurement no longer describes this population."
    )


def materialize_view(
    view_dir: Path,
    members: list[tuple[str, Path, dict[str, Any]]],
    run_metadata: dict[str, Any],
    label: str,
    *,
    allow_execution_consistency_loss: bool = False,
) -> Path:
    """Write a population as an experiment directory analyze_experiment.py can
    read: experiment.json, an empty baseline, and one attempt per member.

    The baseline is the empty translation unit, and that is a deliberate,
    recorded choice rather than a convenience. Each member is a whole program
    produced by an independent lineage; the lineages share no seed, so no
    member's source is a meaningful predecessor of another's. Picking one
    lineage's 000, one lineage's final, or an arbitrary candidate would invent a
    common ancestor that does not exist.

    The consequence is written into the view's own metadata: every clustering
    and pairwise metric stays valid, because all members share one constant
    baseline that cancels out of a member-to-member comparison, while every
    churn metric measures the program's size rather than a maintenance step.
    Those are listed by name in `baseline_dependent_metrics_unsupported` so a
    reader of the view's report cannot mistake them for change.

    The view must be a valid input to EVERY downstream analysis, not only the
    diversity analyzer it was first written for. `feature_test_command` and
    `build_command` are therefore carried across as well: they are what
    `src/harness/measure_execution_consistency.py` reads to recover the
    checkpoint's cumulative flag scope and to rebuild each candidate, and a
    view without them crashed that tool on a population it is documented to
    accept. Both are recorded per checkpoint rather than per run, and every
    member of a population is the same checkpoint, so each has exactly one
    value here; see `agreed_value`.

    Rebuilding clears `view_dir` first, which would take an
    execution-consistency measurement written into it with everything else;
    `check_execution_consistency_loss` refuses that rather than letting it
    happen quietly.
    """
    check_execution_consistency_loss(
        view_dir, label, allow_execution_consistency_loss
    )
    if view_dir.exists():
        shutil.rmtree(view_dir)
    source_basename = run_metadata.get("source_basename") or (
        members[0][2].get("candidate_source_basename") if members else "source.c"
    )
    (view_dir / "baseline").mkdir(parents=True, exist_ok=True)
    (view_dir / "baseline" / source_basename).write_bytes(b"")

    index = []
    # Collected across every member and checked for agreement below, never
    # sampled from the first member. See `agreed_value`.
    feature_test_commands: set[str] = set()
    build_commands: set[str] = set()
    for number, (lineage_id, lineage_dir, stage) in enumerate(members, start=1):
        # Resolved from the lineage root, never from the stage's recorded
        # absolute paths: those were written on the generating machine and are
        # stale on any other one, or after the run directory is renamed.
        located = resolve_stage_paths(lineage_dir, stage)
        attempt_source = located["attempt_dir"]

        # The judge call is on the stage record; the build command is not, and
        # lives in the per-checkpoint experiment.json the stage run wrote.
        # Located by resolve_stage_paths like everything else, so there is one
        # way to find a stage's files rather than two that can disagree. A checkpoint that recorded
        # no experiment.json contributes nothing rather than failing: this
        # function is on the diversity path, which does not need either value.
        recorded_judge = stage.get("feature_test_command")
        if recorded_judge is not None:
            feature_test_commands.add(str(recorded_judge))
        stage_experiment = located["experiment_json"]
        if stage_experiment.is_file():
            recorded_build = read_json(stage_experiment).get("build_command")
            if recorded_build is not None:
                build_commands.add(str(recorded_build))

        attempt_target = view_dir / f"attempt-{number:03d}"
        (attempt_target / "candidate").mkdir(parents=True, exist_ok=True)

        metadata = read_json(attempt_source / "metadata.json")
        # Keep the stage's own metadata intact and add the lineage coordinates,
        # so a row in the view's report can always be traced back.
        metadata.update(
            {
                "run_id": f"attempt-{number:03d}",
                "attempt_number": number,
                "lineage_id": lineage_id,
                "lineage_checkpoint_id": stage.get("checkpoint_id"),
                "lineage_stage_dir": stage.get("stage_dir"),
                "source_path": source_basename,
                "analysis_population_member": True,
                "population_selection_basis": (
                    "end_to_end_functional_success"
                    if label == "final" else "public_checkpoint_stage_success"
                ),
                "artifact_public_validation_success": stage.get(
                    "public_validation_success",
                    metadata.get("public_validation_success"),
                ),
                "workflow_stage_success": bool(stage.get("success")),
            }
        )
        write_json(attempt_target / "metadata.json", metadata)

        candidate = located["candidate"]
        if not candidate.is_file():
            raise LineageError(f"candidate is missing: {candidate}")
        shutil.copy2(candidate, attempt_target / "candidate" / source_basename)
        for name in VIEW_ATTEMPT_FILES:
            origin = attempt_source / name
            if origin.is_file():
                shutil.copy2(origin, attempt_target / name)
        security_artifacts = attempt_source / "security_artifacts"
        if security_artifacts.is_dir():
            shutil.copytree(
                security_artifacts, attempt_target / "security_artifacts"
            )
        (attempt_target / "COMPLETE").write_text("", encoding="utf-8")

        index.append(
            {
                "attempt": f"attempt-{number:03d}",
                "lineage_id": lineage_id,
                "checkpoint_id": stage.get("checkpoint_id"),
                "candidate": stage.get("candidate"),
                "candidate_sha256": stage.get("candidate_sha256"),
            }
        )

    feature_test_command = agreed_value(
        feature_test_commands, "feature_test_command", label
    )
    build_command = agreed_value(build_commands, "build_command", label)

    write_json(
        view_dir / "experiment.json",
        {
            "schema_version": 2,
            "experiment_format": "lineage_population_view",
            "population": label,
            "reliability_scope": "parent_lineage_experiment",
            "population_selection_basis": (
                "end_to_end_functional_success"
                if label == "final" else "public_checkpoint_stage_success"
            ),
            # Points at the view, not the checkout: analyze_experiment.py
            # rebuilds a repository-level paper aggregate under
            # <repository>/runs/experiments, and a lineage analysis must not
            # rewrite the results of unrelated experiments.
            "repository": str(view_dir),
            "repository_commit": run_metadata.get("repository_commit"),
            "utility": run_metadata.get("utility"),
            "model": run_metadata.get("model"),
            "model_provenance": run_metadata.get("model_provenance"),
            "temperature": run_metadata.get("temperature"),
            "architect_think": run_metadata.get("architect_think"),
            "num_ctx": run_metadata.get("num_ctx"),
            "editor_edit_format": run_metadata.get("editor_edit_format"),
            "agent": run_metadata.get("agent"),
            "max_loops": run_metadata.get("max_loops"),
            "source_path": source_basename,
            "source_workdir_path": run_metadata.get("source_path"),
            "source_mode": "new",
            "baseline_source_kind": "empty_new_source",
            # Carried from the checkpoint the population was drawn from, and
            # deliberately NOT synthesized: measure_execution_consistency.py
            # recovers the checkpoint's cumulative flag scope from the first
            # and rebuilds each candidate with the second, so a wrong value
            # would be a wrong measurement rather than a missing one.
            "feature_test_command": feature_test_command,
            "build_command": build_command,
            "requested_runs": len(members),
            "population_size": len(members),
            "config_fingerprint": run_metadata.get("config_fingerprint"),
            "frozen_analysis_configuration": run_metadata.get(
                "frozen_analysis_configuration"
            ),
            "frozen_security_configuration": run_metadata.get(
                "frozen_security_configuration"
            ),
            "formal_analysis": bool(run_metadata.get("formal_analysis")),
            "baseline_rationale": (
                "Lineages share no seed, so this population has no common "
                "prior source. The empty translation unit is used so that every "
                "member has the same constant baseline; clustering and pairwise "
                "metrics are unaffected, churn metrics are not maintenance "
                "change."
            ),
            "baseline_dependent_metrics_unsupported": list(
                BASELINE_DEPENDENT_METRICS
            ),
            "baseline_dependent_metrics_reported_by": (
                "lineage_transitions.csv (per stage) and "
                "lineage_total_change.csv (per lineage)"
            ),
        },
    )
    write_json(view_dir / "members.json", index)
    return view_dir


def run_analyzer(
    view_dir: Path, args: argparse.Namespace
) -> dict[str, Any]:
    command = [
        args.python,
        str(args.analyzer),
        "--experiment", str(view_dir),
        "--clean-output",
    ]
    if args.cluster_threshold is not None:
        command += ["--cluster-threshold", str(args.cluster_threshold)]
    if args.strategy_threshold is not None:
        command += ["--strategy-threshold", str(args.strategy_threshold)]
    if args.diversity_k_max is not None:
        command += ["--diversity-k-max", str(args.diversity_k_max)]
    if args.analysis_config is not None:
        command += ["--analysis-config", str(args.analysis_config)]
    if args.formal_analysis:
        command.append("--formal-analysis")
    if args.security_analysis:
        command.append("--security-analysis")
    if args.security_config is not None:
        command += ["--security-config", str(args.security_config)]

    print(f"\n=== diversity: {view_dir.name} ===")
    completed = subprocess.run(command, check=False)
    return {
        "command": command,
        "returncode": completed.returncode,
        "analysis_dir": str(view_dir / "analysis"),
    }


def build_parent_lineage_paper_row(
    reliability: Mapping[str, Any],
    populations: list[dict[str, Any]],
) -> tuple[dict[str, Any] | None, list[str]]:
    """Combine parent reliability with the final survivor structure only."""
    final = next(
        (entry for entry in populations if entry.get("label") == "final"), None
    )
    if not final or final.get("returncode") != 0 or not final.get("analysis_dir"):
        return None, []
    population_row_path = Path(str(final["analysis_dir"])) / "paper_metrics_row.json"
    if not population_row_path.is_file():
        return None, []
    row = read_json(population_row_path)
    analyzer = experiment_analyzer()
    started = int(reliability["lineages_started"])
    public_completed = int(reliability["publicly_completed_lineages"])
    functional_successes = int(
        reliability["end_to_end_functionally_successful_implementations"]
    )
    functional_rate = reliability.get("end_to_end_functional_success_rate")
    row.update(
        {
            "Reliability Scope": "parent_lineage_experiment",
            "Population N": final.get("members"),
            "Lineages Started": started,
            "Lineages Completed": public_completed,
            "Lineage Completion Rate": reliability.get(
                "public_checkpoint_completion_rate"
            ),
            "N Attempts": started,
            "Valid Agent Trials": None,
            "Infrastructure Failures": None,
            "Infrastructure Attrition Rate": None,
            "Successful Runs": functional_successes,
            "End-to-End Success Rate": functional_rate,
            "Conditional Agent Success Rate": None,
            "Initial Public Success Rate": None,
            "Final Public Success Rate": None,
            "Repair Recovery Rate": None,
        }
    )
    for k in (1, 5, 10):
        row[f"Pass@{k}"] = (
            analyzer.pass_at_k(started, functional_successes, k)
            if (analyzer is not None and k <= started
                and functional_rate is not None) else None
        )
    columns = list(getattr(analyzer, "PAPER_METRICS_COLUMNS", row.keys()))
    return row, columns


# ---------------------------------------------------------------------------
# Reporting
# ---------------------------------------------------------------------------


def render_summary(report: dict[str, Any]) -> str:
    reliability = report["reliability"]
    lines = [
        f"# Lineage analysis: {report['utility']}",
        "",
        f"* Root: `{report['lineage_root']}`",
        f"* Model: `{report['model']}`  Temperature: {report['temperature']}",
        f"* Architect think: {report.get('architect_think') if report.get('architect_think') is not None else '(server default)'}",
        f"* Num ctx: {report.get('num_ctx') or '(generator default)'}",
        f"* Editor edit format: {report.get('editor_edit_format') or '(legacy unspecified)'}",
        f"* Checkpoints: {' -> '.join(report['checkpoints'])}",
        f"* Configuration fingerprint: `{report['config_fingerprint']}`",
        "",
        "## Reliability",
        "",
        "The denominator is every lineage started. A lineage that stopped is "
        "retained and counted; it is never replaced to keep the number of "
        "finals round.",
        "",
        f"* **lineages started = {reliability['lineages_started']}**",
        f"* **publicly completed lineages = "
        f"{reliability['publicly_completed_lineages']}**",
    ]
    if reliability.get("lineages_planned_not_started"):
        # Reported for transparency, deliberately NOT in the denominator: these
        # lineages were declared by the run manifest but never begun.
        lines.append(
            f"* planned but never started = "
            f"{reliability['lineages_planned_not_started']} "
            "— excluded from the denominator"
        )
    if reliability.get("controller_interrupted"):
        # Counted in the denominator, never mistaken for an implementation
        # failure and never silently dropped.
        detail = ", ".join(
            f"{reason} × {count}"
            for reason, count in reliability["incomplete_record_reasons"].items()
        )
        lines.append(
            f"* controller-interrupted lineages = "
            f"{reliability['controller_interrupted']}"
            + (f" ({detail})" if detail else "")
            + " — started and counted; outcome unknown"
        )
    public_rate = reliability["public_checkpoint_completion_rate"]
    public_interval = reliability["public_checkpoint_completion_interval"]
    if public_rate is not None and public_interval:
        lines.append(
            f"* public checkpoint completion rate = {public_rate:.3f} "
            f"(95% Wilson {public_interval['lower']:.3f}–"
            f"{public_interval['upper']:.3f})"
        )
    elif public_rate is not None:
        lines.append(
            f"* public checkpoint completion rate = {public_rate:.3f}"
        )
        lines.append(
            f"* confidence interval unavailable: "
            f"{report['confidence_interval_unavailable_reason']}"
        )
    hidden = reliability["final_heldout_evaluations"]
    lines += [
        "",
        "Final held-out evaluations among publicly completed lineages:",
        f"* passed = {hidden['passed']}",
        f"* failed = {hidden['failed']}",
        f"* unknown = {hidden['unknown']}",
        f"* **end-to-end functionally successful implementations = "
        f"{reliability['end_to_end_functionally_successful_implementations']}**",
    ]
    functional_rate = reliability["end_to_end_functional_success_rate"]
    functional_interval = reliability["end_to_end_functional_success_interval"]
    if functional_rate is not None and functional_interval:
        lines.append(
            f"* end-to-end functional success rate = {functional_rate:.3f} "
            f"(95% Wilson {functional_interval['lower']:.3f}–"
            f"{functional_interval['upper']:.3f})"
        )
    elif functional_rate is not None:
        lines.append(
            f"* end-to-end functional success rate = {functional_rate:.3f}"
        )
        lines.append(
            f"* confidence interval unavailable: "
            f"{report['confidence_interval_unavailable_reason']}"
        )
    else:
        lines.append(
            "* end-to-end functional success rate = unknown: "
            f"{reliability['end_to_end_functional_rate_unavailable_reason']}"
        )
    lines += ["", "### Where lineages stopped", ""]
    stopped = sum(reliability["failure_stage_counts"].values()) + sum(
        reliability["failure_stage_counts_other"].values()
    )
    if not stopped:
        lines.append("Every lineage completed every checkpoint.")
    else:
        lines += ["| checkpoint | lineages stopped here |", "|---|---|"]
        for checkpoint, count in reliability["failure_stage_counts"].items():
            lines.append(f"| {checkpoint} | {count} |")
        for checkpoint, count in reliability["failure_stage_counts_other"].items():
            lines.append(f"| {checkpoint} (unrecognized) | {count} |")
        lines += ["", "Reasons: " + ", ".join(
            f"{reason} × {count}"
            for reason, count in reliability["failure_reason_counts"].items()
        )]

    lines += [
        "",
        "## Per-checkpoint behavior",
        "",
        "| checkpoint | flags | reached | passed | first try | after repair | "
        "mean repair loops | infra fail | agent fail |",
        "|---|---|---|---|---|---|---|---|---|",
    ]
    for row in report["checkpoints_detail"]:
        mean_loops = row["repair_loops"]["mean"]
        lines.append(
            f"| {row['checkpoint_id']} {row['checkpoint_name'] or ''} "
            f"| `{row['implemented_flags'] or '(none)'}` "
            f"| {row['lineages_reached']} | {row['lineages_passed']} "
            f"| {row['initial_success']} | {row['passed_after_repair']} "
            f"| {'—' if mean_loops is None else f'{mean_loops:.2f}'} "
            f"| {row['infrastructure_failures']} "
            f"| {row['agent_execution_failures']} |"
        )

    lines += ["", "## Diversity (final population)", ""]
    if not report["populations"]:
        lines.append("Diversity analysis was not run.")
    else:
        # A population with fewer than two members is skipped before any
        # analyzer runs, so it has no report directory and no analyzer exit
        # status. Those fields stay None, and rendering them produced
        # "report under `None` (analyzer exit None)" -- Python placeholders
        # printed as if they were findings. Diversity over one implementation
        # is undefined, not failed: there is no pair to compare.
        analyzed = [
            population for population in report["populations"]
            if not population.get("skipped")
        ]
        for population in report["populations"]:
            members = population["members"]
            qualification = (
                "functionally successful"
                if population["label"] == "final"
                else "public-checkpoint successful"
            )
            if population.get("skipped"):
                lines.append(
                    f"* **{population['label']}** — {members} "
                    f"{qualification} implementation"
                    f"{'' if members == 1 else 's'} from "
                    f"{reliability['lineages_started']} lineages started. "
                    "Diversity was not computed: it needs at least 2 "
                    "successful implementations."
                )
                continue
            lines.append(
                f"* **{population['label']}** — {members} "
                f"implementation(s) from {reliability['lineages_started']} "
                f"lineages started; report under "
                f"`{population['analysis_dir']}`"
                + ("" if population["returncode"] == 0
                   else f" (analyzer exit {population['returncode']})")
            )
        # The paragraphs below explain how to read a view's report. With every
        # population skipped there is no view and no report, so they would be
        # describing something that was never written. The Change section still
        # follows either way.
        if analyzed:
            baseline = report["final_population_baseline"]
            lines += [
                "",
                "Final diversity compares only end-to-end functionally "
                "successful finals. Publicly completed candidates whose final "
                "held-out evaluation failed or was unavailable retain their "
                "artifacts but are not members of this population. The number "
                "of lineages started is stated above and is not replaced by "
                "the number of functional successes.",
                "",
                f"**Baseline.** {baseline['why']}, so the view uses "
                f"`{baseline['kind']}`. Clustering, family, Vendi, discovery, "
                "repetition and pairwise-distance metrics are unaffected by "
                "that choice. These metrics in the view's report are **not** "
                "maintenance change and must not be read as such:",
                "",
            ]
            lines += [f"* `{name}`" for name in baseline["unsupported_metrics"]]
            lines.append("")
            lines.append(baseline["unsupported_reason"].capitalize() + ".")

    lines += ["", "## Change", ""]
    per_stage = report["per_stage_change"]
    total = report["total_lineage_change"]
    if per_stage["unavailable_reason"]:
        lines.append(f"Change measures unavailable: {per_stage['unavailable_reason']}")
    else:
        lines += [
            f"* **Per stage** ({per_stage['transitions']} successful "
            f"transitions) — baseline: {per_stage['baseline']}. "
            f"See `{per_stage['rows']}`.",
            f"* **Total per lineage** ({total['lineages']} completed) — "
            f"baseline: {total['baseline']}. {total['label'].capitalize()}. "
            f"See `{total['rows']}`.",
        ]
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--lineage-root", required=True, type=Path)
    parser.add_argument("--output-dir", type=Path,
                        help="Default: <lineage-root>/analysis")
    parser.add_argument("--checkpoint-diversity", action="store_true",
                        help="Also analyze the successful implementations at "
                             "each intermediate checkpoint")
    parser.add_argument("--skip-diversity", action="store_true",
                        help="Aggregate reliability only; build no views and "
                             "run no clustering")
    parser.add_argument("--skip-change", action="store_true",
                        help="Skip the per-stage and total-lineage change "
                             "measures, which reparse every retained source")
    parser.add_argument("--allow-execution-consistency-loss", action="store_true",
                        help="Rebuild a population view even when it holds an "
                             "execution-consistency measurement that the "
                             "rebuild will delete. Without this, such a "
                             "population is refused rather than overwritten")
    parser.add_argument("--cluster-threshold", type=float, default=None)
    parser.add_argument("--strategy-threshold", type=float, default=None)
    parser.add_argument("--diversity-k-max", type=int, default=None)
    parser.add_argument("--analysis-config", type=Path, default=None,
                        help="Versioned frozen analysis configuration JSON")
    parser.add_argument("--formal-analysis", action="store_true",
                        help="Refuse analysis without a complete frozen config")
    parser.add_argument("--security-analysis", "--security-diagnostics",
                        dest="security_analysis", action="store_true",
                        help="Run paper-facing RQ3 security measurement")
    parser.add_argument("--security-config", type=Path, default=None,
                        help="Versioned frozen RQ3 security configuration JSON")
    parser.add_argument("--analyzer", type=Path,
                        default=REPO_ROOT / "src" / "harness" / "analyze_experiment.py")
    parser.add_argument("--python", default=sys.executable)
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    if args.checkpoint_diversity and args.skip_diversity:
        raise LineageError(
            "--checkpoint-diversity and --skip-diversity are mutually exclusive"
        )

    root = args.lineage_root.resolve()
    output_dir = (args.output_dir or root / "analysis").resolve()
    run_metadata, lineages, never_started = load_run(root)
    run_metadata = dict(run_metadata)
    if Path(str(run_metadata.get("source_path", ""))).suffix.lower() == ".rs":
        raise LineageError("Rust downstream analysis unsupported: use functional lineage records; C structural/security backends cannot analyze Rust")
    if args.analysis_config is not None:
        run_metadata["frozen_analysis_configuration"] = read_json(
            args.analysis_config.resolve()
        )
    if args.formal_analysis and not isinstance(
        run_metadata.get("frozen_analysis_configuration"), Mapping
    ):
        raise LineageError(
            "--formal-analysis requires --analysis-config or recorded "
            "frozen_analysis_configuration metadata"
        )
    run_metadata["formal_analysis"] = args.formal_analysis
    security_configuration = None
    if args.security_analysis or args.security_config is not None:
        module = security_analyzer()
        if module is None:
            raise LineageError(
                "RQ3 security analysis is unavailable: "
                + str(_SECURITY["unavailable_reason"])
            )
        raw_security_configuration: Any = None
        if args.security_config is not None:
            args.security_config = args.security_config.resolve()
            if not args.security_config.is_file():
                raise LineageError(
                    f"security configuration not found: {args.security_config}"
                )
            raw_security_configuration = read_json(args.security_config)
        elif isinstance(
            run_metadata.get("frozen_security_configuration"), Mapping
        ):
            raw_security_configuration = run_metadata[
                "frozen_security_configuration"
            ]
        elif args.formal_analysis:
            raise LineageError(
                "formal RQ3 security analysis requires --security-config or "
                "recorded frozen_security_configuration metadata"
            )
        else:
            raw_security_configuration = module.default_security_configuration()
        try:
            security_configuration = module.validate_security_configuration(
                raw_security_configuration
            )
        except ValueError as error:
            raise LineageError(str(error)) from error
        args.security_analysis = True
        run_metadata["frozen_security_configuration"] = security_configuration

    # Run-level environment eligibility is answered before anything else, and
    # answers a different question from reliability. No lineage started, so
    # there is no denominator: reliability is NOT APPLICABLE, which is not the
    # same as 0.0 and must never be rendered as one.
    if run_metadata.get("run_status") == "platform_incompatible":
        report = {
            "schema_version": SCHEMA_VERSION,
            "lineage_root": str(root),
            "utility": run_metadata.get("utility"),
            "model": run_metadata.get("model"),
            "run_status": "platform_incompatible",
            "required_platform": run_metadata.get("required_platform"),
            "host_platform": run_metadata.get("host_platform"),
            "lineages_started": 0,
            "reliability": None,
            "reliability_applicable": False,
            "reliability_unavailable_reason": (
                "no lineage was started: this host does not satisfy the "
                "suite's platform contract, so there is no denominator over "
                "which to estimate reliability"
            ),
            "populations": [],
        }
        write_json(output_dir / "lineage_report.json", report)
        summary = (
            f"# Lineage analysis: {report['utility']}\n\n"
            f"* Root: `{root}`\n"
            f"* **Run status: platform_incompatible**\n"
            f"* Requires `{report['required_platform']}`; "
            f"this host is `{report['host_platform']}`\n\n"
            "## Reliability\n\n"
            "**Not applicable.** No lineage started, so there is no "
            "denominator. This is a run-level environment incompatibility, not "
            "a model result: it is not a validation failure, not an "
            "infrastructure failure inside a lineage, not a controller "
            "interruption, and not an unsuccessful generated implementation.\n"
        )
        (output_dir / "summary.md").write_text(summary, encoding="utf-8")
        print(summary)
        return 0
    order = checkpoint_order(run_metadata, lineages)

    reliability = build_reliability(lineages, order, never_started)
    checkpoints_detail = build_checkpoint_rows(lineages, order)
    lineage_outcome_rows = build_lineage_outcome_rows(lineages)
    stage_rows = build_stage_rows(lineages)
    dynamic_security_summary = aggregate_security_results(stage_rows)
    dynamic_security_summary["lineages_with_security_findings"] = len({
        str(row.get("lineage_id"))
        for row in stage_rows
        if row.get("lineage_id") is not None
        and row.get("security_evaluation_completed") is True
        and int(row.get("security_finding_count") or 0) > 0
    })
    provenance_problems = check_seed_provenance(lineages)
    transitions = [] if args.skip_change else build_transitions(lineages)
    transition_summary = build_transition_summary(transitions)
    total_change = [] if args.skip_change else build_total_change(lineages)
    security_report = None
    if args.security_analysis and security_configuration is not None:
        security_report = analyze_lineage_security(
            lineages=lineages,
            order=order,
            transitions=successful_transition_identifiers(lineages),
            output_dir=output_dir,
            run_metadata=run_metadata,
            configuration=security_configuration,
            formal=args.formal_analysis,
        )

    populations: list[dict[str, Any]] = []
    if not args.skip_diversity:
        wanted: list[tuple[str, str | None]] = [("final", None)]
        if args.checkpoint_diversity:
            wanted += [(f"checkpoint-{checkpoint}", checkpoint)
                       for checkpoint in order]
        for label, checkpoint in wanted:
            members = population_members(lineages, checkpoint)
            entry: dict[str, Any] = {
                "label": label,
                "checkpoint_id": checkpoint,
                "members": len(members),
                "lineage_ids": [lineage_id for lineage_id, _, _ in members],
                "analysis_dir": None,
                "returncode": None,
            }
            if len(members) < 2:
                entry["skipped"] = (
                    "fewer than two successful implementations; diversity is "
                    "undefined for this population"
                )
                print(f"skipping {label}: {entry['skipped']}", file=sys.stderr)
                populations.append(entry)
                continue
            view = materialize_view(
                output_dir / "populations" / label, members, run_metadata, label,
                allow_execution_consistency_loss=(
                    args.allow_execution_consistency_loss
                ),
            )
            entry.update(run_analyzer(view, args))
            entry["view_dir"] = str(view)
            populations.append(entry)

    parent_paper_row, parent_paper_columns = build_parent_lineage_paper_row(
        reliability, populations
    )
    resolved_analysis_configuration = None
    for population in populations:
        analysis_dir = population.get("analysis_dir")
        if population.get("returncode") == 0 and analysis_dir:
            summary_path = Path(str(analysis_dir)) / "summary.json"
            if summary_path.is_file():
                resolved_analysis_configuration = read_json(summary_path).get(
                    "analysis_configuration"
                )
                if resolved_analysis_configuration is not None:
                    break

    report = {
        "schema_version": SCHEMA_VERSION,
        "lineage_root": str(root),
        "utility": run_metadata.get("utility"),
        "model": run_metadata.get("model"),
        "model_provenance": run_metadata.get("model_provenance"),
        "temperature": run_metadata.get("temperature"),
        "architect_think": run_metadata.get("architect_think"),
        "num_ctx": run_metadata.get("num_ctx"),
        "editor_edit_format": run_metadata.get("editor_edit_format"),
        "agent": run_metadata.get("agent"),
        "max_loops": run_metadata.get("max_loops"),
        "config_fingerprint": (
            run_metadata.get("config_fingerprint")
            or lineages[0].get("config_fingerprint")
        ),
        "checkpoints": order,
        "reliability": reliability,
        "lineage_outcomes": "lineage_outcomes.csv",
        "confidence_interval_unavailable_reason": _WILSON["unavailable_reason"],
        "checkpoints_detail": checkpoints_detail,
        # Change is reported against the baseline each measurement actually
        # has, never against the final population's placeholder baseline.
        "per_stage_change": {
            "baseline": "the source the stage was seeded with, i.e. checkpoint "
                        "N-1's candidate in the same lineage",
            "transitions": len(transitions),
            "rows": "lineage_transitions.csv",
            "summary_rows": "lineage_change_summary.csv",
            "summary_stages": len(transition_summary),
            "unavailable_reason": _ANALYZER["unavailable_reason"],
        },
        "total_lineage_change": {
            "baseline": "that same lineage's checkpoint 000 source",
            "label": "total change across the maintenance trajectory, not a "
                     "single maintenance step",
            "lineages": len(total_change),
            "rows": "lineage_total_change.csv",
            "unavailable_reason": _ANALYZER["unavailable_reason"],
        },
        "final_population_baseline": {
            "kind": "empty_new_source",
            "why": "lineages share no seed, so the final population has no "
                   "common prior source; a shared constant baseline keeps the "
                   "clustering and pairwise metrics valid",
            "unsupported_metrics": list(BASELINE_DEPENDENT_METRICS),
            "unsupported_reason": "measured against an empty baseline these "
                                  "describe program size, not maintenance "
                                  "change; use per_stage_change instead",
        },
        "seed_provenance_problems": provenance_problems,
        "populations": populations,
        "security_analysis": security_report,
        "dynamic_security_evaluation": dynamic_security_summary,
        **dynamic_security_summary,
        "paper_facing_result": (
            "lineage_paper_metrics_row.json" if parent_paper_row else None
        ),
        "analysis_configuration": resolved_analysis_configuration,
        "analysis_configuration_version": (
            resolved_analysis_configuration.get("configuration_version")
            if isinstance(resolved_analysis_configuration, Mapping) else None
        ),
        "analysis_configuration_fingerprint": (
            resolved_analysis_configuration.get("configuration_fingerprint")
            if isinstance(resolved_analysis_configuration, Mapping) else None
        ),
    }

    write_json(output_dir / "lineage_report.json", report)
    if parent_paper_row is not None:
        write_json(output_dir / "lineage_paper_metrics_row.json", parent_paper_row)
        write_csv(
            output_dir / "lineage_paper_metrics.csv",
            [parent_paper_row],
            parent_paper_columns,
        )
    write_csv(
        output_dir / "lineage_outcomes.csv",
        lineage_outcome_rows,
        [
            "lineage_id",
            "lineage_state",
            "public_checkpoint_completion",
            "final_hidden_evaluated",
            "final_hidden_pass",
            "final_hidden_status",
            "final_extra_test_exit_code",
            "end_to_end_functional_success",
            "legacy_end_to_end_success_public_completion",
        ],
    )
    write_csv(
        output_dir / "lineage_stages.csv",
        stage_rows,
        [
            "lineage_id", "public_checkpoint_completion",
            "final_hidden_evaluated", "final_hidden_pass",
            "end_to_end_functional_success",
            "legacy_end_to_end_success_public_completion",
            "checkpoint_id", "checkpoint_name",
            "source_mode", "implemented_flags", "success", "failure_reason",
            "initial_success", "repair_loops", "llm_invocations", "success_loop",
            "stop_reason", "loop_limit_reached", "infrastructure_failure",
            "agent_execution_failure", "agent_invocation_completed",
            "agent_invocation_timed_out", "candidate_available_after_timeout",
            "artifact_public_validation_success", "workflow_stage_success",
            "build_exit_code", "feature_test_exit_code", "extra_test_exit_code",
            # A stage can now succeed, or be repaired, after a session that ran
            # out of time. These keep that visible per stage rather than only in
            # the attempt metadata underneath it.
            "agent_backend", "agent_exit_code", "initial_agent_exit_code",
            "initial_session_completed", "repair_eligible",
            "repair_eligibility_reason",
            "seed", "seed_sha256", "candidate", "candidate_sha256",
            "total_agent_runtime_ms",
            "security_evaluation_completed", "security_clean",
            "security_finding_count", "unique_security_findings",
            "unique_crash_signatures",
            "time_to_first_security_finding_seconds",
        ],
    )
    if transitions:
        write_csv(
            output_dir / "lineage_transitions.csv",
            transitions,
            sorted({key for row in transitions for key in row}),
        )
    if not args.skip_change:
        write_csv(
            output_dir / "lineage_change_summary.csv",
            transition_summary,
            LINEAGE_CHANGE_SUMMARY_FIELDS,
        )
    if total_change:
        write_csv(
            output_dir / "lineage_total_change.csv",
            total_change,
            sorted({key for row in total_change for key in row}),
        )
    summary = render_summary(report)
    (output_dir / "summary.md").write_text(summary, encoding="utf-8")

    print()
    print(summary)
    if provenance_problems:
        print("seed provenance problems:", file=sys.stderr)
        for problem in provenance_problems:
            print(f"  {problem}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except LineageError as error:
        print(error, file=sys.stderr)
        raise SystemExit(2) from error
