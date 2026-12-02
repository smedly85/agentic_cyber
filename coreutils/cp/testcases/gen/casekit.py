#!/usr/bin/env python3
"""Case toolkit for the GNU cp 9.11 regression corpus (controller-only; never staged).

A fragment is coreutils/cp/testcases/gen/cases/<category>.json =
{"public": [...], "heldout": [...]} in the gen/inputs.json.gz case format.

Run every command from the repository root on the host (C = <category>):

  check   static rules (host python3 >= 3.10, or any container):
    python3 coreutils/cp/testcases/gen/casekit.py check coreutils/cp/testcases/gen/cases/C.json

  freeze  freeze every case twice with GNU cp 9.11, fail on any difference, then self-judge the
          frozen cases with the depth runner against the oracle binary (oracle image only):
    docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
      -v "$PWD:/r" -w /r agentic-linux-utilities:latest \
      python3 coreutils/cp/testcases/gen/casekit.py freeze coreutils/cp/testcases/gen/cases/C.json coreutils/cp/testcases/gen/frozen/C.json

  judge   run frozen cases against <dir>/cp (GNU: every case) and/or <dir>/c_cp (only cases whose
          flags are within -f -i -r) with the depth runner's own code (build image):
    docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
      -v "$PWD:/r" -w /r agent-c sh -c 'cp -r /r/coreutils/cp/gnu /tmp/g && make -s -C /tmp/g >/dev/null \
      && python3 coreutils/cp/testcases/gen/casekit.py judge coreutils/cp/testcases/gen/frozen/C.json /tmp/g'
    docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
      -v "$PWD:/r" -w /r agent-c sh -c 'mkdir /tmp/l && cc -O2 -o /tmp/l/c_cp coreutils/cp/llm/c_cp.c \
      && python3 coreutils/cp/testcases/gen/casekit.py judge coreutils/cp/testcases/gen/frozen/C.json /tmp/l'
    (judge options: --json <report>, --verbose; exit 1 if any selected case fails)

  merge   current gen/inputs.json.gz + fragments -> new inputs file; re-runs check for each
          fragment against everything merged so far (names, duplicate content, isolation):
    python3 coreutils/cp/testcases/gen/casekit.py merge /tmp/inputs.json.gz coreutils/cp/testcases/gen/cases/*.json
    (writing gen/inputs.json.gz itself requires --in-place; after all fragments are merged every
    held-out case is re-checked against the complete public corpus)

  isolation  frozen corpora: no held-out value, frozen stdout/stderr included, in any public case
    python3 coreutils/cp/testcases/gen/casekit.py isolation coreutils/cp/testcases/visible/cases.json.gz \
      coreutils/cp/testcases/hidden/cases.json.gz

Case fields beyond the original format (all opt-in; see coreutils/cp/testcases/harness/engine.py):
  fixture types   fifo, socket, hardlink ("target" = root-relative path of an earlier
                  non-directory entry)
  fixture fields  size, dense, fill_b64, extents (sparse/large files), mtime_ns, atime_ns
  case fields     umask ("0022"), env ({SIMPLE_BACKUP_SUFFIX|VERSION_CONTROL|POSIXLY_CORRECT: str}),
                  link_paths, time_paths, atime_paths, alloc_paths (observation lists),
                  exact_stderr (true: freeze stores stderr_b64 and judges stderr byte-for-byte),
                  diagnostic_subject (str that must appear in stderr; judged as a regex)
"""
from __future__ import annotations

import argparse
import base64
import copy
import gzip
import importlib.machinery
import importlib.util
import json
import re
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
TESTCASES = HERE.parent
HARNESS = TESTCASES / "harness"
REPO = HERE.parents[3]
DEPTH_RUN = REPO / "coreutils/cp/testcases/visible/run"
INPUTS = HERE / "inputs.json.gz"
ORACLE = "/opt/gnu/bin/cp"
SELECTOR = "c-cp"

sys.path.insert(0, str(HARNESS))
sys.path.insert(0, str(REPO / "src/harness"))

