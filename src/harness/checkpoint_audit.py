#!/usr/bin/env python3
"""Audit everything a C lineage agent sees at each checkpoint (user decision b).

For every C selector and checkpoint this stages the bundle
(stage_test_bundle.build_payload), renders the checkpoint prompt as the
controller does (prompt_render), produces a sample of judge feedback and
checks all of it:

  * judge feedback sample: the suite's own runner.py judges the checkpoint's
    visible cases (checkpoint_scope.checkpoint_cases, what docker_benchmark
    .judge sends) with every execution answered by a failing result -- the
    request/response path of docker_benchmark_worker's `judge` action, minus
    Docker -- so every case appears in the output with its argv and expected
    values; for c-mkdir the visible contract tests are rendered as failures by
    contract_tests.feedback; and repair_prompt.py renders the continuation
    prompt from that log and report;
  * findings: an option spelling the checkpoint does not implement (a later
    checkpoint's or one outside the ladder; checkpoint_scope), a later
    contract name or other exposure term (c-mkdir; contract_header), a GNU
    source path, a corpus case name, or a shipped case carrying descriptive
    metadata (tags, flags, dual links) or a non-neutral id.

`findings()` returns the list (empty when clean); tests/unit/test_checkpoint_audit.py
requires it to be empty. CLI: `checkpoint_audit.py [--utility c-mkdir]`.
"""
from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any, Iterable

sys.path.insert(0, str(Path(__file__).resolve().parent))

import checkpoint_scope  # noqa: E402
import contract_tests  # noqa: E402
import prompt_render  # noqa: E402
import stage_test_bundle  # noqa: E402
from linux_utilities_catalog import (  # noqa: E402
    SELECTORS, heldout_corpus_path, manifest_path, public_corpus_path, suite_root, utility_root,
)

REPO = Path(__file__).resolve().parents[2]
REPAIR_TEMPLATE = Path("coreutils/lineage/shared/repair_continuation_template.md")
ID = re.compile(r"case-\d{4}")
DESCRIPTIVE = ("tags", "flags", "absent_flags", "dual_of", "schema", "_reason")

# Drives the suite's runner exactly as the trusted worker does (engine.execute
# replaced by a responder), answering every execution with a failure.
_FEEDBACK_DRIVER = r'''
import dataclasses, json, sys, typing
suite, corpus, config, report = sys.argv[1:5]
sys.path.insert(0, suite)
import engine, runner
VALUES = {"exit_code": 97, "signal": None, "signal_name": None,
          "stdout": b"unexpected output\n", "stderr": b"unexpected diagnostic\n"}
def failing(case, cmd, **kwargs):
    values = {}
    for field in dataclasses.fields(engine.Result):
        if field.name in VALUES:
            values[field.name] = VALUES[field.name]
        elif field.default is dataclasses.MISSING and field.default_factory is dataclasses.MISSING:
            text = str(field.type)
            values[field.name] = (b"" if "bytes" in text else [] if "list" in text
                                  else {} if "dict" in text else False if "bool" in text else None)
    return engine.Result(**values)
engine.execute = failing
sys.argv = ["runner.py", corpus, "--config", config, "--jobs", "1",
            "--json-report", report, "--", "/candidate/program"]
try:
    runner.main()
except SystemExit:
    pass
'''


def gnu_path_pattern(selector: str, repo: Path) -> re.Pattern[str]:
    """GNU source paths: `lib|src|gnulib/<file>.c|h`, and `<file>.c|h:<line>`
    for a file of the vendored GNU tree (coreutils/<utility>/gnu)."""
    gnu = utility_root(repo, selector) / "gnu"
    names = sorted({p.name for p in gnu.rglob("*") if p.suffix in (".c", ".h")}, key=len,
                   reverse=True)
    located = (r"|(?<![\w/.-])(?:" + "|".join(map(re.escape, names)) + r"):\d+") if names else ""
    return re.compile(r"(?<![\w/.-])(?:lib|src|gnulib)/[\w./+-]+\.[ch]\b" + located)


