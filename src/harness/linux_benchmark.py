#!/usr/bin/env python3
"""Linux utilities preparation and bounded oracle validation.

Static inspection is host-safe. All other operations require the pinned Docker
environment. Candidate execution and formal runs remain disabled until a
separate, per-case execution adapter has been validated.
"""
from __future__ import annotations

import argparse
import base64
import copy
import gzip
import hashlib
import importlib
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
import tempfile

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO /'src'/'harness'))
from linux_utilities_catalog import (  # noqa: E402
    gen_root, judge_path, manifest_path, suite_root, testcases_root)
SELECTORS = ('c-cp', 'c-mv', 'c-mkdir', 'c-sort', 'c-grep')

# A frozen payload's members, relative to coreutils/<utility>/testcases/ (and laid
# out the same way under a validate/freeze --output directory).
PUBLIC = 'visible/cases.json.gz'
HELDOUT = 'hidden/cases.json.gz'
FROZEN_MANIFEST = 'harness/MANIFEST.json'
VALIDATION = 'harness/validation.json'
# MANIFEST.json's sha256 table names each corpus by the path it had when the
# corpora were first frozen (the public one is still suites/linux.json.gz inside an
# agent bundle). Kept so a re-freeze reproduces the committed MANIFEST.json byte
# for byte.
MANIFEST_NAMES = {PUBLIC: 'suites/linux.json.gz', HELDOUT: 'heldout/heldout_cases.json.gz'}


def read(path):
    data = path.read_bytes()
    return json.loads(gzip.decompress(data) if path.suffix == '.gz' else data)


def encode(value):
    return (json.dumps(value, sort_keys=True, indent=1, ensure_ascii=True) + '\n').encode()


def digest(data):
    return hashlib.sha256(data).hexdigest()


def environment(required_utilities=('cp', 'mv', 'mkdir', 'sort')):
    if platform.system() != 'Linux' or not Path('/.dockerenv').is_file():
        raise RuntimeError('Linux Docker is required; native execution is forbidden')
    if os.geteuid() == 0:
        raise RuntimeError('permission-sensitive validation must run as non-root')
    if subprocess.check_output(['uname', '-s'], text=True).strip() != 'Linux':
        raise RuntimeError('uname does not identify Linux')
    target = os.environ.get('BENCHMARK_ARCH')
    actual = platform.machine()
    if target not in ('aarch64', 'x86_64') or target != actual:
        raise RuntimeError(f'architecture mismatch: target={target!r}, actual={actual}')
    if platform.python_version() != '3.12.8':
        raise RuntimeError('Python 3.12.8 required')
    cc = subprocess.check_output(['gcc', '-dumpfullversion'], text=True).strip()
    if cc != '12.2.0':
        raise RuntimeError('GCC 12.2.0 required, got ' + cc)
    required_utilities = set(required_utilities)
    versions = {}
    for utility in ('cp', 'mv', 'mkdir', 'sort', 'grep'):
        binary = '/opt/gnu/bin/' + utility
        if not Path(binary).is_file():
            if utility in required_utilities:
                raise RuntimeError('required pinned oracle unavailable: ' + binary)
            continue
        line = subprocess.check_output([binary, '--version'], text=True).splitlines()[0]
        expected = ('grep (GNU grep) 3.12' if utility == 'grep'
                    else f'{utility} (GNU coreutils) 9.11')
        if line != expected:
            raise RuntimeError('oracle identity mismatch: ' + line)
        binary_sha256 = digest(Path(binary).read_bytes())
        versions[utility] = {'version': line, 'sha256': binary_sha256}
        if utility == 'grep':
            lock_path = REPO / 'coreutils/images.lock.json'
            if not lock_path.is_file():
                raise RuntimeError('GNU grep oracle lock is unavailable')
            grep_lock = read(lock_path)
            expected_arch = {'linux/amd64': 'x86_64', 'linux/arm64': 'aarch64'}.get(grep_lock.get('platform'))
            if expected_arch != actual:
                raise RuntimeError('GNU grep oracle lock/architecture mismatch')
            if binary_sha256 != grep_lock.get('grep_binary_sha256'):
                raise RuntimeError('GNU grep oracle binary SHA-256 mismatch')
            sys.path.insert(0, str(REPO /'src'/'harness'))
            try:
                from reference_generators.standard_grep_oracle import verify as verify_grep
                # Probes fail closed but do not alter the frozen provenance
                # schema, which already records the observed version and hash.
                verify_grep(binary)
            finally:
                sys.path.pop(0)
    if os.environ.get('LC_ALL') != 'C' or os.environ.get('TZ') != 'UTC':
        raise RuntimeError('LC_ALL=C and TZ=UTC required')
    os.umask(0o022)
    image = os.environ.get('BENCHMARK_IMAGE_ID', '')
    if not image.startswith('sha256:') or len(image) != 71:
        raise RuntimeError('immutable Docker image ID must be supplied by host launcher')
    return {'os': platform.system(), 'architecture': actual, 'python': platform.python_version(),
            'gcc': cc, 'image_id': image, 'oracles': versions,
            'compiler': subprocess.check_output(['gcc', '--version'], text=True).splitlines()[0]}


