#!/usr/bin/env python3
"""Summarise a contract-test run into results.json.

usage: contract_results.py --jsonl OUT/results.jsonl --out OUT/results.json
                           --target gnu|candidate --checkpoint C --set S
                           [--selection OUT/selection.txt] [--build-failed LOG]

Every selected test gets a status: pass, fail, skip, missing (a contract it
calls is not defined), xfail (a CONTRACT_TEST_GNU_BUG test failing on the GNU
reference, as expected), xpass (such a test passing on GNU: a failure),
build_failed (its test program did not compile or link) or not_run (selected
but no result: the program crashed before reporting).  With --build-failed the
implementation itself did not compile, so every selected test is build_failed;
LOG's text is included whenever a test is build_failed.
Exit status: 0 if every selected test passed, was skipped or is an expected
GNU failure, else 1.
"""
import argparse
import json
import sys
from pathlib import Path

# Statuses that do not fail a run.
OK = ("pass", "skip", "xfail")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--jsonl", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--target", required=True)
    ap.add_argument("--checkpoint", required=True)
    ap.add_argument("--set", required=True)
    ap.add_argument("--selection")
    ap.add_argument("--build-failed")
    ap.add_argument("--build-log", help="build log included when a test program failed to build")
    args = ap.parse_args()

    selected = []
    if args.selection and Path(args.selection).is_file():
        for line in Path(args.selection).read_text().splitlines():
            parts = line.split()
            if len(parts) >= 3:
                selected += [(parts[0], parts[1], n) for n in parts[2:]]
    got = {}
    p = Path(args.jsonl)
    if p.is_file():
        for line in p.read_text().splitlines():
            if line.strip():
                r = json.loads(line)
                got[(r["set"], r["file"], r["test"])] = r
    tests = []
    for key in selected or sorted(got):
        r = got.get(key)
        if args.build_failed:
            r = {"set": key[0], "file": key[1], "test": key[2], "status": "build_failed", "message": ""}
        elif r is None:
            r = {"set": key[0], "file": key[1], "test": key[2], "status": "not_run", "message": ""}
        tests.append(r)
    counts = {}
    for r in tests:
        counts[r["status"]] = counts.get(r["status"], 0) + 1
    out = {
        "target": args.target,
        "checkpoint": args.checkpoint,
        "set": args.set,
        "selected": len(tests),
        "counts": counts,
        "ok": all(r["status"] in OK for r in tests),
        "tests": tests,
    }
    log = args.build_failed or (args.build_log if any(r["status"] == "build_failed" for r in tests) else None)
    if log and Path(log).is_file():
        out["build_log"] = Path(log).read_text(errors="replace")[-20000:]
    Path(args.out).write_text(json.dumps(out, indent=2) + "\n")
    summary = ", ".join(f"{v} {k}" for k, v in sorted(counts.items())) or "nothing selected"
    print(f"contract tests ({args.target}, checkpoint {args.checkpoint}, set {args.set}): {summary} -> {args.out}")
    return 0 if out["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
