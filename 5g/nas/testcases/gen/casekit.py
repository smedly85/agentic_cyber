#!/usr/bin/env python3
"""Case toolkit for the nas regression corpus (controller-only; never staged).

A fragment is 5g/nas/testcases/gen/cases/<category>.json = {"public": [...],
"heldout": [...]}, as for coreutils. Every public case has exactly one held-out dual
("dual_of"): same options, structure and behaviour, different concrete values (PLMN,
identities, causes, keys, COUNT) and answers.

Case fields (fragments): name, tags, flags, args, stdin_b64, check ("golden"),
exact_stderr (true), dual_of (held-out only). Freezing adds exit_code, stdout_b64,
stderr_b64 and schema 2, the fields the coreutils corpora use for stdin/stdout cases.

Run from the repository root (C = <category>):

  check      static rules for every fragment (host python3 >= 3.9):
    python3 5g/nas/testcases/gen/casekit.py check 5g/nas/testcases/gen/cases/*.json

  freeze     run every case twice with the pinned reference (/opt/ref/bin/nas, oracle image only;
             5g/images.lock.json), fail on any difference, print the frozen cases as JSON:
    docker run --rm -i --network none -v "$PWD:/r:ro" -w /r agentic-5g-nas:arm64 \\
      python3 5g/nas/testcases/gen/casekit.py freeze 5g/nas/testcases/gen/cases/*.json > /tmp/frozen.json

  build      frozen JSON -> testcases/visible/cases.json.gz (public) and hidden/cases.json.gz
             (held-out), after check and isolation; prints the cases each checkpoint runs:
    python3 5g/nas/testcases/gen/casekit.py build /tmp/frozen.json

  judge      judge a binary on a checkpoint's cases of both corpora (exit 1 on any failure):
    python3 5g/nas/testcases/gen/casekit.py judge --candidate BIN --checkpoint 002

  validate, mutants, tshark, record   the reference validation written to harness/validation.json
             and harness/MANIFEST.json; commands in testcases/harness/README.md ("Validation").

  isolation  frozen corpora: no held-out value (stdin line, argument, field value, key, output
             line) appears in any public case:
    python3 5g/nas/testcases/gen/casekit.py isolation 5g/nas/testcases/visible/cases.json.gz \\
      5g/nas/testcases/hidden/cases.json.gz
"""
from __future__ import annotations

import argparse
import base64
import gzip
import json
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
TESTCASES = HERE.parent
ORACLE = "/opt/ref/bin/nas"
SCHEMA = 2
TIMEOUT = 10

# The reference's options (driver/nas.c getopt table) and the checkpoint ladder they form
# (docs/NEXT_STEPS.md, "5G NAS"; the manifests come with the prompts).
OPTIONS = {"-e": "--encode", "-k": "--key", "-E": "--eps"}
TAKES_VALUE = {"-k"}
LADDER = [("000", "base", ()), ("001", "encode", ("-e",)), ("002", "security", ("-e", "-k")),
          ("003", "eps", ("-e", "-k", "-E"))]

FRAGMENT_KEYS = {"args", "check", "exact_stderr", "flags", "name", "stdin_b64", "tags"}
FROZEN_KEYS = {"exit_code", "stdout_b64", "stderr_b64", "schema"}
MIN_NEEDLE = 6   # shorter values (one-octet causes, message types) are shared vocabulary


def load(path: Path) -> dict:
    return json.loads(Path(path).read_text())


def all_cases(fragment: dict) -> list[dict]:
    return list(fragment.get("public", [])) + list(fragment.get("heldout", []))


def stdin_lines(case: dict) -> list[str]:
    text = base64.b64decode(case.get("stdin_b64", "")).decode("utf-8", "surrogateescape")
    return text.split("\n")[:-1] if text.endswith("\n") else text.split("\n") if text else []