def load_suite(selector):
    suite = suite_root(REPO, selector)
    # Each utility uses an independently inherited engine. Avoid cross-suite
    # module caching when validating all five in one invocation.
    for name in ('engine', 'props', 'runner', 'config'):
        sys.modules.pop(name, None)
    sys.path.insert(0, str(suite))
    try:
        engine = importlib.import_module('engine')
        runner = importlib.import_module('runner')
    finally:
        sys.path.pop(0)
    return suite, engine, runner


def frozen(case, engine, utility):
    c = copy.deepcopy(case)
    c.pop('linux_freeze_pending', None)
    diagnostic_subject = c.pop('diagnostic_subject', None)
    command = ['/opt/gnu/bin/' + utility]
    if utility == 'grep':
        implemented = {'-H', '-h', '-r', '-i'} - set(c.get('absent_flags', []))
        command = [sys.executable,
                   str(REPO / 'src/harness/reference_generators/standard_grep_oracle.py'),
                   '/opt/gnu/bin/grep', ','.join(sorted(implemented))]
    result = engine.execute(c, command)
    if result.timed_out or result.signal_name == 'SKIP_ROOT':
        raise RuntimeError('oracle timeout or permission precondition failed')
    if result.crashed and result.signal_name not in c.get('allow_signals', []):
        raise RuntimeError('unexpected oracle signal')
    if not result.crashed and not c.pop('nondet_exit', False):
        c['exit_code'] = result.exit_code
    if c.get('check', 'golden') == 'golden':
        if c.pop('digest_stdout', False):
            # Large outputs (sort's multi-pass merges) are frozen as a digest.
            c['stdout_sha256'] = hashlib.sha256(result.stdout).hexdigest()
            c['stdout_size'] = len(result.stdout)
        else:
            c['stdout_b64'] = base64.b64encode(result.stdout).decode()
        if utility == 'mkdir':
            c['tree'] = result.tree
        elif utility in ('cp', 'mv'):
            c['expected_tree'] = result.modes
        elif utility == 'sort' and getattr(result, 'tree', None) is not None:
            # Opt-in (observe_tree): the case directory after the run.
            c['tree'] = result.tree
    if c.pop('exact_stderr', False):
        c['stderr_b64'] = base64.b64encode(result.stderr).decode()
    else:
        c['stderr_class'] = 'nonempty' if result.stderr else 'empty'
    if diagnostic_subject is not None:
        encoded_subject = diagnostic_subject.encode('utf-8', 'surrogateescape')
        if encoded_subject not in result.stderr:
            raise RuntimeError(f'oracle diagnostic omitted subject {diagnostic_subject!r}')
        c['stderr_regex'] = re.escape(diagnostic_subject)
    if 'output_file' in c:
        c['output_file']['contents_b64'] = base64.b64encode(
            result.outfiles.get(c['output_file']['path'], b'')).decode()
    return c


