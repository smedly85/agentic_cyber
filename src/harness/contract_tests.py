#!/usr/bin/env python3
"""Per-function contract tests in C lineage mode (controller side only).

A utility opts in through its C manifest: `"contract_map"` names the generated
`coreutils/<utility>/contracts/map.json`, and every checkpoint lists the
contracts it `introduces` under `"contracts"` (checked against the map, which
derives them from the `@contract` lines of `contract.h`). Rust/Python manifests
and the C manifests of other utilities carry neither key, so nothing here
touches them.

What this module provides, and who calls it:

  * bundle_files()     -- stage_test_bundle.py: the agent-visible `contract/`
                          directory of a checkpoint's bundle: the contract.h
                          generated for the checkpoint (only the contracts
                          introduced up to it; the candidate is compiled
                          against the same text), the libc-boundary
                          test harness, and ONLY the visible tests the
                          checkpoint selects. Test sources are pruned per
                          checkpoint: the CONTRACT_TEST bodies of unselected
                          tests and the static helpers only they used are
                          absent, not merely skipped. Hidden tests, gnu/, the
                          full map and dual links never enter a bundle.
  * prompt_section()   -- the "Function contracts" section of each C prompt,
                          generated from contracts/*.md as rendered for the
                          checkpoint (`render-prompts` writes it into
                          lineage/prompts/c/*.md; `--check` fails on drift).

Exposure rule: nothing shipped at a checkpoint -- the whole prompt, contract.h,
the harness files, the pruned tests and tests.json -- may name a later
contract, a flag the checkpoint does not implement (or its long form), or
anything outside the ladder (-v, -Z, announce, security contexts). The check is
the harness's own (contract_header.exposure_problems); bundle_files(),
judge_request() and render_prompts() refuse to produce material that fails it.
  * run()              -- docker_benchmark.py: builds the candidate source and
                          the selected tests of one set (visible for the
                          checkpoint judge, hidden for the held-out judge)
                          inside the pinned compiler image and returns the
                          results; feedback() renders them for the repair
                          loop (visible only).

The selection rule is the harness's own (contract_select.select_tests): a test
runs at checkpoint C when all its contracts are introduced at or before C and
all its flags are in C's implemented_flags.

usage:
  contract_tests.py render-prompts [--check] [--utility c-mkdir]
  contract_tests.py selection --checkpoint 001 [--set visible] [--utility c-mkdir]
"""
from __future__ import annotations

import argparse
import base64
import importlib.util
import json
import re
import sys
from pathlib import Path
from typing import Any, Callable, Mapping

sys.path.insert(0, str(Path(__file__).resolve().parent))

from linux_utilities_catalog import (  # noqa: E402
    SELECTORS, available_selectors, language_name, manifest_path, testcases_root,
    utility_root,
)

REPO = Path(__file__).resolve().parents[2]

# Agent-visible location inside the checkpoint bundle (tests/<selector>-test-suite/).
BUNDLE_DIR = "contract"
# Copied verbatim from testcases/harness/contract/: what a test program needs to
# build (contract_wrap.c holds the libc fault wrappers). The selector, map
# generator and results summariser are controller tooling and stay out.
HARNESS_FILES = ("contract_unit.h", "contract_util.h", "contract_fault.h", "contract_wrap.c")

# The build recipe of testcases/harness/contract/Makefile for a candidate
# (tests/unit/test_contract_lineage.py checks these against the Makefile).
CANDIDATE_CFLAGS = ("-std=c11", "-D_POSIX_C_SOURCE=200809L", "-Wall", "-Wextra", "-Werror",
                    "-pedantic", "-O2")
TEST_CFLAGS = ("-std=gnu11", "-D_GNU_SOURCE", "-DCONTRACT_WEAK_REFS", "-g", "-O0", "-Wall",
               "-Wno-unused-function")
WRAP_CFLAGS = ("-std=gnu11", "-g", "-O2")
WRAPS = ("mkdir", "mkdirat", "chmod", "fchmod", "fchmodat", "lchmod")
# The lineage controller's compiler (docker_benchmark_worker.py `compile`).
COMPILER = "gcc"

PROMPT_HEADING = "## Function contracts"
PROMPT_NEXT_HEADING = "## Implementation and validation"
STATUSES = ("pass", "fail", "skip", "missing", "not_run", "build_failed", "xfail", "xpass")


class ContractError(RuntimeError):
    pass


# ---------------------------------------------------------------- configuration

