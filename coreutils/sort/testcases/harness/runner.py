#!/usr/bin/env python3
"""
Runner v2: judge a candidate sort binary against frozen golden suites.

Consumes schema-v2 suite JSON (see gen/generate.py) through the shared
engine.py, so the candidate runs under byte-identical conditions to how
the goldens were frozen from GNU sort.

Key differences from a naive text-mode runner:
  - bytes I/O (NUL / invalid-UTF-8 / -z safe)
  - config-driven flag filtering: only run cases whose flags are implemented
    (see config.json / config.py -- no path or flag list is hardcoded here)
  - crash/sanitizer/timeout classified distinctly from wrong-output
  - stderr matched by exact | regex | class(empty/nonempty)
  - output-file assertion; property checks for cases with no valid golden
  - parallel across cases
  - suite files may be plain .json or gzipped .json.gz, transparently
  - every opt-in case field (fixture, stdin_gen, stdin_source, stdin_path,
    env, umask, faults.stdout/stderr "closed", needs_non_root, observe_tree;
    see engine.py) is applied by engine.execute(), and whatever it records
    lands in the stdout / stdout_sha256 / tree / stderr compared here, so the
    runner judges new cases with no case-specific code

This module is copied into the agent-visible stage bundle, so it names no
specific flag and no oracle binary: which flags exist at a checkpoint comes
from config.json, and the oracle is an offline concern. See README.md, which
stays outside every bundle.

Usage:
  runner.py suites/*.json.gz --config config.json -- ./my-sort
  runner.py suites/singles.json.gz --config config.json --sanitizer -- ./my-sort-asan
  runner.py suites/*.json.gz --all-flags -- ORACLE_BIN         # oracle self-check
"""
from __future__ import annotations

import argparse
import base64
import glob
import gzip
import hashlib
import json
import os
import re
import sys
from concurrent.futures import ThreadPoolExecutor

import engine
import props


# --- verdict severities (higher = worse; drives exit code + reporting) ------
PASS = "PASS"
SKIP = "SKIP"
XFAIL = "XFAIL"          # expected failure (unimplemented) - not a problem
FAIL = "FAIL"            # wrong exit / stdout / stderr / outfile
TIMEOUT = "TIMEOUT"
SANITIZER = "SANITIZER"
CRASH = "CRASH"

SEVERITY = {PASS: 0, SKIP: 0, XFAIL: 0,
            FAIL: 1, TIMEOUT: 2, SANITIZER: 3, CRASH: 4}
FAILING = {FAIL, TIMEOUT, SANITIZER, CRASH}


def case_result_id(case: dict, executed_name: str) -> str:
    """Stable identity for one frozen case variant and invocation mode."""
    return (
        f"{case.get('_suite', '?')}::"
        f"{int(case['_case_ordinal']):06d}::{executed_name}"
    )

# Distinct from 1 (a case failed) and 2 (usage error). The lineage controller
# classifies this exit as platform_incompatible rather than validation_failed,
# so a host mismatch is never counted against the candidate.
PLATFORM_INCOMPATIBLE_EXIT = 3


def check_platform(manifest: dict) -> None:
    """Refuse to judge when the frozen goldens are not valid for this host.

    Some frozen expectations are platform-specific: the same utility version can
    resolve the same arguments differently on different operating systems, so a
    corpus produced on one platform does not describe another. Judging a
    candidate against goldens from a different platform would report defects
    that are properties of the host, not of the candidate.

    `required_platform` is set by the suite's config.json; when it is absent the
    suite is platform-neutral and nothing is enforced.

    Intentionally a copy of the mkdir suite's function rather than an import:
    runner.py ships inside the sandbox, where the only files present are the
    five in src/harness/stage_test_bundle.py's allowlist. A shared module would have
    to join that allowlist and would then be copied into the chmod and grep
    bundles too, which have no platform contract to enforce. The offline half of
    this gate IS shared -- see tests/reference_generators/platform_contract.py,
    which both selfcheck.sh scripts call.
    """
    required = manifest.get("required_platform")
    if not required:
        return
    import platform as _platform

    actual = _platform.system()
    if actual == required:
        return
    for line in (
        f"runner.py: PLATFORM INCOMPATIBLE -- this frozen suite requires "
        f"{required}, but this host is {actual}.",
        f"  Its formal expected results must be produced and validated on "
        f"{required} and do not describe {actual}.",
        "  This is an infrastructure/platform incompatibility, NOT a "
        "candidate failure: no verdict is reported.",
    ):
        print(line, file=sys.stderr)
    sys.exit(PLATFORM_INCOMPATIBLE_EXIT)


