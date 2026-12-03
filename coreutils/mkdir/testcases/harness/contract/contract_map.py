#!/usr/bin/env python3
"""Build coreutils/mkdir/contracts/map.json from the sources.

Inputs (single sources of truth):
  contracts/contract.h            the full header: a preamble, one block per
                                  contract starting "/* @contract <name>
                                  <checkpoint> <symbol>", the "/* @end-contracts"
                                  comment, the generated CONTRACT_LIST macro
  contracts/<name>.md             contract docs; "<!-- @checkpoint A[-B] -->" ...
                                  "<!-- @end -->" fragments apply only to
                                  checkpoints A..B (B omitted: A and later)
  lineage/manifests/c.json        checkpoint ids, names, implemented_flags,
                                  flag_aliases
  testcases/{visible,hidden}/contract/test_*.c
                                  CONTRACT_TEST (name, "contracts", "flags") and
                                  CONTRACT_TEST_GNU_BUG (name, "contracts",
                                  "flags", "reason") lines

Output map.json:
  contracts    name -> {checkpoint, symbol, doc}
  checkpoints  id -> {name, implemented_flags, introduces, contracts}
               (contracts: cumulative, everything introduced at or before id)
  contracts    name -> {checkpoint, symbol, doc, declaration}
  header_source {preamble, blocks: [{contract, checkpoint, text}], end, tail}
  docs         name -> [{from, to, text}] (doc fragments, see above)
  flag_aliases, outside_ladder   for the exposure check
  tests        "<set>/<file>::<name>" -> {set, file, test, contracts, flags,
               gnu_bug, dual, first_checkpoint}; gnu_bug is the reason string
               of a CONTRACT_TEST_GNU_BUG (strict expected failure on the GNU
               reference only; a candidate must pass it) or null;
               first_checkpoint is the earliest checkpoint that selects the
               test, or null when one of its flags is outside the ladder (the
               test then runs only with CHECKPOINT=all, e.g. against GNU)
contract_header.py renders per-checkpoint headers and docs from the map.

Checks (errors stop the build): contract blocks are in ladder order and
contract.h equals its own rendering (CONTRACT_LIST up to date; --write fixes
it), doc markers are well formed and never reach before the contract's own
checkpoint, every tagged contract exists, test names are unique within a set,
every visible test has exactly one hidden dual with the same name, contracts,
flags and GNU-bug marking (and vice versa), and no checkpoint's header, docs or
always-shipped harness file names a later contract, a later flag or anything
outside the ladder (contract_header.exposure_problems).

usage: contract_map.py [--write | --check]   (default --write)
"""
import argparse
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
UTIL = HERE.parents[2]                       # coreutils/mkdir
CONTRACTS = UTIL / "contracts"
MAP = CONTRACTS / "map.json"
MANIFEST = UTIL / "lineage" / "manifests" / "c.json"
SETS = ("visible", "hidden")

sys.path.insert(0, str(HERE))
import contract_header  # noqa: E402

HEADER = CONTRACTS / "contract.h"
BLOCK_RE = re.compile(r"^/\* @contract\s+(\w+)\s+(\d{3})\s+(\w+)", re.M)
END_RE = re.compile(r"^/\* @end-contracts\b.*?\*/\n", re.M | re.S)
LIST_RE = re.compile(r"#define CONTRACT_LIST\(X\) \\\n(?:  X \(.*\n)*")
TEST_RE = re.compile(r'^\s*CONTRACT_TEST(_GNU_BUG)?\s*\(\s*(\w+)\s*,\s*"([^"]*)"\s*,\s*"([^"]*)"\s*'
                     r'(?:,\s*"((?:[^"\\]|\\.)*)"\s*)?\)', re.M)
DOC_MARK_RE = re.compile(r"^<!-- @(?:checkpoint (\d{3})(?:-(\d{3}))?|end) -->\n", re.M)
# Never in lineage material: options outside the ladder and their machinery.
OUTSIDE_LADDER = [
    ["-v", r"(?<![\w-])-v(?![\w-])"], ["--verbose", r"--verbose\b"], ["verbose", r"(?i)\bverbose\b"],
    ["-Z", r"(?<![\w-])-Z(?![\w-])"], ["--context", r"--context\b"],
    ["announce", r"(?i)announce"], ["SELinux", r"(?i)selinux"], ["SMACK", r"\bSMACK\b"],
]


def split_tags(text):
    return sorted({t for t in re.split(r"[,\s]+", text) if t})


