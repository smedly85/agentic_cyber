"""Controller-only fsw freeze; never staged for an agent.

Checks the fragments, freezes every case twice with the pinned reference in the oracle
image (cfs/images.lock.json), then writes testcases/{visible,hidden}/cases.json.gz.
Run from the repository root: python3 cfs/fsw/testcases/gen/generate.py
"""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[3]
LOCK = json.loads((REPO / "cfs/images.lock.json").read_text())
FRAGMENTS = sorted(str(p.relative_to(REPO)) for p in (HERE / "cases").glob("*.json"))
CASEKIT = str((HERE / "casekit.py").relative_to(REPO))

if __name__ == "__main__":
    image = LOCK["oracle_image"]
    found = subprocess.run(["docker", "image", "inspect", "-f", "{{.Id}}", image],
                           capture_output=True, text=True).stdout.strip()
    if found != image:
        sys.exit(f"generate: pinned oracle image {image} is not loaded (see cfs/images.lock.json)")
    frozen = subprocess.run(["docker", "run", "--rm", "--network", "none", "-v", f"{REPO}:/r:ro", "-w", "/r",
                             image, "python3", CASEKIT, "freeze", *FRAGMENTS], capture_output=True, text=True)
    if frozen.returncode:
        sys.exit(frozen.stderr)
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as f:
        f.write(frozen.stdout)
    raise SystemExit(subprocess.run([sys.executable, str(HERE / "casekit.py"), "build", f.name]).returncode)
