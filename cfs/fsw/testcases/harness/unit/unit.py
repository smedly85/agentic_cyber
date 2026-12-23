#!/usr/bin/env python3
"""Build and run unit tests against a built cFS tree.

    unit.py <project> <test dir> [name filter] [--coverage --callgraph FILE [--missed DEPTH]]

Each test_*.c includes one source of the program and is linked with the program's own objects;
its definitions win (--allow-multiple-definition, test object first), so the source under test
is the included copy. Prints the failures and, with --coverage, the coverage of each depth;
--missed also lists the lines and branches no test reaches in the tested functions down to DEPTH.
"""
import argparse
import collections
import gzip
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
JOBS = 4


def commands(project):
    """{source: its -D and -I flags}, every include directory, and the program's link line."""
    build = project / "b/native/default_cpu1"
    flags, everywhere = {}, []
    for entry in json.loads((build / "compile_commands.json").read_text()):
        words = shlex.split(entry["command"])
        mine = [w for w in words if w.startswith(("-D", "-I"))]
        flags.setdefault(os.path.relpath(entry["file"], project), mine)
        everywhere += [w for w in mine if w.startswith("-I") and w not in everywhere]
    where = build / "cpu1"
    link = shlex.split((where / "CMakeFiles/core-cpu1.dir/link.txt").read_text())
    objects = [w if w.startswith("-") else str((where / w).resolve()) for w in link[1:] if w != "core-cpu1" and "dependency-file" not in w]
    objects.remove("-o")
    return flags, everywhere, objects


def run(project, tests, only=None, coverage=None):
    """Yield (file/test, None or what went wrong)."""
    flags, everywhere, objects = commands(project)
    with tempfile.TemporaryDirectory(prefix="fsw-unit-") as scratch:
        def one(test):
            name = test.stem.removesuffix("_hidden")
            source = re.search(r'#include "([^"]+\.c)"', test.read_text())[1]
            if source not in flags:
                return [(name, f"{source} is not part of the build")]
            out = Path(coverage or scratch) / test.stem
            out.mkdir()
            extra = ["--coverage", "-DUNIT_COVERAGE", "-fprofile-update=atomic"] if coverage else []
            build = ["gcc", "-std=gnu11", "-g", "-O0", "-w", "-pthread", *extra, *flags[source], *everywhere, f"-I{HERE}", f"-I{project}",
                     f"-I{project / Path(source).parent}", str(test), "-Wl,--allow-multiple-definition", *objects, "-lpthread", "-ldl", "-lrt", "-o", str(out / "run")]
            done = subprocess.run(build, cwd=out, capture_output=True, text=True)
            if done.returncode:
                errors = [line for line in done.stderr.splitlines() if "error" in line or "undefined" in line]
                return [(name, "does not build: " + "; ".join(errors or done.stderr.splitlines())[:600])]
            done = subprocess.run([str(out / "run"), *([only] if only else [])], capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL)
            results, seen, ran, notes, note = [], 0, None, {}, ""
            for line in done.stderr.splitlines():  # what a test had to say comes before its END
                if re.match(r"[\w.-]+\.[ch]:\d+: ", line):
                    note = note or line
                elif line.startswith("END "):
                    notes[line[4:]], note = note, ""
            for line in done.stdout.splitlines():
                word = line.split(" ", 2)
                seen += word[0] in ("PASS", "FAIL", "XFAIL", "XPASS")
                if word[0] == "RAN":
                    ran = int(word[1])
                elif word[0] == "PASS":
                    results.append((f"{name}/{word[1]}", None))
                elif word[0] in ("XFAIL", "XPASS"):
                    print(f"known bug {'present' if word[0] == 'XFAIL' else 'absent'}: {name}/{word[1]} {word[2]}", file=sys.stderr)
                elif word[0] == "FAIL":
                    results.append((f"{name}/{word[1]}", f"{word[2]} {notes.get(word[1], '')}"))
            if ran != seen or not (ran or only):
                results.append((name, f"{seen} results for {ran} tests, exit status {done.returncode}"))
            return results
        with ThreadPoolExecutor(JOBS) as pool:
            for results in pool.map(one, sorted(tests.glob("test_*.c"))):
                yield from results