def freeze(selector, provenance):
    suite, engine, runner = load_suite(selector)
    inputs_path = gen_root(REPO, selector) / 'inputs.json.gz'
    inputs = read(inputs_path)
    sys.path.insert(0, str(REPO /'src'/'harness'))
    from reference_generators import heldout_contract
    public = [frozen(c, engine, selector[2:]) for c in inputs['public']]
    hidden = [frozen(c, engine, selector[2:]) for c in inputs['heldout']]
    metadata = {'benchmark': 'linux-utilities', 'environment': provenance,
                'input_sha256': digest(inputs_path.read_bytes())}
    # Held-out metadata is part of the frozen corpus contract. Manifest-only
    # explanatory fields below must not silently change those private bytes.
    heldout_metadata = dict(metadata)
    if selector == 'c-grep':
        lock = read(REPO / 'coreutils/images.lock.json')
        metadata.update({
            'corpus_counts': {'public_definitions': len(public),
                              'heldout_definitions': len(hidden)},
            'oracle_contract': {
                'project': lock['grep_project'], 'version': lock['grep_version'],
                'source_sha256': lock['grep_source_sha256'],
                'image': lock['grep_oracle_image'],
                'lock': 'coreutils/images.lock.json',
                'adapter': ('GNU grep -a -F under LC_ALL=C; -i only at checkpoint 004; '
                            'deterministic byte-sorted pre-order recursion is controller-driven'),
            },
            'specification_derived_cases': {
                'base-no-arguments-at-all': 'bounded argument grammar',
                'base-rejects-H-before-its-checkpoint': 'checkpoint boundary rejection',
                'base-rejects-h-before-its-checkpoint': 'checkpoint boundary rejection',
                'base-rejects-i-before-its-checkpoint': 'checkpoint boundary rejection',
                'base-rejects-ignore-case-long-before-its-checkpoint': 'checkpoint boundary rejection',
                'base-rejects-r-before-its-checkpoint': 'checkpoint boundary rejection',
                'base-rejects-with-filename-long-before-its-checkpoint': 'checkpoint boundary rejection',
                'base-stdin-dash-is-an-operand-name': "bounded '-' pathname rule differs from GNU stdin semantics",
                'base-unknown-long-option': 'bounded argument grammar',
                'base-unknown-short-option': 'bounded argument grammar',
            },
        })
    payload = {PUBLIC: gzip.compress(encode({'cases': public}), mtime=0),
               HELDOUT: gzip.compress(encode(
                   heldout_contract.build(selector, heldout_metadata, hidden)), mtime=0)}
    metadata['sha256'] = {MANIFEST_NAMES[name]: digest(data) for name, data in payload.items()}
    payload[FROZEN_MANIFEST] = encode(metadata)
    return payload


def write_new(root, payload):
    if root.exists():
        raise RuntimeError('refusing to overwrite an existing output directory: ' + str(root))
    root.mkdir(parents=True)
    for name, data in payload.items():
        target = root / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)


def stage_frozen_root(selector, payload, root):
    """A scratch repository root at ROOT holding SELECTOR's suite, judge and the newly
    frozen PAYLOAD, so bundle staging and case selection see the new corpora."""
    import stage_test_bundle
    source = suite_root(REPO, selector)
    suite = suite_root(root, selector)
    suite.mkdir(parents=True)
    for name in (*stage_test_bundle.ALLOWED_FILES, 'config.json'):
        if (source / name).is_file():
            (suite / name).write_bytes((source / name).read_bytes())
    judge = judge_path(REPO, selector)
    if judge.is_file():
        staged_judge = root / judge.relative_to(REPO)
        staged_judge.parent.mkdir(parents=True, exist_ok=True)
        staged_judge.write_bytes(judge.read_bytes())
    for name, data in payload.items():
        target = testcases_root(root, selector) / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)


def verify_frozen_bundles(selector, payload):
    """Apply the existing bundle/isolation machinery to newly frozen bytes."""
    import stage_test_bundle
    sys.path.insert(0, str(REPO /'src'/'harness'))
    from reference_generators import heldout_contract
    manifest = read(manifest_path(REPO, selector))
    # The suite lives at coreutils/<utility>/testcases (linux_utilities_catalog),
    # not at the manifest's historical test_dir; stage_test_bundle resolves it
    # the same way inside the temporary root.
    source = suite_root(REPO, selector)
    private = json.loads(gzip.decompress(payload[HELDOUT]))
    aliases = manifest['flag_aliases']
    options = frozenset(aliases) | frozenset(a for values in aliases.values() for a in values)
    from linux_benchmark_isolation import identifying_values
    # A frozen output byte-identical to the dual public case's output (a constant
    # GNU message such as "missing operand") is the behaviour under test, not
    # held-out content; casekit isolation applies the same rule.
    public = {c['name']: c for c in json.loads(gzip.decompress(payload[PUBLIC]))['cases']}

    def constant(case):
        dual = public.get(case.get('dual_of'), {})
        return {dual[k] for k in ('stdout_b64', 'stdout_sha256', 'stderr_b64', 'stderr_regex')
                if k in dual and dual.get(k) == case.get(k)}

    needles = [v.encode('utf-8', 'surrogateescape') for c in private['cases']
               for v in identifying_values(selector, c, heldout_contract.scannable_values(c, public_options=options))
               if v not in constant(c)]
    with tempfile.TemporaryDirectory(prefix='frozen-bundle-') as temp:
        root = Path(temp)
        stage_frozen_root(selector, payload, root)
        for checkpoint in manifest['checkpoints']:
            bundle = stage_test_bundle.build_payload(root, manifest['test_dir'], checkpoint, selector)
            for name, data in bundle['files'].items():
                if any(needle in data for needle in needles):
                    matches = [n for n in needles if n in data]
                    raise RuntimeError('frozen held-out value overlap in ' + selector + ': ' + name + ': ' + repr(matches[:1]))
                if name.startswith('suites/'):
                    # Bundle cases carry neutral ids and no flags; map them back
                    # (controller side) to the frozen cases they show.
                    import checkpoint_scope
                    names = checkpoint_scope.case_names(selector, checkpoint['implemented_flags'],
                                                        'visible', repo=root)
                    for case in json.loads(data)['cases']:
                        original = public[names[case['name']]]
                        if not set(original.get('flags', [])) <= set(checkpoint['implemented_flags']):
                            raise RuntimeError('future-checkpoint input leaked into bundle')


