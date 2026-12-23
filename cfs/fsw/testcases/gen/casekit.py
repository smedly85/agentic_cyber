#!/usr/bin/env python3
"""Case toolkit for the fsw checkpoint cases (controller-only; never staged).

A fragment is cfs/fsw/testcases/gen/cases/<category>.json = {"public": [...],
"heldout": [...]}, as for coreutils. Every public case has exactly one held-out dual
("dual_of"): same options, commands, fields and behaviour, different concrete values
(message IDs, codes, data, pipe and application names) and answers. The booted-cFS cases
of depth mode are separate: flights.py and flightkit.py.

Case fields (fragments): name, tags, flags, args, stdin_b64, check ("golden"),
exact_stderr (true), dual_of (held-out only). Freezing adds exit_code, stdout_b64,
stderr_b64 and schema 2, the fields the coreutils corpora use for stdin/stdout cases.

generate.py runs check, freeze and build. By hand, from the repository root:

  check      static rules for every fragment (host python3 >= 3.9):
    python3 cfs/fsw/testcases/gen/casekit.py check cfs/fsw/testcases/gen/cases/*.json

  freeze     run every case twice with the pinned reference (/opt/ref/bin/fsw, oracle image
             only; cfs/images.lock.json), fail on any difference, print the frozen cases
  build      frozen JSON -> testcases/visible/cases.json.gz (public) and hidden/cases.json.gz
             (held-out), after check and isolation; prints the cases each checkpoint runs
  judge      judge a binary on a checkpoint's cases of both corpora (exit 1 on any failure):
    casekit.py judge --candidate BIN --checkpoint 002

  validate, mutants, record   the reference validation written to harness/validation.json and
             harness/MANIFEST.json (`cfs/run-tests fsw validate`)

  isolation  frozen corpora: no held-out value (stdin line, argument, field value, name, output
             line) appears in any public case:
    python3 cfs/fsw/testcases/gen/casekit.py isolation cfs/fsw/testcases/visible/cases.json.gz \\
      cfs/fsw/testcases/hidden/cases.json.gz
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
ORACLE = "/opt/ref/bin/fsw"
SCHEMA = 2
TIMEOUT = 10

# The reference's options (cfs/fsw/cfs/driver/fsw.c getopt table) and the checkpoint ladder
# they form.
OPTIONS = {"-e": "--encode", "-b": "--bus", "-r": "--reports"}
LADDER = [("000", "base", ()), ("001", "encode", ("-e",)), ("002", "bus", ("-e", "-b")),
          ("003", "reports", ("-e", "-b", "-r"))]

FRAGMENT_KEYS = {"args", "check", "exact_stderr", "flags", "name", "stdin_b64", "tags"}
FROZEN_KEYS = {"exit_code", "stdout_b64", "stderr_b64", "schema"}
MIN_NEEDLE = 6   # shorter values (codes, numbers, one-octet data) are shared vocabulary
# Words of the text form and the script language, and the SB application's message IDs.
VOCABULARY = {"unsegmented", "continue", "ignore-mine", "0x1803", "0x180b", "0x180e", "0x0803",
              "0x080a", "0x080d", "0x080e", "0x1fff", "SB_CMD_PIPE"}
SCRIPT_COMMANDS = {"app", "exit", "time", "create", "delete", "find", "options", "subscribe",
                   "subscribe-local", "unsubscribe", "send", "forward", "receive", "noop", "reset",
                   "housekeeping", "statistics", "routes", "pipes", "map", "enable", "disable",
                   "report-on", "report-off", "subscriptions"}
FIELDS = {"id", "type", "version", "secondary", "apid", "segment", "sequence", "code", "seconds",
          "subseconds", "data"}


def load(path: Path) -> dict:
    return json.loads(Path(path).read_text())


def all_cases(fragment: dict) -> list[dict]:
    return list(fragment.get("public", [])) + list(fragment.get("heldout", []))


def stdin_lines(case: dict) -> list[str]:
    text = base64.b64decode(case.get("stdin_b64", "")).decode("utf-8", "surrogateescape")
    return text.split("\n")[:-1] if text.endswith("\n") else text.split("\n") if text else []


def options_in(args: list[str]) -> list[str]:
    """The options ARGS spells, in order, by their short name."""
    names = {name: short for short, long in OPTIONS.items() for name in (short, long)}
    return [names[arg] for arg in args if arg in names]


def line_kind(line: str) -> str:
    """What a held-out line must share with its public one: hex or not, the script command
    and its number of words, the fields given."""
    if re.fullmatch(r"(?:[0-9a-fA-F]{2})+", line):
        return "hex"
    words = line.split(" ")
    kinds = [w.split("=", 1)[0] if w.split("=", 1)[0] in FIELDS else "word" for w in words]
    if words[0] in SCRIPT_COMMANDS:
        kinds[0] = words[0]
    return " ".join(kinds) if line else "empty"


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
    """The concrete values of CASE that must not appear in any public case: the words of its
    input (of FIELD=VALUE, the value), its arguments, and its output lines. An SB report's
    line only counts things, so it is not concrete."""
    found = [word.split("=", 1)[-1] for line in stdin_lines(case) for word in line.split(" ")]
    found += case.get("args", [])
    found += [line for line in _outputs(case) if line not in ("ok", "none") and not
              (line.startswith("id=") and line[3:9] in VOCABULARY) and not line.startswith("CFE_SB_")]
    return sorted({v for v in found if len(v) >= MIN_NEEDLE and v not in VOCABULARY
                   and v not in SCRIPT_COMMANDS and v not in OPTIONS.values()})


def isolation_problems(public: list[dict], heldout: list[dict]) -> list[str]:
    """Held-out values found in any public case (its JSON, decoded stdin or frozen outputs).

    An output line that the dual public case also prints (a constant diagnostic such as
    `fsw: line 1: invalid hex`) is the behaviour under test, not case content.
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
    """A checkpoint's cases: every option the case uses is implemented. (checkpoint_scope
    also drops cases that spell a later option; none does.)"""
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
        "oracles": {"fsw": {"sha256": sha, "version": "fsw driver over cFS v7.0.1 cFE MSG, SB, SBR (commit 088b2fa8)"}},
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


