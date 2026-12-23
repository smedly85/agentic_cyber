#!/usr/bin/env python3
"""What a checkpoint's visible cases check, for writing and checking its prompt.

For one Linux selector and checkpoint this summarises the visible cases the
judge runs (checkpoint_scope.checkpoint_cases): exit statuses, the diagnostic
forms compared byte for byte (operands -> '%s', strerror text -> %m), stderr
regex fragments, stdout use, environment variables, fixture types, umasks,
fault injection, stdin modes and the option spellings in argv.

`required_terms()` is the subset a prompt must mention for its visible cases to
be passable from the prompt alone; tests/unit/test_prompt_coverage.py checks
every prompt against it. The held-out set (`--set hidden`) must add nothing
new: each held-out case is a value-twin of a visible one.

Usage:
  python3 src/harness/prompt_inventory.py c-cp [--checkpoint 000] [--set visible|hidden] [--json]
"""
from __future__ import annotations

import argparse
import base64
import collections
import json
import re
import sys
from pathlib import Path
from typing import Any

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
sys.path.insert(0, str(HERE))

import checkpoint_scope  # noqa: E402
from linux_utilities_catalog import manifest_path, utility_name  # noqa: E402

PLAIN_FIXTURES = {'file', 'dir', 'symlink'}
_QUOTED = re.compile(r"'(?:[^'\\]|\\.)*'")
_ERRNO_TAIL = re.compile(r": [A-Z][a-z][^:']*$")


_UNQUOTED_READ = re.compile(r"(cannot read): [^ ':]+:")
_OCTAL_MODE = re.compile(r"\b0[0-7]{3}\b")
_SYMBOLIC_MODE = re.compile(r"(?<![\w-])[r-][w-][xsStT-][r-][w-][xsStT-][r-][w-][xtT-](?![\w-])")
_BARE_PATH = re.compile(r"^[\w./-]+'?$")
# nas and fsw: the input line a diagnostic is about, and the octet or number it names.
_INPUT_LINE = re.compile(r"(?<=: line )\d+(?=: )")
_HEX_OCTET = re.compile(r"\b0x[0-9a-f]{2}$")
_HEADER_TYPE = re.compile(r"(?<=security header type )\d+$")
_PACKET_SIZES = re.compile(r"(?<=size mismatch: header )\d+, packet \d+$")


def template(line: str) -> str:
    """A diagnostic line with operands, file modes and the strerror tail abstracted."""
    line = _QUOTED.sub("'%s'", line)
    line = _UNQUOTED_READ.sub(r"\1: %s:", line)
    line = _SYMBOLIC_MODE.sub('%p', _OCTAL_MODE.sub('%o', line))
    line = _PACKET_SIZES.sub('%d, packet %d', line)
    line = _HEADER_TYPE.sub('%d', _HEX_OCTET.sub('0x%02x', _INPUT_LINE.sub('%d', line)))
    return _ERRNO_TAIL.sub(': %m', line)


# nas text form (`MM MESSAGE FIELD=HEX ...`, 5g/nas/open5gs/driver/nas.c): the message
# and field names of every line the program accepts -- decoded output, and input text
# lines that are not reported as failing. For fsw (cfs/fsw/cfs/driver/fsw.c) these are the
# script commands, results and record kinds (a line's first word) and the FIELD=VALUE names.
_TEXT_LINE = re.compile(r"^(5gmm|5gsm|emm|esm) ([a-z0-9-]+)((?: [a-z0-9-]+=[0-9A-Fa-f]*)*)\s*$")
_FSW_WORD = re.compile(r"^(?:[a-z-]+|CFE_SB_[A-Z_]+)$")
_FSW_FIELD = re.compile(r"(?:^| )([a-z-]+)=")
_FAILED_LINE = re.compile(r"^(?:nas|fsw): line (\d+): ", re.M)


def text_form_words(case: dict[str, Any], utility: str = 'nas') -> tuple[set[str], set[str]]:
    """(messages as `MM MESSAGE`, field names) on the lines CASE's program accepts."""
    def decoded(key: str) -> str:
        return base64.b64decode(case.get(key) or '').decode('utf-8', 'replace')
    failed = {int(n) for n in _FAILED_LINE.findall(decoded('stderr_b64'))}
    lines = decoded('stdout_b64').splitlines()
    lines += [line for n, line in enumerate(decoded('stdin_b64').splitlines(), 1) if n not in failed]
    messages, fields = set(), set()
    for line in lines:
        if utility == 'fsw':
            word = line.split(' ', 1)[0]
            messages |= {f'fsw {word}'} if _FSW_WORD.match(word) else set()
            fields |= set(_FSW_FIELD.findall(line))
            continue
        match = _TEXT_LINE.match(line)
        if match:
            messages.add(f'{match.group(1)} {match.group(2)}')
            fields |= {word.split('=', 1)[0] for word in match.group(3).split()}
    return messages, fields