def _corpus_names(selector: str, repo: Path) -> list[str]:
    names = set()
    for path in (public_corpus_path(repo, selector), heldout_corpus_path(repo, selector)):
        names |= {case["name"] for case in checkpoint_scope.load_corpus(path)}
    # long, distinctive names only: short ones ("nul", "text") are ordinary words
    return sorted(n for n in names if "-" in n and len(n) >= 10)


def feedback_sample(selector: str, checkpoint: dict[str, Any], repo: Path,
                    work: Path) -> tuple[str, Path]:
    """(judge output, JSON report) for the checkpoint's visible cases, all failing."""
    flags = checkpoint["implemented_flags"]
    cases = checkpoint_scope.checkpoint_cases(selector, flags, "visible", repo=repo)
    config = json.loads((suite_root(repo, selector) / "config.json").read_text())
    config.update(implemented=flags, excluded_tags=[])
    corpus, config_file, report = work / "corpus.json", work / "config.json", work / "report.json"
    corpus.write_text(json.dumps({"cases": cases}))
    config_file.write_text(json.dumps(config))
    result = subprocess.run([sys.executable, "-c", _FEEDBACK_DRIVER, str(suite_root(repo, selector)),
                             str(corpus), str(config_file), str(report)],
                            capture_output=True, text=True, timeout=900, cwd=str(work))
    if not report.is_file():
        raise RuntimeError(f"{selector} {checkpoint['id']}: runner produced no report: "
                           + result.stderr[-2000:])
    output = result.stdout
    data = json.loads(report.read_text())
    if contract_tests.enabled(repo, selector):
        paths = contract_tests.config(repo, selector)
        cmap = contract_tests.load_map(paths)
        tests = [{"set": "visible", "file": file, "test": name, "status": "fail",
                  "contracts": cmap["tests"][f"visible/{file}::{name}"]["contracts"],
                  "message": f"{file}:1: CHECK failed in {name}"}
                 for file, names in contract_tests.selection(paths, cmap, checkpoint["id"], "visible")
                 for name in names]
        results = contract_tests.summary(tests, checkpoint["id"], "visible")
        output += contract_tests.feedback(results)
        data["contract_tests"] = results
    report.write_text(json.dumps(data))
    return output, report


def repair_sample(selector: str, checkpoint: dict[str, Any], repo: Path, work: Path,
                  log: str, report: Path) -> str:
    manifest = json.loads(manifest_path(repo, selector).read_text())
    log_file = work / "feature.log"
    log_file.write_text("===== VALIDATION LOOP 1: checkpoint =====\n" + log)
    result = subprocess.run(
        [sys.executable, str(repo / "src/harness/repair_prompt.py"),
         "--template", str(repo / REPAIR_TEMPLATE),
         "--original-prompt", str(repo / checkpoint["prompt"]),
         "--program", manifest["program"], "--source-path", manifest["source_path"],
         "--loop-number", "1", "--max-loops", "3", "--test-dir", manifest["test_dir"],
         "--feature-test-log", str(log_file), "--feature-test-exit", "1",
         "--feature-json-report", str(report), "--repo", str(repo)],
        capture_output=True, text=True, timeout=120)
    if result.returncode != 0:
        raise RuntimeError(f"repair_prompt failed: {result.stderr[-1500:]}")
    return result.stdout


# A C compiler command line (the prompts' build recipe, tests.json's build
# commands): its options are the compiler's (`cc ... -o build/c_sort`), not the
# utility's.
_COMPILER_LINE = re.compile(r"(?m)^.*\b(?:cc|gcc|clang)\s+-.*$")


def option_spellings(spellings: checkpoint_scope.Spellings, text: str) -> list[str]:
    """Forbidden option spellings in TEXT as an agent reads it.

    Compiler command lines are left out. Escaped regex text (an expected
    stderr regex quoted in feedback, `r\\-\\-r\\-\\-`) is read both as written,
    where a backslash before a dash is part of the escape and not a word
    boundary, and unescaped, so `\\-r\\ not` still counts as `-r`.
    """
    text = _COMPILER_LINE.sub("", text)
    found = []
    # as written, unescaped once (a regex) and twice (a regex quoted by repr())
    for _ in range(3):
        found += spellings.all_in_text(re.sub(r"\\-", "\x00", text))
        text = re.sub(r"\\(.)", r"\1", text, flags=re.S)
    return found