# Deliberately broken references (source edits to the vendored files, each applied to one exact
# text): each must fail cases in both corpora. `where` is relative to cfe/modules/.
MSG, SB, SBR = "msg/fsw/src/cfe_msg_", "sb/fsw/src/cfe_sb_", "sbr/fsw/src/cfe_sbr_"
MUTANTS = [
    ("size-offset", MSG + "ccsdspri.c", "packet size off by one", "#define CFE_MSG_SIZE_OFFSET    7 ", "#define CFE_MSG_SIZE_OFFSET    6 "),
    ("segment-first-last-swapped", MSG + "ccsdspri.c", "first segments read as last",
     "            *SegFlag = CFE_MSG_SegFlag_First;", "            *SegFlag = CFE_MSG_SegFlag_Last;"),
    ("sequence-not-wrapped", MSG + "ccsdspri.c", "sequence counts up to 0x3fff refused",
     "((SeqCnt & ~CFE_MSG_SEQCNT_MASK) != 0)", "((SeqCnt & ~(CFE_MSG_SEQCNT_MASK >> 1)) != 0)"),
    ("checksum-seed", MSG + "sechdr_checksum.c", "checksum starts at 0", "chksum  = 0xFF;", "chksum  = 0;"),
    ("code-mask", MSG + "sechdr_fc.c", "the reserved bit counts as function code", "#define CFE_MSG_FC_MASK 0x7F", "#define CFE_MSG_FC_MASK 0xFF"),
    ("code-any-version", MSG + "sechdr_fc.c", "function code read whatever the header version",
     "    if (version != CFE_MISSION_CCSDSVER || type != CFE_MSG_Type_Cmd || !hassechdr)\n    {\n        *FcnCode = 0;",
     "    if (type != CFE_MSG_Type_Cmd || !hassechdr)\n    {\n        *FcnCode = 0;"),
    ("time-byte-order", MSG + "sechdr_time.c", "the two subsecond bytes swapped on writing",
     "    tlm->Sec.Time[4] = (NewTime.Subseconds >> 24) & 0xFF;", "    tlm->Sec.Time[4] = (NewTime.Subseconds >> 16) & 0xFF;"),
    ("time-not-stamped", MSG + "integrity.c", "sent telemetry keeps its own time", "    CFE_MSG_SetMsgTime(MsgPtr, CFE_TIME_GetTime());", ""),
    ("checksum-not-set-on-send", MSG + "integrity.c", "sent commands keep a stale checksum", "    CFE_MSG_GenerateChecksum(MsgPtr);", ""),
    ("header-size", SB + "msg_id_util.c", "a packet without a secondary header read one byte late",
     "        size = sizeof(CFE_MSG_Message_t);", "        size = sizeof(CFE_MSG_Message_t) + 1;"),
    ("delete-any-owner", SB + "api.c", "any application may delete a pipe",
     "    else if (!CFE_RESOURCEID_TEST_EQUAL(AppId, PipeDscPtr->AppId))\n    {\n        PendingEventID = CFE_SB_DEL_PIPE_ERR2_EID;",
     "    else if (0)\n    {\n        PendingEventID = CFE_SB_DEL_PIPE_ERR2_EID;"),
    ("delete-keeps-routes", SB + "api.c", "deleting a pipe leaves its subscriptions",
     "        CFE_SBR_ForEachRouteId(CFE_SB_RemovePipeFromRoute, &Args, NULL);", ""),
    ("subscribe-duplicates", SB + "api.c", "a repeated subscription is not noticed",
     "            if (CFE_RESOURCEID_TEST_EQUAL(DestPtr->PipeId, PipeId))\n            {\n                PendingEventID = CFE_SB_DUP_SUBSCRIP_EID;",
     "            if (0)\n            {\n                PendingEventID = CFE_SB_DUP_SUBSCRIP_EID;"),
    ("max-destinations", SB + "api.c", "one destination fewer per message ID",
     "            if (DestCount >= CFE_PLATFORM_SB_MAX_DEST_PER_PKT)", "            if (DestCount >= CFE_PLATFORM_SB_MAX_DEST_PER_PKT - 1)"),
    ("local-subscriptions-reported", SB + "api.c", "local subscriptions are reported too",
     "    if (Status == CFE_SUCCESS && Scope == CFE_SB_MSG_GLOBAL)", "    if (Status == CFE_SUCCESS)"),
    ("limit-off-by-one", SB + "priv.c", "one message more than the limit per pipe",
     "                if (DestPtr->BuffCount >= DestPtr->MsgId2PipeLim)", "                if (DestPtr->BuffCount > DestPtr->MsgId2PipeLim)"),
    ("limit-never-released", SB + "priv.c", "receiving does not free the message's place under the limit",
     "handled by the code below.\n        */\n        if (DestPtr != NULL && DestPtr->BuffCount > 0)",
     "handled by the code below.\n        */\n        if (0)"),
    ("overflow-keeps-count", SB + "priv.c", "an overflowed message still counts as queued",
     "        if (DestPtr != NULL && DestPtr->BuffCount > 0)\n        {\n            DestPtr->BuffCount--;\n        }\n\n        CFE_SB_DecrBufUseCnt",
     "        CFE_SB_DecrBufUseCnt"),
    ("ignore-mine-off", SB + "priv.c", "the ignore-mine option has no effect",
     "                if ((PipeDscPtr->Opts & CFE_SB_PIPEOPTS_IGNOREMINE) == 0", "                if (1"),
    ("disabled-routes-deliver", SB + "priv.c", "a disabled route still delivers",
     "            if (DestPtr->Active == CFE_SB_ACTIVE)", "            if (1)"),
    ("one-error-per-pipe", SB + "priv.c", "a send that fails on two pipes counts two errors",
     "            CFE_SB_Global.HKTlmMsg.Payload.MsgSendErrorCounter++;", "            CFE_SB_Global.HKTlmMsg.Payload.MsgSendErrorCounter += NumErrors;"),
    ("destination-order", SB + "priv.c", "a removed first destination drops the rest",
     "        NextNode->Prev = NULL;\n        CFE_SBR_SetDestListHeadPtr(RouteId, NextNode);", "        NextNode->Prev = NULL;\n        CFE_SBR_SetDestListHeadPtr(RouteId, NULL);"),
    ("cleanup-first-pipe-only", SB + "priv.c", "an exiting application leaves all pipes but one",
     "    for (i = 0; i < DelCount; ++i)", "    for (i = 0; i < DelCount && i < 1; ++i)"),
    ("reset-forgets-a-counter", SB + "task.c", "reset leaves the command error counter",
     "    CFE_SB_Global.HKTlmMsg.Payload.CommandErrorCounter           = 0;", ""),
    ("statistics-not-counted", SB + "task.c", "the statistics command is not counted",
     "\"Software Bus Statistics packet sent\");\n\n    CFE_SB_Global.HKTlmMsg.Payload.CommandCounter++;", "\"Software Bus Statistics packet sent\");"),
    ("subscriptions-include-local", SB + "task.c", "the subscription list includes local ones",
     "        if (destptr->Scope == CFE_SB_MSG_GLOBAL)", "        if (1)"),
    ("subscriptions-part-size", SB + "task.c", "21 entries before a new part",
     "Payload.Entries >= CFE_MISSION_SB_SUB_ENTRIES_PER_PKT)", "Payload.Entries >= CFE_MISSION_SB_SUB_ENTRIES_PER_PKT - 1)"),
    ("length-not-checked", SB + "dispatch.c", "commands of the wrong length run",
     "    if (ExpectedLength != ActualLength)", "    if (0)"),
    ("shared-sequence-count", SBR + "route_unsorted.c", "sequence counts shared by all message IDs",
     "        cnt  = &CFE_SBR_RDATA.RoutingTbl[CFE_SBR_RouteIdToValue(RouteId)].SeqCnt;\n        *cnt",
     "        cnt  = &CFE_SBR_RDATA.RoutingTbl[0].SeqCnt;\n        CFE_SBR_RDATA.RoutingTbl[CFE_SBR_RouteIdToValue(RouteId)].SeqCnt = *cnt + 1;\n        *cnt"),
    ("hash-probing", SBR + "map_hash.c", "a colliding message ID takes over the other's route",
     "        while (CFE_SBR_IsValidRouteId(CFE_SBR_MSGMAP[hash]))", "        while (0)"),
]


