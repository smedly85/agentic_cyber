#!/usr/bin/env python3
"""Case toolkit for the GNU grep 3.12 regression corpus (controller-only; never staged).

A fragment is coreutils/grep/testcases/gen/cases/<category>.json =
{"public": [...], "heldout": [...]} in the gen/inputs.json.gz case format. Every public
case has exactly one held-out dual ("dual_of"): same options, structure and behaviour,
different concrete names, contents and answers. Fragment cases are full-grep cases
("mode": "direct"): GNU grep runs with their args exactly as written (no bounded adapter).

Run every command from the repository root on the host (C = <category>):

  check   static rules (host python3 >= 3.10, or any container):
    python3 coreutils/grep/testcases/gen/casekit.py check coreutils/grep/testcases/gen/cases/C.json

  freeze  freeze every case twice with GNU grep 3.12, fail on any difference, again with
          the fixture created in reverse order (output that follows directory order must be
          declared "unordered"), check that a case within the c_grep checkpoints gives what
          the bounded adapter gives, then self-judge the frozen cases with the depth runner
          against the oracle binary (oracle image only):
    docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
      -v "$PWD:/r" -w /r agentic-grep-oracle:latest \
      python3 coreutils/grep/testcases/gen/casekit.py freeze coreutils/grep/testcases/gen/cases/C.json coreutils/grep/testcases/gen/frozen/C.json

  judge   run frozen cases against <dir>/grep (GNU: every case) and/or <dir>/c_grep (only cases
          whose flags are within the last checkpoint's -H -h -r -i and that carry no excluded
          tag) with the depth runner's own code:
    docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
      -v "$PWD:/r" -w /r agentic-grep-oracle:latest sh -c 'mkdir /tmp/o && ln -s /opt/gnu/bin/grep /tmp/o/grep \
      && python3 coreutils/grep/testcases/gen/casekit.py judge coreutils/grep/testcases/gen/frozen/C.json /tmp/o'
    docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
      -v "$PWD:/r" -w /r agent-c sh -c 'cp -r /r/coreutils/grep/gnu /tmp/g && make -s -C /tmp/g >/dev/null \
      && python3 coreutils/grep/testcases/gen/casekit.py judge coreutils/grep/testcases/gen/frozen/C.json /tmp/g'
    (judge options: --json <report>, --verbose; exit 1 if any selected case fails)

  merge   current gen/inputs.json.gz + fragments -> new inputs file; re-runs check for each
          fragment against everything merged so far (names, duplicate content, isolation):
    python3 coreutils/grep/testcases/gen/casekit.py merge /tmp/inputs.json.gz coreutils/grep/testcases/gen/cases/*.json
    (writing gen/inputs.json.gz itself requires --in-place; after all fragments are merged every
    held-out case is re-checked against the complete public corpus)

  isolation  frozen corpora: no held-out value, frozen stdout/stderr included, in any public case
    python3 coreutils/grep/testcases/gen/casekit.py isolation coreutils/grep/testcases/visible/cases.json.gz \
      coreutils/grep/testcases/hidden/cases.json.gz

Case fields are documented in coreutils/grep/testcases/harness/README.md and engine.py.
"""
from __future__ import annotations

import argparse
import base64
import binascii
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
CASES_DIR = HERE / "cases"
DEPTH_RUN = TESTCASES / "visible/run"
INPUTS = HERE / "inputs.json.gz"
ORACLE = "/opt/gnu/bin/grep"
ORACLE_IMAGE = "agentic-grep-oracle:latest"
SELECTOR = "c-grep"

sys.path.insert(0, str(HARNESS))
sys.path.insert(0, str(REPO / "src/harness"))
import engine  # noqa: E402  (the suite's own engine: argument grammar, fixture, sandbox)

# Checkpoint ladder and runtime scope, from the manifest and the suite config.
_MANIFEST = json.loads((UTIL / "lineage/manifests/c.json").read_text())
LADDER = [(cp["id"], cp["name"], frozenset(cp["implemented_flags"])) for cp in _MANIFEST["checkpoints"]]
LLM_FLAGS = LADDER[-1][2]                                     # {-H, -h, -r, -i}
EXCLUDED_TAGS = frozenset(json.loads((HARNESS / "config.json").read_text()).get("excluded_tags", []))

