#!/usr/bin/env python3
"""Per-function line coverage of mkdir's sources, merged over every unit-test binary.

    python3 coverage.py <build-dir> <project>

Each test binary compiles one translation unit into itself and links the rest, so
the same function can be measured by several binaries; a line counts as covered if
any binary executed it. Functions are reported per source file: src/*.c and the
src/*.h helpers they inline, plus the vendored gnulib modules in lib/ and the lib/
headers whose inline functions mkdir uses (savewd.h, smack.h, selinux/selinux.h).
"""
import glob
import os
import re
import shutil
import subprocess
import sys
from collections import defaultdict

LLVM_COV = shutil.which("llvm-cov") or "/usr/lib/llvm-21/bin/llvm-cov"
# Vendored gnulib sources and the lib/ headers with inline functions mkdir uses.
LIB_FILES = ["mkdir-p.c", "mkancesdirs.c", "savewd.c", "dirchownmod.c", "modechange.c",
             "savewd.h", "smack.h", os.path.join("selinux", "selinux.h")]
FUNC = re.compile(r"^function (\S+) called (\d+)")
LINE = re.compile(r"^\s*([^:]+):\s*(\d+):(.*)$")


def main(build, project):
    root = os.path.realpath(project)
    keep = {os.path.join(root, "lib", f) for f in LIB_FILES}
    # Sources are compiled with absolute paths, so llvm-cov can run in a private dir.
    work = os.path.join(build, "gcov")
    os.makedirs(work, exist_ok=True)
    executed = defaultdict(bool)
    funcs = {}  # (file, name) -> {"lines": set, "called": int}
    for gcda in sorted(glob.glob(os.path.join(build, "**", "*.gcda"), recursive=True)):
        subprocess.run([LLVM_COV, "gcov", "-p", "-b", "-o", os.path.dirname(gcda), gcda],
                       cwd=work, capture_output=True, text=True)
        collect(work, root, keep, executed, funcs)
    report(executed, funcs)


def collect(work, root, keep, executed, funcs):
    for path in glob.glob(os.path.join(work, "*.gcov")):
        lines = open(path, errors="replace").read().splitlines()
        os.remove(path)
        source = next((l.split("Source:", 1)[1] for l in lines[:5] if "Source:" in l), "")
        real = os.path.realpath(source if os.path.isabs(source) else os.path.join(work, source))
        if not (real.startswith(os.path.join(root, "src") + os.sep) or real in keep):
            continue
        name = os.path.relpath(real, root)
        current = None
        for line in lines:
            m = FUNC.match(line)
            if m:
                current = (name, m.group(1))
                entry = funcs.setdefault(current, {"lines": set(), "called": 0})
                entry["called"] += int(m.group(2))
                continue
            m = LINE.match(line)
            if not m or m.group(1).strip() == "-":
                continue
            count, lineno = m.group(1).strip(), int(m.group(2))
            if lineno == 0:
                continue
            hit = not count.startswith(("#", "="))
            executed[(name, lineno)] |= hit
            if current:
                funcs[current]["lines"].add(lineno)


def report(executed, funcs):
    rows = []
    for (name, fn), entry in sorted(funcs.items()):
        total = len(entry["lines"])
        hit = sum(executed[(name, l)] for l in entry["lines"])
        rows.append((name, fn, entry["called"], hit, total))
    width = max((len(f"{n}::{f}") for n, f, *_ in rows), default=10)
    print(f"{'function':<{width}}  calls  lines covered")
    for name, fn, called, hit, total in rows:
        pct = 100.0 * hit / total if total else 0.0
        print(f"{name + '::' + fn:<{width}}  {called:>5}  {hit:>4}/{total:<4} {pct:5.1f}%")
    tested = sum(1 for r in rows if r[3] > 0)
    print(f"\n{tested}/{len(rows)} functions executed by the unit tests")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
