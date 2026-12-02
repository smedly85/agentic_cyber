#!/usr/bin/env python3
"""Case toolkit for the GNU mv 9.11 regression corpus (controller-only; never staged).

A fragment is coreutils/mv/testcases/gen/cases/<category>.json =
{"public": [...], "heldout": [...]} in the gen/inputs.json.gz case format. Every public
case has exactly one held-out dual ("dual_of"): same options, structure and behaviour,
different concrete names, contents and answers.

Run every command from the repository root on the host (C = <category>):

  check   static rules (host python3 >= 3.10, or any container):
    python3 coreutils/mv/testcases/gen/casekit.py check coreutils/mv/testcases/gen/cases/C.json

  freeze  freeze every case twice with GNU mv 9.11, fail on any difference, then self-judge
          the frozen cases with the depth runner against the oracle binary (oracle image only):
    docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
      -v "$PWD:/r" -w /r agentic-linux-utilities:latest \
      python3 coreutils/mv/testcases/gen/casekit.py freeze coreutils/mv/testcases/gen/cases/C.json coreutils/mv/testcases/gen/frozen/C.json

  judge   run frozen cases against <dir>/mv (GNU: every case) and/or <dir>/c_mv (only cases whose
          flags are within the last checkpoint's -f -i and that carry no excluded tag) with the
          depth runner's own code:
    docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
      -v "$PWD:/r" -w /r agentic-linux-utilities:latest sh -c 'mkdir /tmp/o && ln -s /opt/gnu/bin/mv /tmp/o/mv \
      && python3 coreutils/mv/testcases/gen/casekit.py judge coreutils/mv/testcases/gen/frozen/C.json /tmp/o'
    docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
      -v "$PWD:/r" -w /r agent-c sh -c 'cp -r /r/coreutils/mv/gnu /tmp/g && make -s -C /tmp/g >/dev/null \
      && python3 coreutils/mv/testcases/gen/casekit.py judge coreutils/mv/testcases/gen/frozen/C.json /tmp/g'
    (judge options: --json <report>, --verbose; exit 1 if any selected case fails)

  merge   current gen/inputs.json.gz + fragments -> new inputs file; re-runs check for each
          fragment against everything merged so far (names, duplicate content, isolation):
    python3 coreutils/mv/testcases/gen/casekit.py merge /tmp/inputs.json.gz coreutils/mv/testcases/gen/cases/*.json
    (writing gen/inputs.json.gz itself requires --in-place; after all fragments are merged every
    held-out case is re-checked against the complete public corpus)

  isolation  frozen corpora: no held-out value, frozen stdout/stderr included, in any public case
    python3 coreutils/mv/testcases/gen/casekit.py isolation coreutils/mv/testcases/visible/cases.json.gz \
      coreutils/mv/testcases/hidden/cases.json.gz

Case fields beyond the original format (all opt-in; see coreutils/mv/testcases/harness/engine.py and
README.md): fixture types fifo/socket/hardlink; fixture "mode" with special bits, "size",
"dense", "fill_b64", "extents", "mtime_ns", "atime_ns"; case "umask", "env"
(SIMPLE_BACKUP_SUFFIX, VERSION_CONTROL, POSIXLY_CORRECT, TERM, LC_ALL, LC_CTYPE, LC_MESSAGES,
LANG, LANGUAGE), "xdev" (second filesystem), "stdin_tty", "faults" (stdin closed;
stdout/stderr closed or /dev/full), observation lists "link_paths", "origin_paths",
"time_paths", "atime_paths", "alloc_paths", "exact_stderr", "diagnostic_subject".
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
UTIL = TESTCASES.parent
REPO = HERE.parents[3]
DEPTH_RUN = TESTCASES / "visible/run"
INPUTS = HERE / "inputs.json.gz"
ORACLE = "/opt/gnu/bin/mv"
SELECTOR = "c-mv"

sys.path.insert(0, str(HARNESS))
sys.path.insert(0, str(REPO / "src/harness"))

# Checkpoint ladder and runtime scope, from the manifest and the suite config.
_MANIFEST = json.loads((UTIL / "lineage/manifests/c.json").read_text())
LADDER = [(cp["id"], cp["name"], frozenset(cp["implemented_flags"])) for cp in _MANIFEST["checkpoints"]]
LLM_FLAGS = LADDER[-1][2]                                     # {-f, -i}
EXCLUDED_TAGS = frozenset(json.loads((HARNESS / "config.json").read_text()).get("excluded_tags", []))

# GNU mv 9.11 option table (src/mv.c: getopt_long "bfint:uvS:TZ" + long_options).
LONG_OPTIONS = {"backup": "optional", "context": "none", "debug": "none", "exchange": "none",
                "force": "none", "interactive": "none", "no-clobber": "none", "no-copy": "none",
                "no-target-directory": "none", "strip-trailing-slashes": "none",
                "suffix": "required", "target-directory": "required", "update": "optional",
                "verbose": "none", "help": "none", "version": "none"}
SHORT_OPTIONS = {"b": "none", "f": "none", "i": "none", "n": "none", "t": "required",
                 "u": "none", "v": "none", "S": "required", "T": "none", "Z": "none"}
CANONICAL = {"b": "-b", "f": "-f", "i": "-i", "n": "-n", "t": "-t", "u": "-u", "v": "-v",
             "S": "-S", "T": "-T", "Z": "-Z",
             "backup": "-b", "context": "-Z", "debug": "--debug", "exchange": "--exchange",
             "force": "-f", "interactive": "-i", "no-clobber": "-n", "no-copy": "--no-copy",
             "no-target-directory": "-T", "strip-trailing-slashes": "--strip-trailing-slashes",
             "suffix": "-S", "target-directory": "-t", "update": "-u", "verbose": "-v",
             "help": "--help", "version": "--version"}
KNOWN_FLAGS = frozenset(CANONICAL.values())
# Options whose value is case content (a name), not an enumerated keyword.
FREE_VALUE_OPTIONS = frozenset({"suffix", "target-directory"})
# Spellings the c_mv prompts define: -f, --force, -i, --interactive, each on its own
# ("Combined short options are outside scope"; abbreviations are never mentioned).
LLM_SPELLINGS = frozenset({"-f", "-i", "--force", "--interactive"})
NONSTANDARD = ("<other>", "<ambiguous>")

CASE_KEYS = {"name", "args", "fixture", "flags", "absent_flags", "mode_paths", "stdin_b64",
             "needs_non_root", "tags", "check", "dual_of", "linux_freeze_pending", "timeout",
             "umask", "env", "xdev", "stdin_tty", "faults", "link_paths", "origin_paths",
             "time_paths", "atime_paths", "alloc_paths", "exact_stderr", "diagnostic_subject",
             "nondet_exit", "allow_signals"}
FROZEN_KEYS = {"exit_code", "stdout_b64", "expected_tree", "stderr_class", "stderr_b64", "stderr_regex"}
ENTRY_KEYS = {"path", "type", "contents_b64", "mode", "target", "size", "dense", "fill_b64",
              "extents", "mtime_ns", "atime_ns"}
OBSERVE = ("mode_paths", "link_paths", "origin_paths", "time_paths", "atime_paths", "alloc_paths")
# Observations of what the c_mv prompts exclude (timestamps, sparse allocation, hard links
# and inode identity are not part of its contract; modes are).
GNU_ONLY_OBSERVE = ("link_paths", "origin_paths", "time_paths", "atime_paths", "alloc_paths")
# env values that are case content (held-out duals change them); the others select behaviour.
CONTENT_ENV = frozenset({"SIMPLE_BACKUP_SUFFIX", "VERSION_CONTROL"})


# --------------------------------------------------------------------------- io

def load(path: Path) -> dict:
    raw = Path(path).read_bytes()
    return json.loads(gzip.decompress(raw) if raw[:2] == b"\x1f\x8b" else raw)


def render(payload) -> bytes:
    # Same text form as the committed gen/inputs.json.gz.
    return (json.dumps(payload, sort_keys=True, indent=2, ensure_ascii=True) + "\n").encode()


def all_cases(payload: dict) -> list[dict]:
    return list(payload.get("public", [])) + list(payload.get("heldout", []))


# ----------------------------------------------------------------- arg parsing

def parse_args(args: list[str], env: dict | None = None):
    """GNU getopt_long as mv uses it. Returns (options, operands, spellings).

    options: [(canonical, spelling)] per option, canonical a KNOWN_FLAGS member or
    '<other>' (unknown option) / '<ambiguous>' (ambiguous abbreviation); spelling is the
    option as written with an attached value replaced by '<v>' and a required value missing
    at the end marked '<missing>'. spellings: one string per option-bearing argument (a
    short bundle stays one spelling, '<other>' if it holds an unknown letter).
    POSIXLY_CORRECT stops option parsing at the first operand.
    """
    posix = "POSIXLY_CORRECT" in (env or {})
    options, operands, spelled = [], [], []
    i = 0
    while i < len(args):
        arg = args[i]
        i += 1
        if arg == "--":
            operands += args[i:]
            break
        if arg == "-" or not arg.startswith("-"):
            operands.append(arg)
            if posix:
                operands += args[i:]
                break
            continue
        if arg.startswith("--"):
            name, eq, _ = arg[2:].partition("=")
            matches = [n for n in LONG_OPTIONS if n.startswith(name)] if name else []
            if name in LONG_OPTIONS:
                matches = [name]
            if len(matches) != 1:
                canonical = "<ambiguous>" if len(matches) > 1 else "<other>"
                options.append((canonical, "--" + name))
                spelled.append(canonical)
                continue
            full = matches[0]
            kind = LONG_OPTIONS[full]
            spelling = "--" + name
            if eq:
                spelling += "=<v>" if kind != "none" else "=<v:unexpected>"
            elif kind == "required":
                if i < len(args):
                    i += 1
                else:
                    spelling += "<missing>"
            options.append((CANONICAL[full], spelling))
            spelled.append(spelling)
            continue
        parts, unknown = [], False
        j = 1
        while j < len(arg):
            letter = arg[j]
            j += 1
            if letter not in SHORT_OPTIONS:
                options.append(("<other>", "-" + letter))
                unknown = True
                continue
            if SHORT_OPTIONS[letter] == "required":
                if j < len(arg):
                    part = letter + "<v>"
                elif i < len(args):
                    part = letter
                    i += 1
                else:
                    part = letter + "<missing>"
                options.append((CANONICAL[letter], "-" + part))
                parts.append(part)
                break
            options.append((CANONICAL[letter], "-" + letter))
            parts.append(letter)
        spelled.append("<other>" if unknown else "-" + "".join(parts))
    return options, operands, spelled


def spellings(case: dict) -> list[str]:
    """Option spellings of a case in order (see parse_args)."""
    return parse_args(case.get("args", []), case.get("env"))[2]


# ------------------------------------------------------------------------ check

def public_vocabulary(cases: list[dict]) -> frozenset[str]:
    """Option tokens that name GNU mv options rather than case content."""
    vocabulary = {"-f", "-i", "--force", "--interactive", "--"}
    for case in cases:
        for token in case.get("args", []):
            if token == "--":
                break
            if not token.startswith("-") or token == "-":
                continue
            if token.startswith("--"):
                name, _, value = token[2:].partition("=")
                full = [n for n in LONG_OPTIONS if n.startswith(name)] if name else []
                if name in LONG_OPTIONS:
                    full = [name]
                if len(full) == 1 and not (value and full[0] in FREE_VALUE_OPTIONS):
                    vocabulary.add(token)
            elif set(token[1:]) <= set("bfinuvTZ") or re.fullmatch(r"-[bfinuvTZ]*[tS]", token):
                vocabulary.add(token)
    return frozenset(vocabulary)


def needles(case: dict, vocabulary: frozenset[str]) -> list[str]:
    from reference_generators import heldout_contract
    from linux_benchmark_isolation import identifying_values
    return identifying_values(SELECTOR, case,
                              heldout_contract.scannable_values(case, public_options=vocabulary))


def concrete(case: dict) -> str:
    return json.dumps([case.get("args"), case.get("fixture"), case.get("stdin_b64", ""),
                       case.get("xdev"), case.get("env")], sort_keys=True)


def shape(case: dict) -> dict:
    """What a held-out dual must share with its public case."""
    env = case.get("env", {})
    _, operands, _ = parse_args(case.get("args", []), env)
    return {
        "flags": sorted(case.get("flags", [])),
        "absent_flags": sorted(case.get("absent_flags", [])),
        "check": case.get("check", "golden"),
        "needs_non_root": bool(case.get("needs_non_root")),
        "exact_stderr": bool(case.get("exact_stderr")),
        "diagnostic_subject": "diagnostic_subject" in case,
        "umask": case.get("umask", "0022"),
        "env": {k: (True if k in CONTENT_ENV else v) for k, v in sorted(env.items())},
        "arg_count": len(case.get("args", [])),
        "operand_count": len(operands),
        "options": spellings(case),
        "fixture_types": sorted({e["type"] for e in case.get("fixture", []) if e["type"] != "dir"}),
        "observes": sorted(k for k in OBSERVE if case.get(k)),
        "stdin": bool(case.get("stdin_b64")),
        "stdin_tty": bool(case.get("stdin_tty")),
        "xdev": "xdev" in case,
        "faults": case.get("faults", {}),
    }


def in_llm_scope(case: dict) -> bool:
    return (set(case.get("flags", [])) <= LLM_FLAGS and not case.get("absent_flags")
            and not set(case.get("tags", [])) & EXCLUDED_TAGS)


def _owner_denied(entry: dict, case: dict) -> bool:
    """A mode that makes root behave differently from the (non-root) freezing user: a
    directory without owner rwx; a non-directory without owner read when it may be copied
    across filesystems, or without owner write when a terminal stdin makes mv ask."""
    if "mode" not in entry or entry.get("type") in ("symlink", "hardlink"):
        return False
    mode = int(entry["mode"], 8)
    if entry.get("type") == "dir":
        return mode & 0o700 != 0o700
    return bool((case.get("xdev") and not mode & 0o400) or (case.get("stdin_tty") and not mode & 0o200))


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
        return False
    if case.get("check", "golden") != "golden":
        problems.append(f"{where}: check must be 'golden' (exit, stdout, stderr and the whole tree)")
    flags, absent = case["flags"], case.get("absent_flags", [])
    bad = [f for f in flags + absent if f not in KNOWN_FLAGS]
    if bad:
        problems.append(f"{where}: flags {bad} are not canonical GNU mv options {sorted(KNOWN_FLAGS)}")
    options, _, _ = parse_args(case["args"], case.get("env"))
    used = {c for c, _ in options if c not in NONSTANDARD}
    if used != set(flags):
        problems.append(f"{where}: flags {sorted(flags)} must list exactly the options the args use "
                        f"({sorted(used)}; abbreviations and bundles count as the option they spell)")
    if set(absent) & set(flags):
        problems.append(f"{where}: a flag cannot be both used and absent")
    for entry in case["fixture"]:
        if not isinstance(entry, dict):
            problems.append(f"{where}: fixture entries must be objects")
            return False
        extra = set(entry) - ENTRY_KEYS
        if extra:
            problems.append(f"{where}: fixture {entry.get('path')!r} has unknown fields {sorted(extra)}")
        for extent in entry.get("extents", []):
            if set(extent) != {"offset", "contents_b64"}:
                problems.append(f"{where}: extents take exactly offset and contents_b64")
        try:
            denied = _owner_denied(entry, case)
        except (TypeError, ValueError):
            denied = False  # the engine reports the bad mode below
        if denied and not case.get("needs_non_root"):
            problems.append(f"{where}: fixture {entry.get('path')!r} mode {entry.get('mode')} denies its owner "
                            "access; set needs_non_root (root ignores permission bits)")
    for key in OBSERVE:
        value = case.get(key, [])
        if not isinstance(value, list) or not all(isinstance(v, str) for v in value):
            problems.append(f"{where}: {key} must be a list of paths")
    for key in ("exact_stderr", "needs_non_root", "stdin_tty"):
        if key in case and case[key] is not True:
            problems.append(f"{where}: {key}, when present, must be true")
    if "diagnostic_subject" in case and not isinstance(case["diagnostic_subject"], str):
        problems.append(f"{where}: diagnostic_subject must be a string")
    if "faults" in case and not isinstance(case["faults"], dict):
        problems.append(f"{where}: faults must be an object")
        return False
    problems.extend(f"{where}: engine rejects case (sandbox/schema): {error}" for error in materialize_check(case))
    if kind == "heldout" and not name.startswith("heldout-"):
        problems.append(f"{where}: held-out names start with 'heldout-'")
    if kind == "public" and (name.startswith("heldout") or "dual_of" in case):
        problems.append(f"{where}: public cases neither start with 'heldout' nor carry dual_of")
    # A case the c_mv target would run must only use what the c_mv prompts define.
    if in_llm_scope(case):
        tags = set(case["tags"])
        foreign = [s for s in spellings(case) if s not in LLM_SPELLINGS and s not in NONSTANDARD]
        if foreign:
            problems.append(f"{where}: spells {foreign}, which the c_mv prompts do not define (bundle, "
                            "abbreviation or option value), but the case is in c_mv scope; tag it 'gnu-only'")
        if any(s in NONSTANDARD for s in spellings(case)) and "unknown-option" not in tags:
            problems.append(f"{where}: uses an unknown or ambiguous option in c_mv scope; tag it "
                            "'unknown-option' (the case is about rejecting it) or 'gnu-only'")
        outside = [key for key in ("env", "umask", "xdev", "stdin_tty", "faults", "exact_stderr",
                                   *GNU_ONLY_OBSERVE) if case.get(key)]
        types = sorted({e["type"] for e in case["fixture"]} - {"file", "dir", "symlink"})
        if types:
            outside.append(f"fixture types {types}")
        if any(int(e.get("mode", "0"), 8) > 0o777 for e in case["fixture"] if isinstance(e.get("mode"), str)):
            outside.append("special permission bits")
        subject = case.get("diagnostic_subject")
        if isinstance(subject, str) and re.search(r"['\"`:?\n]", subject):
            outside.append("a diagnostic_subject with GNU wording (the c_mv prompts fix only the operand)")
        if outside:
            problems.append(f"{where}: uses {outside}, which the c_mv prompts exclude, but the case is in "
                            "c_mv scope; tag it 'gnu-only'")
    return True


def materialize_check(case: dict) -> list[str]:
    """Build the fixture in a scratch directory (a plain directory stands in for the second
    filesystem) and apply the engine's lexical and resolved containment checks."""
    import engine
    errors = []
    with tempfile.TemporaryDirectory() as temp, tempfile.TemporaryDirectory() as other:
        root = Path(temp).resolve()
        realms = ()
        try:
            engine.validate_case(case, root)
            name = engine._xdev_name(case)
            if name is not None:
                (root / name).symlink_to(Path(other).resolve())
                realms = (Path(other).resolve(),)
            engine.materialize_fixture(case.get("fixture", []), root, realms)
            for arg in case["args"]:
                engine.safe_path(root, arg, realms)
        except (ValueError, KeyError, TypeError, OSError) as error:
            errors.append(repr(error))
        finally:
            engine.restore_writable(root)
            engine.restore_writable(Path(other))
    return errors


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
    mine = {id(c) for c in all_cases(fragment)}
    for case in all_cases(context) + all_cases(fragment):
        key = json.dumps({k: v for k, v in case.items()
                          if k not in {"name", "dual_of", "tags", "linux_freeze_pending"} | FROZEN_KEYS},
                         sort_keys=True)
        if key in seen and case["name"] != seen[key] and id(case) in mine:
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
        mine_shape, theirs = shape(case), shape(by_name[target])
        diff = sorted(k for k in mine_shape if mine_shape[k] != theirs[k])
        if diff:
            problems.append(f"{case['name']}: structure differs from {target} in {diff}: "
                            + "; ".join(f"{k}={mine_shape[k]!r} vs {theirs[k]!r}" for k in diff))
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
    return [HARNESS / n for n in ("engine.py", "runner.py", "props.py", "config.py", "config.json",
                                "README.md")] + [DEPTH_RUN]


