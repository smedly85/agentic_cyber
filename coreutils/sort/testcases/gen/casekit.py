#!/usr/bin/env python3
"""Case toolkit for the GNU sort 9.11 regression corpus (controller-only; never staged).

A fragment is coreutils/sort/testcases/gen/cases/<category>.json =
{"public": [...], "heldout": [...]} in the gen/inputs.json.gz case format. Every public
case has exactly one held-out dual ("dual_of"): same options, structure and behaviour,
different concrete names, contents and answers.

Run every command from the repository root on the host (C = <category>):

  check   static rules (host python3 >= 3.10, or any container):
    python3 coreutils/sort/testcases/gen/casekit.py check coreutils/sort/testcases/gen/cases/C.json

  freeze  freeze every case twice with GNU sort 9.11, fail on any difference, then self-judge
          the frozen cases (every stdin mode) with the depth runner against the oracle binary
          (oracle image only):
    docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
      -v "$PWD:/r" -w /r agentic-linux-utilities:latest \
      python3 coreutils/sort/testcases/gen/casekit.py freeze coreutils/sort/testcases/gen/cases/C.json coreutils/sort/testcases/gen/frozen/C.json

  judge   run frozen cases against <dir>/sort (GNU: every case) and/or <dir>/c_sort (only cases
          whose flags are within the last checkpoint's -r -f -u -c, that feed stdin and carry no
          excluded tag) with the depth runner's own code:
    docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
      -v "$PWD:/r" -w /r agentic-linux-utilities:latest sh -c 'mkdir /tmp/o && ln -s /opt/gnu/bin/sort /tmp/o/sort \
      && python3 coreutils/sort/testcases/gen/casekit.py judge coreutils/sort/testcases/gen/frozen/C.json /tmp/o'
    docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
      -v "$PWD:/r" -w /r agent-c sh -c 'cp -r /r/coreutils/sort/gnu /tmp/g && make -s -C /tmp/g >/dev/null \
      && python3 coreutils/sort/testcases/gen/casekit.py judge coreutils/sort/testcases/gen/frozen/C.json /tmp/g'
    (judge options: --json <report>, --verbose; exit 1 if any selected case fails)

  merge   current gen/inputs.json.gz + fragments -> new inputs file; re-runs check for each
          fragment against everything merged so far (names, duplicate content, isolation):
    python3 coreutils/sort/testcases/gen/casekit.py merge /tmp/inputs.json.gz coreutils/sort/testcases/gen/cases/*.json
    (writing gen/inputs.json.gz itself requires --in-place; after all fragments are merged every
    held-out case is re-checked against the complete public corpus)

  isolation  frozen corpora: no held-out value, frozen stdout/stderr included, in any public case
    python3 coreutils/sort/testcases/gen/casekit.py isolation coreutils/sort/testcases/visible/cases.json.gz \
      coreutils/sort/testcases/hidden/cases.json.gz

Case fields beyond the original format (all opt-in; see coreutils/sort/testcases/harness/engine.py and
README.md): "fixture" (file/dir/symlink/fifo with contents_b64, gen, mode, target, mtime_ns,
feed_b64, drain), "stdin_gen", "stdin_source", "stdin_path", "env", "umask", "faults" (stdout
"closed", stderr "closed"/"/dev/full" besides the original ones), "needs_non_root",
"observe_tree", "digest_stdout", "exact_stderr", "diagnostic_subject".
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
ORACLE = "/opt/gnu/bin/sort"
SELECTOR = "c-sort"

sys.path.insert(0, str(HARNESS))
sys.path.insert(0, str(REPO / "src/harness"))
import engine  # noqa: E402  (the suite engine: argument grammar, validation, materialization)

# Checkpoint ladder and runtime scope, from the manifest and the suite config.
_MANIFEST = json.loads((UTIL / "lineage/manifests/c.json").read_text())
LADDER = [(cp["id"], cp["name"], frozenset(cp["implemented_flags"])) for cp in _MANIFEST["checkpoints"]]
LLM_FLAGS = LADDER[-1][2]                                     # {-r, -f, -u, -c}
_CONFIG = json.loads((HARNESS / "config.json").read_text())
EXCLUDED_TAGS = frozenset(_CONFIG.get("excluded_tags", []))
STDIN_ONLY = bool(_CONFIG.get("scope", {}).get("stdin_only"))
MANIFEST_OPTIONS = frozenset(_MANIFEST["flag_aliases"]) | frozenset(
    a for values in _MANIFEST["flag_aliases"].values() for a in values)

# Canonical flags: "-X" for every short option and every long option that is an alias of
# one; "--name" for long-only options; "+POS" for an obsolete key.
LONG_ONLY = {"compress-program", "debug", "files0-from", "random-source", "batch-size",
             "parallel", "help", "version"}
CHECK_WORDS = {"quiet": "-C", "silent": "-C", "diagnose-first": "-c"}
SORT_WORDS = {"general-numeric": "-g", "human-numeric": "-h", "month": "-M", "numeric": "-n",
              "random": "-R", "version": "-V"}
KNOWN_FLAGS = frozenset({"-" + letter for letter in engine.SHORT_OPTIONS}
                        | {"--" + name for name in LONG_ONLY} | {"--check", "--sort", "+POS"})
# Options whose argument is free case content (never public vocabulary when attached).
FREE_VALUE_OPTIONS = frozenset({"key", "output", "temporary-directory", "field-separator", "buffer-size",
                                "batch-size", "parallel", "random-source", "files0-from", "compress-program"})
# Each of these options needs the tag that keeps it out of the c_sort checkpoints.
REQUIRED_TAGS = {"--debug": "debug", "--help": "doc", "--version": "doc", "--compress-program": "compress",
                 "--files0-from": "files0", "+POS": "obsolete", "-y": "obsolete"}
NONSTANDARD = ("<unknown>", "<ambiguous>")
# Locale variables and the locales both images have ("" is unset for setlocale); any other
# value names a missing locale (sort falls back to C; --debug says "failed to set locale").
LOCALE_ENV = ("LC_ALL", "LC_COLLATE", "LC_CTYPE", "LC_MESSAGES", "LC_NUMERIC", "LC_TIME", "LANG")
EXISTING_LOCALES = frozenset({"", "C", "POSIX", "C.utf8", "C.UTF-8"})

CASE_KEYS = {"name", "args", "flags", "absent_flags", "tags", "check", "dual_of", "linux_freeze_pending",
             "timeout", "schema", "stdin_b64", "stdin_modes", "stdin_gen", "stdin_source", "stdin_path",
             "fixture", "env", "umask", "faults", "needs_non_root", "observe_tree", "digest_stdout",
             "exact_stderr", "diagnostic_subject", "nondet_exit", "allow_signals"}
FROZEN_KEYS = {"exit_code", "stdout_b64", "stdout_sha256", "stdout_size", "tree", "stderr_class",
               "stderr_b64", "stderr_regex"}
LEGACY_KEYS = {"stdin", "files", "files_b64", "output_file", "input_files", "_reason"}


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

def argmatch(value: str, table: dict) -> str | None:
    """GNU argmatch: an exact word, or a prefix of words that all mean the same."""
    if value in table:
        return table[value]
    hits = {table[w] for w in table if w.startswith(value)}
    return hits.pop() if len(hits) == 1 else None


def canonical(option: dict) -> str:
    opt = option["opt"]
    if opt in NONSTANDARD or opt == "+POS":
        return opt
    if len(opt) == 1:
        return "-" + opt
    if opt == "check":
        if option["value"] is None:
            return "-c" if option["error"] is None else "--check"
        return argmatch(option["value"], CHECK_WORDS) or "--check"
    if opt == "sort":
        return (argmatch(option["value"], SORT_WORDS) if option["value"] is not None else None) or "--sort"
    short = engine.LONG_OPTIONS[opt][1]
    return "-" + short if short else "--" + opt


def parse(case: dict) -> tuple[list[tuple[str, str]], list[str], list[str]]:
    """([(canonical, spelling)], operands, spellings) as GNU sort 9.11 parses the args."""
    parsed = engine.parse_args(case.get("args", []), case.get("env"))
    return ([(canonical(o), o["spelling"]) for o in parsed["options"]], parsed["operands"],
            parsed["spellings"])


def spellings(case: dict) -> list[str]:
    return parse(case)[2]


# ------------------------------------------------------------------------ check

def public_vocabulary(cases: list[dict]) -> frozenset[str]:
    """Option tokens that name GNU sort options rather than case content."""
    vocabulary = {"--"}
    for name in engine.LONG_OPTIONS:
        vocabulary.add("--" + name)
    for case in cases:
        for token in case.get("args", []):
            if token == "--":
                break
            if not token.startswith("-") or token == "-":
                continue
            if token.startswith("--"):
                name, eq, value = token[2:].partition("=")
                full, status = engine.resolve_long(name)
                # "--files0-from=-" names stdin, not case content.
                if status == "ok" and not (eq and full in FREE_VALUE_OPTIONS
                                           and not (full == "files0-from" and value == "-")):
                    vocabulary.add(token)
            else:
                letters = token[1:]
                head = re.match(r"[bcCdfghimMnrRsuVz]*", letters).group(0)
                rest = letters[len(head):]
                if rest == "" or rest in ("k", "o", "S", "t", "T", "y"):
                    vocabulary.add(token)
    return frozenset(vocabulary)


def nested_b64(node, top=True) -> list[bytes]:
    """Decoded bytes of every *_b64 value below the top level (fixture contents, fifo feeds,
    frozen tree contents); heldout_contract only decodes top-level ones."""
    out = []
    if isinstance(node, dict):
        for key, value in node.items():
            if not top and key.endswith("_b64") and isinstance(value, str):
                try:
                    out.append(base64.b64decode(value, validate=True))
                except ValueError:
                    pass
            elif not (top and key.endswith("_b64")):
                out += nested_b64(value, top=False)
    elif isinstance(node, list):
        for item in node:
            out += nested_b64(item, top=False)
    return out


def needles(case: dict, vocabulary: frozenset[str]) -> list[str]:
    from reference_generators import heldout_contract
    from linux_benchmark_isolation import identifying_values
    values = heldout_contract.scannable_values(case, public_options=vocabulary)
    values += [raw.decode("utf-8", "surrogateescape") for raw in nested_b64(
        {k: v for k, v in case.items() if k not in heldout_contract.NON_IDENTIFYING_KEYS})
        if len(raw) >= heldout_contract.MIN_SCANNABLE_VALUE]
    return identifying_values(SELECTOR, case, values)


def decoded_blob(case: dict) -> bytes:
    """Every base64 payload of a case, decoded (top level and nested), for raw-byte matches."""
    parts = []
    for key, value in case.items():
        if key.endswith("_b64") and isinstance(value, str):
            try:
                parts.append(base64.b64decode(value, validate=True))
            except ValueError:
                pass
    return b"\0\0".join(parts + nested_b64(case))


def concrete(case: dict) -> str:
    return json.dumps([case.get("args"), case.get("fixture"), case.get("stdin_b64"), case.get("stdin_gen"),
                       case.get("stdin_path"), (case.get("env") or {}).get("TMPDIR")], sort_keys=True)


def shape(case: dict) -> dict:
    """What a held-out dual must share with its public case."""
    faults = case.get("faults") or {}
    _, operands, spelled = parse(case)
    env = dict(case.get("env") or {})
    if "TMPDIR" in env:
        env["TMPDIR"] = "<path>"
    for name in LOCALE_ENV:
        # A locale the images do not have is case content: a dual names a different one.
        if name in env and env[name] not in EXISTING_LOCALES:
            env[name] = "<missing-locale>"
    return {
        "flags": sorted(case.get("flags", [])),
        "absent_flags": sorted(case.get("absent_flags", [])),
        "check": case.get("check", "golden"),
        "needs_non_root": bool(case.get("needs_non_root")),
        "exact_stderr": bool(case.get("exact_stderr")),
        "diagnostic_subject": "diagnostic_subject" in case,
        "observe_tree": bool(case.get("observe_tree")),
        "digest_stdout": bool(case.get("digest_stdout")),
        "umask": case.get("umask", "0022"),
        "env": env,
        "arg_count": len(case.get("args", [])),
        "operand_count": len(operands),
        "options": spelled,
        "fixture_types": sorted({e["type"] for e in case.get("fixture") or [] if e["type"] != "dir"}),
        "fifo_roles": sorted(("feed" if "feed_b64" in e else "drain" if e.get("drain") else "none")
                             for e in case.get("fixture") or [] if e["type"] == "fifo"),
        "faults": {k: (v if k in ("stdout", "stderr", "tmpdir") else True) for k, v in faults.items()},
        "stdin": ("source:" + case["stdin_source"] if "stdin_source" in case
                  else "path" if "stdin_path" in case
                  else "bytes" if "stdin_b64" in case or "stdin_gen" in case else "none"),
        "stdin_modes": case.get("stdin_modes"),
        "stdin_gen": "stdin_gen" in case,
        "allow_signals": sorted(case.get("allow_signals", [])),
        "nondet_exit": bool(case.get("nondet_exit")),
    }


def in_llm_scope(case: dict) -> bool:
    """Would the c_sort checkpoints (and the c_sort depth target) run this case?"""
    tags = set(case.get("tags", []))
    if any(re.fullmatch(r"-y[0-9]*", arg) for arg in case.get("args", [])):
        tags.add("obsolete")
    return (set(case.get("flags", [])) <= LLM_FLAGS and not case.get("absent_flags")
            and not tags & EXCLUDED_TAGS and (not STDIN_ONLY or "stdin_b64" in case))


def llm_spelling(spelling: str) -> bool:
    return spelling in ("--reverse", "--ignore-case", "--unique", "--check") or bool(
        re.fullmatch(r"-[rfuc]+", spelling))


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
    elif unknown & LEGACY_KEYS:
        problems.append(f"{where}: legacy fields {sorted(unknown & LEGACY_KEYS)}; new cases use stdin_b64, "
                        "fixture and observe_tree")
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
    if case.get("check", "golden") != "golden":
        problems.append(f"{where}: check must be 'golden' (exit, stdout, stderr and any observed tree)")
    if case.get("schema", 2) != 2:
        problems.append(f"{where}: schema must be 2")
    flags, absent = case["flags"], case.get("absent_flags", [])
    bad = [f for f in flags + absent if f not in KNOWN_FLAGS]
    if bad:
        problems.append(f"{where}: flags {bad} are not canonical GNU sort options {sorted(KNOWN_FLAGS)}")
    options, operands, spelled = parse(case)
    used = {c for c, _ in options if c not in NONSTANDARD}
    if used != set(flags):
        problems.append(f"{where}: flags {sorted(flags)} must list exactly the options the args use "
                        f"({sorted(used)}; abbreviations, bundles, --sort=WORD and --check=WORD count as the "
                        "option they spell)")
    if set(absent) & set(flags):
        problems.append(f"{where}: a flag cannot be both used and absent")
    tags = set(case["tags"])
    env = case.get("env") or {}
    for flag in sorted(used):
        if flag in REQUIRED_TAGS and REQUIRED_TAGS[flag] not in tags:
            problems.append(f"{where}: uses {flag}; tag it {REQUIRED_TAGS[flag]!r} (an excluded checkpoint tag)")
    if "_POSIX2_VERSION" in env and "obsolete" not in tags:
        problems.append(f"{where}: sets _POSIX2_VERSION; tag it 'obsolete'")
    # stdin delivery
    has_bytes = "stdin_b64" in case or "stdin_gen" in case
    if has_bytes and not case.get("stdin_modes"):
        problems.append(f"{where}: a case with stdin bytes declares stdin_modes (subset of file, pipe, redirect)")
    if "file" in (case.get("stdin_modes") or []) and (operands or "--files0-from" in used):
        problems.append(f"{where}: stdin mode 'file' appends an operand; not allowed with operands or --files0-from")
    if case.get("stdin_modes") and not has_bytes:
        problems.append(f"{where}: stdin_modes without stdin_b64/stdin_gen")
    # permission-dependent fixtures behave differently as root
    for entry in case.get("fixture", []):
        if not isinstance(entry, dict) or "mode" not in entry or not isinstance(entry.get("mode"), str):
            continue
        try:
            mode = int(entry["mode"], 8)
        except ValueError:
            continue
        need = 0o700 if entry.get("type") == "dir" else 0o600 if entry.get("type") == "file" else 0o400
        if (mode & need) != need and not case.get("needs_non_root"):
            problems.append(f"{where}: fixture {entry.get('path')!r} denies its owner access ({entry['mode']}); "
                            "set needs_non_root (root ignores permission bits)")
    if (case.get("faults") or {}).get("tmpdir") == "unwritable" and not case.get("needs_non_root"):
        problems.append(f"{where}: faults.tmpdir 'unwritable' needs needs_non_root")
    for key in ("exact_stderr", "needs_non_root", "observe_tree", "digest_stdout", "nondet_exit"):
        if key in case and case[key] is not True:
            problems.append(f"{where}: {key}, when present, must be true")
    if "diagnostic_subject" in case and not isinstance(case["diagnostic_subject"], str):
        problems.append(f"{where}: diagnostic_subject must be a string")
    if "exact_stderr" in case and "diagnostic_subject" in case:
        problems.append(f"{where}: exact_stderr and diagnostic_subject exclude each other")
    if any(e.get("drain") for e in case.get("fixture", []) if isinstance(e, dict)) and not case.get("observe_tree"):
        problems.append(f"{where}: a drained fifo is only recorded with observe_tree")
    with tempfile.TemporaryDirectory() as temp:
        try:
            root = str(Path(temp).resolve())
            engine.validate_case(case, root)
            # Resolved containment needs the fixture on disk (`a -> .` then `a/..`).
            engine.materialize_fixture(case.get("fixture"), root)
            engine.check_resolved(case, root)
        except (ValueError, KeyError, TypeError, OSError) as error:
            problems.append(f"{where}: engine rejects case (sandbox/schema): {error!r}")
        finally:
            engine.make_removable(temp)
    if kind == "heldout" and not name.startswith("heldout-"):
        problems.append(f"{where}: held-out names start with 'heldout-'")
    if kind == "public" and (name.startswith("heldout") or "dual_of" in case):
        problems.append(f"{where}: public cases neither start with 'heldout' nor carry dual_of")
    if kind == "heldout" and "heldout" not in tags:
        problems.append(f"{where}: held-out cases carry the 'heldout' tag")
    # A case the c_sort target would run must only use what the c_sort prompts define.
    if in_llm_scope(case):
        foreign = [s for s in spelled if not llm_spelling(s) and s != "<other>"]
        if foreign:
            problems.append(f"{where}: spells {foreign}, which the c_sort prompts do not define (abbreviation, "
                            "--check=WORD, attached value), but the case is in c_sort scope; tag it 'gnu-only'")
        if "<other>" in spelled and "unknown-option" not in tags:
            problems.append(f"{where}: uses an unknown or ambiguous option in c_sort scope; tag it "
                            "'unknown-option' (the case is about rejecting it) or 'gnu-only'")
        reasons = []
        if operands:
            reasons.append("operands (c_sort reads stdin only and rejects operands)")
        if case.get("fixture"):
            reasons.append("a fixture")
        if env:
            reasons.append(f"env {sorted(env)}")
        if "umask" in case:
            reasons.append("umask")
        faults = case.get("faults") or {}
        if set(faults) - {"stdout"}:
            reasons.append(f"faults {sorted(set(faults) - {'stdout'})}")
        if case.get("exact_stderr") or "diagnostic_subject" in case:
            reasons.append("exact stderr (the c_sort prompts do not prescribe diagnostic wording)")
        if reasons:
            problems.append(f"{where}: in c_sort scope but uses {'; '.join(reasons)}; tag it 'gnu-only'")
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
    mine = {id(c) for c in all_cases(fragment)}
    for case in all_cases(context) + all_cases(fragment):
        key = json.dumps({k: v for k, v in case.items()
                          if k not in {"name", "dual_of", "tags", "linux_freeze_pending", "schema"} | FROZEN_KEYS},
                         sort_keys=True)
        # The committed corpus has same-content pairs of its own; only new cases are judged.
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
        if [t for t in case.get("tags", []) if t != "heldout"] != by_name[target].get("tags"):
            problems.append(f"{case['name']}: tags (minus 'heldout') differ from {target}")
    for name in by_name:
        if len(duals.get(name, [])) != 1:
            problems.append(f"{name}: has {len(duals.get(name, []))} held-out duals, needs exactly 1")

    # Isolation: no held-out value may appear in any public case or agent-visible file.
    every_public = list(context.get("public", [])) + public
    problems += isolation_problems(every_public, heldout, list(context.get("heldout", [])) + heldout,
                                   extra_visible)
    return problems


OUTPUT_KEYS = ("stdout_b64", "stdout_sha256", "stderr_b64", "stderr_regex")
# Copied into every checkpoint bundle verbatim; linux_benchmark.verify_frozen_bundles scans them with
# only the manifest's options as public vocabulary, so they are checked the same strict way here.
BUNDLE_FILES = ("engine.py", "runner.py", "config.json")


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
    raw_public = [json.dumps(c, sort_keys=True).encode() + b"\0" + decoded_blob(c) for c in every_public]
    files = [(p, p.read_bytes()) for p in extra_visible if p.is_file()]
    strict_files = [(p, data) for p, data in files if p.parent == HARNESS and p.name in BUNDLE_FILES]
    for case in heldout:
        dual = public_by_name.get(case.get("dual_of"), {})
        constant = {dual[k] for k in OUTPUT_KEYS if k in dual and dual.get(k) == case.get(k)}
        # needles() also yields each *_b64 output decoded; exempt that form of a constant too.
        constant |= {base64.b64decode(dual[k]).decode("utf-8", "surrogateescape")
                     for k in OUTPUT_KEYS if k.endswith("_b64") and k in dual and dual.get(k) == case.get(k)}
        for value in needles(case, vocabulary):
            if value in constant:
                continue
            needle = value.encode("utf-8", "surrogateescape")
            hits = [c["name"] for c, a, b in zip(every_public, visible, raw_public) if needle in a or needle in b]
            hits += [str(p.relative_to(REPO)) for p, data in files if needle in data]
            if hits:
                problems.append(f"{case['name']}: held-out value {value[:60]!r} also appears in {hits[:3]}")
        for value in needles(case, MANIFEST_OPTIONS):
            if value in constant:
                continue
            needle = value.encode("utf-8", "surrogateescape")
            hits = [str(p.relative_to(REPO)) for p, data in strict_files if needle in data]
            if hits:
                problems.append(f"{case['name']}: held-out value {value[:60]!r} appears in bundled {hits[:3]} "
                                "(validate's frozen-bundle scan would fail)")
    return problems


def agent_visible_files() -> list[Path]:
    return [HARNESS / n for n in ("engine.py", "runner.py", "props.py", "config.py", "config.json",
                                "README.md")] + [DEPTH_RUN]


def scope_counts(cases: list[dict]) -> str:
    parts = []
    for cid, name, implemented in LADDER:
        n = sum(in_llm_scope(c) and set(c.get("flags", [])) <= implemented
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
        # merge adds "schema" and "linux_freeze_pending", so compare without them.
        def key(case):
            return json.dumps({k: v for k, v in case.items() if k not in ("schema", "linux_freeze_pending")},
                              sort_keys=True)
        mine = {key(c) for c in all_cases(fragment)}
        context = {k: [c for c in context.get(k, []) if key(c) not in mine]
                   for k in ("public", "heldout")}
    # Names must also be unique across every other fragment (merged or not).
    if context is not None and not args.standalone:
        me = Path(args.fragment).resolve()
        for other in sorted((HERE / "cases").glob("*.json")):
            if other.resolve() == me:
                continue
            payload = load(other)
            known = {c["name"] for c in all_cases(context)}
            for kind in ("public", "heldout"):
                context[kind] += [c for c in payload.get(kind, []) if c.get("name") not in known]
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
    loader = importlib.machinery.SourceFileLoader("sort_depth_run", str(DEPTH_RUN))
    spec = importlib.util.spec_from_loader("sort_depth_run", loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


def cmd_freeze(args) -> int:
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
                first = linux_benchmark.frozen(copy.deepcopy(case), engine, "sort")
                second = linux_benchmark.frozen(copy.deepcopy(case), engine, "sort")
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
            stdout = (f"{first['stdout_size']}B(sha256)" if "stdout_sha256" in first
                      else f"{len(base64.b64decode(first.get('stdout_b64', '')))}B")
            print(f"frozen   {case['name']}: exit={first.get('exit_code')} stdout={stdout} "
                  f"tree={len(first['tree']) if 'tree' in first else '-'} "
                  f"stderr={first.get('stderr_class', 'exact')} {err_line or ''}")
    # The depth runner must agree with the engine on every frozen case, in every stdin mode.
    run = depth_module()
    for kind in ("public", "heldout"):
        for case in out[kind]:
            for mode, suffix in run.modes(case):
                status, detail = run.judge(case, Path(ORACLE), mode)
                if status != "pass":
                    print(f"FAIL     {case['name']}{suffix}: depth runner disagrees with the freeze: {status} {detail}")
                    failures += 1
    if failures:
        print(f"{failures} problem(s); nothing written")
        return 1
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_bytes(render(out))
    print(f"wrote {args.out}: {len(out['public'])} public + {len(out['heldout'])} held-out frozen cases "
          "(deterministic over two freezes, depth runner self-pass on GNU sort 9.11)")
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
        implemented, stdin_only = run.IMPLEMENTED[program], run.STDIN_ONLY[program]
        counts = {"pass": 0, "fail": 0, "skip": 0}
        rows = []
        for kind in ("public", "heldout"):
            for case in frozen.get(kind, []):
                if "exit_code" not in case and "stdout_b64" not in case and "stdout_sha256" not in case \
                        and case.get("check", "golden") == "golden":
                    print(f"{case['name']}: not frozen", file=sys.stderr)
                    return 2
                if not run.selected(case, implemented, stdin_only):
                    variants = [("", "skip", "out of scope")]
                else:
                    variants = []
                    for mode, suffix in run.modes(case, stdin_only):
                        status, detail = run.judge(case, directory / program, mode)
                        variants.append((suffix, status if status in ("pass", "skip") else "fail", detail))
                for suffix, status, detail in variants:
                    counts[status] += 1
                    rows.append({"name": case["name"] + suffix, "kind": kind, "status": status, "detail": detail})
                    if status != "skip" or args.verbose:
                        print(f"{program:8} {status:4} {case['name']}{suffix}"
                              + (f"  {detail}" if status != "pass" else ""))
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
                case.setdefault("schema", 2)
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
    p.add_argument("public", help="frozen public corpus, e.g. coreutils/sort/testcases/visible/cases.json.gz")
    p.add_argument("heldout", help="frozen held-out corpus, e.g. coreutils/sort/testcases/hidden/cases.json.gz")
    args = parser.parse_args(argv)
    return {"check": cmd_check, "freeze": cmd_freeze, "judge": cmd_judge, "merge": cmd_merge,
            "isolation": cmd_isolation}[args.command](args)


if __name__ == "__main__":
    raise SystemExit(main())