# GNU grep 3.12 option vocabulary (getopt_long; see engine.SHORT_SPEC / LONG_SPEC).
KNOWN_FLAGS = frozenset({"-" + c for c in engine.SHORT_KINDS if not c.isdigit()} | {"-NUM"}
                        | {engine.canonical_long(key) for _, key in engine.LONG_SPEC.values()})
# Options whose value is case content (patterns, files, globs, numbers, labels) rather
# than an enumerated keyword.
FREE_VALUE_KEYS = frozenset({"-e", "-f", "-A", "-B", "-C", "-m", "exclude", "exclude-from",
                             "exclude-dir", "include", "label", "group-separator"})
FREE_VALUE_SHORT = frozenset("efABCm")
# Spellings the c_grep prompts define (the bounded grammar): bundles of -H -h -r -i and
# the four long names written out in full.
LLM_LONG = frozenset({"--with-filename", "--no-filename", "--recursive", "--ignore-case"})
NONSTANDARD = ("<other>", "<ambiguous>")

CASE_KEYS = {"name", "args", "fixture", "flags", "absent_flags", "tags", "check", "dual_of",
             "linux_freeze_pending", "timeout", "schema", "mode", "env", "cwd", "stdin_b64",
             "stdin_chunks", "stdin_modes", "stdin_path", "stdout_path", "stdout_append", "faults",
             "needs_non_root", "unordered", "exact_stderr", "diagnostic_subject", "digest_stdout",
             "allow_signals", "nondet_exit"}
FROZEN_KEYS = {"exit_code", "stdout_b64", "stderr_class", "stderr_b64", "stderr_regex",
               "stdout_sha256", "stdout_size"}
ENTRY_KEYS = {"path", "type", "contents_b64", "chunks", "mode", "target"}
OUTPUT_KEYS = ("stdout_b64", "stdout_sha256", "stderr_b64", "stderr_regex")
LOCALE_KEYS = ("LC_ALL", "LC_CTYPE", "LC_COLLATE", "LC_MESSAGES", "LANG", "LANGUAGE", "POSIXLY_CORRECT")


# --------------------------------------------------------------------------- io

def load(path: Path) -> dict:
    raw = Path(path).read_bytes()
    return json.loads(gzip.decompress(raw) if raw[:2] == b"\x1f\x8b" else raw)


def render(payload) -> bytes:
    # Same text form as the committed gen/inputs.json.gz.
    return (json.dumps(payload, sort_keys=True, indent=2, ensure_ascii=True) + "\n").encode()


def all_cases(payload: dict) -> list[dict]:
    return list(payload.get("public", [])) + list(payload.get("heldout", []))


def parse_args(args: list[str], env: dict | None = None):
    return engine.parse_grep_args(args, env)


def spellings(case: dict) -> list[str]:
    """Option spellings of a case in order (see engine.parse_grep_args)."""
    return parse_args(case.get("args", []), case.get("env"))[2]


def used_flags(case: dict) -> set[str]:
    options, _, _ = parse_args(case.get("args", []), case.get("env"))
    return {c for c, _, _ in options if c not in NONSTANDARD}


# ------------------------------------------------------------------------ check

def public_vocabulary(cases: list[dict]) -> frozenset[str]:
    """Option tokens that name GNU grep options rather than case content."""
    vocabulary = {"--"} | {"-" + c for c in engine.SHORT_KINDS if not c.isdigit()}
    vocabulary |= {"--" + name for name in engine.LONG_SPEC}
    for case in cases:
        for token in case.get("args", []):
            if token == "--":
                break
            if not token.startswith("-") or token == "-":
                continue
            if token.startswith("--"):
                name, eq, value = token[2:].partition("=")
                full = [name] if name in engine.LONG_SPEC else \
                    [n for n in engine.LONG_SPEC if name and n.startswith(name)]
                if len({engine.LONG_SPEC[n] for n in full}) == 1 and \
                        not (eq and engine.LONG_SPEC[full[0]][1] in FREE_VALUE_KEYS):
                    vocabulary.add(token)
                continue
            body = token[1:]
            letters = []
            for index, letter in enumerate(body):
                letters.append(letter)
                if engine.SHORT_KINDS.get(letter) == "required":
                    if index + 1 < len(body) and letter in FREE_VALUE_SHORT:
                        letters = None
                    break
            if letters is not None and all(c in engine.SHORT_KINDS for c in letters):
                vocabulary.add(token)
    return frozenset(vocabulary)


