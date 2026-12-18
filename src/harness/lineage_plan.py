#!/usr/bin/env python3
"""Resolve a utility manifest into an ordered lineage stage plan.

`src/harness/run_lineage_experiment.sh` shells out to this once per invocation so
that no utility detail -- source path, build command, prompt ordering,
cumulative flag list -- lives in the controller. Everything the controller needs
per stage comes back either as JSON (`--emit plan`, stored for provenance) or as
a tab-separated table the shell reads line by line (`--emit stages`).

The plan also carries a configuration fingerprint, recorded in `lineages.json`
as provenance (nothing refuses a run because of it). It covers the resolved
manifest, the *contents* of every checkpoint prompt, the contents of the judge
script, each checkpoint's cumulative implemented flags, each checkpoint's
visible test bundle, the generator, model and repair settings, the sampling
configuration, explicit model-definition provenance, and the shared automation
notice that is expanded into every prompt. The number of lineages is excluded.

Each checkpoint additionally resolves the fingerprint of the test bundle the
agent will be able to read there (`src/harness/stage_test_bundle.py`). That is the
one piece of stage configuration that is neither a file in the repository nor a
command-line setting -- it is derived from the suite, the allowlist and the
checkpoint's flags -- so it has to be computed rather than hashed from a path.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import platform
import sys
from pathlib import Path, PurePosixPath
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
import prompt_render  # noqa: E402
import stage_test_bundle  # noqa: E402
import temperature_value  # noqa: E402

SCHEMA_VERSION = 1
# LiteLLM's reasoning_effort (kept in step with src/config.py; this script runs standalone).
REASONING_EFFORTS = ("none", "minimal", "low", "medium", "high")

# ASCII unit separator. Chosen for `--emit stages` because it is not IFS
# whitespace in Bash: adjacent separators therefore delimit an empty field
# rather than collapsing, and fields are not whitespace-trimmed. See
# emit_stages for the bug that motivated it.
RECORD_SEPARATOR = "\x1f"


from linux_utilities_catalog import SELECTORS as LINUX_SELECTORS, suite_root as linux_suite_root, utility_name, manifest_path as catalog_manifest_path, judge_path as catalog_judge_path, available_selectors

class ManifestError(SystemExit):
    def __init__(self, message: str) -> None:
        super().__init__(f"lineage_plan: {message}")


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def require_workdir_relative(value: str, label: str) -> str:
    path = PurePosixPath(value)
    ok = bool(value) and not path.is_absolute() and ".." not in path.parts
    ok = ok and str(path) == value and "\\" not in value
    if not ok:
        raise ManifestError(f"{label} must be a normalized relative path: {value!r}")
    return value


def require_repo_file(repo: Path, value: str, label: str) -> Path:
    require_workdir_relative(value, label)
    resolved = repo / value
    if not resolved.is_file():
        raise ManifestError(f"{label} not found: {resolved}")
    return resolved


def load_manifest(repo: Path, utility: str) -> tuple[Path, dict[str, Any]]:
    if "/" in utility or "\\" in utility or utility.startswith("."):
        raise ManifestError(f"--utility must be a bare manifest name: {utility!r}")
    if utility not in LINUX_SELECTORS:
        available = ", ".join(available_utilities(repo)) or "(none)"
        raise ManifestError(f"no manifest for {utility!r}; available: {available}")
    path = catalog_manifest_path(repo, utility)
    if not path.is_file():
        available = ", ".join(sorted(available_utilities(repo))) or "(none)"
        raise ManifestError(f"no manifest for {utility!r}; available: {available}")
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, json.JSONDecodeError) as error:
        raise ManifestError(f"cannot read {path}: {error}") from error
    if not isinstance(data, dict):
        raise ManifestError(f"{path} must contain a JSON object")
    return path, data


def available_utilities(repo: Path) -> list[str]:
    return available_selectors(repo)


def optional_float(value: Any, label: str) -> float | None:
    """A sampling knob that may be unset. Unset stays None -- a real JSON null
    in the plan -- rather than 0 or "", so "left to the server default" and
    "explicitly set to zero" never collapse into the same recorded condition."""
    if value is None or value == "":
        return None
    try:
        return float(value)
    except (TypeError, ValueError):
        raise ManifestError(f"{label} must be numeric, got {value!r}") from None


def optional_int(value: Any, label: str) -> int | None:
    if value is None or value == "":
        return None
    try:
        return int(value)
    except (TypeError, ValueError):
        raise ManifestError(f"{label} must be an integer, got {value!r}") from None


def optional_json_object(value: Any, label: str) -> dict[str, Any] | None:
    if value is None or value == "":
        return None
    try:
        parsed = json.loads(value) if isinstance(value, str) else value
    except json.JSONDecodeError as error:
        raise ManifestError(f"{label} must be valid JSON: {error}") from None
    if not isinstance(parsed, dict):
        raise ManifestError(f"{label} must be a JSON object")
    return parsed


def seed_schedule(base: Any, sampling_seed: Any = None) -> dict[str, Any] | None:
    """Only explicit schedules add fingerprint material; legacy plans are unchanged."""
    if base is None or base == "":
        return None
    if sampling_seed is not None and sampling_seed != "":
        raise ManifestError("--lineage-seed-base and --sampling-seed are mutually exclusive")
    if not str(base).isascii() or not str(base).isdigit():
        raise ManifestError("--lineage-seed-base must be a non-negative integer")
    return {"version": 1, "base_seed": int(base),
            "formula": "base_seed + lineage_number - 1"}


def resolve_plan(
    repo: Path,
    utility: str,
    model: str,
    temperature: str,
    agent: str | None,
    max_loops: int,
    timeout_seconds: int,
    top_p: Any = None,
    sampling_seed: Any = None,
    max_tokens: Any = None,
    num_ctx: Any = None,
    model_provenance_json: Any = None,
    generator_version: str = "unknown",
    lineage_seed_base: Any = None,
    top_k: Any = None,
    reasoning_effort: Any = None,
) -> dict[str, Any]:
    # `agent` is a positional slot kept for the bundle-only callers
    # (stage_test_bundle, linux_benchmark, check_heldout_isolation).
    del agent
    schedule = seed_schedule(lineage_seed_base, sampling_seed)
    temperature = temperature_value.canonicalize(temperature)
    manifest_path, manifest = load_manifest(repo, utility)

    schema_version = manifest.get("schema_version")
    if schema_version != SCHEMA_VERSION:
        raise ManifestError(
            f"{manifest_path}: schema_version must be {SCHEMA_VERSION}, "
            f"got {schema_version!r}"
        )
    if manifest.get("utility") != utility:
        raise ManifestError(
            f"{manifest_path}: 'utility' is {manifest.get('utility')!r} but the "
            f"file is named {utility}.json"
        )

    for key in ("program", "source_path", "executable_path", "build_command",
                "test_dir", "judge"):
        if not isinstance(manifest.get(key), str) or not manifest[key]:
            raise ManifestError(f"{manifest_path}: '{key}' must be a non-empty string")

    source_path = require_workdir_relative(manifest["source_path"], "source_path")
    executable_path = require_workdir_relative(
        manifest["executable_path"], "executable_path"
    )
    test_dir = require_workdir_relative(manifest["test_dir"], "test_dir")
    # test_dir and judge name the agent's sandbox layout; their host sources
    # live under coreutils/<utility>/ (src/harness/linux_utilities_catalog.py).
    suite_dir = linux_suite_root(repo, utility)
    if not suite_dir.is_dir():
        raise ManifestError(f"test suite not found: {suite_dir}")
    judge = require_workdir_relative(manifest["judge"], "judge")
    judge_file = catalog_judge_path(repo, utility)
    if not judge_file.is_file():
        raise ManifestError(f"judge not found: {judge_file}")

    checkpoints = manifest.get("checkpoints")
    if not isinstance(checkpoints, list) or not checkpoints:
        raise ManifestError(f"{manifest_path}: 'checkpoints' must be a non-empty list")

    resolved: list[dict[str, Any]] = []
    seen_ids: set[str] = set()
    previous_flags: set[str] = set()
    for index, checkpoint in enumerate(checkpoints):
        if not isinstance(checkpoint, dict):
            raise ManifestError(f"{manifest_path}: checkpoint {index} must be an object")
        checkpoint_id = checkpoint.get("id")
        if not isinstance(checkpoint_id, str) or not checkpoint_id:
            raise ManifestError(f"{manifest_path}: checkpoint {index} needs a string id")
        if any(character in checkpoint_id for character in "/\\ \t"):
            raise ManifestError(
                f"{manifest_path}: checkpoint id {checkpoint_id!r} must be a bare "
                "directory-safe token"
            )
        if checkpoint_id in seen_ids:
            raise ManifestError(f"{manifest_path}: duplicate checkpoint id {checkpoint_id!r}")
        seen_ids.add(checkpoint_id)

        expected_mode = "new" if index == 0 else "existing"
        source_mode = checkpoint.get("source_mode", expected_mode)
        if source_mode != expected_mode:
            raise ManifestError(
                f"{manifest_path}: checkpoint {checkpoint_id} must use "
                f"source_mode {expected_mode!r} (a lineage creates the source at the "
                "first checkpoint and inherits it at every later one)"
            )

        prompt = checkpoint.get("prompt")
        if not isinstance(prompt, str) or not prompt:
            raise ManifestError(
                f"{manifest_path}: checkpoint {checkpoint_id} needs a 'prompt' path"
            )
        prompt_file = require_repo_file(repo, prompt, f"checkpoint {checkpoint_id} prompt")

        flags = checkpoint.get("implemented_flags", [])
        if not isinstance(flags, list) or not all(isinstance(f, str) for f in flags):
            raise ManifestError(
                f"{manifest_path}: checkpoint {checkpoint_id} implemented_flags must "
                "be a list of strings"
            )
        if any(RECORD_SEPARATOR in flag or "\n" in flag or not flag
               for flag in flags):
            raise ManifestError(
                f"{manifest_path}: checkpoint {checkpoint_id} implemented_flags must "
                "be non-empty and tab-free"
            )
        if len(set(flags)) != len(flags):
            raise ManifestError(
                f"{manifest_path}: checkpoint {checkpoint_id} repeats an implemented flag"
            )
        # implemented_flags is cumulative by contract: the judge receives it
        # verbatim, and a checkpoint that dropped an earlier flag would stop
        # re-checking that earlier checkpoint's cases.
        if not previous_flags <= set(flags):
            missing = sorted(previous_flags - set(flags))
            raise ManifestError(
                f"{manifest_path}: checkpoint {checkpoint_id} drops previously "
                f"implemented flags {missing}; implemented_flags must be cumulative"
            )
        previous_flags = set(flags)

        feature_test_command = checkpoint.get("feature_test_command")
        if feature_test_command is None:
            feature_test_command = " ".join([judge, executable_path, *flags])
        if not isinstance(feature_test_command, str) or not feature_test_command:
            raise ManifestError(
                f"{manifest_path}: checkpoint {checkpoint_id} feature_test_command "
                "must be a non-empty string"
            )
        if (RECORD_SEPARATOR in feature_test_command
                or "\n" in feature_test_command):
            raise ManifestError(
                f"{manifest_path}: checkpoint {checkpoint_id} "
                "feature_test_command must not contain the record separator "
                "or a newline"
            )

        entry = {
            "index": index,
            "id": checkpoint_id,
            "name": checkpoint.get("name", checkpoint_id),
            "prompt": prompt,
            "prompt_sha256": sha256_file(prompt_file),
            "source_mode": source_mode,
            "implemented_flags": list(flags),
            "feature_test_command": feature_test_command,
        }
        # What the agent will actually be able to read at this checkpoint. The
        # bundle is derived from the suite, the allowlist and this checkpoint's
        # flags, so hashing it covers all three: regenerated goldens, an edited
        # allowlist and a changed flag list each move the fingerprint.
        entry["test_bundle_fingerprint"] = stage_test_bundle.fingerprint(
            repo, test_dir, entry, utility
        )
        resolved.append(entry)

    # Long-form spellings of the checkpoint flags. The boundary gate probes
    # these alongside the short forms, so a candidate cannot slip a future
    # feature in under its long name. Declared here rather than discovered, and
    # validated against the ladder so an alias can never name a flag no
    # checkpoint introduces.
    # The suite's own config.json owns the platform contract; the manifest
    # simply inherits it, so there is one place to change it.
    manifest_platform = None
    suite_config = suite_dir / "config.json"
    if suite_config.is_file():
        try:
            manifest_platform = json.loads(
                suite_config.read_text(encoding="utf-8")
            ).get("required_platform")
        except (OSError, UnicodeError, json.JSONDecodeError):
            manifest_platform = None

    flag_aliases = manifest.get("flag_aliases", {})
    if not isinstance(flag_aliases, dict):
        raise ManifestError(f"{manifest_path}: 'flag_aliases' must be an object")
    ladder = {flag for entry in resolved for flag in entry["implemented_flags"]}
    for flag, aliases in sorted(flag_aliases.items()):
        if flag not in ladder:
            raise ManifestError(
                f"{manifest_path}: flag_aliases names {flag!r}, which no "
                "checkpoint introduces"
            )
        if not isinstance(aliases, list) or not aliases:
            raise ManifestError(
                f"{manifest_path}: flag_aliases[{flag!r}] must be a non-empty list"
            )
        for alias in aliases:
            if not isinstance(alias, str) or not alias.startswith("--"):
                raise ManifestError(
                    f"{manifest_path}: {alias!r} is not a long option"
                )
    duplicates = [
        alias for alias in
        [a for aliases in flag_aliases.values() for a in aliases]
        if [a for aliases in flag_aliases.values() for a in aliases].count(alias) > 1
    ]
    if duplicates:
        raise ManifestError(
            f"{manifest_path}: alias {sorted(set(duplicates))} is claimed by "
            "more than one flag"
        )

    base_test_command = manifest.get("base_test_command", "")
    extra_test_command = manifest.get("extra_test_command", "")
    for label, command in (
        ("base_test_command", base_test_command),
        ("extra_test_command", extra_test_command),
    ):
        if not isinstance(command, str):
            raise ManifestError(f"{manifest_path}: '{label}' must be a string")
        if RECORD_SEPARATOR in command or "\n" in command:
            raise ManifestError(
                f"{manifest_path}: '{label}' must not contain the record "
                "separator or a newline"
            )

    sampling = {
        "temperature": float(temperature),
        "top_p": optional_float(top_p, "top_p"),
        "top_k": optional_int(top_k, "top_k"),
        "seed": optional_int(sampling_seed, "sampling_seed"),
        "max_tokens": optional_int(max_tokens, "max_tokens"),
        "num_ctx": optional_int(num_ctx, "num_ctx"),
        "reasoning_effort": reasoning_effort or None,
    }
    if sampling["top_p"] is not None and not 0.0 <= sampling["top_p"] <= 1.0:
        raise ManifestError("top_p must be between 0 and 1")
    for key in ("top_k", "max_tokens", "num_ctx"):
        if sampling[key] is not None and sampling[key] < 1:
            raise ManifestError(f"{key} must be a positive integer")
    if sampling["reasoning_effort"] not in (None, *REASONING_EFFORTS):
        raise ManifestError(f"reasoning_effort must be one of {REASONING_EFFORTS}")
    if sampling["seed"] is not None and sampling["seed"] < 0:
        raise ManifestError("sampling_seed must be a non-negative integer")

    reference_provenance = {}
    for field in ("functional_oracle", "historical_vulnerability_source"):
        if field in manifest:
            if not isinstance(manifest[field], dict):
                raise ManifestError(f"{field} must be an object")
            reference_provenance[field] = manifest[field]

    plan = {
        **reference_provenance,
        "schema_version": SCHEMA_VERSION,
        "manifest": str(manifest_path.relative_to(repo).as_posix()),
        "utility": utility,
        "program": manifest["program"],
        "source_path": source_path,
        "source_basename": PurePosixPath(source_path).name,
        "executable_path": executable_path,
        "build_command": manifest["build_command"],
        "test_dir": test_dir,
        "judge": judge,
        "judge_sha256": sha256_file(judge_file),
        "flag_aliases": {k: list(v) for k, v in sorted(flag_aliases.items())},
        # Platform contract. Some frozen suites are only valid on one OS, so
        # the requirement and the host actually running are both part of the
        # configuration: resuming a run on a different platform must not
        # silently mix results produced under different expectations.
        "required_platform": manifest_platform,
        "host_platform": platform.system(),
        "base_test_command": base_test_command,
        "extra_test_command": extra_test_command,
        "checkpoints": resolved,
        "generator_version": generator_version,
        "model": model,
        # Explicit metadata only (e.g. the pipeline's agent settings); never
        # sent as a request parameter.
        "model_provenance": optional_json_object(
            model_provenance_json, "model_provenance_json"
        ),
        # Null means unset, so the server's own default applies.
        "sampling": sampling,
        "max_loops": max_loops,
        "timeout_seconds": timeout_seconds,
        # The shared automation notice is expanded into every prompt the model
        # sees (src/harness/prompt_render.py). It is therefore part of the prompt
        # configuration even though no checkpoint prompt file contains it, so
        # its hash is carried here: editing the notice moves the fingerprint
        # exactly as editing a checkpoint prompt does.
        "automation_notice_sha256": prompt_render.notice_sha256(repo),
    }
    if schedule is not None:
        plan["sampling_seed_schedule"] = schedule
        plan["sampling"]["seed"] = "per_lineage"
    plan["config_fingerprint"] = fingerprint(plan)
    if utility in LINUX_SELECTORS:
        # New identities only: do not change historical fingerprints. Changes to
        # the language-neutral contract or Docker verification are scientific
        # configuration changes, even before functional validation is available.
        infrastructure = [
            "src/harness/linux_benchmark.py",
            "src/harness/docker_benchmark.py",
            "src/harness/docker_benchmark_worker.py",
            "src/harness/linux_utilities_catalog.py",
            "src/harness/python_candidate.py",
            "src/harness/linux_benchmark_isolation.py",
            "coreutils/docs/contract.md",
            "docker/Dockerfile",
            "coreutils/images.lock.json",
        ]
        plan["execution_environment"] = {
            "benchmark": "linux-utilities", "protocol_version": 1, "required_platform": "Linux",
            "preferred_architecture": "aarch64", "formal_execution_enabled": True,
            "infrastructure_sha256": {name: sha256_file(repo / name) for name in infrastructure},
        }
        from docker_benchmark import settings, execution_profile
        plan["execution_environment"]["docker"] = settings()
        plan["execution_environment"]["execution_profile"] = execution_profile()
        plan["config_fingerprint"] = fingerprint(plan)
    return plan


def fingerprint(plan: dict[str, Any]) -> str:
    """Hash everything that must not change between resumed stage runs.

    The plan carries all of it, so hashing the plan covers: the resolved
    manifest (utility, program, source path, executable path, build command,
    test directory, judge path, ordered checkpoint list); the *contents* of
    every checkpoint prompt and of the judge script, via their SHA-256; each
    checkpoint's cumulative implemented flags and its resolved judge command;
    each checkpoint's visible test bundle, via its bundle fingerprint; the
    generator version, model, repair budget and per-session timeout; the
    sampling configuration (a null among them is itself a condition, meaning
    the server default applied); explicit model provenance; and the shared
    automation notice, via automation_notice_sha256, since it is expanded into
    every prompt the model sees without appearing in any prompt file.

    Excluded: the number of lineages and the output directory.
    """
    material = {key: value for key, value in plan.items() if key != "config_fingerprint"}
    canonical = json.dumps(material, sort_keys=True, separators=(",", ":"))
    return hashlib.sha256(canonical.encode("utf-8")).hexdigest()


def emit_stages(plan: dict[str, Any]) -> str:
    """One record per checkpoint, fields separated by ASCII US (0x1f).

    Not tab: tab is IFS whitespace in Bash, so adjacent tabs would collapse and
    drop checkpoint 000's empty flag list. 0x1f keeps empty fields.
    """
    lines = []
    for checkpoint in plan["checkpoints"]:
        fields = [
            checkpoint["id"],
            checkpoint["name"],
            checkpoint["prompt"],
            checkpoint["source_mode"],
            checkpoint["feature_test_command"],
            ",".join(checkpoint["implemented_flags"]),
        ]
        for field in fields:
            if RECORD_SEPARATOR in field or "\n" in field:
                raise ManifestError(
                    f"checkpoint {checkpoint['id']} field {field!r} contains "
                    "the record separator or a newline; it cannot be passed to "
                    "the controller unambiguously"
                )
        lines.append(RECORD_SEPARATOR.join(fields))
    return "\n".join(lines)


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", type=Path, default=Path("."))
    parser.add_argument("--utility")
    parser.add_argument("--model", default="")
    parser.add_argument("--generator-version", default="unknown")
    parser.add_argument("--temperature", default="0")
    parser.add_argument("--max-loops", type=int, default=3)
    parser.add_argument("--timeout-seconds", type=int, default=1800)
    # Passed through as strings so "unset" survives the shell as an empty
    # argument and becomes a JSON null rather than 0.
    parser.add_argument("--top-p", default="")
    parser.add_argument("--top-k", default="")
    parser.add_argument("--sampling-seed", default="")
    parser.add_argument("--lineage-seed-base", default="")
    parser.add_argument("--max-tokens", default="")
    parser.add_argument("--num-ctx", default="")
    parser.add_argument("--reasoning-effort", default="")
    parser.add_argument("--model-provenance-json", default="")
    parser.add_argument(
        "--emit",
        choices=("plan", "stages", "utilities", "fingerprint"),
        default="plan",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    repo = args.repo.resolve()

    if args.emit == "utilities":
        print("\n".join(available_utilities(repo)))
        return 0

    if not args.utility:
        raise ManifestError("--utility is required")

    plan = resolve_plan(
        repo,
        args.utility,
        args.model,
        args.temperature,
        None,
        args.max_loops,
        args.timeout_seconds,
        top_p=args.top_p,
        top_k=args.top_k,
        sampling_seed=args.sampling_seed,
        lineage_seed_base=args.lineage_seed_base,
        max_tokens=args.max_tokens,
        num_ctx=args.num_ctx,
        reasoning_effort=args.reasoning_effort,
        model_provenance_json=args.model_provenance_json,
        generator_version=args.generator_version,
    )

    if args.emit == "stages":
        # LF explicitly. On Windows `print` would translate to CRLF, and the
        # shell reader would then carry a trailing carriage return into the last
        # field of every record -- silently corrupting the test-bundle
        # fingerprint it parses out.
        try:
            sys.stdout.reconfigure(newline="\n")
        except (AttributeError, ValueError):        # pragma: no cover
            pass
        print(emit_stages(plan))
    elif args.emit == "fingerprint":
        print(plan["config_fingerprint"])
    else:
        print(json.dumps(plan, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except ManifestError as error:
        print(error, file=sys.stderr)
        raise SystemExit(2) from error