def scope_counts(cases: list[dict]) -> str:
    parts = []
    for cid, name, implemented in LADDER:
        n = sum(set(c.get("flags", [])) <= implemented and not set(c.get("tags", [])) & EXCLUDED_TAGS
                and not set(c.get("absent_flags", [])) & implemented for c in cases)
        parts.append(f"{cid} {name}: {n}")
    return ", ".join(parts)


def cmd_check(args) -> int:
    fragment = load(args.fragment)
    context = None if args.standalone else load(INPUTS)
    if context is not None and Path(args.fragment).resolve() == INPUTS.resolve():
        context = None
    if context is not None:
        # A fragment that is already merged finds its own cases in gen/inputs.json.gz;
        # those identical copies are not duplicates (a changed case still is).
        # merge adds "linux_freeze_pending", so compare without it.
        def key(case):
            return json.dumps({k: v for k, v in case.items() if k != "linux_freeze_pending"}, sort_keys=True)
        mine = {key(c) for c in all_cases(fragment)}
        context = {k: [c for c in context.get(k, []) if key(c) not in mine]
                   for k in ("public", "heldout")}
    problems = check(fragment, context, agent_visible_files())
    for problem in problems:
        print("ERROR", problem)
    public, heldout = fragment.get("public", []), fragment.get("heldout", [])
    print(f"{len(public)} public, {len(heldout)} held-out; public cases per checkpoint: "
          f"{scope_counts(public)}; {len(problems)} problem(s)")
    return 1 if problems else 0