def static_report(selectors):
    import lineage_plan
    import stage_test_bundle
    import checkpoint_boundary_gate
    import checkpoint_scope
    report = {'status': 'Static plans plus recorded Docker oracle evidence; no new functional execution', 'utilities': {}}
    for selector in selectors:
        plan = lineage_plan.resolve_plan(REPO, selector, '', '0', None, 0, 0)
        inputs = read(gen_root(REPO, selector) / 'inputs.json.gz')
        evidence_path = suite_root(REPO, selector) / 'validation.json'
        evidence = read(evidence_path) if evidence_path.exists() else None
        rows = []
        for checkpoint in plan['checkpoints']:
            bundle = stage_test_bundle.build_payload(REPO, plan['test_dir'], checkpoint, selector)
            implemented = set(checkpoint['implemented_flags'])
            rows.append({'checkpoint': checkpoint['id'],
                         'public_inputs': bundle['manifest']['cases_included'],
                         'heldout_inputs': len(checkpoint_scope.checkpoint_cases(
                             selector, checkpoint['implemented_flags'], 'hidden', repo=REPO)),
                         'oracle_cases_executed': 0, 'functional_pass': None, 'functional_fail': None,
                         'bundle_fingerprint': bundle['manifest']['bundle_fingerprint']})
            if evidence:
                row = next(r for r in evidence['checkpoints'] if r['checkpoint'] == checkpoint['id'])
                passed = row['public'].get('PASS', 0) + row['heldout'].get('PASS', 0)
                rows[-1].update(oracle_cases_executed=passed, functional_pass=passed, functional_fail=0,
                                oracle_public_counts=row['public'], oracle_heldout_counts=row['heldout'],
                                recorded_environment=evidence['environment'])
            assert all(not f.startswith(('heldout/', 'hidden/', 'gen/')) for f in bundle['files'])
            assert (REPO / checkpoint['prompt']).is_file()
        assert selector in checkpoint_boundary_gate.PROBES
        report['utilities'][selector] = rows
    return report


