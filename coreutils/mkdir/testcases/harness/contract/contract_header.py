#!/usr/bin/env python3
"""Per-checkpoint contract material, generated from contracts/map.json alone.

A checkpoint must see only the contracts introduced at or before it.  This
module renders, for one checkpoint,

  * the contract header (render_header): the preamble of contracts/contract.h,
    the declaration blocks of the contracts introduced up to the checkpoint
    (nothing later, not even behind #if), and a CONTRACT_LIST (X) macro naming
    exactly those contracts (contract_unit.h iterates over it);
  * each contract's document (render_doc / checkpoint_docs): the fragments of
    contracts/<name>.md whose checkpoint range contains the checkpoint
    (fragments are delimited in the .md by "<!-- @checkpoint A[-B] -->" and
    "<!-- @end -->" lines; text outside markers is always included);
  * an exposure check (exposure_problems): text shipped at a checkpoint must
    not name a later contract, a flag the checkpoint does not implement (or its
    long alias), or anything outside the ladder (-v/--verbose, -Z/--context,
    announce, SELinux/SMACK).

contract_map.py stores everything this needs in map.json ("header_source",
"docs", "flag_aliases", "outside_ladder"), so the bundle stager and the prompt
renderer need nothing but the map.

Python:
    from contract_header import load_map, render_header, checkpoint_docs
    render_header(cmap, "001")            -> str (contract.h for checkpoint 001)
    checkpoint_docs(cmap, "001")          -> {name: markdown} (introduced contracts)
    exposure_problems(cmap, "001", {label: text}) -> [problem, ...]

CLI:
    contract_header.py header --checkpoint 001 [--out FILE]
    contract_header.py doc --checkpoint 001 --contract make_dir_parents
    contract_header.py check [--files FILE...]   exposure check of every
                                                 checkpoint's header, docs and
                                                 the given (always shipped) files
"""
import argparse
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
DEFAULT_MAP = HERE.parents[2] / "contracts" / "map.json"
# Harness files shipped in every bundle (checked by "check" and contract_map.py).
SHIPPED_HARNESS = ("contract_unit.h", "contract_util.h", "contract_fault.h", "contract_wrap.c")


def load_map(path=DEFAULT_MAP):
    return json.loads(Path(path).read_text())


def _known(cmap, checkpoint):
    if checkpoint == "all":
        return cmap["checkpoint_order"][-1]
    if checkpoint not in cmap["checkpoints"]:
        raise SystemExit(f"contract_header: unknown checkpoint {checkpoint!r}; "
                         f"known: {', '.join(cmap['checkpoint_order'])}, all")
    return checkpoint


def cumulative(cmap, checkpoint):
    """Contracts introduced at or before CHECKPOINT, in header order."""
    checkpoint = _known(cmap, checkpoint)
    return [b["contract"] for b in cmap["header_source"]["blocks"] if b["checkpoint"] <= checkpoint]


def contract_list_macro(cmap, names):
    lines = ["#define CONTRACT_LIST(X) \\"]
    for i, name in enumerate(names):
        tail = " \\" if i + 1 < len(names) else ""
        lines.append(f"  X ({name}, {cmap['contracts'][name]['symbol']}){tail}")
    return "\n".join(lines) + "\n"


def render_header(cmap, checkpoint):
    """contract.h exactly as checkpoint CHECKPOINT sees it ("all": the last one)."""
    checkpoint = _known(cmap, checkpoint)
    src = cmap["header_source"]
    names = cumulative(cmap, checkpoint)
    parts = [src["preamble"]]
    parts += [b["text"] for b in src["blocks"] if b["checkpoint"] <= checkpoint]
    parts.append(src["end"])
    parts.append(contract_list_macro(cmap, names))
    parts.append(src["tail"])
    return "".join(parts)