LLM_FLAGS = frozenset({"-f", "-i", "-r"})
# Option spellings the c_cp target understands; anything else needs a flag outside LLM_FLAGS.
LLM_TOKENS = frozenset({"-f", "-i", "-r", "--force", "--interactive", "--recursive"})
# GNU cp 9.11 long options; tokens built from these (with an enumerated value) are public
# vocabulary, not held-out content.
LONG_OPTIONS = frozenset("""archive attributes-only backup context copy-contents debug dereference
force help interactive keep-directory-symlink link no-clobber no-dereference no-preserve
no-target-directory one-file-system parents preserve recursive reflink remove-destination sparse
strip-trailing-slashes suffix symbolic-link target-directory update verbose version""".split())
FREE_VALUE_OPTIONS = frozenset({"suffix", "target-directory", "context"})
SHORT_OPTIONS = set("abdfiHlLnPpRrsStTuvxZ")

CASE_KEYS = {"name", "args", "fixture", "flags", "absent_flags", "mode_paths", "stdin_b64",
             "needs_non_root", "tags", "check", "dual_of", "linux_freeze_pending", "timeout",
             "umask", "env", "link_paths", "time_paths", "atime_paths", "alloc_paths",
             "exact_stderr", "diagnostic_subject", "nondet_exit", "allow_signals"}
FROZEN_KEYS = {"exit_code", "stdout_b64", "expected_tree", "stderr_class", "stderr_b64", "stderr_regex"}
ENTRY_KEYS = {"path", "type", "contents_b64", "mode", "target", "size", "dense", "fill_b64",
              "extents", "mtime_ns", "atime_ns"}
OBSERVE = ("mode_paths", "link_paths", "time_paths", "atime_paths", "alloc_paths")


# --------------------------------------------------------------------------- io

def load(path: Path) -> dict:
    raw = Path(path).read_bytes()
    return json.loads(gzip.decompress(raw) if raw[:2] == b"\x1f\x8b" else raw)


def render(payload) -> bytes:
    # Same text form as the committed gen/inputs.json.gz.
    return (json.dumps(payload, sort_keys=True, indent=2, ensure_ascii=True) + "\n").encode()


def all_cases(payload: dict) -> list[dict]:
    return list(payload.get("public", [])) + list(payload.get("heldout", []))


# ------------------------------------------------------------------------ check

def option_tokens(args: list[str]) -> list[str]:
    tokens = []
    for arg in args:
        if arg == "--":
            break
        if arg.startswith("-") and arg != "-":
            tokens.append(arg)
    return tokens


def option_name(token: str) -> str:
    return token.split("=", 1)[0]


def known_option(token: str) -> str:
    """The option a token spells; any token that is not a GNU cp option reads as '<other>'."""
    if token.startswith("--"):
        return option_name(token) if option_name(token)[2:] in LONG_OPTIONS else "<other>"
    return token if set(token[1:]) <= SHORT_OPTIONS else "<other>"


def public_vocabulary(cases: list[dict]) -> frozenset[str]:
    """Option tokens that name GNU cp options rather than case content."""
    vocabulary = set(LLM_TOKENS)
    for case in cases:
        for token in option_tokens(case.get("args", [])):
            if token.startswith("--"):
                name, _, value = token[2:].partition("=")
                if name in LONG_OPTIONS and not (value and name in FREE_VALUE_OPTIONS):
                    vocabulary.add(token)
            elif set(token[1:]) <= SHORT_OPTIONS:
                vocabulary.add(token)
    return frozenset(vocabulary)


def needles(case: dict, vocabulary: frozenset[str]) -> list[str]:
    from reference_generators import heldout_contract
    from linux_benchmark_isolation import identifying_values
    return identifying_values(SELECTOR, case,
                              heldout_contract.scannable_values(case, public_options=vocabulary))


def concrete(case: dict) -> str:
    return json.dumps([case.get("args"), case.get("fixture"), case.get("stdin_b64", "")], sort_keys=True)


