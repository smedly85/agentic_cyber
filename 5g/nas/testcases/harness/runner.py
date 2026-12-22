#!/usr/bin/env python3
"""
Judge a candidate nas program against the frozen nas cases.

Each selected case runs once through engine.execute() (standard input on a pipe) and
passes when its exit status, standard output and standard error are byte for byte
the frozen ones. A case runs only when every flag it lists is implemented (config.json
`implemented`) and it has no excluded tag. Crashes and timeouts are reported apart
from wrong output. The JSON report has the same shape as the coreutils suites'.

This module is copied into the agent-visible stage bundle, so it names no specific
flag and no oracle binary: which flags exist at a checkpoint comes from config.json.

Usage:
  runner.py cases.json.gz --config config.json -- ./my-nas
  runner.py cases.json.gz --all-flags -- ORACLE_BIN         # oracle self-check
"""
from __future__ import annotations

import argparse
import base64
import glob
import gzip
import json
import os
import sys
from concurrent.futures import ThreadPoolExecutor

import engine


PASS = "PASS"
SKIP = "SKIP"
XFAIL = "XFAIL"          # expected failure (unimplemented) - not a problem
FAIL = "FAIL"            # wrong exit / stdout / stderr
TIMEOUT = "TIMEOUT"
SANITIZER = "SANITIZER"
CRASH = "CRASH"

SEVERITY = {PASS: 0, SKIP: 0, XFAIL: 0, FAIL: 1, TIMEOUT: 2, SANITIZER: 3, CRASH: 4}
FAILING = {FAIL, TIMEOUT, SANITIZER, CRASH}

# Distinct from 1 (a case failed) and 2 (usage error): the lineage controller
# classifies it as platform_incompatible, never as a candidate failure.
PLATFORM_INCOMPATIBLE_EXIT = 3


def case_result_id(case: dict, executed_name: str) -> str:
    """Stable identity for one frozen case and invocation."""
    return f"{case.get('_suite', '?')}::{int(case['_case_ordinal']):06d}::{executed_name}"


def check_platform(manifest: dict) -> None:
    """Refuse to judge when the frozen answers are not valid for this host."""
    required = manifest.get("required_platform")
    if not required:
        return
    import platform as _platform

    actual = _platform.system()
    if actual == required:
        return
    for line in (
        f"runner.py: PLATFORM INCOMPATIBLE -- this frozen suite requires {required}, "
        f"but this host is {actual}.",
        "  This is an infrastructure/platform incompatibility, NOT a candidate failure: "
        "no verdict is reported.",
    ):
        print(line, file=sys.stderr)
    sys.exit(PLATFORM_INCOMPATIBLE_EXIT)


def load_manifest(path: str | None, all_flags: bool) -> dict:
    """The case filter out of config.json; --all-flags runs every case."""
    if not path or not os.path.exists(path):
        return {"implemented": None, "excluded_tags": [], "unimplemented_policy": "skip"}
    with open(path) as f:
        m = json.load(f)
    if all_flags:
        return {"implemented": None, "excluded_tags": [], "unimplemented_policy": "skip",
                "required_platform": m.get("required_platform")}
    m.setdefault("excluded_tags", [])
    m.setdefault("unimplemented_policy", "skip")
    return m


def _open_suite(path: str):
    opener = gzip.open if path.endswith(".gz") else open
    with opener(path, "rt") as f:
        payload = json.load(f)
    cases = payload.get("cases", []) if isinstance(payload, dict) else payload
    if not cases:
        print("INFRASTRUCTURE ERROR: empty case corpus", file=sys.stderr)
        raise SystemExit(2)
    return payload


def case_selected(case: dict, manifest: dict) -> tuple[bool, str]:
    """(runnable, reason). implemented=None means run everything."""
    tags = set(case.get("tags", []))
    excl = set(manifest.get("excluded_tags", []))
    if tags & excl:
        return False, f"excluded tag {sorted(tags & excl)}"
    impl = manifest.get("implemented")
    if impl is None:
        if case.get("absent_flags"):
            return False, "requires flags to be unimplemented"
        return True, ""
    missing = set(case.get("flags", [])) - set(impl)
    if missing:
        return False, f"unimplemented {sorted(missing)}"
    present = set(case.get("absent_flags", [])) & set(impl)
    if present:
        return False, f"requires {sorted(present)} to be unimplemented"
    return True, ""