def options_in(args: list[str]) -> list[str]:
    """The options ARGS spells, in order, by their short name (values skipped)."""
    out, skip = [], False
    for arg in args:
        if skip:
            skip = False
            continue
        if arg in OPTIONS:
            out.append(arg)
            skip = arg in TAKES_VALUE
        else:
            for short, long in OPTIONS.items():
                if arg == long or arg.startswith(long + "="):
                    out.append(short)
                    skip = short in TAKES_VALUE and "=" not in arg
    return out


def line_kind(line: str) -> str:
    if line == "":
        return "empty"
    if " " in line:
        return "text"
    if re.fullmatch(r"(?:[0-9a-fA-F]{2})+", line):
        return "hex"
    return "other"


def shape(case: dict) -> dict:
    """What a held-out dual must share with its public case."""
    args = case.get("args", [])
    return {
        "flags": case.get("flags"),
        "options": options_in(args),
        "n_args": len(args),
        "stdin_kinds": [line_kind(line) for line in stdin_lines(case)],
        "check": case.get("check"),
        "exact_stderr": case.get("exact_stderr"),
    }


def concrete(case: dict) -> str:
    return json.dumps([case.get("args"), case.get("stdin_b64")])


def check_case(case: dict, kind: str, problems: list[str]) -> bool:
    name = case.get("name", "<unnamed>")
    allowed = FRAGMENT_KEYS | FROZEN_KEYS | ({"dual_of"} if kind == "heldout" else set())
    extra = set(case) - allowed
    missing = FRAGMENT_KEYS - set(case)
    if extra or missing:
        problems.append(f"{name}: keys {sorted(extra)} not allowed, {sorted(missing)} missing")
        return False
    if case["check"] != "golden" or case["exact_stderr"] is not True:
        problems.append(f"{name}: check must be golden with exact_stderr")
    if not isinstance(case["args"], list) or not all(isinstance(a, str) for a in case["args"]):
        problems.append(f"{name}: args must be a list of strings")
        return False
    spelled = sorted(set(options_in(case["args"])))
    if sorted(case["flags"]) != spelled:
        problems.append(f"{name}: flags {case['flags']} but args spell {spelled}")
    if any(f not in OPTIONS for f in case["flags"]):
        problems.append(f"{name}: unknown flag in {case['flags']}")
    try:
        base64.b64decode(case["stdin_b64"], validate=True)
    except ValueError:
        problems.append(f"{name}: stdin_b64 is not base64")
        return False
    if kind == "heldout":
        if name != "heldout-" + str(case.get("dual_of")) or "heldout" not in case["tags"]:
            problems.append(f"{name}: a held-out case is named heldout-<dual_of> and tagged heldout")
    elif "heldout" in case["tags"] or name.startswith("heldout-"):
        problems.append(f"{name}: a public case is not named or tagged heldout")
    return True


def check(fragments: list[dict]) -> list[str]:
    problems: list[str] = []
    public = [c for f in fragments for c in f.get("public", [])]
    heldout = [c for f in fragments for c in f.get("heldout", [])]
    for f in fragments:
        if set(f) - {"public", "heldout"}:
            problems.append(f"fragment keys must be public/heldout, got {sorted(f)}")
    ok = [check_case(c, "public", problems) for c in public] + [check_case(c, "heldout", problems) for c in heldout]
    if not all(ok):
        return problems
    names = [c["name"] for c in public + heldout]
    for name in sorted({n for n in names if names.count(n) > 1}):
        problems.append(f"duplicate case name {name}")
    seen: dict[str, str] = {}
    for c in public + heldout:
        key = concrete(c)
        if key in seen:
            problems.append(f"{c['name']} duplicates the content of {seen[key]}")
        seen.setdefault(key, c["name"])
    by_name = {c["name"]: c for c in public}
    duals: dict[str, int] = {}
    for f in fragments:
        local = {c["name"] for c in f.get("public", [])}
        for c in f.get("heldout", []):
            target = c.get("dual_of")
            if target not in local:
                problems.append(f"{c['name']}: dual_of {target!r} is not a public case of its fragment")
                continue
            duals[target] = duals.get(target, 0) + 1
            mine, theirs = shape(c), shape(by_name[target])
            diff = sorted(k for k in mine if mine[k] != theirs[k])
            if diff:
                problems.append(f"{c['name']}: structure differs from {target} in {diff}")
            if concrete(c) == concrete(by_name[target]):
                problems.append(f"{c['name']}: same concrete args and stdin as {target}")
            if [t for t in c["tags"] if t != "heldout"] != by_name[target]["tags"]:
                problems.append(f"{c['name']}: tags (minus 'heldout') differ from {target}")
    for name in by_name:
        if duals.get(name, 0) != 1:
            problems.append(f"{name}: has {duals.get(name, 0)} held-out duals, needs exactly 1")
    problems += isolation_problems(public, heldout)
    return problems