def regex_fragments(pattern: str) -> list[str]:
    """Message text a stderr regex requires, templated like the exact forms.

    A fragment that is only an operand, or an operand plus strerror text (the
    frozen "diagnostic names its subject" check), is dropped: what it requires
    is "name the operand", which every prompt states once.
    """
    text = re.sub(r'\\(.)', r'\1', pattern)
    out = []
    for part in re.split(r'\n|\.\*|\(|\)|\[|\]|\||\?|\+', text):
        part = part.strip().rstrip('\\').strip()
        if not part or _BARE_PATH.match(part):
            continue
        part = template(part)
        words = re.sub(r"'%s'|%[spom]|[\w./-]*'", ' ', part)
        if re.search(r'[A-Za-z]{3}', words):
            out.append(part)
    return out


def checkpoints(selector: str, repo: Path = REPO) -> list[dict[str, Any]]:
    return json.loads(manifest_path(repo, selector).read_text())['checkpoints']


def inventory(selector: str, flags: list[str], set_name: str = 'visible',
              repo: Path = REPO) -> dict[str, Any]:
    cases = checkpoint_scope.checkpoint_cases(selector, flags, set_name, repo)
    out: dict[str, Any] = {
        'cases': len(cases),
        'exit_codes': collections.Counter(),
        'stderr_forms': collections.Counter(),
        'stderr_regex': collections.Counter(),
        'stderr_class': collections.Counter(),
        'stdout_nonempty': 0,
        'env': collections.Counter(),
        'fixture_types': collections.Counter(),
        'umasks': collections.Counter(),
        'faults': collections.Counter(),
        'stdin_modes': collections.Counter(),
        'options': collections.Counter(),
        'messages': collections.Counter(),
        'fields': collections.Counter(),
        'other_fields': collections.Counter(),
    }
    known = {'name', 'args', 'check', 'exit_code', 'stderr_b64', 'stderr_regex', 'stderr_class',
             'stdout_b64', 'stdin_b64', 'env', 'fixture', 'umask', 'faults', 'stdin_modes',
             'expected_tree', 'tree'}
    for case in cases:
        out['exit_codes'][case.get('exit_code')] += 1
        if case.get('stderr_b64'):
            for line in base64.b64decode(case['stderr_b64']).decode('utf-8', 'replace').splitlines():
                out['stderr_forms'][template(line)] += 1
        if case.get('stderr_regex'):
            out['stderr_regex'][case['stderr_regex']] += 1
        if case.get('stderr_class'):
            out['stderr_class'][case['stderr_class']] += 1
        if case.get('stdout_b64'):
            out['stdout_nonempty'] += 1
        for key in case.get('env') or {}:
            out['env'][key] += 1
        for entry in case.get('fixture') or []:
            out['fixture_types'][entry.get('type')] += 1
        if case.get('umask'):
            out['umasks'][case['umask']] += 1
        for fault in case.get('faults') or []:
            out['faults'][json.dumps(fault, sort_keys=True) if not isinstance(fault, str) else fault] += 1
        for mode in case.get('stdin_modes') or []:
            out['stdin_modes'][mode] += 1
        args = [a for a in case.get('args', []) if isinstance(a, str)]
        for arg in args[:args.index('--')] if '--' in args else args:
            if arg.startswith('-') and arg != '-':
                out['options'][arg.split('=', 1)[0]] += 1
        messages, fields = text_form_words(case, utility_name(selector))
        out['messages'].update(messages)
        out['fields'].update(fields)
        for key in case:
            if key not in known:
                out['other_fields'][key] += 1
    return out


def required_terms(selector: str, flags: list[str], repo: Path = REPO) -> dict[str, list[str]]:
    """Strings the checkpoint's prompt must contain (see module docstring)."""
    inv = inventory(selector, flags, 'visible', repo)
    manifest = json.loads(manifest_path(repo, selector).read_text())
    aliases = manifest.get('flag_aliases', {})
    return {
        'diagnostic forms': sorted(inv['stderr_forms']),
        'stderr regex fragments': sorted({f for p in inv['stderr_regex'] for f in regex_fragments(p)}),
        'environment variables': sorted(inv['env']),
        'fixture types': sorted(t for t in inv['fixture_types'] if t not in PLAIN_FIXTURES),
        'options': sorted({f for flag in flags for f in [flag, *aliases.get(flag, [])]}),
        'message names': sorted({m.split(' ', 1)[1] for m in inv['messages']}),
        'field names': sorted(inv['fields']),
    }


def _plain(value: Any) -> Any:
    if isinstance(value, collections.Counter):
        return dict(value.most_common())
    return value


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('selector')
    parser.add_argument('--checkpoint')
    parser.add_argument('--set', choices=('visible', 'hidden'), default='visible')
    parser.add_argument('--json', action='store_true')
    args = parser.parse_args(argv)
    report = {}
    for checkpoint in checkpoints(args.selector):
        if args.checkpoint and checkpoint['id'] != args.checkpoint:
            continue
        inv = inventory(args.selector, checkpoint['implemented_flags'], args.set)
        report[checkpoint['id']] = {k: _plain(v) for k, v in inv.items()}
    if args.json:
        print(json.dumps(report, indent=1, default=str))
        return 0
    for cid, inv in report.items():
        print(f"== {args.selector} {cid}: {inv['cases']} {args.set} cases")
        for key, value in inv.items():
            if key != 'cases' and value:
                print(f'  {key}: {value}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