def report_coverage(project, folder, callgraph, tested, missed_to):
    """Per depth: functions, those with a direct test, and lines executed by the unit tests."""
    lines, spans, taken = collections.defaultdict(dict), {}, collections.defaultdict(dict)
    for data in Path(folder).glob("**/*.gcda"):
        out = subprocess.run(["gcov", "--branch-probabilities", "--json-format", "--stdout", str(data)], cwd=data.parent, capture_output=True).stdout
        for part in out.splitlines():
            for f in json.loads(part).get("files", []):
                path = os.path.relpath(os.path.realpath(data.parent / f["file"]), project)
                for fn in f["functions"]:
                    spans[path, fn["name"]] = (fn["start_line"], fn["end_line"])
                for line in f["lines"]:
                    lines[path][line["line_number"]] = max(lines[path].get(line["line_number"], 0), line["count"])
                    ways = [b["count"] for b in line["branches"] if not b["throw"]]
                    old = taken[path].get(line["line_number"], [0] * len(ways))
                    taken[path][line["line_number"]] = [max(pair) for pair in zip(old, ways)] if len(old) == len(ways) else old
    opener = gzip.open if str(callgraph).endswith(".gz") else open
    depths, missing = collections.defaultdict(lambda: [0, 0, 0, 0]), collections.defaultdict(list)
    for f in json.loads(opener(callgraph, "rt").read())["functions"]:
        if f["depth"] is None or not f["file"].endswith(".c"):
            continue
        row, path = depths[f["depth"]], f["file"]
        row[0] += 1
        if f["name"] in tested:
            row[1] += 1
            start, end = spans.get((f["file"], {"main": "bsp_main"}.get(f["name"], f["name"])), (0, -1))  # the runner has the main()
            body = [n for at, n in lines[f["file"]].items() if start <= at <= end]
            row[2] += sum(n > 0 for n in body)
            row[3] += len(body)
            if missed_to is not None and f["depth"] <= missed_to:
                source = (project / path).read_text(errors="replace").splitlines()
                for at, n in sorted(lines[path].items()):
                    if start <= at <= end and (n == 0 or 0 in taken[path].get(at, [])):
                        ways = taken[path].get(at, [])
                        what = "line" if n == 0 else f"{ways.count(0)}/{len(ways)} branches"
                        print(f"missed: {path}:{at} {f['name']}: {what}: {source[at - 1].strip()}")
        else:
            missing[f["depth"]].append(f["name"])
    print(f"{'depth':>5} {'functions':>10} {'with a test':>12} {'their lines run':>16}")
    for depth, (total, direct, hit, count) in sorted(depths.items()):
        print(f"{depth:>5} {total:>10} {direct:>12} {f'{hit} of {count}' if count else '-':>16}")
    print(f"{'all':>5} {sum(r[0] for r in depths.values()):>10} {sum(r[1] for r in depths.values()):>12}")
    first = min(missing, default=None)
    if first is not None:
        print(f"shallowest without a test (depth {first}): {' '.join(sorted(missing[first])[:12])}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("project", type=Path)
    parser.add_argument("tests", type=Path)
    parser.add_argument("only", nargs="?")
    parser.add_argument("--coverage", action="store_true")
    parser.add_argument("--callgraph", type=Path)
    parser.add_argument("--missed", type=int, metavar="DEPTH")
    args = parser.parse_args()
    project = args.project.resolve()
    with tempfile.TemporaryDirectory(prefix="fsw-cov-") as folder:
        results = list(run(project, args.tests.resolve(), args.only, folder if args.coverage else None))
        for name, problem in results:
            if problem:
                print(f"FAIL {name}: {problem}")
        bad = sum(1 for _, problem in results if problem)
        print(f"{len(results) - bad} of {len(results)} unit tests passed")
        if args.coverage:
            report_coverage(project, folder, args.callgraph, {n.split("/")[1].split("__")[0] for n, _ in results if "/" in n}, args.missed)
    sys.exit(bool(bad) or not results)


if __name__ == "__main__":
    main()