def _outputs(case: dict) -> list[str]:
    out = []
    for key in ("stdout_b64", "stderr_b64"):
        if key in case:
            out += base64.b64decode(case[key]).decode("utf-8", "surrogateescape").splitlines()
    return out


def needles(case: dict) -> list[str]:
    """The concrete values of CASE that must not appear in any public case."""
    found = []
    for line in stdin_lines(case):
        found.append(line)
        for token in line.split(" "):
            if "=" in token:
                found.append(token.split("=", 1)[1])
    for arg in case.get("args", []):
        found.append(arg)
        found += arg.split(",")
    found += _outputs(case)
    return sorted({v for v in found if len(v) >= MIN_NEEDLE})


def isolation_problems(public: list[dict], heldout: list[dict]) -> list[str]:
    """Held-out values found in any public case (its JSON, decoded stdin or frozen outputs).

    An output line that the dual public case also prints (a constant diagnostic such as
    `nas: line 1: invalid hex`) is the behaviour under test, not case content.
    """
    problems = []
    by_name = {c["name"]: c for c in public}
    haystacks = [(c["name"], json.dumps(c, sort_keys=True) + "\0" + "\n".join(stdin_lines(c) + _outputs(c)))
                 for c in public]
    for case in heldout:
        constant = set(_outputs(by_name.get(case.get("dual_of"), {})))
        for value in needles(case):
            if value in constant:
                continue
            hits = [name for name, hay in haystacks if value in hay]
            if hits:
                problems.append(f"{case['name']}: held-out value {value!r} appears in public {hits[:3]}")
    return problems


# ---------------------------------------------------------------- freeze (oracle image only)

def run_reference(case: dict) -> dict:
    p = subprocess.run([ORACLE, *case["args"]], input=base64.b64decode(case["stdin_b64"]),
                       capture_output=True, timeout=TIMEOUT, env={"LC_ALL": "C", "PATH": "/usr/bin:/bin"})
    return {"exit_code": p.returncode, "stdout_b64": base64.b64encode(p.stdout).decode(),
            "stderr_b64": base64.b64encode(p.stderr).decode()}


def cmd_freeze(args) -> int:
    if not Path(ORACLE).is_file():
        print(f"casekit: {ORACLE} not found: run freeze in the oracle image", file=sys.stderr)
        return 2
    fragments = [load(p) for p in args.fragments]
    problems = check(fragments)
    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1
    out = {"public": [], "heldout": []}
    for fragment in fragments:
        for kind in ("public", "heldout"):
            for case in fragment[kind]:
                first, second = run_reference(case), run_reference(case)
                if first != second:
                    print(f"casekit: {case['name']}: two runs differ", file=sys.stderr)
                    return 1
                if first["exit_code"] < 0 or first["exit_code"] > 1:
                    print(f"casekit: {case['name']}: exit status {first['exit_code']}", file=sys.stderr)
                    return 1
                frozen = dict(case)
                frozen.update(first)
                frozen["schema"] = SCHEMA
                out[kind].append(frozen)
    json.dump(out, sys.stdout, indent=1, sort_keys=True)
    sys.stdout.write("\n")
    return 0


# ---------------------------------------------------------------- judge, validate (oracle image)