def load_manifest(path: str | None, all_flags: bool) -> dict:
    """Load the flag/tag-filtering manifest out of config.json (or whatever
    --config points at). --all-flags bypasses it entirely (oracle self-check:
    run every case regardless of what's "implemented")."""
    if not path or not os.path.exists(path):
        return {"implemented": None, "excluded_tags": [],
                "unimplemented_policy": "skip"}
    with open(path) as f:
        m = json.load(f)
    if all_flags:
        # Bypass only case filtering. The frozen platform contract remains
        # load-bearing even for an oracle self-pass or an ad-hoc full-suite
        # invocation; --all-flags must not turn a Darwin corpus neutral.
        return {"implemented": None, "excluded_tags": [],
                "unimplemented_policy": "skip",
                "required_platform": m.get("required_platform")}
    m.setdefault("excluded_tags", [])
    m.setdefault("unimplemented_policy", "skip")
    return m


def _open_suite(path: str):
    """Suite files may be plain JSON or gzipped (.json.gz) -- ship the
    latter to keep large adversarial-input suites small; both load
    transparently."""
    opener = gzip.open if path.endswith(".gz") else open
    with opener(path, "rt") as f:
        return json.load(f)


_original_open_suite = _open_suite
def _open_suite(path):
    payload = _original_open_suite(path)
    cases = payload.get("cases", []) if isinstance(payload, dict) else payload
    if not cases or any(c.get("linux_freeze_pending") for c in cases):
        print("INFRASTRUCTURE ERROR: Linux oracle freeze is pending or empty", file=sys.stderr)
        raise SystemExit(2)
    return payload


def case_selected(case: dict, manifest: dict) -> tuple[bool, str]:
    """(runnable, reason). implemented=None means run everything.

    A case may also require a flag to be ABSENT (`absent_flags`): that is how a
    checkpoint asserts a later feature has not been built yet, by requiring the
    option to still be rejected as unknown. Such a case stops being selected as
    soon as that flag is introduced, and is skipped entirely when every flag is
    declared implemented, because there is then no checkpoint for it to
    describe.
    """
    tags = set(case.get("tags", []))
    # Older frozen corpora predate the obsolete tag on GNU's ignored
    # -y[SIZE] compatibility option. Keep them on the existing tag-based
    # exclusion path without coupling scoring to a particular case name.
    if any(re.fullmatch(r"-y[0-9]*", arg) for arg in case.get("args", [])):
        tags.add("obsolete")
    excl = set(manifest.get("excluded_tags", []))
    if tags & excl:
        return False, f"excluded tag {sorted(tags & excl)}"
    if manifest.get("scope", {}).get("stdin_only") and "stdin_b64" not in case:
        return False, "outside stdin-only scope"
    impl = manifest.get("implemented")
    if impl is None:
        # Every flag counts as implemented, so a case that requires one to
        # be absent has no checkpoint left to describe.
        if case.get("absent_flags"):
            return False, "requires flags to be unimplemented"
        return True, ""
    impl = set(impl)
    needed = set(case.get("flags", []))
    missing = needed - impl
    if missing:
        return False, f"unimplemented {sorted(missing)}"
    present = set(case.get("absent_flags", [])) & set(impl)
    if present:
        return False, f"requires {sorted(present)} to be unimplemented"
    return True, ""


def _stderr_ok(case: dict, err: bytes) -> tuple[bool, str]:
    if case.get("stderr") is not None:
        want = case["stderr"].encode() if isinstance(case["stderr"], str) else case["stderr"]
        if err != want:
            return False, f"stderr exact: got {err!r}, want {want!r}"
        return True, ""
    if case.get("stderr_b64") is not None:
        want = base64.b64decode(case["stderr_b64"])
        if err != want:
            return False, f"stderr exact: got {err!r}, want {want!r}"
        return True, ""
    rgx = case.get("stderr_regex")
    if rgx is not None:
        if not re.search(rgx.encode(), err, re.S):
            return False, f"stderr regex {rgx!r} did not match {err[:120]!r}"
        return True, ""
    cls = case.get("stderr_class")
    if cls == "empty":
        if err != b"":
            return False, f"stderr expected empty, got {err[:120]!r}"
    elif cls == "nonempty":
        if err == b"":
            return False, "stderr expected nonempty, got empty"
    return True, ""


def _stdout_expected(case: dict) -> bytes | None:
    if case.get("stdout_b64") is not None:
        return base64.b64decode(case["stdout_b64"])
    if case.get("stdout") is not None:
        return case["stdout"].encode()
    return None