def render_doc(cmap, name, checkpoint):
    """contracts/<name>.md as checkpoint CHECKPOINT sees it."""
    checkpoint = _known(cmap, checkpoint)
    if cmap["contracts"][name]["checkpoint"] > checkpoint:
        raise SystemExit(f"contract_header: {name} is not introduced by checkpoint {checkpoint}")
    out = []
    for frag in cmap["docs"][name]:
        lo, hi = frag["from"], frag["to"]
        if (lo is None or lo <= checkpoint) and (hi is None or checkpoint <= hi):
            out.append(frag["text"])
    return "".join(out)


def checkpoint_docs(cmap, checkpoint):
    """{name: rendered doc} for every contract introduced up to CHECKPOINT."""
    return {name: render_doc(cmap, name, checkpoint) for name in cumulative(cmap, checkpoint)}


def _flag_re(flag):
    return re.compile(r"(?<![\w-])" + re.escape(flag) + r"(?![\w-])")


def forbidden_terms(cmap, checkpoint):
    """[(label, regex)] that text shipped at CHECKPOINT must not match."""
    checkpoint = _known(cmap, checkpoint)
    have = set(cumulative(cmap, checkpoint))
    terms = []
    for name, c in cmap["contracts"].items():
        if name not in have:
            terms.append((f"later contract {name}", re.compile(r"\b" + re.escape(name) + r"\b")))
            if c["symbol"] != name:
                terms.append((f"later contract symbol {c['symbol']}",
                              re.compile(r"\b" + re.escape(c["symbol"]) + r"\b")))
    implemented = set(cmap["checkpoints"][checkpoint]["implemented_flags"])
    every = set()
    for cp in cmap["checkpoints"].values():
        every |= set(cp["implemented_flags"])
    for flag in sorted(every - implemented):
        for spelling in [flag, *cmap["flag_aliases"].get(flag, [])]:
            terms.append((f"later flag {spelling}", _flag_re(spelling)))
    for label, pattern in cmap["outside_ladder"]:
        terms.append((f"outside the ladder: {label}", re.compile(pattern)))
    return terms


def exposure_problems(cmap, checkpoint, texts):
    """Problems for TEXTS ({label: text}) shipped at CHECKPOINT."""
    problems = []
    terms = forbidden_terms(cmap, checkpoint)
    for label, text in texts.items():
        for what, rx in terms:
            m = rx.search(text)
            if m:
                line = text.count("\n", 0, m.start()) + 1
                problems.append(f"checkpoint {checkpoint}: {label}:{line}: {what} ({m.group(0)!r})")
    return problems


def check_all(cmap, extra_files=()):
    """Exposure problems of every checkpoint's header, docs and EXTRA_FILES."""
    problems = []
    extra = {str(p): Path(p).read_text() for p in extra_files}
    for cp in cmap["checkpoint_order"]:
        texts = {f"contract.h@{cp}": render_header(cmap, cp)}
        texts.update({f"{n}.md@{cp}": t for n, t in checkpoint_docs(cmap, cp).items()})
        texts.update(extra)
        problems += exposure_problems(cmap, cp, texts)
    return problems


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--map", default=str(DEFAULT_MAP))
    sub = ap.add_subparsers(dest="cmd", required=True)
    h = sub.add_parser("header")
    h.add_argument("--checkpoint", required=True)
    h.add_argument("--out")
    d = sub.add_parser("doc")
    d.add_argument("--checkpoint", required=True)
    d.add_argument("--contract", required=True)
    c = sub.add_parser("check")
    c.add_argument("--files", nargs="*", default=[str(HERE / f) for f in SHIPPED_HARNESS])
    args = ap.parse_args()
    cmap = load_map(args.map)
    if args.cmd == "header":
        text = render_header(cmap, args.checkpoint)
        if args.out:
            out = Path(args.out)
            out.parent.mkdir(parents=True, exist_ok=True)
            if not out.is_file() or out.read_text() != text:
                out.write_text(text)
        else:
            sys.stdout.write(text)
    elif args.cmd == "doc":
        sys.stdout.write(render_doc(cmap, args.contract, args.checkpoint))
    else:
        problems = check_all(cmap, args.files)
        for p in problems:
            print(f"contract_header: {p}", file=sys.stderr)
        return 1 if problems else 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