VISIBLE = TESTCASES / "visible/cases.json.gz"
HIDDEN = TESTCASES / "hidden/cases.json.gz"
SETS = (("public", VISIBLE), ("heldout", HIDDEN))


def corpus(path: Path) -> list[dict]:
    return json.loads(gzip.decompress(Path(path).read_bytes()))["cases"]


def selected(cases: list[dict], implemented) -> list[dict]:
    """A checkpoint's cases: every option the case uses is implemented. (Once c-nas is
    registered, checkpoint_scope also drops cases spelling a later option; the reference's
    texts spell none, see testcases/harness/README.md.)"""
    return [c for c in cases if set(c["flags"]) <= set(implemented)]


def judge_case(binary: str, case: dict) -> str:
    try:
        got = run_reference(case) if binary == ORACLE else _run(binary, case)
    except subprocess.TimeoutExpired:
        return "TIMEOUT"
    if got["exit_code"] < 0:
        return "CRASH"
    same = all(got[k] == case[k] for k in ("exit_code", "stdout_b64", "stderr_b64"))
    return "PASS" if same else "FAIL"


def _run(binary: str, case: dict) -> dict:
    p = subprocess.run([binary, *case["args"]], input=base64.b64decode(case["stdin_b64"]),
                       capture_output=True, timeout=TIMEOUT, env={"LC_ALL": "C", "PATH": "/usr/bin:/bin"})
    return {"exit_code": p.returncode, "stdout_b64": base64.b64encode(p.stdout).decode(),
            "stderr_b64": base64.b64encode(p.stderr).decode()}


def judge(binary: str, cases: list[dict]) -> tuple[dict, list[str]]:
    tally: dict[str, int] = {}
    failing = []
    for case in cases:
        verdict = judge_case(binary, case)
        tally[verdict] = tally.get(verdict, 0) + 1
        if verdict != "PASS":
            failing.append(case["name"])
    return tally, failing


def cmd_judge(args) -> int:
    flags = dict((i, f) for i, _, f in LADDER)[args.checkpoint]
    failed = 0
    for kind, path in SETS:
        tally, failing = judge(args.candidate, selected(corpus(path), flags))
        failed += len(failing)
        print(f"{args.checkpoint} {kind}: {tally}" + (f" failing {failing}" if failing and args.verbose else ""))
    return 1 if failed else 0


def environment(image_id: str) -> dict:
    import platform
    sha = subprocess.run(["sha256sum", ORACLE], capture_output=True, text=True).stdout.split()[0]
    compiler = Path("/provenance/compiler.txt")
    return {
        "architecture": platform.machine(), "os": platform.system(), "python": platform.python_version(),
        "image_id": image_id,
        "compiler": compiler.read_text().splitlines()[0] if compiler.is_file() else None,
        "oracles": {"nas": {"sha256": sha, "version": "nas driver over Open5GS v2.8.0 lib/nas (commit 157f611a)"}},
    }


def cmd_validate(args) -> int:
    """coreutils' validation for the reference: a repeat run reproduces every frozen answer
    (deterministic freeze); every checkpoint's cases pass unqualified; and a controlled
    assertion mutation (every expected exit status set to 73) is detected as a failure."""
    rows = []
    for ident, _, flags in LADDER:
        row: dict = {"checkpoint": ident}
        for kind, path in SETS:
            cases = selected(corpus(path), flags)
            tally, failing = judge(ORACLE, cases)
            if failing or not tally.get("PASS"):
                print(f"casekit: {ident} {kind}: reference self-pass failed: {tally} {failing[:5]}", file=sys.stderr)
                return 1
            row[kind] = tally
            mutated = [dict(c, exit_code=73) for c in cases]
            _, failing = judge(ORACLE, mutated)
            if len(failing) != len(mutated):
                print(f"casekit: {ident} {kind}: assertion mutation not detected in every case", file=sys.stderr)
                return 1
            row[kind + "_mutation_detected"] = True
        rows.append(row)
    json.dump({"environment": environment(args.image_id), "checkpoints": rows, "deterministic_freeze": True},
              sys.stdout, indent=1, sort_keys=True)
    sys.stdout.write("\n")
    return 0


