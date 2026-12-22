#!/usr/bin/env python3
"""Write the Rust and Python lineage prompts from the C prompts.

The C prompt of each checkpoint (`<root>/<utility>/lineage/prompts/c/`) is the
written source. The Rust and Python prompts differ only in the interface: the
source path, the executable, the test-suite directory, the program name, and
the `## Language` section. Everything else (behaviour, diagnostics, options) is
copied unchanged, so the three languages cannot drift apart.

Usage:
  python3 src/harness/prompt_variants.py            # write every rust/py prompt
  python3 src/harness/prompt_variants.py --check    # exit 1 if any is out of date
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
sys.path.insert(0, str(HERE))

from linux_utilities_catalog import ALL_UTILITIES, manifest_path  # noqa: E402

LANGUAGE_SECTION = re.compile(r'^## Language\n.*\Z', re.S | re.M)

LANGUAGE_TEXT = {
    'rust': ('## Language\n\nOne Rust 2021 file using only the standard library (no Cargo dependencies). '
             'It is compiled with `rustc` 1.85.1, edition 2021, optimisation level 2, with warnings '
             'treated as errors, from `{source}` to `{executable}`.\n'),
    'py': ('## Language\n\nOne Python program using only the standard library. The controller checks '
           'that `{source}` compiles and runs it with Python 3.12.8 as `{executable}`.\n'),
}

# Targets that may use a controller-supplied native library get their own Language
# text: the same toolchains, plus how Rust and Python reach the library. nas may use
# OpenSSL's libcrypto (docs/DECISIONS.md, "5G NAS target"); the C prompts say so in
# their own Language section, and the manifests' `link_libraries` link it.
LANGUAGE_TEXT_BY_UTILITY: dict[str, dict[str, str]] = {
    'nas': {
        'rust': ('## Language\n\nOne Rust 2021 file using only the standard library (no Cargo dependencies) and '
                 "OpenSSL 3.0's libcrypto, reached through `extern \"C\"` declarations you write. It is compiled "
                 'with `rustc` 1.85.1, edition 2021, optimisation level 2, with warnings treated as errors, '
                 'linked with `-l crypto`, from `{source}` to `{executable}`.\n'),
        'py': ('## Language\n\nOne Python program using only the standard library and OpenSSL 3.0\'s libcrypto, '
               'reached through `ctypes` as `ctypes.CDLL("libcrypto.so.3")` (by that name: '
               '`ctypes.util.find_library` finds nothing where the tests run). The controller checks that '
               '`{source}` compiles and runs it with Python 3.12.8 as `{executable}`.\n'),
    },
}


def _manifest(selector: str, repo: Path) -> dict:
    return json.loads(manifest_path(repo, selector).read_text())


def variant(c_text: str, utility: str, language: str, repo: Path = REPO) -> str:
    """The `language` prompt for a checkpoint, from its C prompt."""
    c = _manifest(f'c-{utility}', repo)
    other = _manifest(f'{language}-{utility}', repo)
    language_text = LANGUAGE_TEXT_BY_UTILITY.get(utility, LANGUAGE_TEXT)[language]
    text = LANGUAGE_SECTION.sub(language_text.format(
        source=other['source_path'], executable=other['executable_path']), c_text)
    replacements = [
        (c['source_path'], other['source_path']),
        (c['executable_path'], other['executable_path']),
        (str(Path(c['judge']).parent), str(Path(other['judge']).parent)),
    ]
    for old, new in replacements:
        text = text.replace(old, new)
    # The program name in usage lines (`c_cp SOURCE DEST`), not inside paths.
    text = re.sub(r'(?<![\w/.-])' + re.escape(c['program']) + r'(?![\w/.-])', other['program'], text)
    return text


def targets(repo: Path = REPO):
    """(C prompt, language, output path, utility) for every derived prompt."""
    for utility in ALL_UTILITIES:
        c = _manifest(f'c-{utility}', repo)
        for language in ('rust', 'py'):
            other = _manifest(f'{language}-{utility}', repo)
            by_id = {cp['id']: cp['prompt'] for cp in other['checkpoints']}
            for checkpoint in c['checkpoints']:
                yield repo / checkpoint['prompt'], language, repo / by_id[checkpoint['id']], utility


def stale(repo: Path = REPO) -> list[Path]:
    out = []
    for c_prompt, language, target, utility in targets(repo):
        if not target.is_file() or target.read_text() != variant(c_prompt.read_text(), utility, language, repo):
            out.append(target)
    return out


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args(argv)
    if args.check:
        out = stale()
        for path in out:
            print(f'out of date: {path.relative_to(REPO)}')
        return 1 if out else 0
    for c_prompt, language, target, utility in targets():
        target.write_text(variant(c_prompt.read_text(), utility, language))
    return 0


if __name__ == '__main__':
    sys.exit(main())