def shape(case: dict) -> dict:
    """What a held-out dual must share with its public case."""
    return {
        "flags": sorted(case.get("flags", [])),
        "absent_flags": sorted(case.get("absent_flags", [])),
        "check": case.get("check", "golden"),
        "needs_non_root": bool(case.get("needs_non_root")),
        "exact_stderr": bool(case.get("exact_stderr")),
        "diagnostic_subject": "diagnostic_subject" in case,
        "umask": case.get("umask", "0022"),
        "env": sorted(case.get("env", {})),
        "arg_count": len(case.get("args", [])),
        "options": [known_option(t) for t in option_tokens(case.get("args", []))],
        "fixture_types": sorted({e["type"] for e in case.get("fixture", []) if e["type"] != "dir"}),
        "observes": sorted(k for k in OBSERVE if case.get(k)),
        "stdin": bool(case.get("stdin_b64")),
    }


def check_case(case: dict, kind: str, problems: list[str]) -> bool:
    """Append rule violations; False when the case is too malformed for cross-case rules."""
    import engine
    name = case.get("name")
    if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]*", name or ""):
        problems.append(f"bad case name {name!r}")
        return False
    where = f"{kind}:{name}"
    unknown = set(case) - CASE_KEYS
    if unknown & FROZEN_KEYS:
        problems.append(f"{where}: carries frozen fields {sorted(unknown & FROZEN_KEYS)}; fragments are unfrozen inputs")
    elif unknown:
        problems.append(f"{where}: unknown fields {sorted(unknown)}")
    for key, typ in (("args", list), ("fixture", list), ("flags", list), ("tags", list)):
        if not isinstance(case.get(key), typ):
            problems.append(f"{where}: {key!r} must be a list")
            return False
    if not all(isinstance(a, str) for a in case["args"]):
        problems.append(f"{where}: args must be strings")
    if case.get("check", "golden") != "golden":
        problems.append(f"{where}: check must be 'golden'")
    if not all(isinstance(f, str) and f.startswith("-") for f in case["flags"] + case.get("absent_flags", [])):
        problems.append(f"{where}: flags must be option spellings")
    for entry in case["fixture"]:
        extra = set(entry) - ENTRY_KEYS
        if extra:
            problems.append(f"{where}: fixture {entry.get('path')!r} has unknown fields {sorted(extra)}")
        for extent in entry.get("extents", []):
            if set(extent) != {"offset", "contents_b64"}:
                problems.append(f"{where}: extents take exactly offset and contents_b64")
    for key in OBSERVE:
        value = case.get(key, [])
        if not isinstance(value, list) or not all(isinstance(v, str) for v in value):
            problems.append(f"{where}: {key} must be a list of paths")
    if "exact_stderr" in case and case["exact_stderr"] is not True:
        problems.append(f"{where}: exact_stderr, when present, must be true")
    with tempfile.TemporaryDirectory() as temp:
        try:
            engine.validate_case(case, Path(temp).resolve())
        except (ValueError, KeyError, TypeError) as error:
            problems.append(f"{where}: engine rejects case: {error!r}")
    if kind == "heldout" and not name.startswith("heldout-"):
        problems.append(f"{where}: held-out names start with 'heldout-'")
    if kind == "public" and (name.startswith("heldout") or "dual_of" in case):
        problems.append(f"{where}: public cases neither start with 'heldout' nor carry dual_of")
    # A case the c_cp target would run must only use options c_cp knows.
    if set(case["flags"]) <= LLM_FLAGS and "unknown-option" not in case["tags"]:
        foreign = [t for t in option_tokens(case["args"])
                   if t not in LLM_TOKENS and not re.fullmatch(r"-[fir]+", t)]
        if foreign:
            problems.append(f"{where}: uses {foreign} but its flags {case['flags']} are all within -f -i -r, "
                            "so c_cp would be judged on it; list the option in flags (or tag 'unknown-option' "
                            "when the case is about rejecting it)")
    return True