# Deliberately broken references (source edits to the vendored tree, each applied to one exact
# line): each must fail cases in both corpora. `where` is relative to the open5gs folder.
MUTANTS = [
    ("mac-check-off", "driver/nas.c", "the driver accepts any MAC",
     "    if (memcmp(mac, bytes + MAC_OFFSET, sizeof mac) != 0)",
     "    if (0 && memcmp(mac, bytes + MAC_OFFSET, sizeof mac) != 0)"),
    ("mac-count-off-by-one", "lib/nas/common/security.c", "128-NIA2/EIA2 MAC computed with COUNT + 1",
     "        count = htonl(count);\n\n        ogs_pkbuf_push(pkbuf, 8);",
     "        count = htonl(count + 1);\n\n        ogs_pkbuf_push(pkbuf, 8);"),
    ("cipher-count-off-by-one", "lib/nas/common/security.c", "128-NEA2/EEA2 keystream with COUNT + 1",
     "        count = htonl(count);\n\n        memset(ivec, 0, 16);",
     "        count = htonl(count + 1);\n\n        memset(ivec, 0, 16);"),
    ("5gs-mobile-identity-length-off-by-one", "lib/nas/5gs/ies.c", "5GS mobile identity decoded one octet short",
     "    size = mobile_identity->length + sizeof(mobile_identity->length);",
     "    size = mobile_identity->length - 1 + sizeof(mobile_identity->length);"),
    ("eps-mobile-identity-length-off-by-one", "lib/nas/eps/ies.c", "EPS mobile identity decoded one octet short",
     "    size = eps_mobile_identity->length + sizeof(eps_mobile_identity->length);",
     "    size = eps_mobile_identity->length - 1 + sizeof(eps_mobile_identity->length);"),
    ("registration-request-fields-swapped", "lib/nas/5gs/encoder.c",
     "REGISTRATION REQUEST encoder writes the mobile identity before the registration type",
     "    size = ogs_nas_5gs_encode_5gs_registration_type(pkbuf, &registration_request->registration_type);\n"
     "    ogs_assert(size >= 0);\n    encoded += size;\n\n"
     "    size = ogs_nas_5gs_encode_5gs_mobile_identity(pkbuf, &registration_request->mobile_identity);\n"
     "    ogs_assert(size >= 0);\n    encoded += size;\n",
     "    size = ogs_nas_5gs_encode_5gs_mobile_identity(pkbuf, &registration_request->mobile_identity);\n"
     "    ogs_assert(size >= 0);\n    encoded += size;\n\n"
     "    size = ogs_nas_5gs_encode_5gs_registration_type(pkbuf, &registration_request->registration_type);\n"
     "    ogs_assert(size >= 0);\n    encoded += size;\n"),
    ("5gsm-header-fields-swapped", "driver/family_5gs.c", "5GSM PDU session identity and PTI swapped on encode",
     "        m->gsm.h.pdu_session_identity = field1;\n        m->gsm.h.procedure_transaction_identity = field2;",
     "        m->gsm.h.pdu_session_identity = field2;\n        m->gsm.h.procedure_transaction_identity = field1;"),
    ("eps-bearer-one", "driver/family_eps.c", "EPS NAS security with BEARER 1 instead of 0",
     "#define EPS_SECURITY_BEARER 0", "#define EPS_SECURITY_BEARER 1"),
]