def validate(selector, provenance, output):
    first = freeze(selector, provenance)
    second = freeze(selector, provenance)
    if first != second:
        raise RuntimeError('repeat freeze differs; no corpus published')
    verify_frozen_bundles(selector, first)
    suite, engine, runner = load_suite(selector)
    manifest = read(manifest_path(REPO, selector))
    import checkpoint_scope
    rows = []
    with tempfile.TemporaryDirectory(prefix='linux-benchmark-') as temp:
        work = Path(temp)
        # The oracle self-pass judges exactly what a checkpoint's judges run: the
        # checkpoint_scope selection (neutral ids, runtime fields), taken from the
        # newly frozen corpora staged in a scratch root.
        staged = work / 'repo'
        stage_frozen_root(selector, first, staged)
        for checkpoint in manifest['checkpoints']:
            config = read(suite / 'config.json')
            config['implemented'] = checkpoint['implemented_flags']
            config['excluded_tags'] = []
            config_file = work / 'config.json'
            config_file.write_bytes(encode(config))
            row = {'checkpoint': checkpoint['id']}
            for kind, set_name in [('public', 'visible'), ('heldout', 'hidden')]:
                selected = checkpoint_scope.checkpoint_cases(
                    selector, checkpoint['implemented_flags'], set_name, repo=staged)
                if not selected:
                    raise RuntimeError(f'{selector} {checkpoint["id"]} {kind}: no case selected')
                corpus = work / (kind + '.json.gz')
                corpus.write_bytes(gzip.compress(encode({'cases': selected}), mtime=0))
                report_path = work / (kind + '-report.json')
                oracle_command = ['/opt/gnu/bin/' + selector[2:]]
                if selector == 'c-grep':
                    oracle_command = [sys.executable,
                        str(REPO / 'src/harness/reference_generators/standard_grep_oracle.py'),
                        '/opt/gnu/bin/grep', ','.join(config['implemented'])]
                command = [sys.executable, str(suite / 'runner.py'), str(corpus),
                           '--config', str(config_file), '--jobs', '1', '--json-report', str(report_path),
                           '--', *oracle_command]
                result = subprocess.run(command, capture_output=True, timeout=600)
                if result.returncode != 0 or not report_path.is_file():
                    if kind == 'public':
                        print(result.stdout.decode(errors='replace')[-12000:], file=sys.stderr)
                        print(result.stderr.decode(errors='replace')[-3000:], file=sys.stderr)
                    # Keep hidden concrete failures controller-only.
                    raise RuntimeError(f'{selector} {checkpoint["id"]} {kind} oracle self-pass failed')
                row[kind] = read(report_path)['counts']
                if not row[kind].get('PASS') or any(row[kind].get(k, 0) for k in
                                                  ('XFAIL', 'FAIL', 'TIMEOUT', 'SANITIZER', 'CRASH')):
                    raise RuntimeError('oracle self-pass did not produce an unqualified scored pass')
                # Controlled mutation of assertions, not a supplied candidate
                # implementation: every selected normal exit expectation is wrong.
                payload = {'cases': json.loads(json.dumps(selected))}
                mutated = 0
                for case in payload['cases']:
                    if 'exit_code' in case:
                        case['exit_code'] = 73
                        mutated += 1
                if not mutated:
                    raise RuntimeError('no mutation-sensitive cases selected')
                corpus.write_bytes(gzip.compress(encode(payload), mtime=0))
                result = subprocess.run(command, capture_output=True, timeout=600)
                if result.returncode != 1:
                    raise RuntimeError('controlled assertion mutation not detected as candidate failure')
                row[kind + '_mutation_detected'] = True
            rows.append(row)
    first[VALIDATION] = encode({'environment': provenance, 'checkpoints': rows,
                                      'deterministic_freeze': True,
                                      'frozen_bundle_isolation': True,
                                      'candidate_isolation': 'Oracle-only job; see separate Docker adapter validation'})
    write_new(output, first)
    return {'utility': selector, 'output': str(output), 'checkpoints': rows}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('static', 'verify', 'freeze', 'validate', 'build'))
    parser.add_argument('--utility', choices=SELECTORS, action='append')
    parser.add_argument('--output', type=Path)
    args = parser.parse_args(argv)
    selectors = args.utility or list(SELECTORS)
    if args.action == 'static':
        report = static_report(selectors)
    elif args.action == 'build':
        raise RuntimeError('Formal candidate compilation disabled pending Docker adapter validation')
    else:
        provenance = environment(selector[2:] for selector in selectors)
        if args.action == 'verify':
            # Compiler probe is an object-only translation unit, never a utility
            # implementation, seed, executable or lineage artifact.
            with tempfile.TemporaryDirectory() as temp:
                subprocess.run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-pedantic',
                                '-x', 'c', '-c', '-o', str(Path(temp) / 'probe.o'), '-'],
                               input=b'int benchmark_compiler_probe;\n', check=True, timeout=30)
            report = provenance
        else:
            if args.output is None:
                raise RuntimeError('--output must name a new directory')
            if args.output.exists():
                raise RuntimeError('output already exists; use a fresh directory')
            reports = []
            for selector in selectors:
                target = args.output / selector
                if args.action == 'freeze':
                    write_new(target, freeze(selector, provenance))
                    reports.append({'utility': selector, 'status': 'frozen but not self-checked'})
                else:
                    reports.append(validate(selector, provenance, target))
            report = reports
    print(json.dumps(report, indent=2, sort_keys=True))
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (RuntimeError, OSError, subprocess.SubprocessError) as error:
        print('INFRASTRUCTURE ERROR: ' + str(error), file=sys.stderr)
        raise SystemExit(2)