def _declaration(block):
    code = re.sub(r"/\*.*?\*/", " ", block, flags=re.S)
    decls = [" ".join(s.replace("CONTRACT_REF", "").split()) + ";"
             for s in code.split(";") if s.strip()]
    return " ".join(decls)


def read_header(errors):
    """(contracts, header_source) parsed from contract.h."""
    text = HEADER.read_text()
    marks = list(BLOCK_RE.finditer(text))
    end = END_RE.search(text)
    if not marks or not end or end.start() < marks[-1].start():
        errors.append("contract.h: needs @contract blocks followed by a /* @end-contracts ... */ comment")
        return {}, None
    rest = text[end.end():]
    lst = LIST_RE.match(rest)
    tail = rest[lst.end():] if lst else rest
    source = {"preamble": text[:marks[0].start()], "blocks": [],
              "end": text[end.start():end.end()], "tail": tail}
    contracts = {}
    last = "000"
    for i, m in enumerate(marks):
        name, cp, symbol = m.groups()
        block = text[m.start():marks[i + 1].start() if i + 1 < len(marks) else end.start()]
        if cp < last:
            errors.append(f"contract.h: {name} ({cp}) comes after a checkpoint {last} contract")
        last = max(last, cp)
        if name in contracts:
            errors.append(f"contract.h: contract {name} declared twice")
        contracts[name] = {"checkpoint": cp, "symbol": symbol, "doc": f"{name}.md",
                           "declaration": _declaration(block)}
        source["blocks"].append({"contract": name, "checkpoint": cp, "text": block})
    return contracts, source


def read_doc(name, contract, ids, errors):
    """Fragments [{from, to, text}] of contracts/<name>.md."""
    path = CONTRACTS / contract["doc"]
    if not path.is_file():
        errors.append(f"contract {name}: missing contracts/{contract['doc']}")
        return []
    text = path.read_text()
    frags, pos, open_ = [], 0, None
    for m in DOC_MARK_RE.finditer(text):
        piece = text[pos:m.start()]
        if piece:
            frags.append({"from": open_[0] if open_ else None,
                          "to": open_[1] if open_ else None, "text": piece})
        pos = m.end()
        lo, hi = m.group(1), m.group(2)
        is_end = lo is None
        if is_end:
            if open_ is None:
                errors.append(f"{path.name}: '<!-- @end -->' without an open @checkpoint")
            open_ = None
            continue
        if open_ is not None:
            errors.append(f"{path.name}: nested @checkpoint {lo}")
        for cp in (lo, hi):
            if cp is not None and cp not in ids:
                errors.append(f"{path.name}: unknown checkpoint {cp}")
        if lo < contract["checkpoint"] or (hi is not None and hi < lo):
            errors.append(f"{path.name}: fragment {lo}-{hi or ''} outside the contract's checkpoints")
        open_ = (lo, hi)
    if open_ is not None:
        errors.append(f"{path.name}: @checkpoint {open_[0]} is never closed")
    if text[pos:]:
        frags.append({"from": None, "to": None, "text": text[pos:]})
    return frags


def read_checkpoints(contracts):
    manifest = json.loads(MANIFEST.read_text())
    read_checkpoints.flag_aliases = manifest.get("flag_aliases", {})
    out = {}
    ids = []
    for cp in manifest["checkpoints"]:
        ids.append(cp["id"])
        out[cp["id"]] = {
            "name": cp["name"],
            "implemented_flags": list(cp.get("implemented_flags", [])),
            "introduces": sorted(n for n, c in contracts.items() if c["checkpoint"] == cp["id"]),
            "contracts": sorted(n for n, c in contracts.items() if c["checkpoint"] <= cp["id"]),
        }
    return out, ids


def contract_dir(set_name):
    return UTIL / "testcases" / set_name / "contract"


def scan_tests(errors):
    tests = {}
    for set_name in SETS:
        seen = {}
        d = contract_dir(set_name)
        for path in sorted(d.glob("test_*.c")) if d.is_dir() else []:
            for bug, name, contracts, flags, reason in TEST_RE.findall(path.read_text()):
                if name in seen:
                    errors.append(f"{set_name}: test {name} in both {seen[name]} and {path.name}")
                if bug and not reason.strip():
                    errors.append(f"{set_name}/{path.name}::{name}: CONTRACT_TEST_GNU_BUG needs a reason")
                if not bug and reason:
                    errors.append(f"{set_name}/{path.name}::{name}: CONTRACT_TEST takes three arguments")
                seen[name] = path.name
                tests[(set_name, name)] = {
                    "set": set_name, "file": path.name, "test": name,
                    "contracts": split_tags(contracts), "flags": split_tags(flags),
                    "gnu_bug": reason if bug else None,
                }
    return tests