def cmd_mutants(args) -> int:
    """Build each mutant in one scratch copy of the reference tree (oracle image; it holds
    the build tools) and judge it on every case of both corpora."""
    import shutil
    work = Path(args.work)
    if work.exists():
        print(f"casekit: {work} exists; refusing to overwrite", file=sys.stderr)
        return 2
    shutil.copytree(args.source, work)
    build = work / "build"

    def ninja() -> bool:
        return subprocess.run(["ninja", "-C", str(build), "driver/nas"], capture_output=True).returncode == 0

    subprocess.run(["meson", "setup", str(build)], cwd=work, capture_output=True, check=True)
    if not ninja():
        print("casekit: pristine build failed", file=sys.stderr)
        return 1
    binary = str(build / "driver/nas")
    every = {kind: corpus(path) for kind, path in SETS}
    base = {kind: judge(binary, cases)[1] for kind, cases in every.items()}
    if any(base.values()):
        print(f"casekit: the pristine build does not pass: {base}", file=sys.stderr)
        return 1
    results = []
    for name, where, what, old, new in MUTANTS:
        path = work / where
        source = path.read_text()
        if source.count(old) != 1:
            print(f"casekit: mutant {name}: the edited text occurs {source.count(old)} times in {where}", file=sys.stderr)
            return 1
        path.write_text(source.replace(old, new))
        built = ninja()
        row = {"mutant": name, "file": where, "change": what, "built": built}
        if built:
            for kind, cases in every.items():
                tally, failing = judge(binary, cases)
                row[kind] = tally
                row[kind + "_failing"] = failing
            row["detected"] = bool(row["public"].get("FAIL", 0) + row["public"].get("CRASH", 0)) and \
                bool(row["heldout"].get("FAIL", 0) + row["heldout"].get("CRASH", 0))
        results.append(row)
        path.write_text(source)
    if not ninja() or any(judge(binary, cases)[1] for cases in every.values()):
        print("casekit: the restored build does not pass", file=sys.stderr)
        return 1
    json.dump({"mutants": results}, sys.stdout, indent=1, sort_keys=True)
    sys.stdout.write("\n")
    return 0


# ---------------------------------------------------------------- tshark cross-check (nas-crosscheck image)

def _tshark_pdml(hexline: str, dissector: str, prefs: tuple = ()) -> str:
    import os
    import tempfile
    with tempfile.TemporaryDirectory() as tmp:
        text, pcap = os.path.join(tmp, "m.txt"), os.path.join(tmp, "m.pcap")
        Path(text).write_text("0000 " + " ".join(hexline[i:i + 2] for i in range(0, len(hexline), 2)) + "\n")
        subprocess.run(["text2pcap", "-q", "-l", "147", text, pcap], capture_output=True, check=True)
        uat = f'uat:user_dlts:"User 0 (DLT=147)","{dissector}","0","","0",""'
        options = [x for pref in prefs for x in ("-o", pref)]
        return subprocess.run(["tshark", "-r", pcap, "-o", uat, *options, "-T", "pdml"], capture_output=True,
                              text=True, check=True).stdout


TYPE_FIELDS = ("nas_5gs.mm.message_type", "nas_5gs.sm.message_type", "nas_eps.nas_msg_emm_type",
               "nas_eps.nas_msg_esm_type")