def check(fragment: dict, context: dict | None, extra_visible: list[Path] = ()) -> list[str]:
    """Static rules for `fragment`; `context` is the corpus it will join (names, isolation)."""
    problems: list[str] = []
    context = context or {"public": [], "heldout": []}
    if set(fragment) - {"public", "heldout"}:
        problems.append(f"fragment keys must be public/heldout, got {sorted(fragment)}")
    public, heldout = fragment.get("public", []), fragment.get("heldout", [])
    wellformed = [check_case(case, "public", problems) for case in public]
    wellformed += [check_case(case, "heldout", problems) for case in heldout]
    if not all(wellformed):
        return problems

    names = [c["name"] for c in all_cases(fragment)]
    taken = {c["name"] for c in all_cases(context)}
    for name in sorted({n for n in names if names.count(n) > 1} | (set(names) & taken)):
        problems.append(f"duplicate case name {name}")
    seen = {}
    for case in all_cases(context) + all_cases(fragment):
        key = json.dumps({k: v for k, v in case.items()
                          if k not in {"name", "dual_of", "tags", "linux_freeze_pending"} | FROZEN_KEYS},
                         sort_keys=True)
        if key in seen and case["name"] != seen[key]:
            problems.append(f"{case['name']} duplicates the content of {seen[key]}")
        seen.setdefault(key, case["name"])

    if len(public) != len(heldout):
        problems.append(f"{len(public)} public but {len(heldout)} held-out cases")
    by_name = {c["name"]: c for c in public}
    duals: dict[str, list[str]] = {}
    for case in heldout:
        target = case.get("dual_of")
        if target not in by_name:
            problems.append(f"{case['name']}: dual_of {target!r} is not a public case of this fragment")
            continue
        duals.setdefault(target, []).append(case["name"])
        mine, theirs = shape(case), shape(by_name[target])
        diff = sorted(k for k in mine if mine[k] != theirs[k])
        if diff:
            problems.append(f"{case['name']}: structure differs from {target} in {diff}: "
                            + "; ".join(f"{k}={mine[k]!r} vs {theirs[k]!r}" for k in diff))
        if concrete(case) == concrete(by_name[target]):
            problems.append(f"{case['name']}: same concrete args/fixture/stdin as {target}")
        if case.get("tags") != by_name[target].get("tags"):
            problems.append(f"{case['name']}: tags differ from {target}")
    for name in by_name:
        if len(duals.get(name, [])) != 1:
            problems.append(f"{name}: has {len(duals.get(name, []))} held-out duals, needs exactly 1")

    # Isolation: no held-out value may appear in any public case or agent-visible file.
    every_public = list(context.get("public", [])) + public
    problems += isolation_problems(every_public, heldout, list(context.get("heldout", [])) + heldout,
                                   extra_visible)
    return problems


OUTPUT_KEYS = ("stdout_b64", "stderr_b64", "stderr_regex")


def isolation_problems(every_public: list[dict], heldout: list[dict], every_heldout: list[dict],
                       extra_visible=()) -> list[str]:
    """Held-out values (of `heldout`) found in any public case or agent-visible file.

    A frozen output that is byte-identical to the dual public case's output (a constant
    GNU message such as --version text) is the behaviour under test, not case content.
    """
    problems: list[str] = []
    vocabulary = public_vocabulary(every_public + every_heldout)
    public_by_name = {c["name"]: c for c in every_public}
    visible = [json.dumps(c, sort_keys=True, ensure_ascii=False).encode("utf-8", "surrogateescape")
               for c in every_public]
    raw_public = [json.dumps(c, sort_keys=True).encode() for c in every_public]
    files = [(p, p.read_bytes()) for p in extra_visible if p.is_file()]
    for case in heldout:
        dual = public_by_name.get(case.get("dual_of"), {})
        constant = {dual[k] for k in OUTPUT_KEYS if k in dual and dual.get(k) == case.get(k)}
        for value in needles(case, vocabulary):
            if value in constant:
                continue
            needle = value.encode("utf-8", "surrogateescape")
            hits = [c["name"] for c, a, b in zip(every_public, visible, raw_public) if needle in a or needle in b]
            hits += [str(p.relative_to(REPO)) for p, data in files if needle in data]
            if hits:
                problems.append(f"{case['name']}: held-out value {value[:60]!r} also appears in {hits[:3]}")
    return problems


def agent_visible_files() -> list[Path]:
    return [HARNESS / n for n in ("engine.py", "runner.py", "props.py", "config.json", "README.md")] + [DEPTH_RUN]