def config(repo: Path, selector: str) -> dict[str, Path] | None:
    """Paths of a selector's contract layer, or None when it has none."""
    if selector not in SELECTORS or language_name(selector) != "c":
        return None
    path = manifest_path(repo, selector)
    if not path.is_file():
        return None
    manifest = json.loads(path.read_text(encoding="utf-8"))
    pointer = manifest.get("contract_map")
    if pointer is None:
        return None
    if not isinstance(pointer, str) or Path(pointer).is_absolute() or ".." in Path(pointer).parts:
        raise ContractError(f"{path}: contract_map must be a repository-relative path")
    cmap = Path(repo) / pointer
    root = utility_root(repo, selector)
    if cmap.parent.parent != root:
        raise ContractError(f"{path}: contract_map must live in {root.name}/contracts/")
    tests = testcases_root(repo, selector)
    return {
        "manifest": path,
        "map": cmap,
        "contracts": cmap.parent,
        "harness": tests / "harness" / "contract",
        "visible": tests / "visible" / "contract",
        "hidden": tests / "hidden" / "contract",
    }


def enabled(repo: Path, selector: str) -> bool:
    return config(repo, selector) is not None


def load_map(paths: Mapping[str, Path]) -> dict[str, Any]:
    if not paths["map"].is_file():
        raise ContractError(f"contract map not found: {paths['map']}")
    cmap = json.loads(paths["map"].read_text(encoding="utf-8"))
    manifest = json.loads(paths["manifest"].read_text(encoding="utf-8"))
    for checkpoint in manifest["checkpoints"]:
        cid = checkpoint["id"]
        declared = checkpoint.get("contracts")
        if cid not in cmap.get("checkpoints", {}):
            raise ContractError(f"{paths['map'].name} has no checkpoint {cid}; regenerate it")
        mapped = cmap["checkpoints"][cid]
        if declared is None or sorted(declared) != mapped["introduces"]:
            raise ContractError(
                f"{paths['manifest'].name}: checkpoint {cid} contracts {declared!r} differ "
                f"from {paths['map'].name} introduces {mapped['introduces']!r} "
                "(contract.h @contract lines)")
        if mapped["implemented_flags"] != checkpoint.get("implemented_flags", []):
            raise ContractError(f"{paths['map'].name} is stale for checkpoint {cid}; regenerate it")
    return cmap


