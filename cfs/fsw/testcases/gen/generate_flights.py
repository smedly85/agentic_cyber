#!/usr/bin/env python3
"""Freeze flights.py from the reference in the pinned oracle image (run on the host, from anywhere).

Writes ../{visible,hidden}/flights.json.gz, ../harness/functional.json and flights.json. Every
case is recorded twice, in separate containers. If the two differ it is recorded again, until two
recordings are identical from first to last step; if none of five are, nothing is written.
"""
import gzip
import hashlib
import json
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
CASES, REPO = HERE.parent, HERE.parents[3]
IMAGE = json.loads((REPO / "cfs/images.lock.json").read_text())["oracle_image"]


def tool(*args):
    command = ["docker", "run", "--rm", "--init", "--network", "none", "--cap-drop", "ALL", "--cpus", "4", "--memory", "4g",
               "-v", f"{REPO}:/r:ro", "-w", "/tmp", IMAGE, "python3", "/r/cfs/fsw/testcases/gen/flightkit.py", *args]
    done = subprocess.run(command, capture_output=True, text=True)
    if done.returncode:
        sys.exit(f"{' '.join(args)}: {done.stdout[-2000:]}{done.stderr[-2000:]}")
    return json.loads(done.stdout)


with ThreadPoolExecutor(6) as pool:
    jobs = [pool.submit(tool, *args) for args in (("freeze", "--set", "visible"), ("freeze", "--set", "hidden"), ("functional", "--freeze")) for _ in range(2)]
    first, second = [j.result() for j in jobs[::2]], [j.result() for j in jobs[1::2]]
for index, name in enumerate(("visible", "hidden")):
    for at, (a, b) in enumerate(zip(first[index], second[index])):
        tries = [a, b]
        while tries[-1] not in tries[:-1]:   # an answer that came late is filed under the next step
            x, y = next((x, y) for x, y in zip(tries[0]["steps"], tries[-1]["steps"]) if x != y)
            print(f"{name}/{a['name']}, {x['note']}: recordings differ, recording again")
            if len(tries) == 5:
                sys.exit(f"no two of {len(tries)} recordings agree:\n{x}\n{y}")
            tries += tool("freeze", "--set", name, "--case", a["name"])
        first[index][at] = tries[-1]
if first[2] != second[2]:
    sys.exit("two runs of the functional suite disagree")
visible, hidden, functional = first
manifest = {"schema_version": 1, "oracle_image": IMAGE, "sets": {}}
for name, cases in (("visible", visible), ("hidden", hidden)):
    data = json.dumps({"schema_version": 1, "set": name, "cases": cases}, separators=(",", ":")).encode()
    (CASES / name / "flights.json.gz").write_bytes(gzip.compress(data, 9, mtime=0))
    manifest["sets"][name] = {"cases": len(cases), "steps": sum(len(c["steps"]) for c in cases), "sha256": hashlib.sha256(data).hexdigest()}
(CASES / "harness/functional.json").write_text(json.dumps(functional, separators=(",", ":")) + "\n")
(HERE / "flights.json").write_text(json.dumps(manifest, indent=2) + "\n")
print(json.dumps(manifest["sets"], indent=1), f"functional: {sum(functional.values())} checks in {len(functional)} tests")