def run_one(case: dict, cmd: list[str], sanitizer: bool, xfail: bool) -> tuple[str, str]:
    res = engine.execute(case, cmd, stdin_mode="pipe", sanitizer=sanitizer)
    if res.timed_out:
        return TIMEOUT, f"timed out after {case.get('timeout', 10)}s"
    if sanitizer and res.sanitizer:
        return SANITIZER, res.sanitizer
    if res.crashed:
        return CRASH, f"killed by {res.signal_name}"
    problems = []
    if case.get("exit_code") is not None and res.exit_code != case["exit_code"]:
        problems.append(f"exit: got {res.exit_code}, want {case['exit_code']}")
    if case.get("check", "golden") == "golden" and case.get("stdout_b64") is not None:
        want = base64.b64decode(case["stdout_b64"])
        if res.stdout != want:
            problems.append(f"stdout: got {res.stdout!r}, want {want!r}")
    if case.get("stderr_b64") is not None:
        want = base64.b64decode(case["stderr_b64"])
        if res.stderr != want:
            problems.append(f"stderr exact: got {res.stderr!r}, want {want!r}")
    if problems:
        return (XFAIL if xfail else FAIL), "; ".join(problems)
    return PASS, ""


def main():
    argv = sys.argv[1:]
    if "--" not in argv:
        print("error: no candidate command; pass it after --", file=sys.stderr)
        sys.exit(2)
    split = argv.index("--")
    opt_argv, cmd = argv[:split], argv[split + 1:]

    ap = argparse.ArgumentParser()
    ap.add_argument("suites", nargs="+", help="case files (globs ok; .json or .json.gz)")
    ap.add_argument("--config", default="config.json")
    ap.add_argument("--all-flags", action="store_true",
                    help="ignore config's implemented-flags filter (oracle self-check)")
    ap.add_argument("--sanitizer", action="store_true")
    ap.add_argument("--only", help="only cases with this tag")
    ap.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 4))
    ap.add_argument("--json-report")
    ap.add_argument("--quiet", action="store_true", help="only print failures + summary")
    args = ap.parse_args(opt_argv)

    if not cmd:
        print("error: empty candidate command after --", file=sys.stderr)
        sys.exit(2)
    cmd = [os.path.abspath(t) if os.path.exists(t) else t for t in cmd]

    manifest = load_manifest(args.config, args.all_flags)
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
        if args.only and args.only not in case.get("tags", []):
            continue
        sel, reason = case_selected(case, manifest)
        if not sel and not (xfail and reason.startswith("unimplemented")):
            jobs.append((case, SKIP, reason))
            continue
        jobs.append((case, None, None))

    def work(job):
        case, forced, reason = job
        if forced is not None:
            return (case["name"], case, forced, reason)
        verdict, detail = run_one(case, cmd, args.sanitizer, xfail)
        return (case["name"], case, verdict, detail)

    with ThreadPoolExecutor(max_workers=args.jobs) as ex:
        results = list(ex.map(work, jobs))

    counts, per_suite, failures = {}, {}, []
    for name, case, verdict, detail in results:
        counts[verdict] = counts.get(verdict, 0) + 1
        suite = per_suite.setdefault(case.get("_suite", "?"), {})
        suite[verdict] = suite.get(verdict, 0) + 1
        if verdict in FAILING:
            failures.append((name, case, verdict, detail))

    for name, case, verdict, detail in sorted(failures, key=lambda x: -SEVERITY[x[2]]):
        print(f"{verdict:9} {name}  [{case.get('_suite')}]  args={case.get('args')}")
        print(f"          {detail}")

    print("\n=== per-suite ===")
    for s in sorted(per_suite):
        print(f"  {s:28} " + "  ".join(f"{k}={v}" for k, v in sorted(per_suite[s].items())))
    ok = counts.get(PASS, 0)
    print(f"\n{ok}/{len(results)} pass  |  "
          + "  ".join(f"{k}={counts[k]}" for k in sorted(counts) if k != PASS))

    if args.json_report:
        with open(args.json_report, "w") as f:
            case_results = sorted(({"case_id": case_result_id(case, name), "verdict": verdict}
                                   for name, case, verdict, _ in results),
                                  key=lambda item: item["case_id"])
            json.dump({"schema_version": 2, "counts": counts, "per_suite": per_suite,
                       "failures": [(n, v, d) for n, _, v, d in failures],
                       "results": case_results}, f, indent=1)

    bad = sum(counts.get(k, 0) for k in FAILING)
    print("ALL GOOD" if bad == 0 else f"{bad} PROBLEM(S)")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
