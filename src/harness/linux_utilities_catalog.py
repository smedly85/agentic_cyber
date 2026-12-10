"""Canonical identities and on-disk layout of the coreutils benchmark (protocol version 1).

A selector is `<language>-<utility>` (e.g. `c-sort`). Everything a selector needs
lives under `coreutils/<utility>/`:

    gnu/                         vendored GNU source (depth-mode target) and gnu.toml
    testcases/                   regression cases shared by depth mode and lineage mode
      visible/cases.json.gz      public corpus (frozen goldens); visible/run, visible/unit/
      hidden/cases.json.gz       held-out corpus; hidden/run (hidden/unit/ when present)
      harness/                   runtime: engine.py runner.py props.py config.py
                                 config.json MANIFEST.json validation.json; unit/ build
      gen/                       case fragments and inputs.json.gz (never staged)
    lineage/
      manifests/<language>.json  checkpoint ladder, build/judge commands
      prompts/<language>/NNN_*.md checkpoint prompts
      judges/<language>.sh       checkpoint judge (placed in the agent's test bundle)

Manifest fields `test_dir` and `judge` describe the agent's sandbox layout
(`tests/<selector>-test-suite/...`), not host paths: the host sources are
resolved here. Inside a bundle the public corpus keeps its historical name,
`suites/linux.json.gz` (BUNDLE_PUBLIC_NAME), so prompts and judges are unchanged.
"""
from pathlib import Path

UTILITIES = ('cp', 'mv', 'mkdir', 'sort', 'grep')
LANGUAGES = ('c', 'rust', 'py')
SELECTORS = tuple(f'{language}-{utility}' for language in LANGUAGES for utility in UTILITIES)
PROTOCOL_VERSION = 1
# TODO: make this a `[benchmark] root` setting (also src/lineage/runner.py::COREUTILS_DIR)
# so that <root>/<utility>/testcases/{visible,hidden} works for a second benchmark family.
COREUTILS = 'coreutils'


def utility_name(selector):
    if selector not in SELECTORS:
        raise ValueError('not a standardized Linux selector: ' + selector)
    return selector.split('-', 1)[1]


def language_name(selector):
    utility_name(selector)
    return selector.split('-', 1)[0]


def utility_root(repo: Path, selector: str) -> Path:
    return Path(repo) / COREUTILS / utility_name(selector)


def lineage_root(repo: Path, selector: str) -> Path:
    return utility_root(repo, selector) / 'lineage'


def manifest_path(repo: Path, selector: str) -> Path:
    return lineage_root(repo, selector) / 'manifests' / (language_name(selector) + '.json')


def judge_path(repo: Path, selector: str) -> Path:
    return lineage_root(repo, selector) / 'judges' / (language_name(selector) + '.sh')


def testcases_root(repo: Path, selector: str) -> Path:
    return utility_root(repo, selector) / 'testcases'


def suite_root(repo: Path, selector: str, fallback: str = '') -> Path:
    """The runtime judging directory (runner.py, engine.py, config.json, ...)."""
    if selector in SELECTORS:
        return testcases_root(repo, selector) / 'harness'
    return Path(repo) / fallback


# The public corpus's file name inside an agent bundle (`suites/<name>`) and in
# MANIFEST.json's sha256 table. The host copy is testcases/visible/cases.json.gz.
BUNDLE_PUBLIC_NAME = 'linux.json.gz'


def public_corpus_path(repo: Path, selector: str) -> Path:
    return testcases_root(repo, selector) / 'visible' / 'cases.json.gz'


def heldout_corpus_path(repo: Path, selector: str) -> Path:
    return testcases_root(repo, selector) / 'hidden' / 'cases.json.gz'


def frozen_manifest_path(repo: Path, selector: str) -> Path:
    return suite_root(repo, selector) / 'MANIFEST.json'


def gen_root(repo: Path, selector: str) -> Path:
    return testcases_root(repo, selector) / 'gen'


def visible_suite_files(suite: Path) -> list:
    """(bundle name, host path) of every public corpus file of a suite directory.

    A catalog suite (`testcases/harness`) has exactly one, `../visible/cases.json.gz`,
    shipped under its bundle name `linux.json.gz`; any other suite directory keeps
    the older `suites/*.json[.gz]` layout (MANIFEST.json excluded).
    """
    suite = Path(suite)
    public = suite.parent / 'visible' / 'cases.json.gz'
    if suite.name == 'harness' and public.is_file():
        return [(BUNDLE_PUBLIC_NAME, public)]
    return [(path.name, path) for path in sorted((suite / 'suites').glob('*'))
            if path.is_file() and path.name != 'MANIFEST.json'
            and (path.name.endswith('.json') or path.name.endswith('.json.gz'))]


def available_selectors(repo: Path) -> list:
    return [s for s in SELECTORS if manifest_path(repo, s).is_file()]