def needles(case: dict, vocabulary: frozenset[str]) -> list[str]:
    from reference_generators import heldout_contract
    from linux_benchmark_isolation import identifying_values
    return identifying_values(SELECTOR, case,
                              heldout_contract.scannable_values(case, public_options=vocabulary))


def concrete(case: dict) -> str:
    return json.dumps([case.get("args"), case.get("fixture"), case.get("cwd"), case.get("stdin_b64"),
                       case.get("stdin_chunks"), case.get("stdin_path"), case.get("stdout_path"),
                       case.get("env")], sort_keys=True)


def stdin_kind(case: dict) -> str:
    if case.get("stdin_path"):
        return "path"
    if "stdin_b64" in case or "stdin_chunks" in case:
        return "bytes"
    return "none"


def shape(case: dict) -> dict:
    """What a held-out dual must share with its public case."""
    _, operands, _ = parse_args(case.get("args", []), case.get("env"))
    env = case.get("env") or {}
    return {
        "mode": case.get("mode"),
        "flags": sorted(case.get("flags", [])),
        "absent_flags": sorted(case.get("absent_flags", [])),
        "check": case.get("check", "golden"),
        "needs_non_root": bool(case.get("needs_non_root")),
        "exact_stderr": bool(case.get("exact_stderr")),
        "diagnostic_subject": "diagnostic_subject" in case,
        "digest_stdout": bool(case.get("digest_stdout")),
        "env_keys": sorted(env),
        "env_locale": {k: env[k] for k in LOCALE_KEYS if k in env},
        "arg_count": len(case.get("args", [])),
        "operand_count": len(operands),
        "options": spellings(case),
        "fixture_types": sorted({e["type"] for e in case.get("fixture") or [] if e["type"] != "dir"}),
        "fixture_modes": sorted({e["mode"] for e in case.get("fixture") or [] if "mode" in e}),
        "faults": case.get("faults") or {},
        "cwd": "cwd" in case,
        "stdin": stdin_kind(case),
        "stdin_modes": case.get("stdin_modes"),
        "stdout_path": "stdout_path" in case,
        "stdout_append": bool(case.get("stdout_append")),
        "unordered": sorted(case.get("unordered") or []),
    }


def in_llm_scope(case: dict) -> bool:
    return (set(case.get("flags", [])) <= LLM_FLAGS and not case.get("absent_flags")
            and not set(case.get("tags", [])) & EXCLUDED_TAGS)


def bounded_spelling(spelling: str) -> bool:
    return spelling in LLM_LONG or re.fullmatch(r"-[Hhri]+", spelling) is not None


def _chunks_ok(value) -> bool:
    if not isinstance(value, list):
        return False
    for item in value:
        if not (isinstance(item, list) and len(item) == 2 and isinstance(item[0], str)
                and isinstance(item[1], int) and item[1] >= 1):
            return False
        try:
            base64.b64decode(item[0], validate=True)
        except (binascii.Error, ValueError):
            return False
    return True


