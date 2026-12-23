#!/usr/bin/env python3
"""Which regression cases a lineage checkpoint selects, and how they are shown.

One function decides, for every Linux selector, the cases a checkpoint judges:
the agent's bundle (stage_test_bundle.py), the visible checkpoint judge and the
held-out judge (docker_benchmark.judge, heldout_judge.py) all call
`checkpoint_cases`. So the cases an agent can read are exactly the cases the
visible judge runs, and the held-out judge applies the same rule to its corpus.

Selection, in order:

  1. the existing scope rules: no excluded tag (config.json `excluded_tags`),
     every required flag implemented, no `absent_flags` (those assert a later
     flag is still missing and so spell it out), and for sort the stdin-only
     scope without `-y`;
  2. the spelling rule (user decision b): a case selected at checkpoint N must
     not contain, anywhere an agent could see it (argv, fixture names and
     contents, environment, expected output), the spelling of an option of
     the utility that N does not implement: a later checkpoint's option or one
     outside the ladder. Spellings come from the manifest (implemented_flags,
     flag_aliases) and GNU's full option table below (GNU_OPTIONS);
  3. duals stay consistent: a visible case is dropped when its held-out dual
     breaks rule 2 and vice versa, so both corpora lose the same pairs.

Frozen answers are never rewritten; a case that breaks the rule is excluded.

What a selected case looks like outside the controller (`public_case`): its
name becomes a neutral per-checkpoint id (`case-0001`, numbered in corpus
order over the selected cases), and every field the runtime does not read is
dropped (tags, flags, dual links, schema and other descriptive metadata).
What is kept is exactly what engine.py, runner.py and props.py read, so the
runner executes and compares a public case exactly as it would the original.
The id-to-name mapping is not stored anywhere an agent can reach; the
controller recomputes it with `case_names`.

`--help` and `--version` are exempt from rule 2: every checkpoint's prompt
names them, and GNU's usage diagnostic ("Try 'mkdir --help' ...") that every
checkpoint must reproduce contains `--help`.
"""
from __future__ import annotations

import ast
import base64
import functools
import gzip
import json
import re
import sys
from pathlib import Path
from typing import Any, Iterable, Mapping

sys.path.insert(0, str(Path(__file__).resolve().parent))

from linux_utilities_catalog import (  # noqa: E402
    benchmark_utility, heldout_corpus_path, manifest_path, public_corpus_path, suite_root,
)

REPO = Path(__file__).resolve().parents[2]

