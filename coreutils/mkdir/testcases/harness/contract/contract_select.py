#!/usr/bin/env python3
"""Select the contract tests a checkpoint runs (used by the Makefile and by the
lineage controller).

A test runs at checkpoint C when every contract it is tagged with is
introduced at or before C and every flag it is tagged with is in C's
implemented_flags (both from contracts/map.json).  CHECKPOINT "all" selects
every test, including tests of behaviour outside the ladder (e.g. -v); use it
for the GNU reference.

usage: contract_select.py [--map PATH] --checkpoint {000,001,002,all}
                          [--set {visible,hidden,all}] [--files GLOB]
                          [--format {lines,json}]
  lines: one line per test file: "<set> <file> <test> <test>..."
  json:  {"checkpoint", "sets", "contracts", "flags", "files": {"<set>/<file>": [tests]}}

Python callers: select_tests(load_map(), "001", ["visible"]) -> {(set, file): [tests]}
"""
import argparse
import fnmatch
import json
import sys
from pathlib import Path

DEFAULT_MAP = Path(__file__).resolve().parents[3] / "contracts" / "map.json"


def load_map(path=DEFAULT_MAP):
    return json.loads(Path(path).read_text())


def checkpoint_scope(cmap, checkpoint):
    """(contracts, flags) a checkpoint allows; None means unrestricted."""
    if checkpoint == "all":
        return None, None
    try:
        cp = cmap["checkpoints"][checkpoint]
    except KeyError:
        raise SystemExit(f"contract_select: unknown checkpoint {checkpoint!r}; "
                         f"known: {', '.join(cmap['checkpoint_order'])}, all")
    return set(cp["contracts"]), set(cp["implemented_flags"])


def select_tests(cmap, checkpoint, sets=("visible", "hidden"), files=None):
    contracts, flags = checkpoint_scope(cmap, checkpoint)
    if files and not files.endswith(".c"):
        files += ".c"
    out = {}
    for key in sorted(cmap["tests"]):
        t = cmap["tests"][key]
        if t["set"] not in sets:
            continue
        if files and not fnmatch.fnmatch(t["file"], files):
            continue
        if contracts is not None and not set(t["contracts"]) <= contracts:
            continue
        if flags is not None and not set(t["flags"]) <= flags:
            continue
        out.setdefault((t["set"], t["file"]), []).append(t["test"])
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--map", default=str(DEFAULT_MAP))
    ap.add_argument("--checkpoint", required=True)
    ap.add_argument("--set", default="all", choices=["visible", "hidden", "all"])
    ap.add_argument("--files", default=None, help="glob on test file names, e.g. 'test_mode_*'")
    ap.add_argument("--format", default="lines", choices=["lines", "json"])
    args = ap.parse_args()
    cmap = load_map(args.map)
    sets = ["visible", "hidden"] if args.set == "all" else [args.set]
    sel = select_tests(cmap, args.checkpoint, sets, args.files)
    if args.format == "lines":
        for (s, f), names in sel.items():
            print(s, f, *names)
    else:
        contracts, flags = checkpoint_scope(cmap, args.checkpoint)
        print(json.dumps({
            "checkpoint": args.checkpoint,
            "sets": sets,
            "contracts": sorted(contracts) if contracts is not None else "all",
            "flags": sorted(flags) if flags is not None else "all",
            "files": {f"{s}/{f}": names for (s, f), names in sel.items()},
        }, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