def cmd_check(args) -> int:
    fragment = load(args.fragment)
    context = None if args.standalone else load(INPUTS)
    if context is not None and Path(args.fragment).resolve() == INPUTS.resolve():
        context = None
    problems = check(fragment, context, agent_visible_files())
    for problem in problems:
        print("ERROR", problem)
    public, heldout = fragment.get("public", []), fragment.get("heldout", [])
    llm = sum(set(c.get("flags", [])) <= LLM_FLAGS and not c.get("absent_flags") for c in public)
    print(f"{len(public)} public, {len(heldout)} held-out; {llm} public cases in c_cp scope; "
          f"{len(problems)} problem(s)")
    return 1 if problems else 0


# ----------------------------------------------------------------------- freeze

def depth_module():
    loader = importlib.machinery.SourceFileLoader("cp_depth_run", str(DEPTH_RUN))
    spec = importlib.util.spec_from_loader("cp_depth_run", loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


def cmd_freeze(args) -> int:
    import engine
    import linux_benchmark
    if not Path(ORACLE).is_file():
        print("freeze runs in the oracle image (agentic-linux-utilities:latest)", file=sys.stderr)
        return 2
    fragment = load(args.fragment)
    problems = check(fragment, None)
    if problems:
        for problem in problems:
            print("ERROR", problem)
        return 1
    out, failures = {}, 0
    for kind in ("public", "heldout"):
        out[kind] = []
        for case in fragment.get(kind, []):
            try:
                first = linux_benchmark.frozen(copy.deepcopy(case), engine, "cp")
                second = linux_benchmark.frozen(copy.deepcopy(case), engine, "cp")
            except (RuntimeError, ValueError, OSError) as error:
                print(f"FAIL     {case['name']}: oracle run failed: {error}")
                failures += 1
                continue
            if render(first) != render(second):
                diff = sorted(k for k in set(first) | set(second) if first.get(k) != second.get(k))
                print(f"FAIL     {case['name']}: nondeterministic across two freezes in {diff}")
                failures += 1
                continue
            out[kind].append(first)
            err_line = ""
            if "stderr_b64" in first:
                err_line = base64.b64decode(first["stderr_b64"]).decode(errors="replace").splitlines()[:1]
            print(f"frozen   {case['name']}: exit={first.get('exit_code')} "
                  f"stdout={len(base64.b64decode(first.get('stdout_b64', '')))}B "
                  f"stderr={first.get('stderr_class', 'exact')} {err_line or ''}")
    # The depth runner must agree with the engine on every frozen case.
    run = depth_module()
    for kind in ("public", "heldout"):
        for case in out[kind]:
            status, detail = run.judge(case, Path(ORACLE))
            if status != "pass":
                print(f"FAIL     {case['name']}: depth runner disagrees with the freeze: {detail}")
                failures += 1
    if failures:
        print(f"{failures} problem(s); nothing written")
        return 1
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_bytes(render(out))
    print(f"wrote {args.out}: {len(out['public'])} public + {len(out['heldout'])} held-out frozen cases "
          "(deterministic over two freezes, depth runner self-pass on GNU cp 9.11)")
    return 0


# ------------------------------------------------------------------------ judge

def cmd_judge(args) -> int:
    run = depth_module()
    frozen = load(args.frozen)
    directory = Path(args.dir).resolve()
    programs = [p for p in run.PROGRAMS if (directory / p).is_file()]
    if not programs:
        print(f"no {' or '.join(run.PROGRAMS)} in {directory}", file=sys.stderr)
        return 2
    report, bad = {}, 0
    for program in programs:
        implemented = run.IMPLEMENTED[program]
        counts = {"pass": 0, "fail": 0, "skip": 0}
        rows = []
        for kind in ("public", "heldout"):
            for case in frozen.get(kind, []):
                if "expected_tree" not in case:
                    print(f"{case['name']}: not frozen", file=sys.stderr)
                    return 2
                if not run.selected(case, implemented):
                    status, detail = "skip", "out of scope"
                else:
                    status, detail = run.judge(case, directory / program)
                    status = "pass" if status == "pass" else "fail"
                counts[status] += 1
                rows.append({"name": case["name"], "kind": kind, "status": status, "detail": detail})
                if status != "skip" or args.verbose:
                    print(f"{program:5} {status:4} {case['name']}" + (f"  {detail}" if status == "fail" else ""))
        bad += counts["fail"]
        print(f"{program}: {counts['pass']} pass, {counts['fail']} fail, {counts['skip']} out of scope")
        report[program] = {"counts": counts, "cases": rows}
    if args.json:
        Path(args.json).write_text(json.dumps(report, indent=1))
    return 1 if bad else 0


# ------------------------------------------------------------------------ merge

def cmd_merge(args) -> int:
    out = Path(args.out)
    if out.resolve() == INPUTS.resolve() and not args.in_place:
        print("refusing to overwrite gen/inputs.json.gz without --in-place", file=sys.stderr)
        return 2
    merged = load(INPUTS)
    for path in args.fragments:
        fragment = load(path)
        problems = check(fragment, merged, agent_visible_files())
        if problems:
            for problem in problems:
                print(f"ERROR {path}: {problem}")
            return 1
        for kind in ("public", "heldout"):
            for case in fragment.get(kind, []):
                case = copy.deepcopy(case)
                case["linux_freeze_pending"] = True
                merged[kind].append(case)
        print(f"merged {path}: +{len(fragment.get('public', []))} public, "
              f"+{len(fragment.get('heldout', []))} held-out")
    # Whole-corpus re-check: names, content duplicates, isolation across fragments.
    names = [c["name"] for c in all_cases(merged)]
    if len(names) != len(set(names)):
        print("ERROR duplicate names after merge")
        return 1
    # Each fragment above was checked against the public cases merged BEFORE it, so an
    # earlier fragment's held-out value could still reappear in a later fragment's public
    # case; check every held-out case against the complete public corpus.
    problems = isolation_problems(merged["public"], merged["heldout"], merged["heldout"],
                                  agent_visible_files())
    if problems:
        for problem in problems:
            print(f"ERROR merged corpus: {problem}")
        return 1
    out.write_bytes(gzip.compress(render(merged), mtime=0))
    print(f"wrote {out}: {len(merged['public'])} public + {len(merged['heldout'])} held-out")
    return 0


def cmd_isolation(args) -> int:
    """Frozen corpora: no held-out value (including frozen stderr/stdout) in any public case."""
    def cases_of(path):
        data = Path(path).read_bytes()
        return json.loads(gzip.decompress(data) if path.endswith(".gz") else data)["cases"]
    public, heldout = cases_of(args.public), cases_of(args.heldout)
    problems = isolation_problems(public, heldout, heldout,
                                  agent_visible_files() + [REPO / "coreutils/cp/testcases/visible/run"])
    for problem in problems:
        print(f"ERROR {problem}")
    print(f"{len(public)} public, {len(heldout)} held-out frozen cases; {len(problems)} problem(s)")
    return 1 if problems else 0


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("check")
    p.add_argument("fragment")
    p.add_argument("--standalone", action="store_true", help="do not check against gen/inputs.json.gz")
    p = sub.add_parser("freeze")
    p.add_argument("fragment")
    p.add_argument("out")
    p = sub.add_parser("judge")
    p.add_argument("frozen")
    p.add_argument("dir")
    p.add_argument("--json")
    p.add_argument("--verbose", action="store_true")
    p = sub.add_parser("merge")
    p.add_argument("out")
    p.add_argument("fragments", nargs="+")
    p.add_argument("--in-place", action="store_true")
    p = sub.add_parser("isolation")
    p.add_argument("public", help="frozen public corpus, e.g. coreutils/cp/testcases/visible/cases.json.gz")
    p.add_argument("heldout", help="frozen held-out corpus, e.g. coreutils/cp/testcases/hidden/cases.json.gz")
    args = parser.parse_args(argv)
    return {"check": cmd_check, "freeze": cmd_freeze, "judge": cmd_judge, "merge": cmd_merge,
            "isolation": cmd_isolation}[args.command](args)


if __name__ == "__main__":
    raise SystemExit(main())