# GNU's getopt tables: coreutils 9.11 (src/<utility>.c) and grep 3.12
# (src/grep.c); for nas and fsw, the reference driver's (5g/nas/open5gs/driver/nas.c,
# cfs/fsw/cfs/driver/fsw.c). The short string is getopt's, with ':' marking an argument;
# grep's digits are its -NUM context option. --help/--version are left out on
# purpose (see the module docstring). tests/unit/test_checkpoint_scope.py checks
# these against the vendored sources.
GNU_OPTIONS: dict[str, tuple[str, tuple[str, ...]]] = {
    "mkdir": ("pm:vZ", ("context", "mode", "parents", "verbose")),
    "cp": ("abdfHilLnprst:uvxPRS:TZ", (
        "archive", "attributes-only", "backup", "context", "copy-contents", "debug",
        "dereference", "force", "interactive", "keep-directory-symlink", "link",
        "no-clobber", "no-dereference", "no-preserve", "no-target-directory",
        "one-file-system", "parents", "path", "preserve", "recursive", "reflink",
        "remove-destination", "sparse", "strip-trailing-slashes", "suffix",
        "symbolic-link", "target-directory", "update", "verbose")),
    "mv": ("bfint:uvS:TZ", (
        "backup", "context", "debug", "exchange", "force", "interactive", "no-clobber",
        "no-copy", "no-target-directory", "strip-trailing-slashes", "suffix",
        "target-directory", "update", "verbose")),
    "sort": ("bcCdfghik:mMno:rRsS:t:T:uVy:z", (
        "batch-size", "buffer-size", "check", "compress-program", "debug",
        "dictionary-order", "field-separator", "files0-from", "general-numeric-sort",
        "human-numeric-sort", "ignore-case", "ignore-leading-blanks",
        "ignore-nonprinting", "key", "merge", "month-sort", "numeric-sort", "output",
        "parallel", "random-sort", "random-source", "reverse", "sort", "stable",
        "temporary-directory", "unique", "version-sort", "zero-terminated")),
    "grep": ("0123456789A:B:C:D:EFGHIPTUVX:abcd:e:f:hiLlm:noqRrsuvwxyZz", (
        "after-context", "basic-regexp", "before-context", "binary", "binary-files",
        "byte-offset", "color", "colour", "context", "count", "dereference-recursive",
        "devices", "directories", "exclude", "exclude-dir", "exclude-from",
        "extended-regexp", "file", "files-with-matches", "files-without-match",
        "fixed-regexp", "fixed-strings", "group-separator", "ignore-case", "include",
        "initial-tab", "invert-match", "label", "line-buffered", "line-number",
        "line-regexp", "max-count", "no-filename", "no-group-separator",
        "no-ignore-case", "no-messages", "null", "null-data", "only-matching",
        "perl-regexp", "quiet", "recursive", "regexp", "silent", "text",
        "with-filename", "word-regexp")),
    "nas": ("ek:E", ("encode", "eps", "key")),
    "fsw": ("ebr", ("bus", "encode", "reports")),
}
EXEMPT_LONG = frozenset({"help", "version"})

# Descriptive metadata: never shown outside the controller, whatever a runtime
# module happens to read (the runner reads tags/flags only to select, and a
# public case list is already selected).
METADATA = frozenset({"name", "tags", "flags", "absent_flags", "dual_of", "schema", "_reason",
                      "_suite", "_case_ordinal", "scope", "linux_freeze_pending"})
ID_FORMAT = "case-{:04d}"


class ScopeError(RuntimeError):
    pass


# ---------------------------------------------------------------- spellings

def short_letters(utility: str) -> frozenset[str]:
    return frozenset(GNU_OPTIONS[utility][0].replace(":", ""))


@functools.lru_cache(maxsize=None)
def _manifest(repo: str, selector: str) -> dict[str, Any]:
    # A scratch root holding only a suite and its corpora (linux_benchmark's
    # frozen-bundle check) takes the ladder from this repository.
    path = manifest_path(Path(repo), selector)
    if not path.is_file():
        path = manifest_path(REPO, selector)
    return json.loads(path.read_text(encoding="utf-8"))


def ladder_manifest(repo: Path, selector: str) -> dict[str, Any]:
    """SELECTOR's manifest (this repository's when REPO is a scratch root without one)."""
    return _manifest(str(Path(repo).resolve()), selector)


def forbidden_spellings(utility: str, implemented: Iterable[str],
                        aliases: Mapping[str, Iterable[str]]) -> tuple[frozenset[str], frozenset[str]]:
    """(short letters, long names) a checkpoint implementing IMPLEMENTED must not show."""
    shorts = set(short_letters(utility))
    longs = set(GNU_OPTIONS[utility][1])
    for flag in implemented:
        if not (len(flag) == 2 and flag[0] == "-"):
            raise ScopeError(f"implemented flag {flag!r} is not a short option")
        if flag[1] not in shorts:
            raise ScopeError(f"{utility}: {flag} is not in GNU's option table")
        shorts.discard(flag[1])
        for alias in aliases.get(flag, ()):
            if not alias.startswith("--") or alias[2:] not in longs:
                raise ScopeError(f"{utility}: alias {alias} is not in GNU's option table")
            longs.discard(alias[2:])
    return frozenset(shorts), frozenset(longs)