def _build_reference(tree: Path, binary: Path) -> bool:
    return subprocess.run(["sh", "driver/build.sh", str(binary)], cwd=tree, capture_output=True).returncode == 0


def cmd_mutants(args) -> int:
    """Build each mutant in its own scratch copy of the reference tree (oracle image; it holds
    the build tools) and judge it on every case of both corpora."""
    import shutil
    import tempfile
    from concurrent.futures import ThreadPoolExecutor
    every = {kind: corpus(path) for kind, path in SETS}
    keep = shutil.ignore_patterns("b", "exe", "apps", "libs", "tools", "unit-test*", "ut-*", "doc*")

    def one(mutant):
        name, where, what, old, new = mutant
        with tempfile.TemporaryDirectory() as td:
            tree, binary = Path(td) / "tree", Path(td) / "fsw"
            shutil.copytree(args.source, tree, ignore=keep)
            if where:
                path = tree / "cfe/modules" / where
                source = path.read_text()
                if source.count(old) != 1:
                    raise SystemExit(f"casekit: mutant {name}: the edited text occurs {source.count(old)} times in {where}")
                path.write_text(source.replace(old, new))
            row = {"mutant": name, "file": where, "change": what, "built": _build_reference(tree, binary)}
            if row["built"]:
                for kind, cases in every.items():
                    row[kind], row[kind + "_failing"] = judge(str(binary), cases)
                row["detected"] = bool(row["public_failing"]) and bool(row["heldout_failing"])
            return row

    with ThreadPoolExecutor(8) as pool:
        control, *results = pool.map(one, [("control", "", "none", "", ""), *MUTANTS])
    if not control["built"] or control["public_failing"] or control["heldout_failing"]:
        print(f"casekit: the unchanged tree does not pass: {control}", file=sys.stderr)
        return 1
    json.dump({"mutants": results}, sys.stdout, indent=1, sort_keys=True)
    sys.stdout.write("\n")
    return 0


def cmd_record(args) -> int:
    """Write harness/validation.json and harness/MANIFEST.json from the two validation reports."""
    import hashlib
    validate, mutants = load(args.validate), load(args.mutants)
    missed = [m["mutant"] for m in mutants["mutants"] if not m.get("detected")]
    if missed:
        print(f"casekit: not detected: {missed}", file=sys.stderr)
        return 1
    validation = dict(validate)
    validation["reference_mutants"] = mutants["mutants"]
    sha = {name: hashlib.sha256(path.read_bytes()).hexdigest()
           for name, path in (("visible/cases.json.gz", VISIBLE), ("hidden/cases.json.gz", HIDDEN))}
    fragments = sorted((HERE / "cases").glob("*.json"))
    inputs = hashlib.sha256(b"".join(p.read_bytes() for p in fragments)).hexdigest()
    manifest = {"benchmark": "cfs", "environment": validate["environment"], "input_sha256": inputs,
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
    p = sub.add_parser("mutants"); p.add_argument("--source", default="/opt/ref/cfs"); p.set_defaults(func=cmd_mutants)
    p = sub.add_parser("record"); p.add_argument("validate"); p.add_argument("mutants")
    p.set_defaults(func=cmd_record)
    args = parser.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
