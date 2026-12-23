#!/usr/bin/env python3
"""Write sources.json and gen/ for the depth pipeline (build.sources).

    sh build.sh && python3 sources.py [OUT]     (in a Linux copy of this directory; OUT: default .)

sources.json lists the .c files core-cpu1 is linked from, taken from its debug information, with
each file's -D and -I flags. gen/ holds the files CMake generates that those sources need, with
the build directory's paths made relative, so the call graph and the compiler checks work on the
source tree alone. The program itself is always built by build.sh.
"""
import glob
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

ROOT = os.path.realpath(".")
BUILD = os.path.join(ROOT, "b")
OUT = os.path.realpath(sys.argv[1] if len(sys.argv) > 1 else ".")


def rel(path):
    path = os.path.realpath(path)
    return "gen/" + os.path.relpath(path, BUILD) if path.startswith(BUILD + "/") else os.path.relpath(path, ROOT)


dwarf = subprocess.run(["readelf", "--debug-dump=info", "--dwarf-depth=1", "exe/cpu1/core-cpu1"], capture_output=True, text=True, check=True).stdout
linked = {os.path.realpath(p) for p in re.findall(r"DW_AT_name\s*:.*?(/\S+\.c)\s*$", dwarf, re.M)}
entries = {}
for db in glob.glob("b/**/compile_commands.json", recursive=True):
    for e in json.load(open(db)):
        if os.path.realpath(e["file"]) in linked:
            entries.setdefault(os.path.realpath(e["file"]), e)
if linked != set(entries):
    sys.exit(f"no compile command for {sorted(linked - set(entries))}")

rows, needed = [], set()
for source, e in sorted(entries.items()):
    args, flags = shlex.split(e["command"])[1:], []
    for i, a in enumerate(args):
        if a in ("-I", "-isystem"):
            flags.append(("-I", os.path.join(e["directory"], args[i + 1])))
        elif a.startswith("-I"):
            flags.append(("-I", os.path.join(e["directory"], a[2:])))
        elif a.startswith(("-D", "-U")):
            flags.append((a, None))
    deps = subprocess.run(["gcc", "-M", *(k + (v or "") for k, v in flags), source], capture_output=True, text=True, check=True).stdout
    needed |= {os.path.realpath(p) for p in deps.replace("\\\n", " ").split()[1:]} | {source}
    rows.append({"file": rel(source), "flags": [k + rel(v) if v else k for k, v in flags]})
rows.sort(key=lambda r: r["file"])

if os.path.isdir(os.path.join(OUT, "gen")):
    sys.exit(f"{OUT}/gen exists; remove it first")
for path in sorted(p for p in needed if p.startswith(BUILD + "/")):
    target = os.path.join(OUT, rel(path))
    os.makedirs(os.path.dirname(target), exist_ok=True)
    text = open(path).read().replace(BUILD + "/", "gen/").replace(ROOT + "/", "")
    open(target, "w").write(text)
with open(os.path.join(OUT, "sources.json"), "w") as out:
    out.write("[\n" + ",\n".join(json.dumps(r) for r in rows) + "\n]\n")
print(f"{len(rows)} sources, {len(glob.glob(OUT + '/gen/**/*.[ch]', recursive=True))} generated files")