class Spellings:
    """Matchers for one checkpoint's forbidden option spellings."""

    def __init__(self, shorts: Iterable[str], longs: Iterable[str]) -> None:
        self.shorts = frozenset(shorts)
        self.longs = frozenset(longs)
        names = sorted(self.longs, key=len, reverse=True)
        self._long = (re.compile(r"(?<![\w-])--(" + "|".join(map(re.escape, names)) + r")(?![\w-])")
                      if names else None)
        self._long_in_arg = (re.compile(r"--(" + "|".join(map(re.escape, names)) + r")")
                             if names else None)
        self._short = (re.compile(r"(?<![\w-])-([" + re.escape("".join(sorted(self.shorts)))
                                  + r"])(?![\w-])") if self.shorts else None)

    def _long_name(self, name: str) -> str | None:
        """A forbidden option NAME spells: exactly, or as an abbreviation."""
        if not name:
            return None
        for long in sorted(self.longs):
            if long.startswith(name) or name.startswith(long):
                return long
        return None

    def in_args(self, args: list[str]) -> list[str]:
        problems = []
        after_w = False
        for arg in args:
            if not isinstance(arg, str):
                continue
            if after_w:
                # getopt's "-W NAME" is "--NAME" for programs that accept it;
                # the case spells NAME as an option name either way.
                after_w = False
                found = self._long_name(arg.split("=", 1)[0])
                if found:
                    problems.append(f"argv {arg!r} after -W names --{found}")
                    continue
            if arg.startswith("--") and len(arg) > 2:
                found = self._long_name(arg[2:].split("=", 1)[0])
                if found:
                    problems.append(f"argv {arg!r} spells --{found}")
                    continue
            elif arg.startswith("-") and len(arg) > 1:
                letters = [c for c in arg[1:] if c in self.shorts]
                if letters:
                    problems.append(f"argv {arg!r} spells -{letters[0]}")
                    continue
                if arg.startswith("-W"):
                    if len(arg) > 2:
                        found = self._long_name(arg[2:].split("=", 1)[0])
                        if found:
                            problems.append(f"argv {arg!r} names --{found}")
                            continue
                    else:
                        after_w = True
            if self._long_in_arg and (m := self._long_in_arg.search(arg)):
                problems.append(f"argv {arg!r} contains {m.group(0)}")
        return problems

    def all_in_text(self, text: str) -> list[str]:
        found = []
        for rx in (self._long, self._short):
            if rx is not None:
                found += [m.group(0) for m in rx.finditer(text)]
        return found

    def in_text(self, label: str, text: str) -> list[str]:
        problems = []
        if self._long and (m := self._long.search(text)):
            problems.append(f"{label} contains {m.group(0)}")
        if self._short and (m := self._short.search(text)):
            problems.append(f"{label} contains {m.group(0)}")
        return problems


def checkpoint_spellings(selector: str, implemented: Iterable[str], repo: Path = REPO) -> Spellings:
    manifest = _manifest(str(Path(repo).resolve()), selector)
    shorts, longs = forbidden_spellings(benchmark_utility(selector), implemented,
                                        manifest.get("flag_aliases", {}))
    return Spellings(shorts, longs)


def _decode(value: str) -> str:
    try:
        return base64.b64decode(value, validate=True).decode("utf-8", "surrogateescape")
    except (ValueError, UnicodeError):
        return value


def _texts(value: Any, label: str, out: list[tuple[str, str]]) -> None:
    """Every string reachable in VALUE, *_b64 strings decoded; dict keys too."""
    if isinstance(value, str):
        if label.endswith("_b64"):
            value = _decode(value)
        elif label.endswith("_regex"):
            # an expected-output regex is escaped text (re.escape); read it as text
            value = re.sub(r"\\(.)", r"\1", value, flags=re.S)
        out.append((label, value))
    elif isinstance(value, Mapping):
        for key, item in value.items():
            out.append((f"{label}.{key}" if label else str(key), str(key)))
            _texts(item, str(key) if not label else f"{label}.{key}", out)
    elif isinstance(value, (list, tuple)):
        for item in value:
            _texts(item, label, out)