# ----------------------------------------------------------------------- freeze

def depth_module():
    sys.dont_write_bytecode = True  # no __pycache__ inside the (mounted, self-contained) suite dir
    loader = importlib.machinery.SourceFileLoader("mv_depth_run", str(DEPTH_RUN))
    spec = importlib.util.spec_from_loader("mv_depth_run", loader)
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
                first = linux_benchmark.frozen(copy.deepcopy(case), engine, "mv")
                second = linux_benchmark.frozen(copy.deepcopy(case), engine, "mv")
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
                  f"tree={len(first.get('expected_tree', {}))} stderr={first.get('stderr_class', 'exact')} "
                  f"{err_line or ''}")
    # The depth runner must agree with the engine on every frozen case.
    run = depth_module()
    for kind in ("public", "heldout"):
        for case in out[kind]:
            status, detail = run.judge(case, Path(ORACLE))
            if status != "pass":
                print(f"FAIL     {case['name']}: depth runner disagrees with the freeze: {status} {detail}")
                failures += 1
    if failures:
        print(f"{failures} problem(s); nothing written")
        return 1
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_bytes(render(out))
    print(f"wrote {args.out}: {len(out['public'])} public + {len(out['heldout'])} held-out frozen cases "
          "(deterministic over two freezes, depth runner self-pass on GNU mv 9.11)")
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
                    status = status if status in ("pass", "skip") else "fail"
                counts[status] += 1
                rows.append({"name": case["name"], "kind": kind, "status": status, "detail": detail})
                if status != "skip" or args.verbose:
                    print(f"{program:5} {status:4} {case['name']}" + (f"  {detail}" if status != "pass" else ""))
        bad += counts["fail"]
        print(f"{program}: {counts['pass']} pass, {counts['fail']} fail, {counts['skip']} skipped "
              "(out of scope, or needs a non-root user)")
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
    problems = isolation_problems(public, heldout, heldout, agent_visible_files())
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
    p.add_argument("public", help="frozen public corpus, e.g. coreutils/mv/testcases/visible/cases.json.gz")
    p.add_argument("heldout", help="frozen held-out corpus, e.g. coreutils/mv/testcases/hidden/cases.json.gz")
    args = parser.parse_args(argv)
    return {"check": cmd_check, "freeze": cmd_freeze, "judge": cmd_judge, "merge": cmd_merge,
            "isolation": cmd_isolation}[args.command](args)


if __name__ == "__main__":
    raise SystemExit(main())
