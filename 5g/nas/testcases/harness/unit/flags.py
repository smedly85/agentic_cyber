#!/usr/bin/env python3
"""Print the compiler flags meson used for one source of the reference build.

    python3 flags.py <build-dir> <source>

Reads <build-dir>/compile_commands.json and prints the -I/-D/-W/-f/-std flags (include
paths made absolute), so a unit test that #includes the source compiles it exactly as the
reference build did.
"""
import json
import os
import shlex
import sys

build, source = sys.argv[1], os.path.realpath(sys.argv[2])
for entry in json.load(open(os.path.join(build, "compile_commands.json"))):
    path = os.path.realpath(os.path.join(entry["directory"], entry["file"]))
    if path != source:
        continue
    args = shlex.split(entry["command"])[1:]
    out, skip = [], False
    for a in args:
        if skip:
            skip = False
            continue
        if a in ("-o", "-MF", "-MQ"):
            skip = True
            continue
        if a.startswith("-I"):
            out.append("-I" + os.path.realpath(os.path.join(entry["directory"], a[2:])))
        elif a.startswith(("-D", "-W", "-f", "-std", "-pthread")) and not a.startswith("-fdiagnostics"):
            out.append(a)
    print(" ".join(out))
    break
else:
    sys.exit(f"flags.py: {source} not in {build}/compile_commands.json")