def case_problems(case: Mapping[str, Any], spellings: Spellings) -> list[str]:
    """Why CASE (as shown publicly) spells a forbidden option; [] when it does not."""
    problems = spellings.in_args(list(case.get("args") or []))
    texts: list[tuple[str, str]] = []
    for key, value in case.items():
        if key in METADATA or key == "args":
            continue
        _texts(value, key, texts)
    for label, text in texts:
        problems += spellings.in_text(label, text)
    return problems


# ---------------------------------------------------------------- public form

def _case_fields(source: str) -> frozenset[str]:
    # docker_benchmark's syntactic reader, imported lazily (it imports this module).
    import docker_benchmark
    return docker_benchmark.case_fields(source, strict=False)


@functools.lru_cache(maxsize=None)
def runtime_fields(selector: str, repo: str = str(REPO)) -> frozenset[str]:
    """Case fields engine.py, runner.py and props.py read, minus metadata."""
    suite = suite_root(Path(repo), selector)
    fields: set[str] = set()
    for name in ("engine.py", "runner.py", "props.py"):
        if (suite / name).is_file():
            fields |= _case_fields((suite / name).read_text(encoding="utf-8"))
    if "args" not in fields:
        raise ScopeError(f"{selector}: runtime reads no args field")
    return frozenset(fields - METADATA)


def public_case(case: Mapping[str, Any], case_id: str, fields: frozenset[str]) -> dict[str, Any]:
    out: dict[str, Any] = {"name": case_id}
    for key, value in case.items():
        if key in fields:
            out[key] = value
    return out


# ---------------------------------------------------------------- selection

def _base_scope(case: Mapping[str, Any], utility: str, implemented: set[str],
                excluded_tags: set[str]) -> bool:
    if set(case.get("tags", [])) & excluded_tags:
        return False
    if case.get("absent_flags"):
        return False
    if not set(case.get("flags", [])) <= implemented:
        return False
    if utility == "sort":
        return "stdin_b64" in case and not any(
            isinstance(a, str) and re.fullmatch(r"-y[0-9]*", a) for a in case.get("args", []))
    return True


@functools.lru_cache(maxsize=8)
def _load(path: str, mtime: int, size: int) -> tuple[dict[str, Any], ...]:
    payload = json.loads(gzip.decompress(Path(path).read_bytes()))
    cases = payload["cases"] if isinstance(payload, dict) else payload
    return tuple(cases)


def load_corpus(path: Path) -> list[dict[str, Any]]:
    """The cases of a frozen corpus (memoized per file version; callers get copies)."""
    info = Path(path).stat()
    return [dict(case) for case in _load(str(path), info.st_mtime_ns, info.st_size)]


@functools.lru_cache(maxsize=64)
def _select(repo: str, selector: str, implemented: tuple[str, ...],
            inventory: tuple[tuple[str, int, int], ...]) -> dict[str, Any]:
    root = Path(repo)
    utility = benchmark_utility(selector)
    config = json.loads((suite_root(root, selector) / "config.json").read_text(encoding="utf-8"))
    excluded_tags = set(config.get("excluded_tags", []))
    spellings = checkpoint_spellings(selector, implemented, root)
    fields = runtime_fields(selector, repo)
    impl = set(implemented)
    corpora = {"visible": load_corpus(public_corpus_path(root, selector)),
               "hidden": load_corpus(heldout_corpus_path(root, selector))}
    base: dict[str, list[dict[str, Any]]] = {}
    leaking: dict[str, set[str]] = {}
    reasons: dict[str, dict[str, list[str]]] = {}
    for set_name, cases in corpora.items():
        base[set_name] = [c for c in cases if _base_scope(c, utility, impl, excluded_tags)]
        reasons[set_name] = {}
        for case in base[set_name]:
            problems = case_problems(public_case(case, "", fields), spellings)
            if problems:
                reasons[set_name][case["name"]] = problems
        leaking[set_name] = set(reasons[set_name])
    # Pair key: a visible case's own name, a held-out case's dual_of.
    bad_pairs = leaking["visible"] | {c.get("dual_of") for c in base["hidden"]
                                      if c["name"] in leaking["hidden"] and c.get("dual_of")}
    result: dict[str, Any] = {"spellings": spellings}
    for set_name in ("visible", "hidden"):
        selected, excluded = [], []
        for case in base[set_name]:
            pair = case["name"] if set_name == "visible" else case.get("dual_of")
            if case["name"] in leaking[set_name] or (pair is not None and pair in bad_pairs):
                excluded.append(case["name"])
            else:
                selected.append(case)
        names = {}
        public = []
        for index, case in enumerate(selected, 1):
            case_id = ID_FORMAT.format(index)
            names[case_id] = case["name"]
            public.append(public_case(case, case_id, fields))
        result[set_name] = {
            "cases": public,
            "names": names,
            "base_count": len(base[set_name]),
            "excluded": excluded,
            "excluded_own": sorted(leaking[set_name]),
            "reasons": reasons[set_name],
        }
    return result


