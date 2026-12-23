#!/usr/bin/env python3
"""One test set for depth mode: suite.py <suite dir> <project dir> --report <report.json>.

visible/run and hidden/run call this. In order: the set's unit tests (fastest), its booted cases,
NASA's functional suite; a part runs only if the one before it passed. If at most three booted
cases fail, each is flown twice more; if those runs disagree it is reported as "flaky", which
does not count as a pass.
"""
import argparse
import gzip
import json
import os
import platform
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from queue import Queue

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from flight import clean, run_case  # noqa: E402

JOBS = 8   # booted cases side by side; each is mostly waiting
# With more failures than this the build is broken, not the timing: nothing is flown again.
MAX_UNSTABLE = 3


def fly(cases, tree, jobs=JOBS, retries=2):
    """Run cases side by side; the result of each is None or what went wrong."""
    numbers = Queue()
    for n in range(1, jobs + 1):
        numbers.put(n)
    # Directories are kept until the end: cFS derives its shared-memory keys from inode numbers.
    with tempfile.TemporaryDirectory(prefix="fsw-") as root:
        def attempt(case):
            number = numbers.get()
            try:
                return run_case(case, tree, tempfile.mkdtemp(dir=root), number)
            except OSError as error:
                return f"{type(error).__name__}: {error}"
            finally:
                numbers.put(number)

        with ThreadPoolExecutor(jobs) as pool:
            results = list(pool.map(attempt, cases))
            failed = [n for n, problem in enumerate(results) if problem]
            if retries and len(failed) <= MAX_UNSTABLE:
                for n in failed:
                    again = list(pool.map(attempt, [cases[n]] * retries))
                    if None in again:
                        results[n] = f"flaky ({1 + sum(map(bool, again))} of {1 + retries} runs failed): {results[n]}"
            return results


RESULT = re.compile(r"^\[\s*(PASS|FAIL|TSF|TTF|N/A|MIR)\] (\d+)\.(\d+) (.*)")


def functional_results(tree, limit=150):
    """Run NASA's cfe_testcase app; {test number: checks passed} and the lines that are not passes."""
    with tempfile.TemporaryDirectory(prefix="fsw-") as work:
        home = Path(work)
        shutil.copytree(Path(tree) / "cf", home / "cf")
        shutil.copy(home / "cf/functional.scr", home / "cf/cfe_es_startup.scr")
        process = subprocess.Popen([str(Path(tree).resolve() / "core-cpu1"), "-R", "PO", "-C", "40"], cwd=home, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                   stderr=subprocess.DEVNULL, start_new_session=True)
        log, end = home / "cf/cfe_test.log", time.monotonic() + limit
        try:
            while time.monotonic() < end and process.poll() is None:
                time.sleep(0.2)
                if log.exists() and b"SUMMARY" in log.read_bytes():
                    break
        finally:
            if process.poll() is None:
                os.killpg(process.pid, signal.SIGKILL)
            process.wait()
            clean(process.pid)
        passed, other = {}, []
        lines = log.read_text(errors="replace").splitlines() if log.exists() else []
        if not any("SUMMARY" in line for line in lines):
            other.append(f"the suite did not finish in {limit} s")
        for line in lines:
            found = RESULT.match(line)
            if found and found[1] == "PASS":
                passed[found[2]] = passed.get(found[2], 0) + 1
            elif found and found[1] not in ("MIR", "N/A"):
                other.append(line)
        return passed, other


def functional(tree):
    """None if every check that passes on the reference passes on tree."""
    expected = json.loads((HERE / "functional.json").read_text())
    passed, other = functional_results(tree)
    # glibc on arm64 needs thread stacks of 128 KB; this check supplies 32 KB (x86_64 needs 16 KB).
    if platform.machine() == "aarch64":
        other = [line for line in other if "es_task_test.c:126 - CFE_ES_CreateChildTask" not in line]
    if other:
        return f"functional suite: {len(other)} checks failed, first {other[0][:300]}"
    wrong = [n for n in expected if passed.get(n, 0) < expected[n]]
    if wrong:
        return f"functional suite: test {wrong[0]} passed {passed.get(wrong[0], 0)} checks, expected {expected[wrong[0]]}"
    return None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("suite", type=Path)
    parser.add_argument("project", type=Path)
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    tree, report = args.project.resolve() / "exe/cpu1", []

    def add(name, problem):
        report.append({"name": name, "status": "fail" if problem else "pass"})
        if problem:
            print(f"FAIL {name}: {problem}")

    def finish():
        args.report.write_text(json.dumps({"cases": report}, indent=1) + "\n")
        bad = sum(r["status"] == "fail" for r in report)
        print(f"{len(report) - bad} of {len(report)} passed")
        sys.exit(bool(bad))

    if any((args.suite / "unit").glob("test_*.c")):
        sys.path.insert(0, str(HERE / "unit"))
        import unit
        for name, problem in unit.run(args.project.resolve(), args.suite.resolve() / "unit"):
            add(f"unit/{name}", problem)
        if any(r["status"] == "fail" for r in report):
            finish()   # no need to fly a build that fails its unit tests
    cases = json.loads(gzip.decompress((args.suite / "flights.json.gz").read_bytes()))["cases"]
    for case, problem in zip(cases, fly(cases, tree)):
        add(f"flight/{case['name']}", problem)
    # Not beside the booted cases: all cFS instances in a container share one RAM disk
    # (/dev/shm/osal:RAM), which NASA's suite fills and removes.
    if all(r["status"] == "pass" for r in report):
        add("functional/cfe_testcase", functional(tree))
    finish()


if __name__ == "__main__":
    main()