def check_case(case: dict, kind: str, problems: list[str]) -> bool:
    """Append rule violations; False when the case is too malformed for cross-case rules."""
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
    for key in ("args", "flags", "tags"):
        if not isinstance(case.get(key), list):
            problems.append(f"{where}: {key!r} must be a list")
            return False
    if not isinstance(case.get("fixture", []), list):
        problems.append(f"{where}: 'fixture' must be a list")
        return False
    if not all(isinstance(a, str) for a in case["args"]):
        problems.append(f"{where}: args must be strings")
        return False
    if case.get("mode") != "direct":
        problems.append(f"{where}: new cases are full-grep cases: set \"mode\": \"direct\"")
    if case.get("check", "golden") != "golden":
        problems.append(f"{where}: check must be 'golden' (exit status, stdout and stderr)")
    flags, absent = case["flags"], case.get("absent_flags", [])
    bad = [f for f in flags + absent if f not in KNOWN_FLAGS]
    if bad:
        problems.append(f"{where}: flags {bad} are not canonical GNU grep options {sorted(KNOWN_FLAGS)}")
    used = used_flags(case)
    if used != set(flags):
        problems.append(f"{where}: flags {sorted(flags)} must list exactly the options the args use "
                        f"({sorted(used)}; abbreviations, bundles and long names count as the option "
                        "they spell: a short letter when one exists, else --<long name>, -NUM for digits)")
    if absent:
        problems.append(f"{where}: absent_flags belong to the original checkpoint-rejection cases only")
    env = case.get("env", {})
    if not isinstance(env, dict) or not all(k in engine.ENV_KEYS and (v is None or isinstance(v, str))
                                            for k, v in env.items()):
        problems.append(f"{where}: env must map keys from {sorted(engine.ENV_KEYS)} to strings (null unsets)")
    faults = case.get("faults", {})
    if not isinstance(faults, dict) or any(k not in engine.FAULT_STREAMS or v not in engine.FAULT_STREAMS[k]
                                           for k, v in faults.items()):
        problems.append(f"{where}: faults must be {engine.FAULT_STREAMS}")
    if case.get("stdout_path") and (faults or {}).get("stdout"):
        problems.append(f"{where}: stdout_path and faults.stdout are exclusive")
    if "stdout_append" in case and not case.get("stdout_path"):
        problems.append(f"{where}: stdout_append needs stdout_path")
    if case.get("stdin_path") and ("stdin_b64" in case or "stdin_chunks" in case or "stdin_modes" in case):
        problems.append(f"{where}: stdin_path excludes stdin_b64/stdin_chunks/stdin_modes")
    if "stdin_chunks" in case and not _chunks_ok(case["stdin_chunks"]):
        problems.append(f"{where}: stdin_chunks must be [[base64, count>=1], ...]")
    if "stdin_modes" in case and (not isinstance(case["stdin_modes"], list) or not case["stdin_modes"]
                                  or set(case["stdin_modes"]) - {"pipe", "redirect", "none"}):
        problems.append(f"{where}: stdin_modes must be a non-empty subset of pipe/redirect/none")
    unordered = case.get("unordered", [])
    if not isinstance(unordered, list) or set(unordered) - {"stdout", "stderr"} or not unordered and "unordered" in case:
        problems.append(f"{where}: unordered must be a non-empty subset of ['stdout', 'stderr']")
    for key in ("exact_stderr", "needs_non_root", "digest_stdout", "stdout_append"):
        if key in case and case[key] is not True:
            problems.append(f"{where}: {key}, when present, must be true")
    if "diagnostic_subject" in case and not isinstance(case["diagnostic_subject"], str):
        problems.append(f"{where}: diagnostic_subject must be a string")
    if "timeout" in case and not (isinstance(case["timeout"], (int, float)) and 0 < case["timeout"] <= 120):
        problems.append(f"{where}: timeout must be a number of seconds in (0, 120]")
    paths = set()
    for entry in case.get("fixture", []):
        if not isinstance(entry, dict):
            problems.append(f"{where}: fixture entries must be objects")
            return False
        extra = set(entry) - ENTRY_KEYS
        if extra:
            problems.append(f"{where}: fixture {entry.get('path')!r} has unknown fields {sorted(extra)}")
        if entry.get("type") not in ("file", "dir", "symlink"):
            problems.append(f"{where}: fixture {entry.get('path')!r} type must be file, dir or symlink")
        if entry.get("path") in paths:
            problems.append(f"{where}: fixture path {entry.get('path')!r} listed twice")
        paths.add(entry.get("path"))
        if "chunks" in entry and (entry.get("type") != "file" or not _chunks_ok(entry["chunks"])):
            problems.append(f"{where}: fixture {entry.get('path')!r}: chunks are [[base64, count>=1], ...] on a file")
        if "mode" in entry:
            if entry.get("type") == "symlink" or not re.fullmatch(r"0[0-7]{3}", str(entry["mode"])):
                problems.append(f"{where}: fixture {entry.get('path')!r}: mode is an octal string 0000-0777 "
                                "on a file or directory")
            else:
                mode = int(entry["mode"], 8)
                denied = (mode & 0o500) != 0o500 if entry.get("type") == "dir" else not mode & 0o400
                if denied and not case.get("needs_non_root"):
                    problems.append(f"{where}: fixture {entry.get('path')!r} denies its owner access; "
                                    "set needs_non_root (root ignores permission bits)")
    files = {e.get("path") for e in case.get("fixture", []) if e.get("type") == "file"}
    if case.get("stdin_path") and case["stdin_path"] not in files:
        problems.append(f"{where}: stdin_path must name a fixture file")
    with tempfile.TemporaryDirectory() as temp:
        try:
            root = str(Path(temp).resolve())
            engine.validate_paths(case, root)
            engine.materialize_fixture(case.get("fixture"), root)
            engine.check_resolved(case, root)
        except (ValueError, KeyError, TypeError, OSError, binascii.Error) as error:
            problems.append(f"{where}: engine rejects case (sandbox/schema): {error!r}")
        finally:
            engine.restore_writable(temp)
    if kind == "heldout" and not name.startswith("heldout-"):
        problems.append(f"{where}: held-out names start with 'heldout-'")
    if kind == "public" and (name.startswith("heldout") or "dual_of" in case):
        problems.append(f"{where}: public cases neither start with 'heldout' nor carry dual_of")
    if kind == "heldout" and "heldout" not in case["tags"]:
        problems.append(f"{where}: held-out cases carry the 'heldout' tag")
    # A case the c_grep checkpoints would run must fit the bounded contract exactly (freeze
    # also compares it with the bounded adapter); anything else is tagged gnu-only.
    tags = set(case["tags"])
    if in_llm_scope(case):
        foreign = [s for s in spellings(case) if not bounded_spelling(s) and s not in NONSTANDARD]
        if foreign:
            problems.append(f"{where}: spells {foreign}, which the c_grep prompts do not define "
                            "(abbreviation, '=' value), but the case is in c_grep scope; tag it 'gnu-only'")
        if any(s in NONSTANDARD for s in spellings(case)) and "unknown-option" not in tags:
            problems.append(f"{where}: uses an unknown or ambiguous option in c_grep scope; tag it "
                            "'unknown-option' (the case is about rejecting it) or 'gnu-only'")
        for key in ("env", "faults", "stdin_path", "stdout_path", "unordered", "exact_stderr",
                    "digest_stdout"):
            if case.get(key):
                problems.append(f"{where}: sets {key} in c_grep scope (the bounded contract judges "
                                "stderr by class and runs without these); tag it 'gnu-only'")
    elif "gnu-only" not in tags:
        problems.append(f"{where}: uses options beyond -H -h -r -i; tag it 'gnu-only'")
    if not in_llm_scope(case) and not case.get("exact_stderr") and "diagnostic_subject" not in case:
        problems.append(f"{where}: a gnu-only case freezes stderr exactly: set exact_stderr")
    return True