def first_checkpoint(test, contracts, checkpoints, order):
    for cp in order:
        c = checkpoints[cp]
        if set(test["contracts"]) <= set(c["contracts"]) and set(test["flags"]) <= set(c["implemented_flags"]):
            return cp
    return None


def build():
    errors = []
    contracts, header_source = read_header(errors)
    if not contracts:
        errors.append("contract.h declares no @contract blocks")
    checkpoints, order = read_checkpoints(contracts)
    docs = {}
    for name, c in contracts.items():
        if c["checkpoint"] not in checkpoints:
            errors.append(f"contract {name}: checkpoint {c['checkpoint']} is not in {MANIFEST.name}")
        docs[name] = read_doc(name, c, set(checkpoints), errors)
    raw = scan_tests(errors)
    tests = {}
    for (set_name, name), t in sorted(raw.items()):
        for c in t["contracts"]:
            if c not in contracts:
                errors.append(f"{set_name}/{t['file']}::{name}: unknown contract {c!r}")
        if not t["contracts"]:
            errors.append(f"{set_name}/{t['file']}::{name}: no contracts tagged")
        for f in t["flags"]:
            if not f.startswith("-"):
                errors.append(f"{set_name}/{t['file']}::{name}: flag {f!r} must start with '-'")
        other = "hidden" if set_name == "visible" else "visible"
        dual = raw.get((other, name))
        if dual is None:
            errors.append(f"{set_name}/{t['file']}::{name}: no {other} dual named {name}")
        elif (dual["contracts"], dual["flags"]) != (t["contracts"], t["flags"]):
            errors.append(f"{set_name}/{t['file']}::{name}: tags differ from its {other} dual")
        elif (dual["gnu_bug"] is None) != (t["gnu_bug"] is None):
            errors.append(f"{set_name}/{t['file']}::{name}: GNU-bug marking differs from its {other} dual")
        t = dict(t)
        t["dual"] = f"{other}/{dual['file']}::{name}" if dual else None
        t["first_checkpoint"] = first_checkpoint(t, contracts, checkpoints, order)
        tests[f"{set_name}/{t['file']}::{name}"] = t
    data = {
        "comment": "Generated by testcases/harness/contract/contract_map.py; do not edit.",
        "utility": "mkdir",
        "language": "c",
        "header": "contract.h",
        "header_source": header_source,
        "docs": docs,
        "flag_aliases": read_checkpoints.flag_aliases,
        "outside_ladder": OUTSIDE_LADDER,
        "checkpoint_order": order,
        "contracts": contracts,
        "checkpoints": checkpoints,
        "tests": tests,
    }
    if header_source and not errors:
        errors += contract_header.check_all(
            data, [HERE / f for f in contract_header.SHIPPED_HARNESS])
    return data, errors


def header_text(data):
    """contract.h as it must read (its CONTRACT_LIST regenerated)."""
    return contract_header.render_header(data, "all")


def render(data):
    return json.dumps(data, indent=2, sort_keys=True) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--write", action="store_true", help="write contracts/map.json (default)")
    g.add_argument("--check", action="store_true", help="fail if contracts/map.json is stale")
    args = ap.parse_args()
    data, errors = build()
    for e in errors:
        print(f"contract_map: {e}", file=sys.stderr)
    if errors:
        return 1
    text = render(data)
    header = header_text(data)
    if args.check:
        if HEADER.read_text() != header:
            print(f"contract_map: {HEADER} has a stale CONTRACT_LIST; run contract_map.py --write",
                  file=sys.stderr)
            return 1
        if not MAP.is_file() or MAP.read_text() != text:
            print(f"contract_map: {MAP} is stale; run contract_map.py --write (make map)", file=sys.stderr)
            return 1
        return 0
    if HEADER.read_text() != header:
        HEADER.write_text(header)
    if not MAP.is_file() or MAP.read_text() != text:
        MAP.write_text(text)
    n = {s: sum(1 for t in data["tests"].values() if t["set"] == s) for s in SETS}
    print(f"contract_map: {len(data['contracts'])} contracts, {n['visible']} visible + {n['hidden']} hidden tests -> {MAP}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