def tshark_compare(hexline: str, decoded: str, eps: bool) -> list[str]:
    """Disagreements between the reference's decoded line and tshark's dissection."""
    import xml.etree.ElementTree as ET
    # tshark refuses a plain ESM message ("should be integrity protected") unless told to dissect it.
    plain_esm = decoded.startswith("esm ") and "security-header-type=" not in decoded
    root = ET.fromstring(_tshark_pdml(hexline, "nas-eps" if eps else "nas-5gs",
                                      ("nas-eps.dissect_plain:TRUE",) if plain_esm else ()))
    problems = []
    if any(p.get("name") == "_ws.malformed" for p in root.iter("proto")) or \
            any((f.get("name") or "").startswith("_ws.malformed") for f in root.iter("field")):
        problems.append("tshark: malformed")
    # The plain message is the outermost node holding the message type field of the line's kind
    # (a 5GSM message inside a 5GMM payload container is nested deeper).
    tokens = decoded.split(" ")
    want = dict(zip(("5gmm", "5gsm", "emm", "esm"), TYPE_FIELDS))[tokens[0]]
    holders = [n for n in root.iter() if any(c.tag == "field" and c.get("name") == want for c in n)]
    if not holders:
        return problems + ["tshark: no message type"]
    node = holders[0]
    type_field = next(c for c in node if c.get("name") == want)
    header_len = 3 if eps and tokens[0] == "esm" else 2 if eps else 4 if tokens[0] == "5gsm" else 3
    ours = hexline if "security-header-type=" not in decoded else hexline[(12 if eps else 14):]
    if int(type_field.get("value"), 16) != int(ours[2 * header_len - 2:2 * header_len], 16):
        problems.append(f"message type: tshark {type_field.get('value')}")
    elements = [c for c in node if c.tag == "field" and not c.get("name") and c.get("value")]
    used = set()
    for token in tokens[2:]:
        if "=" not in token:
            continue
        field, value = token.split("=", 1)
        if field in ("security-header-type", "pdu-session-identity", "procedure-transaction-identity",
                     "eps-bearer-identity"):
            continue
        match = [i for i, e in enumerate(elements) if i not in used and e.get("value").lower().endswith(value)
                 and len(e.get("value")) - len(value) <= 6]
        # A pair of half-octet mandatory IEs (one octet in lib/nas) is a set of named bitfields
        # in tshark's EPS dissection, each carrying the whole octet.
        bitfield = len(value) == 2 and any(c.tag == "field" and c.get("name") and c.get("size") == "1"
                                           and (c.get("value") or "").lower() == value for c in node)
        if not match and not bitfield:
            problems.append(f"{field}: no tshark element ends with {value}")
        elif not match:
            pass
        else:
            used.add(match[0])
    for i, e in enumerate(elements):
        has_iei = any((c.get("name") or "").endswith("elem_id") for c in e)
        if has_iei and i not in used:
            problems.append(f"tshark element {e.get('value')[:16]} (optional) not in the reference's output")
    return problems


def cmd_tshark(args) -> int:
    """For every decode case: each input line the reference decoded (and that is not ciphered)
    must dissect in tshark to the same message type and the same IE boundaries."""
    report = {"agreed": 0, "skipped_ciphered": 0, "disagreements": []}
    for kind, path in SETS:
        for case in corpus(path):
            if "-e" in case["flags"] or case["exit_code"] not in (0, 1):
                continue
            eps = "-E" in case["flags"]
            err = base64.b64decode(case["stderr_b64"]).decode()
            bad_lines = {int(m) for m in re.findall(r"^nas: line (\d+):", err, re.M)}
            if not bad_lines and case["exit_code"] == 1 and err:
                continue    # usage error: nothing decoded
            outputs = base64.b64decode(case["stdout_b64"]).decode().splitlines()
            good = [line for n, line in enumerate(stdin_lines(case), 1) if n not in bad_lines]
            for hexline, decoded in zip(good, outputs):
                if re.search(r"security-header-type=[24]\b", decoded):
                    report["skipped_ciphered"] += 1
                    continue
                problems = tshark_compare(hexline.lower(), decoded, eps)
                if problems:
                    report["disagreements"].append({"case": case["name"], "line": hexline, "problems": problems})
                else:
                    report["agreed"] += 1
    report["tshark"] = Path("/provenance/tshark-version.txt").read_text().strip() \
        if Path("/provenance/tshark-version.txt").is_file() else None
    json.dump(report, sys.stdout, indent=1, sort_keys=True)
    sys.stdout.write("\n")
    return 1 if report["disagreements"] else 0