def dedupe_key(case: dict) -> str:
    # merge adds "linux_freeze_pending" (and possibly "schema"), so compare without them.
    return json.dumps({k: v for k, v in case.items() if k not in ("schema", "linux_freeze_pending")},
                      sort_keys=True)


def check(fragment: dict, context: dict | None, extra_visible: list[Path] = (),
          other_heldout: list[dict] = ()) -> list[str]:
    """Static rules for `fragment`; `context` is the corpus it joins (names, isolation);
    `other_heldout` are other fragments' held-out cases (must not leak into this public side)."""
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
                          if k not in {"name", "dual_of", "tags", "linux_freeze_pending", "schema"} | FROZEN_KEYS},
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
        ours, theirs = shape(case), shape(by_name[target])
        diff = sorted(k for k in ours if ours[k] != theirs[k])
        if diff:
            problems.append(f"{case['name']}: structure differs from {target} in {diff}: "
                            + "; ".join(f"{k}={ours[k]!r} vs {theirs[k]!r}" for k in diff))
        if concrete(case) == concrete(by_name[target]):
            problems.append(f"{case['name']}: same concrete args/fixture/stdin as {target}")
        if [t for t in case.get("tags", []) if t != "heldout"] != by_name[target].get("tags"):
            problems.append(f"{case['name']}: tags (minus 'heldout') differ from {target}")
    for name in by_name:
        if len(duals.get(name, [])) != 1:
            problems.append(f"{name}: has {len(duals.get(name, []))} held-out duals, needs exactly 1")

    # Isolation: no held-out value may appear in any public case or agent-visible file.
    every_public = list(context.get("public", [])) + public
    every_heldout = list(context.get("heldout", [])) + heldout
    problems += isolation_problems(every_public, heldout, every_heldout, extra_visible)
    # ... and no other fragment's held-out value may appear in this fragment's public cases.
    if other_heldout and public:
        problems += [p + " (in this fragment's public cases)" for p in
                     isolation_problems(public, list(other_heldout), every_heldout, (), dual_public=every_public)]
    return problems