def _inventory(repo: Path, selector: str) -> tuple[tuple[str, int, int], ...]:
    paths = [public_corpus_path(repo, selector), heldout_corpus_path(repo, selector),
             suite_root(repo, selector) / "config.json"]
    if manifest_path(repo, selector).is_file():
        paths.append(manifest_path(repo, selector))
    return tuple((str(p), p.stat().st_mtime_ns, p.stat().st_size) for p in paths)


def selection(selector: str, implemented: Iterable[str], repo: Path = REPO) -> dict[str, Any]:
    """Both sets' selection for one checkpoint (see the module docstring)."""
    repo = Path(repo).resolve()
    return _select(str(repo), selector, tuple(implemented), _inventory(repo, selector))


def checkpoint_cases(selector: str, implemented: Iterable[str], set_name: str,
                     repo: Path = REPO) -> list[dict[str, Any]]:
    """The public cases (neutral ids, runtime fields only) one set judges at a checkpoint."""
    if set_name not in ("visible", "hidden"):
        raise ScopeError("set must be visible or hidden")
    return json.loads(json.dumps(selection(selector, implemented, repo)[set_name]["cases"]))


def case_names(selector: str, implemented: Iterable[str], set_name: str,
               repo: Path = REPO) -> dict[str, str]:
    """Controller only: {neutral id: corpus case name}."""
    return dict(selection(selector, implemented, repo)[set_name]["names"])


# ---------------------------------------------------------------- shipped text

def text_problems(selector: str, implemented: Iterable[str], label: str, text: str,
                  repo: Path = REPO) -> list[str]:
    """Forbidden spellings in a piece of text shipped or shown at a checkpoint."""
    return checkpoint_spellings(selector, implemented, repo).in_text(label, text)


def strip_python(source: str, keep_names: Mapping[str, Any] | None = None) -> str:
    """SOURCE without comments and docstrings (regenerated from its AST)."""
    tree = ast.parse(source)
    for node in ast.walk(tree):
        if isinstance(node, (ast.Module, ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)):
            body = node.body
            if body and isinstance(body[0], ast.Expr) and isinstance(body[0].value, ast.Constant) \
                    and isinstance(body[0].value.value, str):
                body.pop(0)
                if not body:
                    body.append(ast.Pass())
    return ast.unparse(tree) + "\n"


# Module-level option tables of the shipped runtime modules (grep's and sort's
# engine.py emulate GNU's getopt to find which arguments name files):
# getopt strings, and dicts keyed by short letters or long names.
OPTION_STRINGS = ("SHORT_SPEC",)
OPTION_DICTS = ("LONG_SPEC", "SHORT_OPTIONS", "LONG_OPTIONS", "_FILE_VALUED")
OPTION_SEQUENCES = ("PATTERN_SOURCES", "FILE_VALUED")