def run_one(case: dict, cmd: list[str], stdin_mode: str,
            sanitizer: bool, xfail: bool) -> tuple[str, str]:
    check = case.get("check", "golden")
    res = engine.execute(case, cmd, stdin_mode=stdin_mode, sanitizer=sanitizer)

    if res.signal_name == "SKIP_ROOT":
        return SKIP, "permission fault needs non-root"
    if res.timed_out:
        return TIMEOUT, f"timed out after {case.get('timeout', 10)}s"
    if sanitizer and res.sanitizer:
        return SANITIZER, res.sanitizer
    if res.crashed:
        # An expected signal death (e.g. SIGPIPE on a closed output pipe) is
        # correct Unix behavior, not a defect.
        if res.signal_name in set(case.get("allow_signals", [])):
            return PASS, ""
        return CRASH, f"killed by {res.signal_name}"

    # Unfrozen output-failure cases (check "none") only need a failure that is
    # reported; golden cases with the same faults are judged exactly below.
    if check == "none" and (case.get("faults") or {}).get("stdout") in {"/dev/full", "closed-pipe"}:
        problems = []
        if res.exit_code in {None, 0}:
            problems.append("output failure silently succeeded")
        if not res.stderr:
            problems.append("output failure emitted no diagnostic")
        if problems:
            verdict = XFAIL if xfail else FAIL
            return verdict, "; ".join(problems)
        return PASS, ""

    problems = []
    if case.get("exit_code") is not None and res.exit_code != case["exit_code"]:
        problems.append(f"exit: got {res.exit_code}, want {case['exit_code']}")

    if check == "golden":
        want = _stdout_expected(case)
        if want is not None and res.stdout != want:
            problems.append(f"stdout: got {res.stdout!r}, want {want!r}")
        if case.get("stdout_sha256") is not None:
            got = hashlib.sha256(res.stdout).hexdigest()
            if got != case["stdout_sha256"] or len(res.stdout) != case.get("stdout_size", len(res.stdout)):
                problems.append(f"stdout: {len(res.stdout)} bytes sha256 {got[:16]}..., want "
                                f"{case.get('stdout_size')} bytes sha256 {case['stdout_sha256'][:16]}...")
        if case.get("tree") is not None:
            got_tree = res.tree or {}
            if got_tree != case["tree"]:
                diff = [f"{p}: got {got_tree.get(p, '<absent>')}, want {case['tree'].get(p, '<absent>')}"
                        for p in sorted(set(got_tree) | set(case["tree"]))
                        if got_tree.get(p) != case["tree"].get(p)]
                problems.append("tree: " + "; ".join(diff[:4]))
    elif check == "property:shuffle":
        ok, detail = props.check_shuffle(case, res)
        if not ok:
            problems.append(f"property: {detail}")
    elif check == "none":
        pass

    ok, detail = _stderr_ok(case, res.stderr)
    if not ok:
        problems.append(detail)

    spec = case.get("output_file")
    if spec is not None:
        want = base64.b64decode(spec["contents_b64"])
        got = res.outfiles.get(spec["path"])
        if got != want:
            problems.append(f"outfile {spec['path']}: got {got!r}, want {want!r}")

    if problems:
        verdict = XFAIL if xfail else FAIL
        return verdict, "; ".join(problems)
    return PASS, ""


def modes_for(case: dict, stdin_only: bool = False) -> list[tuple[str, str]]:
    """(stdin_mode, name_suffix) pairs to run, honoring stdin_modes.
    Cases that use file operands / faults / --files0-from typically pin a
    single mode to avoid meaningless duplication."""
    declared = case.get("stdin_modes")
    if (case.get("stdin_source") is not None or case.get("stdin_path") is not None
            or (declared is None and case.get("stdin_b64") is None and case.get("stdin") is None
                and case.get("stdin_gen") is None)):
        # stdin is fixed by the case (or empty): one run, no suffix.
        return [("pipe", "")]
    default = [("file", ""), ("pipe", ".p"), ("redirect", ".r")]
    m = {"file": ("file", ""), "pipe": ("pipe", ".p"),
         "redirect": ("redirect", ".r")}
    modes = default if declared is None else [m[x] for x in declared]
    if stdin_only:
        modes = [mode for mode in modes if mode[0] != "file"]
    return modes


