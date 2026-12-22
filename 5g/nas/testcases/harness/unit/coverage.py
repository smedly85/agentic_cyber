#!/usr/bin/env python3
"""Per-function line coverage of lib/nas, merged over every unit-test binary.

    python3 coverage.py <build-dir> <project> [--functions]

Each test binary compiles one translation unit (with --coverage) into itself and links the
rest uninstrumented, so a source is measured by the binaries that include it; a line counts
as covered if any of them executed it. Uses GCC's `gcov --json-format --stdout` (coreutils'
coverage.py uses llvm-cov; the nas-oracle image has GCC). Prints, per lib/nas source, the
functions reached and the lines covered; --functions also lists every function and its
lines covered.
"""
import glob
import gzip
import json
import os
import subprocess
import sys
from collections import defaultdict


def main(build, project, list_functions):
    root = os.path.realpath(os.path.join(project, "lib", "nas"))
    lines = defaultdict(dict)        # file -> line -> executed
    functions = defaultdict(dict)    # file -> name -> (start, end)
    for gcda in sorted(glob.glob(os.path.join(build, "**", "*.gcda"), recursive=True)):
        out = subprocess.run(["gcov", "--json-format", "--stdout", "-o", os.path.dirname(gcda), gcda],
                             capture_output=True, cwd=build)
        for chunk in out.stdout.splitlines():
            try:
                report = json.loads(chunk)
            except ValueError:
                continue
            for f in report.get("files", []):
                path = os.path.realpath(f["file"] if os.path.isabs(f["file"])
                                        else os.path.join(report.get("current_working_directory", build), f["file"]))
                if not path.startswith(root + os.sep):
                    continue
                name = os.path.relpath(path, root)
                for fn in f.get("functions", []):
                    functions[name][fn["name"]] = (fn["start_line"], fn["end_line"])
                for ln in f.get("lines", []):
                    lines[name][ln["line_number"]] = lines[name].get(ln["line_number"], False) or ln["count"] > 0
    if not lines:
        sys.exit("coverage.py: no lib/nas coverage data found (run `make coverage`)")
    print(f"{'source':<20} {'functions reached':>18} {'lines covered':>16}")
    for name in sorted(lines):
        per_fn = {}
        for fn, (start, end) in functions[name].items():
            body = [ok for ln, ok in lines[name].items() if start <= ln <= end]
            per_fn[fn] = (sum(body), len(body))
        reached = sum(1 for hit, total in per_fn.values() if hit)
        covered = sum(lines[name].values())
        print(f"{'lib/nas/' + name:<20} {reached:>8} / {len(per_fn):<7} {covered:>7} / {len(lines[name]):<6}"
              f" ({100.0 * covered / len(lines[name]):.1f}%)")
        if list_functions:
            for fn, (hit, total) in sorted(per_fn.items(), key=lambda kv: functions[name][kv[0]][0]):
                print(f"    {hit:>4} / {total:<4} {fn}")


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if a != "--functions"]
    if len(args) != 2:
        sys.exit(__doc__)
    main(args[0], args[1], "--functions" in sys.argv)