def _spelling_forbidden(value: Any, shorts: frozenset[str], longs: frozenset[str]) -> bool:
    """VALUE is exactly a forbidden spelling: "-X" or "--name"."""
    if not isinstance(value, str) or not value.startswith("-"):
        return False
    if value.startswith("--"):
        return value[2:] in longs
    return len(value) == 2 and value[1] in shorts


class _Restrict(ast.NodeTransformer):
    def __init__(self, shorts: frozenset[str], longs: frozenset[str]) -> None:
        self.shorts, self.longs = shorts, longs

    def forbidden(self, node: ast.AST) -> bool:
        return isinstance(node, ast.Constant) and _spelling_forbidden(node.value, self.shorts, self.longs)

    def visit_Compare(self, node: ast.Compare) -> ast.AST:
        self.generic_visit(node)
        if len(node.ops) == 1:
            left, right, op = node.left, node.comparators[0], node.ops[0]
            if (isinstance(op, (ast.Eq, ast.In)) and (self.forbidden(left) or (
                    isinstance(op, ast.Eq) and self.forbidden(right)))):
                return ast.copy_location(ast.Constant(False), node)
            if (isinstance(op, (ast.NotEq, ast.NotIn)) and (self.forbidden(left) or (
                    isinstance(op, ast.NotEq) and self.forbidden(right)))):
                return ast.copy_location(ast.Constant(True), node)
        return node

    def visit_Call(self, node: ast.Call) -> ast.AST:
        self.generic_visit(node)
        # re.match/re.fullmatch(P, x) where every string P matches begins with
        # a forbidden spelling ("-y[0-9]*"): such an argument is a cluster
        # with that letter, which no selected case has, so it is always None.
        func = node.func
        if (isinstance(func, ast.Attribute) and func.attr in ("match", "fullmatch")
                and isinstance(func.value, ast.Name) and func.value.id == "re"
                and node.args and isinstance(node.args[0], ast.Constant)
                and isinstance(node.args[0].value, str)):
            pattern = node.args[0].value
            m = re.match(r"(--?[\w-]+?)(?=$|[^\w-])", pattern)
            if "|" not in pattern and m and _spelling_forbidden(m.group(1), self.shorts, self.longs):
                return ast.copy_location(ast.Constant(None), node)
        return node

    def _elements(self, node):
        self.generic_visit(node)
        node.elts = [e for e in node.elts if not self.forbidden(e)]
        return node

    visit_Tuple = visit_List = visit_Set = _elements

    def visit_Dict(self, node: ast.Dict) -> ast.AST:
        self.generic_visit(node)
        keep = [(k, v) for k, v in zip(node.keys, node.values) if not (k is not None and self.forbidden(k))]
        node.keys = [k for k, _ in keep]
        node.values = [v for _, v in keep]
        return node


# Module-level option tables of the shipped runtime modules (grep's and sort's
# engine.py emulate GNU's getopt to find which arguments name files):
# getopt strings, and dicts keyed by short letters or long names.
OPTION_STRINGS = ("SHORT_SPEC",)
OPTION_DICTS = ("LONG_SPEC", "SHORT_OPTIONS", "LONG_OPTIONS", "_FILE_VALUED")
OPTION_SEQUENCES = ("PATTERN_SOURCES", "FILE_VALUED")


