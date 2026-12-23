#!/usr/bin/env python3
"""Freeze and judge the booted-cFS cases. Runs inside a cFS image; needs only Python and a build.

    flightkit.py freeze --set S [--tree DIR]                print the frozen set as JSON
    flightkit.py judge [--tree DIR] [--set S] [--case GLOB] [--repeat N] [--jobs N]
    flightkit.py functional [--tree DIR] [--freeze]         NASA's functional suite

--tree is the built exe/cpu1 (default: the reference in the oracle image).
"""
import argparse
import collections
import fnmatch
import gzip
import json
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from queue import Queue

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "harness")]
import flights  # noqa: E402
import suite  # noqa: E402
from flight import run_case  # noqa: E402

SETS = ("visible", "hidden")


def frozen(name):
    return json.loads(gzip.decompress((HERE.parent / name / "flights.json.gz").read_bytes()))["cases"]


def freeze(args):
    todo = [(args.set, case) for case in flights.build(args.set == "hidden") if fnmatch.fnmatch(case["name"], args.case)]
    numbers = Queue()
    for n in range(1, args.jobs + 1):
        numbers.put(n)

    def one(item):
        number = numbers.get()
        try:
            with tempfile.TemporaryDirectory(prefix="fsw-") as work:
                return run_case(item[1], args.tree, work, number, freeze=True)
        finally:
            numbers.put(number)
    with ThreadPoolExecutor(args.jobs) as pool:
        problems = [f"{name}/{case['name']}: {p}" for (name, case), p in zip(todo, pool.map(one, todo)) if p]
    if problems:
        sys.exit("\n".join(problems))
    print(json.dumps([case for _, case in todo]))


def judge(args):
    todo = [(s, case) for s in (SETS if args.set == "all" else [args.set]) for case in frozen(s) if fnmatch.fnmatch(case["name"], args.case)]
    results = suite.fly([case for _, case in todo] * args.repeat, args.tree, args.jobs, retries=0)
    failed, first = collections.Counter(), {}
    for (name, case), problem in zip(todo * args.repeat, results):
        if problem:
            failed[f"{name}/{case['name']}"] += 1
            first.setdefault(f"{name}/{case['name']}", problem)
    for key, count in failed.items():
        print(f"FAIL {key} ({count} of {args.repeat}): {first[key]}")
    print(f"{len(results) - sum(failed.values())} of {len(results)} runs passed ({len(todo)} cases x {args.repeat})")
    sys.exit(bool(failed))


def functional(args):
    if args.freeze:
        print(json.dumps(suite.functional_results(args.tree)[0], indent=0))
        return
    problem = suite.functional(args.tree)
    print(problem or "functional suite: as the reference")
    sys.exit(bool(problem))


parser = argparse.ArgumentParser()
parser.add_argument("command", choices=("freeze", "judge", "functional"))
parser.add_argument("--tree", default="/opt/ref/cfs/exe/cpu1")
parser.add_argument("--set", choices=(*SETS, "all"), default="all")
parser.add_argument("--case", default="*")
parser.add_argument("--repeat", type=int, default=1)
parser.add_argument("--jobs", type=int, default=8)
parser.add_argument("--freeze", action="store_true")
args = parser.parse_args()
globals()[args.command](args)
