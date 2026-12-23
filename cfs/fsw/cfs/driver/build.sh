#!/bin/sh
# Build the fsw reference program of the checkpoint ladder: the driver and the shim over the
# unmodified MSG, SB, SBR and resource ID sources, with the flags cFS itself compiles them with.
#   sh driver/build.sh OUT      (from the directory above, on Linux)
set -e
modules='cfe/modules/(msg|sb|sbr|resourceid)/'
flags=$(MODULES="$modules" python3 -c '
import json, os, re
rows = [r for r in json.load(open("sources.json")) if re.match(os.environ["MODULES"], r["file"])]
print(*dict.fromkeys(f for r in rows for f in r["flags"]))')
sources=$(MODULES="$modules" python3 -c '
import json, os, re
print(*(r["file"] for r in json.load(open("sources.json")) if re.match(os.environ["MODULES"], r["file"])))')
cc -O2 -static -Wall $flags -I. -Icfe/modules/sb/fsw/src -Ishim -o "$1" driver/fsw.c shim/shim.c $sources