def _decoded_files(files: dict[str, bytes]) -> dict[str, str]:
    return {name: data.decode("utf-8", "replace") for name, data in files.items()}


def checkpoint_findings(selector: str, checkpoint: dict[str, Any], repo: Path = REPO,
                        *, feedback: bool = True) -> list[str]:
    repo = Path(repo).resolve()
    cid = checkpoint["id"]
    flags = checkpoint["implemented_flags"]
    spellings = checkpoint_scope.checkpoint_spellings(selector, flags, repo)
    manifest = json.loads(manifest_path(repo, selector).read_text())
    payload = stage_test_bundle.build_payload(repo, manifest["test_dir"], checkpoint, selector)
    texts = _decoded_files(payload["files"])
    texts["BUNDLE.json"] = json.dumps(payload["manifest"], indent=2)
    texts["prompt"] = prompt_render.render_file(repo, repo / checkpoint["prompt"])
    if feedback:
        with tempfile.TemporaryDirectory(prefix="checkpoint-audit-") as temp:
            work = Path(temp)
            log, report = feedback_sample(selector, checkpoint, repo, work)
            texts["judge feedback"] = log
            texts["judge report"] = report.read_text()
            texts["repair prompt"] = repair_sample(selector, checkpoint, repo, work, log, report)
    found: list[str] = []
    where = f"{selector} {cid}"

    # Shipped cases: neutral ids, no descriptive metadata, no forbidden spelling.
    for name, data in payload["files"].items():
        if not name.startswith("suites/"):
            continue
        for case in json.loads(data)["cases"]:
            if not ID.fullmatch(str(case.get("name"))):
                found.append(f"{where}: {name}: case id {case.get('name')!r} is not neutral")
            for key in DESCRIPTIVE:
                if key in case:
                    found.append(f"{where}: {name}: {case['name']} carries {key!r}")
            found += [f"{where}: {name}: {case['name']}: {p}"
                      for p in checkpoint_scope.case_problems(case, spellings)]
        texts.pop(name)   # its strings were scanned per case above

    gnu = gnu_path_pattern(selector, repo)
    candidate_source = manifest["source_path"]
    names = _corpus_names(selector, repo)
    name_rx = re.compile(r"(?<![\w-])(" + "|".join(map(re.escape, names)) + r")(?![\w-])") if names else None
    for label, text in texts.items():
        for hit in sorted(set(option_spellings(spellings, text))):
            found.append(f"{where}: {label}: option spelling {hit}")
        for match in gnu.finditer(text):
            if match.group(0) != candidate_source:
                found.append(f"{where}: {label}: GNU source path {match.group(0)}")
                break
        if name_rx and (m := name_rx.search(text)):
            found.append(f"{where}: {label}: corpus case name {m.group(0)}")
    if contract_tests.enabled(repo, selector):
        paths = contract_tests.config(repo, selector)
        cmap = contract_tests.load_map(paths)
        header = contract_tests._header_module(paths)
        found += [f"{where}: {p}" for p in header.exposure_problems(cmap, cid, texts)]
    return found


def findings(selectors: Iterable[str] | None = None, repo: Path = REPO,
             *, feedback: bool = True) -> list[str]:
    repo = Path(repo).resolve()
    out: list[str] = []
    for selector in selectors or [s for s in SELECTORS if s.startswith("c-")]:
        manifest = json.loads(manifest_path(repo, selector).read_text())
        for checkpoint in manifest["checkpoints"]:
            out += checkpoint_findings(selector, checkpoint, repo, feedback=feedback)
    return out


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--utility", action="append")
    parser.add_argument("--no-feedback", action="store_true")
    args = parser.parse_args(argv)
    problems = findings(args.utility, feedback=not args.no_feedback)
    for problem in problems:
        print(problem)
    print(f"{len(problems)} finding(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    raise SystemExit(main())
