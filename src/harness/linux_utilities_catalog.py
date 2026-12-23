"""Canonical identities and on-disk layout of the benchmarks (protocol version 1).

A selector is `<language>-<utility>` (e.g. `c-sort`). Everything a selector needs
lives under `<root>/<utility>/`, where the root is the utility's benchmark family
(`coreutils/` for cp, mv, mkdir, sort and grep; `5g/` for nas; `cfs/` for fsw; see
BENCHMARK_ROOTS):

    gnu/                         vendored GNU source (depth-mode target) and gnu.toml (coreutils only)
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
PROTOCOL_VERSION = 1
COREUTILS = 'coreutils'

# Benchmark families: each is a top-level folder with the same per-target layout
# (<root>/<utility>/{lineage,testcases}). A utility can have its lineage files
# before it is a registered selector: REGISTERED lists only targets whose test
# cases, judge and boundary probe exist, because code that loops over every
# selector needs all three.
BENCHMARK_ROOTS = {
    COREUTILS: UTILITIES,
    '5g': ('nas',),
    'cfs': ('fsw',),
}
ROOT_OF = {utility: root for root, utilities in BENCHMARK_ROOTS.items() for utility in utilities}
ALL_UTILITIES = tuple(ROOT_OF)
REGISTERED = UTILITIES + ('nas', 'fsw')
SELECTORS = tuple(f'{language}-{utility}' for language in LANGUAGES for utility in REGISTERED)


def utility_name(selector):
    if selector not in SELECTORS:
        raise ValueError('not a standardized Linux selector: ' + selector)
    return selector.split('-', 1)[1]


def language_name(selector):
    utility_name(selector)
    return selector.split('-', 1)[0]


def benchmark_root(utility: str) -> str:
    """The top-level folder of a utility: `cp` -> `coreutils`, `nas` -> `5g`."""
    if utility not in ROOT_OF:
        raise ValueError('not a benchmark utility: ' + utility)
    return ROOT_OF[utility]


def _laid_out(selector: str) -> tuple:
    """(language, utility) of any selector with a benchmark folder, registered or not."""
    language, _, utility = selector.partition('-')
    if language not in LANGUAGES or utility not in ROOT_OF:
        raise ValueError('not a benchmark selector: ' + selector)
    return language, utility


def benchmark_utility(selector: str) -> str:
    """The utility of any selector with a benchmark folder (`c-nas` -> `nas`), registered
    or not. Case selection and the prompt checks use it, so a target's prompts are
    checked before it is registered; everything that runs a candidate uses utility_name."""
    return _laid_out(selector)[1]


def utility_root(repo: Path, selector: str) -> Path:
    utility = _laid_out(selector)[1]
    return Path(repo) / benchmark_root(utility) / utility


def lineage_root(repo: Path, selector: str) -> Path:
    return utility_root(repo, selector) / 'lineage'


def manifest_path(repo: Path, selector: str) -> Path:
    return lineage_root(repo, selector) / 'manifests' / (_laid_out(selector)[0] + '.json')


def judge_path(repo: Path, selector: str) -> Path:
    return lineage_root(repo, selector) / 'judges' / (_laid_out(selector)[0] + '.sh')


def testcases_root(repo: Path, selector: str) -> Path:
    return utility_root(repo, selector) / 'testcases'


def suite_root(repo: Path, selector: str, fallback: str = '') -> Path:
    """The runtime judging directory (runner.py, engine.py, config.json, ...)."""
    try:
        _laid_out(selector)
    except ValueError:
        return Path(repo) / fallback
    return testcases_root(repo, selector) / 'harness'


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


def laid_out_selectors(repo: Path) -> list:
    """Every selector with a manifest, registered or not (registered ones: available_selectors)."""
    return [f'{language}-{utility}' for utility in ALL_UTILITIES for language in LANGUAGES
            if manifest_path(repo, f'{language}-{utility}').is_file()]