def isolation_problems(every_public: list[dict], heldout: list[dict], every_heldout: list[dict],
                       extra_visible=(), dual_public: list[dict] | None = None) -> list[str]:
    """Held-out values (of `heldout`) found in any case of `every_public` or agent-visible file.

    A frozen output that is byte-identical to the dual public case's output (a constant
    GNU message such as --version text) is the behaviour under test, not case content.
    """
    problems: list[str] = []
    vocabulary = public_vocabulary(list(dual_public or every_public) + every_heldout)
    public_by_name = {c["name"]: c for c in (dual_public or every_public)}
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


def fragment_context(path: Path, fragment: dict) -> tuple[dict, list[dict]]:
    """gen/inputs.json.gz plus every other fragment in gen/cases/, without cases identical to
    one already present (a fragment that is already merged is not its own duplicate)."""
    path = Path(path).resolve()
    mine = {dedupe_key(c) for c in all_cases(fragment)}
    context = {"public": [], "heldout": []}
    seen = set(mine)
    other_heldout = []
    sources = []
    if path != INPUTS.resolve():
        sources.append((load(INPUTS), False))
    for other in sorted(CASES_DIR.glob("*.json")):
        if other.resolve() != path:
            sources.append((load(other), True))
    for payload, is_fragment in sources:
        for kind in ("public", "heldout"):
            for case in payload.get(kind, []):
                key = dedupe_key(case)
                if key in seen:
                    continue
                seen.add(key)
                context[kind].append(case)
                if kind == "heldout" and is_fragment:
                    other_heldout.append(case)
    return context, other_heldout


def cmd_check(args) -> int:
    fragment = load(args.fragment)
    if args.standalone:
        context, other_heldout = None, []
    else:
        context, other_heldout = fragment_context(Path(args.fragment), fragment)
    problems = check(fragment, context, agent_visible_files(), other_heldout)
    for problem in problems:
        print("ERROR", problem)
    public, heldout = fragment.get("public", []), fragment.get("heldout", [])
    print(f"{len(public)} public, {len(heldout)} held-out; public cases per checkpoint: "
          f"{scope_counts(public)}; {len(problems)} problem(s)")
    return 1 if problems else 0


# ----------------------------------------------------------------------- freeze