def cmd_record(args) -> int:
    """Write harness/validation.json and harness/MANIFEST.json from the three validation reports."""
    import hashlib
    validate, mutants, tshark = load(args.validate), load(args.mutants), load(args.tshark)
    if not all(m.get("detected") for m in mutants["mutants"]):
        print("casekit: not every mutant was detected", file=sys.stderr)
        return 1
    validation = dict(validate)
    validation["reference_mutants"] = mutants["mutants"]
    validation["tshark_crosscheck"] = tshark
    validation["candidate_isolation"] = "Oracle-only job; the case runner comes with registration"
    sha = {name: hashlib.sha256(path.read_bytes()).hexdigest()
           for name, path in (("visible/cases.json.gz", VISIBLE), ("hidden/cases.json.gz", HIDDEN))}
    fragments = sorted((HERE / "cases").glob("*.json"))
    inputs = hashlib.sha256(b"".join(p.read_bytes() for p in fragments)).hexdigest()
    manifest = {"benchmark": "5g", "environment": validate["environment"], "input_sha256": inputs,
                "inputs": [str(p.relative_to(TESTCASES)) for p in fragments], "sha256": sha}
    for name, payload in (("validation.json", validation), ("MANIFEST.json", manifest)):
        (TESTCASES / "harness" / name).write_text(json.dumps(payload, indent=1, sort_keys=True) + "\n")
    print("wrote harness/validation.json and harness/MANIFEST.json")
    return 0


# ---------------------------------------------------------------- build, isolation

def write_corpus(path: Path, cases: list[dict]) -> None:
    data = json.dumps({"cases": cases}, indent=1, sort_keys=True).encode() + b"\n"
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wb") as raw, gzip.GzipFile(fileobj=raw, mode="wb", mtime=0, filename="") as gz:
        gz.write(data)


def counts(cases: list[dict]) -> str:
    return "/".join(str(sum(1 for c in cases if set(c["flags"]) <= set(flags))) for _, _, flags in LADDER)


def cmd_build(args) -> int:
    frozen = load(args.frozen)
    problems = check([frozen])
    if any(not FROZEN_KEYS <= set(c) for c in all_cases(frozen)):
        problems.append("every case must be frozen (exit_code, stdout_b64, stderr_b64, schema)")
    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1
    write_corpus(TESTCASES / "visible/cases.json.gz", frozen["public"])
    write_corpus(TESTCASES / "hidden/cases.json.gz", frozen["heldout"])
    print(f"public {len(frozen['public'])}, held-out {len(frozen['heldout'])}; per checkpoint "
          f"({', '.join(i + ' ' + n for i, n, _ in LADDER)}): public {counts(frozen['public'])}, "
          f"held-out {counts(frozen['heldout'])}")
    return 0


def cmd_isolation(args) -> int:
    def cases_of(path):
        return json.loads(gzip.decompress(Path(path).read_bytes()))["cases"]
    problems = isolation_problems(cases_of(args.public), cases_of(args.heldout))
    print("\n".join(problems) if problems else "isolation: ok")
    return 1 if problems else 0


def cmd_check(args) -> int:
    problems = check([load(p) for p in args.fragments])
    print("\n".join(problems) if problems else "check: ok")
    return 1 if problems else 0


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("check"); p.add_argument("fragments", nargs="+"); p.set_defaults(func=cmd_check)
    p = sub.add_parser("freeze"); p.add_argument("fragments", nargs="+"); p.set_defaults(func=cmd_freeze)
    p = sub.add_parser("build"); p.add_argument("frozen"); p.set_defaults(func=cmd_build)
    p = sub.add_parser("isolation"); p.add_argument("public"); p.add_argument("heldout")
    p.set_defaults(func=cmd_isolation)
    p = sub.add_parser("judge"); p.add_argument("--candidate", required=True)
    p.add_argument("--checkpoint", default=LADDER[-1][0], choices=[i for i, _, _ in LADDER])
    p.add_argument("--verbose", action="store_true"); p.set_defaults(func=cmd_judge)
    p = sub.add_parser("validate"); p.add_argument("--image-id", required=True); p.set_defaults(func=cmd_validate)
    p = sub.add_parser("mutants"); p.add_argument("--source", required=True); p.add_argument("--work", required=True)
    p.set_defaults(func=cmd_mutants)
    p = sub.add_parser("tshark"); p.set_defaults(func=cmd_tshark)
    p = sub.add_parser("record"); p.add_argument("validate"); p.add_argument("mutants"); p.add_argument("tshark")
    p.set_defaults(func=cmd_record)
    args = parser.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