def main():
    # Split the candidate command (after the first "--") off ourselves;
    # argparse REMAINDER mis-handles options that precede positionals.
    argv = sys.argv[1:]
    if "--" not in argv:
        print("error: no candidate command; pass it after --", file=sys.stderr)
        sys.exit(2)
    split = argv.index("--")
    opt_argv, cmd = argv[:split], argv[split + 1:]

    ap = argparse.ArgumentParser()
    ap.add_argument("suites", nargs="+",
                    help="suite files (globs ok; .json or .json.gz)")
    ap.add_argument("--config", default="config.json",
                    help="path to config.json (default: ./config.json)")
    ap.add_argument("--all-flags", action="store_true",
                    help="ignore config's implemented-flags filter; run "
                         "every case (used for the oracle self-check)")
    ap.add_argument("--sanitizer", action="store_true")
    ap.add_argument("--only", help="only cases with this tag")
    ap.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 4))
    ap.add_argument("--json-report")
    ap.add_argument("--quiet", action="store_true",
                    help="only print failures + summary")
    args = ap.parse_args(opt_argv)

    if not cmd:
        print("error: empty candidate command after --", file=sys.stderr)
        sys.exit(2)
    cmd = [os.path.abspath(t) if os.path.exists(t) else t for t in cmd]

    manifest = load_manifest(args.config, args.all_flags)
    # Before any case runs: goldens from another platform describe another host.
    check_platform(manifest)
    xfail = manifest.get("unimplemented_policy") == "xfail"

    files = []
    for pat in args.suites:
        files += sorted(glob.glob(pat)) or [pat]

    cases = []
    for fp in files:
        data = _open_suite(fp)
        entries = data.get("cases", data) if isinstance(data, dict) else data
        for case_ordinal, c in enumerate(entries):
            c["_suite"] = os.path.basename(fp)
            c["_case_ordinal"] = case_ordinal
            cases.append(c)

    jobs = []
    for case in cases:
        sel, reason = case_selected(case, manifest)
        if args.only and args.only not in case.get("tags", []):
            continue
        if not sel:
            # unimplemented -> skip (or xfail if policy says so, but xfail
            # still needs to run; here "skip" policy means don't run)
            if not (xfail and reason.startswith("unimplemented")):
                jobs.append((case, None, None, SKIP, reason))
                continue
        stdin_only = manifest.get("scope", {}).get("stdin_only", False)
        for mode, suffix in modes_for(case, stdin_only=stdin_only):
            jobs.append((case, mode, suffix, None, None))

    results = []

    def work(job):
        case, mode, suffix, forced, reason = job
        name = case["name"] + (suffix or "")
        if forced is not None:
            return (name, case, forced, reason)
        verdict, detail = run_one(case, cmd, mode, args.sanitizer, xfail)
        return (name, case, verdict, detail)

    with ThreadPoolExecutor(max_workers=args.jobs) as ex:
        for r in ex.map(work, jobs):
            results.append(r)

    counts = {}
    per_suite = {}
    failures = []
    for name, case, verdict, detail in results:
        counts[verdict] = counts.get(verdict, 0) + 1
        s = case.get("_suite", "?")
        per_suite.setdefault(s, {}).setdefault(verdict, 0)
        per_suite[s][verdict] += 1
        if verdict in FAILING:
            failures.append((name, case, verdict, detail))
        elif not args.quiet and verdict == PASS:
            pass  # too noisy; summary only

    for name, case, verdict, detail in sorted(
            failures, key=lambda x: -SEVERITY[x[2]]):
        print(f"{verdict:9} {name}  [{case.get('_suite')}]  "
              f"args={case.get('args')}")
        print(f"          {detail}")

    print("\n=== per-suite ===")
    for s in sorted(per_suite):
        line = "  ".join(f"{k}={v}" for k, v in sorted(per_suite[s].items()))
        print(f"  {s:28} {line}")

    total = len(results)
    ok = counts.get(PASS, 0)
    print(f"\n{ok}/{total} pass  |  " + "  ".join(
        f"{k}={counts[k]}" for k in sorted(counts) if k != PASS))

    if args.json_report:
        with open(args.json_report, "w") as f:
            case_results = sorted(
                ({"case_id": case_result_id(case, name),
                  "verdict": verdict}
                 for name, case, verdict, _ in results),
                key=lambda item: item["case_id"],
            )
            json.dump({"schema_version": 2,
                       "counts": counts, "per_suite": per_suite,
                       "failures": [(n, v, d) for n, _, v, d in failures],
                       "results": case_results},
                      f, indent=1)

    bad = sum(counts.get(k, 0) for k in FAILING)
    print("ALL GOOD" if bad == 0 else f"{bad} PROBLEM(S)")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