def depth_module():
    sys.dont_write_bytecode = True  # no __pycache__ inside the (mounted, self-contained) suite dir
    loader = importlib.machinery.SourceFileLoader("grep_depth_run", str(DEPTH_RUN))
    spec = importlib.util.spec_from_loader("grep_depth_run", loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


def outputs(frozen: dict) -> dict:
    return {k: frozen.get(k) for k in ("exit_code", *OUTPUT_KEYS, "stderr_class", "stdout_size")}


def reversed_fixture(case: dict) -> dict | None:
    """The case with its files and directories created in reverse order (symlinks last, in
    their order), which reverses directory order on tmpfs; None if order is load-bearing."""
    fixture = case.get("fixture") or []
    links = [e for e in fixture if e["type"] == "symlink"]
    if len(fixture) - len(links) < 2:
        return None
    link_paths = {e["path"] for e in links}
    for entry in fixture:
        parts = Path(entry["path"]).parts
        if any(str(Path(*parts[:i])) in link_paths for i in range(1, len(parts))):
            return None
    # A dir entry replaces whatever exists at its path, so directories come first (parents
    # before children, reversed within a depth), then files reversed, then symlinks.
    dirs = [e for e in reversed(fixture) if e["type"] == "dir"]
    dirs.sort(key=lambda e: len(Path(e["path"]).parts))
    other = copy.deepcopy(case)
    other["fixture"] = dirs + [e for e in reversed(fixture) if e["type"] == "file"] + links
    return other


def cmd_freeze(args) -> int:
    import linux_benchmark
    if not Path(ORACLE).is_file():
        print(f"freeze runs in the oracle image ({ORACLE_IMAGE})", file=sys.stderr)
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
                first = linux_benchmark.frozen(copy.deepcopy(case), engine, "grep")
                second = linux_benchmark.frozen(copy.deepcopy(case), engine, "grep")
                flipped = reversed_fixture(case)
                third = linux_benchmark.frozen(flipped, engine, "grep") if flipped else first
                bounded = None
                if in_llm_scope(case):
                    plain = copy.deepcopy(case)
                    plain.pop("mode")
                    bounded = linux_benchmark.frozen(plain, engine, "grep")
            except (RuntimeError, ValueError, OSError) as error:
                print(f"FAIL     {case['name']}: oracle run failed: {error}")
                failures += 1
                continue
            if render(first) != render(second):
                diff = sorted(k for k in set(first) | set(second) if first.get(k) != second.get(k))
                print(f"FAIL     {case['name']}: nondeterministic across two freezes in {diff}")
                failures += 1
                continue
            if outputs(first) != outputs(third):
                print(f"FAIL     {case['name']}: output depends on directory order (fixture created in "
                      "reverse order); redesign the fixture or declare \"unordered\"")
                failures += 1
                continue
            if bounded is not None:
                mismatch = [k for k in ("exit_code", "stdout_b64") if bounded.get(k) != first.get(k)]
                if bounded.get("stderr_class") != first.get("stderr_class", bounded.get("stderr_class")):
                    mismatch.append("stderr_class")
                if mismatch:
                    print(f"FAIL     {case['name']}: in c_grep scope but GNU grep with the args as written "
                          f"differs from the bounded adapter in {mismatch}; tag it 'gnu-only'")
                    failures += 1
                    continue
            out[kind].append(first)
            err_line = ""
            if "stderr_b64" in first:
                err_line = base64.b64decode(first["stderr_b64"]).decode(errors="replace").splitlines()[:1]
            print(f"frozen   {case['name']}: exit={first.get('exit_code')} "
                  f"stdout={first.get('stdout_size', len(base64.b64decode(first.get('stdout_b64', ''))))}B "
                  f"stderr={first.get('stderr_class', 'exact')} {err_line or ''}")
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
          "(deterministic over two freezes and reversed fixture order, depth runner self-pass on "
          "GNU grep 3.12)")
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
                if "exit_code" not in case and not case.get("nondet_exit"):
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
                    print(f"{program:8} {status:4} {case['name']}" + (f"  {detail}" if status != "pass" else ""))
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
    p.add_argument("--standalone", action="store_true",
                   help="do not check against gen/inputs.json.gz and the other fragments")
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
    p.add_argument("public", help="frozen public corpus, e.g. coreutils/grep/testcases/visible/cases.json.gz")
    p.add_argument("heldout", help="frozen held-out corpus, e.g. coreutils/grep/testcases/hidden/cases.json.gz")
    args = parser.parse_args(argv)
    return {"check": cmd_check, "freeze": cmd_freeze, "judge": cmd_judge, "merge": cmd_merge,
            "isolation": cmd_isolation}[args.command](args)


if __name__ == "__main__":
    raise SystemExit(main())