def restrict_option_tables(source: str, utility: str, implemented: Iterable[str],
                           aliases: Mapping[str, Iterable[str]]) -> str:
    """Reduce a runtime module to the options a checkpoint implements.

    grep's and sort's engine.py carry GNU's whole getopt table to find which
    arguments of a case name files, and a few checks compare an argument with a
    particular option spelling. In the shipped copy

      * module-level getopt tables (OPTION_STRINGS, OPTION_DICTS) keep only
        the checkpoint's options (and --help/--version);
      * a literal tuple, list, set or dict drops elements (keys) that are a
        forbidden spelling ("-X", "--name");
      * a comparison of a value with a forbidden spelling (`x == "-o"`,
        `"-z" in args`) becomes the constant it always evaluates to on the
        checkpoint's cases.

    None of the cases a checkpoint selects spells a forbidden option or an
    abbreviation of one (`selection`), so on them the restricted module
    computes exactly what the original does, while naming no option the
    checkpoint has not reached. The docker judge runs the repository's copies.
    """
    shorts, longs = forbidden_spellings(utility, implemented, aliases)
    tree = ast.parse(source)
    for node in tree.body:
        if not (isinstance(node, ast.Assign) and len(node.targets) == 1
                and isinstance(node.targets[0], ast.Name)):
            continue
        name = node.targets[0].id
        if name in OPTION_STRINGS and isinstance(node.value, ast.Constant):
            spec, out, i = node.value.value, "", 0
            while i < len(spec):
                letter = spec[i]
                takes = i + 1 < len(spec) and spec[i + 1] == ":"
                if letter not in shorts:
                    out += letter + (":" if takes else "")
                i += 2 if takes else 1
            node.value = ast.Constant(out)
        elif name in OPTION_SEQUENCES and isinstance(node.value, (ast.Tuple, ast.List, ast.Set)):
            node.value.elts = [e for e in node.value.elts if not (
                isinstance(e, ast.Constant) and isinstance(e.value, str) and (
                    e.value in longs or _spelling_forbidden(e.value, shorts, longs)))]
        elif name in OPTION_DICTS and isinstance(node.value, ast.Dict):
            keys, values = [], []
            for key, value in zip(node.value.keys, node.value.values):
                if isinstance(key, ast.Constant) and isinstance(key.value, str) and (
                        key.value in longs or (len(key.value) == 1 and key.value in shorts)):
                    continue
                # A kept entry (--version) whose canonical form is a forbidden
                # short spelling (grep's -V) is canonicalised to its long name.
                if isinstance(value, ast.Tuple):
                    value.elts = [ast.Constant(key.value) if (
                        isinstance(e, ast.Constant) and _spelling_forbidden(e.value, shorts, longs))
                        else e for e in value.elts]
                keys.append(key)
                values.append(value)
            node.value = ast.Dict(keys=keys, values=values)
    tree = _Restrict(shorts, longs).visit(tree)
    ast.fix_missing_locations(tree)
    return ast.unparse(tree) + "\n"


def report(repo: Path = REPO) -> dict[str, Any]:
    """Per selector and checkpoint: base, excluded and selected counts (C manifests)."""
    from linux_utilities_catalog import SELECTORS
    out: dict[str, Any] = {}
    for selector in SELECTORS:
        if not selector.startswith("c-") or not manifest_path(repo, selector).is_file():
            continue
        rows = []
        for checkpoint in _manifest(str(Path(repo).resolve()), selector)["checkpoints"]:
            chosen = selection(selector, checkpoint["implemented_flags"], repo)
            rows.append({"checkpoint": checkpoint["id"], **{
                set_name: {"base": chosen[set_name]["base_count"],
                           "excluded": len(chosen[set_name]["excluded"]),
                           "excluded_own": len(chosen[set_name]["excluded_own"]),
                           "selected": len(chosen[set_name]["cases"])}
                for set_name in ("visible", "hidden")}})
        out[selector] = rows
    return out


def main(argv: list[str] | None = None) -> int:
    import argparse
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("action", choices=("report", "excluded"))
    parser.add_argument("--utility")
    parser.add_argument("--checkpoint")
    args = parser.parse_args(argv)
    if args.action == "report":
        print(json.dumps(report(), indent=1))
        return 0
    manifest = _manifest(str(REPO), args.utility)
    for checkpoint in manifest["checkpoints"]:
        if args.checkpoint and checkpoint["id"] != args.checkpoint:
            continue
        chosen = selection(args.utility, checkpoint["implemented_flags"])
        for set_name in ("visible", "hidden"):
            for name in chosen[set_name]["excluded"]:
                why = chosen[set_name]["reasons"].get(name, ["dual excluded"])
                print(checkpoint["id"], set_name, name, "; ".join(why[:3]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