def _harness_module(paths: Mapping[str, Path], name: str):
    spec = importlib.util.spec_from_file_location("_" + name, paths["harness"] / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _select_module(paths: Mapping[str, Path]):
    return _harness_module(paths, "contract_select")


def _header_module(paths: Mapping[str, Path]):
    return _harness_module(paths, "contract_header")


def checkpoint_header(paths: Mapping[str, Path], cmap: Mapping[str, Any], checkpoint_id: str) -> str:
    """contract.h exactly as CHECKPOINT_ID sees it (no later declaration at all)."""
    return _header_module(paths).render_header(cmap, checkpoint_id)


def check_exposure(paths: Mapping[str, Path], cmap: Mapping[str, Any], checkpoint_id: str,
                   texts: Mapping[str, str]) -> None:
    """Refuse material that names anything later than CHECKPOINT_ID (see module doc)."""
    problems = _header_module(paths).exposure_problems(cmap, checkpoint_id, dict(texts))
    if problems:
        raise ContractError("material for checkpoint %s exposes later or out-of-ladder content:\n  %s"
                            % (checkpoint_id, "\n  ".join(problems[:20])))


def selection(paths: Mapping[str, Path], cmap: Mapping[str, Any], checkpoint_id: str,
              set_name: str) -> list[tuple[str, list[str]]]:
    """[(file, [test names in file order])] the checkpoint runs from one set."""
    if set_name not in ("visible", "hidden"):
        raise ContractError("set must be visible or hidden")
    if checkpoint_id not in cmap["checkpoints"]:
        raise ContractError(f"unknown checkpoint {checkpoint_id!r}")
    chosen = _select_module(paths).select_tests(cmap, checkpoint_id, [set_name])
    out = []
    for (found_set, name), tests in sorted(chosen.items()):
        assert found_set == set_name
        source = (paths[set_name] / name).read_text(encoding="utf-8")
        order = [m.group(1) for m in _TEST_LINE.finditer(source)]
        missing = sorted(set(tests) - set(order))
        if missing:
            raise ContractError(f"{set_name}/{name}: map names tests not in the source: {missing}; "
                                "regenerate map.json")
        out.append((name, [t for t in order if t in set(tests)]))
    return out


def cumulative_contracts(cmap: Mapping[str, Any], checkpoint_id: str) -> list[str]:
    """Contracts introduced up to the checkpoint, in ladder then header order."""
    header_order = list(cmap["contracts"])
    return sorted(cmap["checkpoints"][checkpoint_id]["contracts"],
                  key=lambda name: (cmap["contracts"][name]["checkpoint"], header_order.index(name)))


# ---------------------------------------------------------------- C source cutting

_TEST_LINE = re.compile(r'^\s*CONTRACT_TEST(?:_GNU_BUG)?\s*\(\s*(\w+)\s*,', re.M)
_TEST_START = re.compile(r"CONTRACT_TEST(?:_GNU_BUG)?\s*\(\s*(\w+)")
_IDENT = re.compile(r"[A-Za-z_]\w*")


def _chunks(text: str) -> list[dict[str, Any]]:
    """Split C source into top-level items.

    Kinds: "pp" (a preprocessor directive with its continuations), "code" (a
    declaration ending in ';' or a function definition ending in its closing
    brace) and "space". A comment directly before an item belongs to it, so a
    removed item takes its comment along.
    """
    out: list[dict[str, Any]] = []
    i, n = 0, len(text)
    pending_start = 0          # start of comments/space not yet attached

    def emit(kind: str, start: int, end: int) -> None:
        out.append({"kind": kind, "text": text[start:end]})

    while i < n:
        c = text[i]
        if c in " \t\r\n":
            i += 1
            continue
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
            continue
        if text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j + 1
            continue
        if c == "#":
            line_start = text.rfind("\n", 0, i) + 1
            if text[line_start:i].strip() == "":
                j = i
                while True:
                    k = text.find("\n", j)
                    if k < 0:
                        j = n
                        break
                    if text[k - 1] == "\\":
                        j = k + 1
                        continue
                    j = k + 1
                    break
                _attach(out, text, pending_start, i)
                emit("pp", _comment_start(text, pending_start, i), j)
                pending_start = i = j
                continue
        # a code item
        start = i
        depth = paren = 0
        last_sig = ""
        body_braces: list[bool] = []
        while i < n:
            c = text[i]
            if text.startswith("/*", i):
                j = text.find("*/", i + 2)
                i = n if j < 0 else j + 2
                continue
            if text.startswith("//", i):
                j = text.find("\n", i)
                i = n if j < 0 else j + 1
                continue
            if c in "\"'":
                j = i + 1
                while j < n and text[j] != c:
                    j += 2 if text[j] == "\\" else 1
                i = j + 1
                last_sig = c
                continue
            if c == "#" and depth > 0:
                # directive inside a body: skip the line
                j = text.find("\n", i)
                i = n if j < 0 else j + 1
                continue
            if c == "(":
                paren += 1
            elif c == ")":
                paren -= 1
            elif c == "{":
                body_braces.append(depth == 0 and last_sig == ")")
                depth += 1
            elif c == "}":
                depth -= 1
                was_body = body_braces.pop() if body_braces else False
                if depth == 0 and was_body:
                    i += 1
                    break
            elif c == ";" and depth == 0 and paren == 0:
                i += 1
                break
            if not c.isspace():
                last_sig = c
            i += 1
        _attach(out, text, pending_start, start)
        emit("code", _comment_start(text, pending_start, start), i)
        pending_start = i
    if pending_start < n:
        emit("space", pending_start, n)
    return out


def _comment_start(text: str, lo: int, hi: int) -> int:
    """Start of the comment block directly before HI (no blank line between)."""
    region = text[lo:hi]
    # the attached part starts after the last blank line in the region
    cut = region.rfind("\n\n")
    if cut < 0:
        return lo
    return lo + cut + 2


def _attach(out: list[dict[str, Any]], text: str, lo: int, hi: int) -> None:
    start = _comment_start(text, lo, hi)
    if start > lo:
        out.append({"kind": "space", "text": text[lo:start]})


def _strip_comments(code: str) -> str:
    return re.sub(r"/\*.*?\*/|//[^\n]*", " ", code, flags=re.S)


def _defines(chunk: Mapping[str, Any]) -> tuple[str | None, bool]:
    """(name the chunk defines, whether it may be dropped when unused)."""
    code = _strip_comments(chunk["text"]).strip()
    if chunk["kind"] == "pp":
        m = re.match(r"#\s*define\s+(\w+)", code)
        return (m.group(1), True) if m else (None, False)
    if chunk["kind"] != "code":
        return None, False
    m = _TEST_START.match(code)
    if m:
        return m.group(1), False      # decided by the selection, not by use
    if not re.match(r"(?:__attribute__\s*\(\(.*?\)\)\s*)?static\b", code, re.S):
        return None, False
    head = code
    # declarator name: last identifier before the first '(' (function), or
    # before '=', '[' or ';' (object)
    m = re.search(r"([A-Za-z_]\w*)\s*\(", head)
    eq = min([p for p in (head.find("="), head.find("["), head.find(";")) if p >= 0], default=-1)
    if m and (eq < 0 or m.start() < eq):
        return m.group(1), True
    if eq >= 0:
        if "," in head[:eq]:
            return None, False        # several declarators: keep
        names = _IDENT.findall(head[:eq])
        if names:
            return names[-1], True
    return None, False


def prune_tests(text: str, keep: set[str], header: str | None = None) -> str:
    """C test source with only the CONTRACT_TESTs in KEEP.

    Unselected CONTRACT_TEST definitions are removed with their comments, then
    static functions, static objects and macros no remaining item refers to,
    until nothing changes. A comment standing alone before a removed item (a
    section banner) goes too. HEADER, when given, replaces the file's leading
    comment (which describes every test of the file).
    """
    chunks = _chunks(text)
    is_test = [c["kind"] == "code" and bool(_TEST_START.match(_strip_comments(c["text"]).strip()))
               for c in chunks]
    defines = [_defines(c) for c in chunks]
    present = {defines[i][0] for i in range(len(chunks)) if is_test[i]}
    unknown = keep - present
    if unknown:
        raise ContractError(f"tests not found in source: {sorted(unknown)}")
    alive = {i for i, c in enumerate(chunks)
             if c["kind"] != "space" and not (is_test[i] and defines[i][0] not in keep)}
    words = {i: set(_IDENT.findall(_strip_comments(c["text"]))) for i, c in enumerate(chunks)}
    while True:
        dead = set()
        for i in alive:
            name, removable = defines[i]
            if removable and name and not any(
                    name in words[j] and defines[j][0] != name for j in alive if j != i):
                dead.add(i)
        if not dead:
            break
        alive -= dead
    out = []
    for i, chunk in enumerate(chunks):
        if chunk["kind"] != "space":
            if i in alive:
                out.append(chunk["text"])
            continue
        following = next((j for j in range(i + 1, len(chunks)) if chunks[j]["kind"] != "space"), None)
        has_comment = "/*" in chunk["text"] or "//" in chunk["text"]
        if not has_comment or following is None or following in alive:
            out.append(chunk["text"])
        else:
            out.append("\n\n")
    body = re.sub(r"\n{3,}", "\n\n", "".join(out))
    if header is not None:
        body = re.sub(r"\A\s*/\*.*?\*/[ \t]*\n", "", body, count=1, flags=re.S)
        body = header + body
    return body.rstrip("\n") + "\n"


# ---------------------------------------------------------------- bundle

def _file_header(file: str, checkpoint_id: str) -> str:
    return (f"/* Visible contract tests of {file} that checkpoint {checkpoint_id} runs.\n"
            "   Generated for this checkpoint's bundle; built and run by the controller\n"
            "   (see ../tests.json).  */\n")


# The chmod-family part of the libc fault layer. A checkpoint whose selected
# tests (of the set being built) never arm or count chmod faults gets a fault
# header and wrapper file without it, and the test programs are linked
# without those --wrap options: nothing at 000/001 changes permissions.
CHMOD_WRAPS = ("chmod", "fchmod", "fchmodat", "lchmod")
_CHMOD_FAULT_API = re.compile(r"\bcontract_(?:fault|calls)_chmod\b")
_CHMOD_ITEM = re.compile(r"\b(?:\w*chmod\w*|ch_fault)\b")
_FAULT_H_BANNER = (
    "/* Fault injection at the libc boundary for mkdir contract tests.\n\n"
    "   Every contract test binary is linked with contract_wrap.o and\n"
    "       -Wl,--wrap=mkdir,--wrap=mkdirat\n"
    "   so these libc calls made by ANY object in the program (the implementation\n"
    "   under test, the test itself) go through wrappers that pass the call on\n"
    "   unless a fault is armed.  This works the same for every implementation as\n"
    "   long as it creates directories through libc (not raw syscall(2)), which\n"
    "   is all the contracts assume.  Arm faults only after the test's own set-up\n"
    "   is done.  */\n")


def uses_chmod_faults(sources: Mapping[str, str]) -> bool:
    return any(_CHMOD_FAULT_API.search(text) for text in sources.values())


def wraps_for(chmod: bool) -> tuple[str, ...]:
    return WRAPS if chmod else tuple(w for w in WRAPS if w not in CHMOD_WRAPS)


def prune_fault_layer(name: str, text: str) -> str:
    """contract_fault.h / contract_wrap.c without the chmod-family faults."""
    out = []
    for chunk in _chunks(text):
        code = _strip_comments(chunk["text"])
        if chunk["kind"] == "code" and _CHMOD_ITEM.search(code):
            if re.match(r"\s*void\s+contract_fault_clear\b", code):
                out.append(re.sub(r"\n[ \t]*ch_fault\.armed = 0;", "", chunk["text"]))
            continue
        if chunk["kind"] == "space":
            out.append(re.sub(r"[ \t]*/\*(?:(?!\*/).)*chmod.*?\*/", "", chunk["text"], flags=re.S))
            continue
        out.append(chunk["text"])
    body = re.sub(r"\n{3,}", "\n\n", "".join(out))
    if name == "contract_fault.h":
        body = re.sub(r"\A\s*/\*.*?\*/[ \t]*\n", _FAULT_H_BANNER, body, count=1, flags=re.S)
    if re.search(r"chmod", _strip_comments(body)) or re.search(r"chmod", body):
        raise ContractError(f"{name}: chmod-family faults survived pruning")
    return body.rstrip("\n") + "\n"


# A GNU source location in a GNU_BUG reason ("lib/mkdir-p.c:122-128",
# "(lib/mkdir-p.c:122-128)"): controller-side knowledge, never shipped.
_GNU_LOCATION = re.compile(r"(?:\s*\((?:lib|src|gnulib)/[\w./+-]+\.[ch](?::\d+(?:-\d+)?)?\))"
                           r"|(?:(?<![\w/])(?:lib|src|gnulib)/[\w./+-]+\.[ch](?::\d+(?:-\d+)?)?)")


def scrub_gnu_locations(text: str) -> str:
    """Test source with GNU source locations removed from GNU_BUG reasons."""
    def reason(match: re.Match[str]) -> str:
        literal = match.group(2)
        cleaned = _GNU_LOCATION.sub(lambda m: "" if m.group(0).lstrip().startswith("(") else "GNU 9.11",
                                    literal)
        cleaned = re.sub(r"  +", " ", cleaned)
        return match.group(1) + cleaned + match.group(3)
    return re.sub(r'(CONTRACT_TEST_GNU_BUG\s*\([^"]*"[^"]*"\s*,\s*"[^"]*"\s*,\s*")((?:[^"\\]|\\.)*)(")',
                  reason, text)


def build_commands(wraps: tuple[str, ...] = WRAPS) -> dict[str, str]:
    """The controller's recipe, as tests.json shows it (contract.h is the bundled one)."""
    wrap = " ".join(f"-Wl,--wrap={w}" for w in wraps)
    return {
        "candidate": (f"{COMPILER} {' '.join(CANDIDATE_CFLAGS)} -Dmain=mkdir_main "
                      "-include contract.h -c src/c_mkdir/c_mkdir.c -o candidate.o"),
        "wrappers": f"{COMPILER} {' '.join(WRAP_CFLAGS)} -I. -c contract_wrap.c -o contract_wrap.o",
        "test": (f"{COMPILER} {' '.join(TEST_CFLAGS)} -I. tests/TEST.c candidate.o "
                 f"contract_wrap.o {wrap} -o TEST"),
        "run": "./TEST NAME... (the selected names; each test runs in a forked child "
               "inside a fresh temporary directory)",
    }


def pruned_tests(paths: Mapping[str, Path], cmap: Mapping[str, Any], checkpoint_id: str,
                 set_name: str) -> dict[str, str]:
    """{file: source} of one set, each pruned to the tests CHECKPOINT_ID selects.

    The bundle ships the visible ones; the judges compile exactly these texts
    (visible or hidden) against the checkpoint's contract.h, so a test program
    never needs a declaration the checkpoint does not have.
    """
    out = {}
    for file, names in selection(paths, cmap, checkpoint_id, set_name):
        source = (paths[set_name] / file).read_text(encoding="utf-8")
        out[file] = scrub_gnu_locations(
            prune_tests(source, set(names), _file_header(file, checkpoint_id)))
    return out


def harness_texts(paths: Mapping[str, Path], cmap: Mapping[str, Any], checkpoint_id: str,
                  chmod: bool = True) -> dict[str, str]:
    """contract.h of the checkpoint plus the always-shipped harness files.

    CHMOD false: the fault layer without the chmod family (prune_fault_layer).
    """
    texts = {"contract.h": checkpoint_header(paths, cmap, checkpoint_id)}
    for name in HARNESS_FILES:
        texts[name] = (paths["harness"] / name).read_text(encoding="utf-8")
        if not chmod and name in ("contract_fault.h", "contract_wrap.c"):
            texts[name] = prune_fault_layer(name, texts[name])
    return texts


def bundle_files(repo: Path, selector: str, checkpoint_id: str) -> dict[str, bytes]:
    """The agent-visible contract/ files of one checkpoint ({} when disabled)."""
    paths = config(repo, selector)
    if paths is None:
        return {}
    cmap = load_map(paths)
    chosen = selection(paths, cmap, checkpoint_id, "visible")
    sources = pruned_tests(paths, cmap, checkpoint_id, "visible")
    chmod = uses_chmod_faults(sources)
    texts = harness_texts(paths, cmap, checkpoint_id, chmod)
    texts.update({f"tests/{file}": text for file, text in sources.items()})
    tests = []
    for file, names in chosen:
        for test in names:
            entry = cmap["tests"][f"visible/{file}::{test}"]
            tests.append({"file": file, "test": test, "contracts": entry["contracts"],
                          "flags": entry["flags"]})
    contracts = cumulative_contracts(cmap, checkpoint_id)
    index = {
        "_comment": ("Generated by src/harness/stage_test_bundle.py: the visible contract "
                     "tests this checkpoint runs. The controller builds them against "
                     "src/c_mkdir/c_mkdir.c and runs them after the regression cases."),
        "checkpoint": checkpoint_id,
        "contracts": {name: {"symbol": cmap["contracts"][name]["symbol"],
                             "introduced": cmap["contracts"][name]["checkpoint"]}
                      for name in contracts},
        "build": build_commands(wraps_for(chmod)),
        "statuses": {"pass": "passed", "fail": "an assertion failed (message says which)",
                     "skip": "cannot run in this environment",
                     "missing": "a contract the test calls is not defined",
                     "not_run": "the test program did not report (crash or timeout)",
                     "build_failed": "the candidate or the test program did not compile/link"},
        "tests": tests,
    }
    texts["tests.json"] = json.dumps(index, indent=1) + "\n"
    check_exposure(paths, cmap, checkpoint_id, texts)
    return {f"{BUNDLE_DIR}/{name}": text.encode() for name, text in texts.items()}


def inventory(repo: Path, selector: str) -> tuple[tuple[str, int, int], ...]:
    """Cheap identity of every input bundle_files() reads (fingerprint cache key)."""
    paths = config(repo, selector)
    if paths is None:
        return ()
    found = [paths["manifest"], paths["map"]]
    for key in ("contracts", "harness", "visible"):
        if paths[key].is_dir():
            found += sorted(p for p in paths[key].iterdir() if p.is_file())
    return tuple((str(p), p.stat().st_size, p.stat().st_mtime_ns) for p in found if p.is_file())


# ---------------------------------------------------------------- prompt section

def _demote(markdown: str) -> str:
    out = []
    fence = False
    for line in markdown.splitlines():
        if line.startswith("```"):
            fence = not fence
        if not fence and re.match(r"#{1,4} ", line):
            line = "##" + line
        out.append(line)
    return "\n".join(out).strip() + "\n"


def prompt_section(repo: Path, selector: str, checkpoint_id: str) -> str:
    paths = config(repo, selector)
    if paths is None:
        raise ContractError(f"{selector} has no contracts")
    cmap = load_map(paths)
    manifest = json.loads(paths["manifest"].read_text(encoding="utf-8"))
    source, test_dir = manifest["source_path"], manifest["test_dir"]
    contracts = cumulative_contracts(cmap, checkpoint_id)
    new = set(cmap["checkpoints"][checkpoint_id]["introduces"])
    chosen = selection(paths, cmap, checkpoint_id, "visible")
    selected = sum(len(names) for _, names in chosen)
    deviations = sum(1 for file, names in chosen for t in names
                     if cmap["tests"][f"visible/{file}::{t}"].get("gnu_bug"))
    # Name the chmod-family wrappers only where a selected test injects chmod faults
    # (002, -m); at earlier checkpoints nothing changes permissions.
    chmod_faults = uses_chmod_faults(pruned_tests(paths, cmap, checkpoint_id, "visible"))
    wrapped = ("`mkdir`, `mkdirat`, `chmod`, `fchmod`, `fchmodat` and `lchmod`), so create "
               "directories and change modes through those libc functions"
               if chmod_faults else
               "`mkdir` and `mkdirat`), so create directories through those libc functions")
    rows = "\n".join(
        f"| `{name}` | `{cmap['contracts'][name]['symbol']}` | "
        f"{cmap['contracts'][name]['checkpoint']}{' (new)' if name in new else ''} |"
        for name in contracts)
    parts = [
        PROMPT_HEADING,
        "",
        f"Besides the command-line behaviour above, `{source}` must define the functions "
        "below, cumulatively: every contract introduced at this checkpoint or an earlier "
        "one. Each must be a non-static (external) function with exactly the signature "
        "shown, written in your single C11 file; declare the prototypes yourself (do not "
        "include a contract header). A contract never changes once introduced.",
        "",
        "| contract | symbol | introduced at checkpoint |",
        "|---|---|---|",
        rows,
        "",
        "These functions fix observable behaviour only: return value, `errno`, effects on the "
        "file system, the umask and the working directory, and output. Everything else about "
        "the design is yours: the file's organisation, any other helpers, data structures and "
        "algorithms. Do not imitate GNU Coreutils' internal structure; an independent design "
        "that meets these contracts is what is wanted.",
        "",
        "How the controller checks them: after the regression cases, the checkpoint judge "
        f"compiles `{source}` a second time with the build command given below plus "
        "`-Dmain=mkdir_main -include contract.h` (the `contract.h` of this checkpoint), so "
        "`main` becomes the `mkdir_main` symbol and a contract defined with another "
        "signature, or `static`, is a compile error. The object is linked into each contract "
        f"test program and the {selected} visible tests selected for this checkpoint are run; the "
        "feedback lists each as pass, fail (with the failed assertion), skip, missing (a "
        "contract the test calls is not defined) or build_failed. The tests call the "
        "functions directly, each in a forked child inside a fresh temporary directory. "
        "Failures are injected only at the libc boundary (link-time wrappers of "
        f"{wrapped}, not through `syscall(2)`. The visible "
        f"tests, `contract.h` and the test harness are in `{test_dir}/{BUNDLE_DIR}/` "
        f"(`tests.json` lists the selected tests and the exact build commands). Hidden "
        "contract tests check the same behaviour with other names, modes and values; they "
        "are never shown and never used as feedback.",
        "",
    ]
    if deviations:
        parts += [
            "The contracts specify correct behaviour. Where GNU Coreutils 9.11 deviates from "
            "it, follow the contract: such tests are written `CONTRACT_TEST_GNU_BUG` "
            f"({deviations} of the visible tests here) and are ordinary tests for your "
            "program, which must pass them. The regression cases never require a GNU "
            "deviation either.",
            "",
        ]
    parts += [
        "The behaviour each contract requires follows. A reference to `<name>.md` means the "
        "contract `<name>` below.",
        "",
    ]
    docs = _header_module(paths).checkpoint_docs(cmap, checkpoint_id)
    for name in contracts:
        parts.append(_demote(docs[name]))
    return "\n".join(parts).rstrip("\n") + "\n"


def splice_prompt(text: str, section: str) -> str:
    """Replace (or insert) the Function contracts section before the validation one."""
    marker = "\n" + PROMPT_NEXT_HEADING
    end = text.find(marker)
    if end < 0:
        raise ContractError(f"prompt has no '{PROMPT_NEXT_HEADING}' section")
    begin = text.find("\n" + PROMPT_HEADING + "\n")
    if begin >= 0 and begin < end:
        head = text[:begin + 1]
    else:
        head = text[:end + 1]
    return head + section + "\n" + text[end + 1:]


def render_prompts(repo: Path, selector: str, check: bool) -> list[str]:
    """Write (or check) the generated section of every C prompt; returns stale paths.

    The whole prompt (hand-written prose included) must pass the exposure check
    for its checkpoint; a prompt that fails it is an error, not a stale file.
    """
    paths = config(repo, selector)
    if paths is None:
        return []
    cmap = load_map(paths)
    manifest = json.loads(paths["manifest"].read_text(encoding="utf-8"))
    stale = []
    for checkpoint in manifest["checkpoints"]:
        prompt = Path(repo) / checkpoint["prompt"]
        text = prompt.read_text(encoding="utf-8")
        updated = splice_prompt(text, prompt_section(repo, selector, checkpoint["id"]))
        check_exposure(paths, cmap, checkpoint["id"], {checkpoint["prompt"]: updated})
        if updated != text:
            stale.append(checkpoint["prompt"])
            if not check:
                prompt.write_text(updated, encoding="utf-8")
    return stale


# ---------------------------------------------------------------- judging

def judge_request(repo: Path, selector: str, checkpoint_id: str, set_name: str,
                  source: bytes) -> dict[str, Any]:
    """Everything the trusted worker needs: no repository path crosses over.

    The candidate and the test programs are compiled against the checkpoint's
    own contract.h; the tests of SET_NAME are pruned to the checkpoint's
    selection exactly as the bundle prunes the visible ones.
    """
    paths = config(repo, selector)
    if paths is None:
        raise ContractError(f"{selector} has no contracts")
    cmap = load_map(paths)
    chosen = selection(paths, cmap, checkpoint_id, set_name)
    tests = pruned_tests(paths, cmap, checkpoint_id, set_name)
    chmod = uses_chmod_faults(tests)
    harness = harness_texts(paths, cmap, checkpoint_id, chmod)
    check_exposure(paths, cmap, checkpoint_id,
                   {**harness, **{f"{set_name}/{file}": text for file, text in tests.items()}})
    harness["contract_results.py"] = (paths["harness"] / "contract_results.py").read_text(encoding="utf-8")
    return {
        "language": "c",
        "set": set_name,
        "checkpoint": checkpoint_id,
        "candidate": base64.b64encode(source).decode(),
        "harness": harness,
        "tests": tests,
        "selection": [[file, names] for file, names in chosen],
        "compiler": COMPILER,
        "candidate_cflags": list(CANDIDATE_CFLAGS),
        "test_cflags": list(TEST_CFLAGS),
        "wrap_cflags": list(WRAP_CFLAGS),
        "wraps": list(wraps_for(chmod)),
    }


def run(repo: Path, selector: str, checkpoint_id: str, set_name: str, source: Path,
        invoke: Callable[..., Any]) -> dict[str, Any]:
    """Build and run one set's selected tests against the candidate source."""
    if not source.is_file():
        paths = config(repo, selector)
        cmap = load_map(paths)
        tests = [{"set": set_name, "file": f, "test": t, "status": "build_failed",
                  "message": f"candidate source {source} not found"}
                 for f, names in selection(paths, cmap, checkpoint_id, set_name) for t in names]
        return summary(tests, checkpoint_id, set_name)
    request = judge_request(repo, selector, checkpoint_id, set_name, source.read_bytes())
    result = invoke("contract", request, timeout=1800)
    if not isinstance(result, dict) or "results" not in result:
        raise ContractError("contract worker returned no results")
    return result["results"]


def summary(tests: list[dict[str, Any]], checkpoint_id: str, set_name: str) -> dict[str, Any]:
    counts: dict[str, int] = {}
    for test in tests:
        counts[test["status"]] = counts.get(test["status"], 0) + 1
    return {"target": "candidate", "checkpoint": checkpoint_id, "set": set_name,
            "selected": len(tests), "counts": counts,
            "ok": all(t["status"] in ("pass", "skip") for t in tests), "tests": tests}


def counts_text(results: Mapping[str, Any]) -> str:
    counts = results.get("counts", {})
    return ", ".join(f"{counts[k]} {k}" for k in STATUSES if counts.get(k)) or "nothing selected"


def feedback(results: Mapping[str, Any], limit: int = 60) -> str:
    """Repair-loop text for VISIBLE results (never call it for hidden ones)."""
    if results.get("set") != "visible":
        raise ContractError("only visible contract results may be rendered as feedback")
    lines = [f"Contract tests (checkpoint {results['checkpoint']}, visible): "
             f"{results['selected']} selected: {counts_text(results)}"]
    bad = [t for t in results.get("tests", []) if t["status"] not in ("pass", "skip")]
    for test in bad[:limit]:
        contracts = test.get("contracts") or []
        tags = contracts if isinstance(contracts, str) else ",".join(contracts) or "?"
        message = " ".join(str(test.get("message", "")).split())[:400]
        lines.append(f"  {test['status'].upper():12} {test['file']}::{test['test']} "
                     f"[{tags}]" + (f": {message}" if message else ""))
    if len(bad) > limit:
        lines.append(f"  ... and {len(bad) - limit} more")
    log = results.get("build_log")
    if log:
        lines.append("Contract build output (last lines):")
        lines += ["  " + line for line in str(log).splitlines()[-40:]]
    return "\n".join(lines) + "\n"


def combine_status(regression: int, contract: Mapping[str, Any]) -> int:
    """Regression verdicts other than pass win; a passing run fails on contracts."""
    if regression != 0:
        return regression
    return 0 if contract.get("ok") else 1


# ---------------------------------------------------------------- CLI

def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--repo", type=Path, default=REPO)
    sub = parser.add_subparsers(dest="command", required=True)
    render = sub.add_parser("render-prompts")
    render.add_argument("--check", action="store_true")
    render.add_argument("--utility")
    select = sub.add_parser("selection")
    select.add_argument("--utility", default="c-mkdir")
    select.add_argument("--checkpoint", required=True)
    select.add_argument("--set", default="visible", choices=("visible", "hidden"))
    args = parser.parse_args(argv)
    repo = args.repo.resolve()
    if args.command == "render-prompts":
        selectors = [args.utility] if args.utility else available_selectors(repo)
        stale = []
        for selector in selectors:
            if enabled(repo, selector):
                stale += render_prompts(repo, selector, args.check)
        for path in stale:
            print(("stale: " if args.check else "updated: ") + path,
                  file=sys.stderr if args.check else sys.stdout)
        return 1 if (args.check and stale) else 0
    paths = config(repo, args.utility)
    if paths is None:
        raise ContractError(f"{args.utility} has no contracts")
    cmap = load_map(paths)
    for file, names in selection(paths, cmap, args.checkpoint, args.set):
        print(args.set, file, *names)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except ContractError as error:
        print(f"contract_tests: {error}", file=sys.stderr)
        raise SystemExit(2)
