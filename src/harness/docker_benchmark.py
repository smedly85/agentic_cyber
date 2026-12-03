#!/usr/bin/env python3
"""Host-side Docker transport only: never compiles or executes native candidates."""
import argparse
import ast
import base64
import functools
import gzip
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import threading
import uuid
from linux_utilities_catalog import SELECTORS, suite_root, utility_name, language_name, manifest_path, frozen_manifest_path, public_corpus_path, heldout_corpus_path

ROOT = Path(__file__).resolve().parents[2]


# Must match docker_benchmark_worker.CASE_SECOND_FS: a second filesystem in
# the case container for cases that need one (mv's cross-device moves).
CASE_SECOND_FS = '/tmp/xdev'
# Masked in the case container by empty, root-only, read-only mounts: the GNU
# oracle and every directory of system utilities (Debian's own coreutils and
# grep among them), so a candidate can neither read nor run another
# implementation, and the image's /output volume, which would otherwise be a
# writable place outside the case directory.
CASE_MASKED = ('/opt/gnu', '/usr/bin', '/usr/sbin', '/usr/local/sbin', '/usr/games',
               '/usr/libexec', '/output', '/work', '/provenance', '/home', '/root', '/srv', '/mnt',
               '/media')
# The worker source travels on stdin, never on the command line, so the
# candidate cannot read it from /proc/1/cmdline.
BOOTSTRAP = ('import sys,json;exec(compile(json.loads(sys.stdin.readline()),'
             "'docker_benchmark_worker.py','exec'),{'__name__':'__main__'})")


def worker_preamble():
    return json.dumps((ROOT / 'src/harness/docker_benchmark_worker.py').read_text()) + '\n'


class InfrastructureError(RuntimeError):
    pass


def lock_path():
    path = Path(os.environ.get('LINUX_BENCHMARK_LOCK', os.environ.get('C_BENCHMARK_LOCK', ROOT / 'coreutils/images.lock.json')))
    if os.environ.get('LINUX_BENCHMARK_PROFILE', 'standard') == 'vessel-8g':
        if not os.environ.get('LINUX_BENCHMARK_LOCK') or not path.is_absolute():
            raise InfrastructureError('vessel-8g requires an explicit absolute LINUX_BENCHMARK_LOCK')
        legacy = os.environ.get('C_BENCHMARK_LOCK')
        if legacy and Path(legacy).resolve() != path.resolve():
            raise InfrastructureError('conflicting benchmark locks; unset C_BENCHMARK_LOCK')
    return path


def settings():
    path = lock_path()
    config = json.loads(path.read_text())
    for key in ('oracle_image', 'compiler_image', 'rust_compiler_image'):
        if key == 'rust_compiler_image' and key not in config:
            continue
        if not re.fullmatch(r'(sha256:[a-f0-9]{64}|[^\s]+@sha256:[a-f0-9]{64})', config[key]):
            raise InfrastructureError('immutable image reference required')
    if config['platform'] not in ('linux/amd64', 'linux/arm64'):
        raise InfrastructureError('unsupported target platform')
    return config


def execution_profile():
    profile = os.environ.get('LINUX_BENCHMARK_PROFILE', 'standard')
    if profile not in ('standard', 'vessel-8g'):
        raise InfrastructureError('invalid LINUX_BENCHMARK_PROFILE; use standard or vessel-8g')
    mode = os.environ.get('VESSEL_DIAGNOSTIC_ROSETTA', '0')
    if mode not in ('0', '1'):
        raise InfrastructureError('invalid VESSEL_DIAGNOSTIC_ROSETTA value')
    if mode == '1':
        if profile != 'standard':
            raise InfrastructureError('vessel-8g cannot be combined with unlimited diagnostics')
        return {'mode': 'vessel-rosetta-diagnostic', 'rlimit_as_bytes': None,
                'diagnostic_only': True, 'formal_result': False}
    return {'mode': profile, 'rlimit_as_bytes': 8 * 1024**3 if profile == 'vessel-8g' else 256 * 1024**2}


def command(action, name, language='c'):
    config = settings()
    profile = execution_profile()
    if profile.get('diagnostic_only') or profile['mode'] == 'vessel-8g':
        if config['platform'] != 'linux/amd64':
            raise InfrastructureError('Vessel execution requires linux/amd64')
    arch = 'x86_64' if config['platform'] == 'linux/amd64' else 'aarch64'
    args = ['docker', 'run', '--rm', '--name', name, '--platform', config['platform'],
            '--network', 'none', '--read-only', '--cap-drop', 'ALL',
            '--security-opt', 'no-new-privileges', '--cpus', '1', '--memory', '768m',
            '--pids-limit', '64',
            # The case supervisor walks fixture trees deeper than 256 levels
            # with one descriptor per level; the candidate is put back to
            # 256 descriptors (docker_benchmark_worker.set_child_limits).
            '--ulimit', 'nofile=4096:4096' if action == 'case' else 'nofile=256:256',
            # In the case container /tmp is root's 0755: the candidate user
            # owns only its case directory inside it.
            '--tmpfs', '/tmp:rw,exec,nosuid,nodev,size=512m' + (',mode=0755' if action == 'case' else ''),
            '-e', 'LC_ALL=C', '-e', 'TZ=UTC', '-e', 'BENCHMARK_ARCH=' + arch]
    # Always override image ENV defaults; the reported profile must be the one
    # received by the trusted worker, including when standard is selected.
    args += ['-e', 'BENCHMARK_DIAGNOSTIC_ROSETTA=' + ('1' if profile.get('diagnostic_only') else '0'),
             '-e', 'BENCHMARK_EXECUTION_PROFILE=' + ('vessel-8g' if profile['mode'] == 'vessel-8g' else 'standard')]
    if action == 'case':
        # The supervisor starts as root only to give the case directory to the
        # candidate user, inspect it afterwards and drop to uid/gid 1000 before
        # exec (docker_benchmark_worker.drop_privileges); no capability beyond
        # those survives into the candidate, and no chroot is used, so the
        # candidate has the image's normal libc and /proc.
        args += ['--tmpfs', CASE_SECOND_FS + ':rw,exec,nosuid,nodev,size=64m,mode=0755',
                 '--ipc', 'none']
        for path in CASE_MASKED:
            args += ['--tmpfs', path + ':ro,nosuid,nodev,noexec,size=4k,mode=0700']
        args += ['--user', '0:0']
        for cap in CASE_CAPABILITIES:
            args += ['--cap-add', cap]
    else:
        args += ['--user', '1000:1000']
    # 'contract' builds a C candidate source with its contract tests, so it
    # runs in the same pinned compiler image as 'compile' (normal user above).
    image_key = ('rust_compiler_image' if language == 'rust' else 'compiler_image') if action in ('compile','toolchain','contract') else 'oracle_image'
    if image_key not in config:
        raise InfrastructureError('missing pinned image: ' + image_key)
    args += ['-i', config[image_key], 'python3', '-I', '-c', BOOTSTRAP, action]
    return args


# The case supervisor's capabilities: ownership hand-over (CHOWN, FOWNER,
# FSETID), inspecting and restoring unreadable fixtures (DAC_OVERRIDE),
# dropping to the candidate user (SETUID, SETGID) and killing its process
# group (KILL). setuid to a non-root user clears all of them for the child.
CASE_CAPABILITIES = ('SETUID', 'SETGID', 'CHOWN', 'DAC_OVERRIDE', 'FOWNER', 'FSETID', 'KILL')


def cleanup(name):
    try:
        subprocess.run(['docker', 'rm', '-fv', name], capture_output=True, timeout=20)
    except (OSError, subprocess.TimeoutExpired):
        # Keep the original classified infrastructure error; cleanup must not
        # turn a missing daemon into an unhandled host exception or fallback.
        pass


def invoke(action, request, timeout=90):
    name = 'c-benchmark-' + uuid.uuid4().hex
    try:
        result = subprocess.run(command(action, name, request.get('language', 'c')),
                                input=(worker_preamble() + json.dumps(request) + '\n').encode(),
                                capture_output=True, timeout=timeout)
        if result.returncode != 0:
            raise InfrastructureError('Docker worker failed: ' + result.stderr.decode(errors='replace')[-1500:])
        return json.loads(result.stdout)
    except (OSError, subprocess.TimeoutExpired, json.JSONDecodeError) as error:
        raise InfrastructureError(str(error)) from error
    finally:
        cleanup(name)


def compile_source(source, executable):
    language = {'.c':'c','.rs':'rust','.py':'py'}.get(source.suffix)
    if language is None:
        raise InfrastructureError('unsupported source extension')
    result = invoke('compile', {'source': base64.b64encode(source.read_bytes()).decode(),
                               'language':language,
                               'python_validator': (ROOT/'src/harness/python_candidate.py').read_text() if language == 'py' else None})
    if result['stderr']:
        print(result['stderr'], file=sys.stderr)
    if result['status'] not in (0, 1):
        raise InfrastructureError('abnormal compiler termination: ' + str(result['status']))
    if result['status'] != 0:
        if executable.is_file():
            executable.unlink()
        return 1
    executable.parent.mkdir(parents=True, exist_ok=True)
    executable.write_bytes(base64.b64decode(result['binary']))
    executable.chmod(0o755)
    return 0


def runtime(selector):
    suite = suite_root(ROOT, selector)
    return {name: (suite / name).read_text() for name in ('engine.py', 'runner.py', 'props.py', 'config.py')}


# Fields that never enter a candidate container even if an engine reads them:
# expected results, assertion policy and corpus metadata. Everything else a
# case carries must be an input the selector's engine reads (engine_case_fields),
# or the case is refused, so no execution input is ever dropped silently.
CONTROLLER_ONLY = frozenset({
    'name', 'tags', 'flags', 'check', 'dual_of', 'schema', '_reason', '_suite', '_case_ordinal',
    'exit_code', 'stdout_b64', 'stderr_b64', 'stdout', 'stderr', 'stderr_class', 'stderr_regex',
    'stdout_sha256', 'stdout_size', 'tree', 'expected_tree', 'golden', 'targets', 'targets_ok',
    'preserve_mode', 'allow_signals', 'absent_flags', 'scope'})
# Nested input fields reduced to what the engine needs to locate them.
NESTED_INPUTS = {'output_file': ('path',)}


def _string_set(node, constants):
    if isinstance(node, ast.Constant) and isinstance(node.value, str):
        return {node.value}
    if isinstance(node, (ast.Tuple, ast.List, ast.Set)) and node.elts and all(
            isinstance(e, ast.Constant) and isinstance(e.value, str) for e in node.elts):
        return {e.value for e in node.elts}
    if isinstance(node, ast.Name) and node.id in constants:
        return constants[node.id]
    return None


def case_fields(source, variable='case', strict=True):
    """The case fields a runtime module reads from its `case` argument.

    Derived from the module's syntax: `case[K]`, `case.get(K, ...)` and
    `K in case`, where K is a string literal or a loop variable over a literal
    tuple (or a module-level tuple constant). A key that cannot be resolved is
    an error, so a new engine field can never be dropped silently.
    """
    tree = ast.parse(source)
    constants = {}
    for node in tree.body:
        if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
            values = _string_set(node.value, {})
            if values is not None and not isinstance(node.value, ast.Constant):
                constants[node.targets[0].id] = values
    parents = {child: node for node in ast.walk(tree) for child in ast.iter_child_nodes(node)}

    def resolve(key):
        if isinstance(key, ast.Constant) and isinstance(key.value, str):
            return {key.value}
        if isinstance(key, ast.Name):
            node = key
            while node in parents:
                node = parents[node]
                if isinstance(node, ast.For):
                    loops = [(node.target, node.iter)]
                elif isinstance(node, (ast.ListComp, ast.SetComp, ast.GeneratorExp, ast.DictComp)):
                    loops = [(g.target, g.iter) for g in node.generators]
                else:
                    continue
                for target, iterable in loops:
                    if isinstance(target, ast.Name) and target.id == key.id:
                        values = _string_set(iterable, constants)
                        if values is not None:
                            return values
        if strict:
            raise InfrastructureError('cannot resolve case field at line %d' % key.lineno)
        return set()

    def is_case(node):
        return isinstance(node, ast.Name) and node.id == variable

    fields = set()
    for node in ast.walk(tree):
        if isinstance(node, ast.Subscript) and is_case(node.value):
            fields |= resolve(node.slice)
        elif (isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute)
              and node.func.attr == 'get' and is_case(node.func.value) and node.args):
            fields |= resolve(node.args[0])
        elif (isinstance(node, ast.Compare) and len(node.ops) == 1
              and isinstance(node.ops[0], (ast.In, ast.NotIn)) and is_case(node.comparators[0])):
            fields |= resolve(node.left)
    return frozenset(fields)


@functools.lru_cache(maxsize=None)
def engine_case_fields(selector):
    """Execution inputs of SELECTOR's engine: what may enter a case container."""
    fields = case_fields((suite_root(ROOT, selector) / 'engine.py').read_text())
    if 'args' not in fields:
        raise InfrastructureError('engine schema derivation found no args field')
    return fields - CONTROLLER_ONLY


@functools.lru_cache(maxsize=None)
def controller_case_fields(selector):
    """Fields only the trusted judge reads (runner/property checks)."""
    suite = suite_root(ROOT, selector)
    fields = set(CONTROLLER_ONLY)
    for name in ('runner.py', 'props.py'):
        if (suite / name).is_file():
            fields |= case_fields((suite / name).read_text(), strict=False)
    return frozenset(fields - engine_case_fields(selector))


def input_case(case, selector):
    # Expectations, private corpus metadata and unrelated cases never enter the
    # candidate container: exactly the execution inputs its engine reads. The
    # engine itself still validates them (sandbox escapes, value ranges) inside
    # the container before anything runs.
    accepted = engine_case_fields(selector)
    unknown = sorted(set(case) - accepted - CONTROLLER_ONLY - controller_case_fields(selector))
    if unknown:
        raise InfrastructureError('case %r has fields its engine does not read: %s'
                                  % (case.get('name'), ', '.join(unknown)))
    result = {k: v for k, v in case.items() if k in accepted}
    for key, keep in NESTED_INPUTS.items():
        if isinstance(result.get(key), dict):
            result[key] = {k: v for k, v in result[key].items() if k in keep}
    return result


def execute_case(selector, binary, case, mode='pipe', *, executable_kind=None):
    return invoke('case', {'runtime': runtime(selector), 'utility': utility_name(selector),
                          'language': executable_kind or language_name(selector),
                          'binary': base64.b64encode(binary).decode(),
                          'case': input_case(case, selector), 'mode': mode},
                  timeout=max(60, int(case.get('timeout', 10)) + 45))


def boundary_probe(executable, selector, option, flag):
    utility = utility_name(selector)
    case = {'args': [option], 'fixture': [], 'stdin_b64': 'YgphCg=='}
    if option == '@existing-file-operand':
        case['args'] = ['input']
        case['fixture'] = []
        case['files_b64'] = {'input': 'YgphCg=='}
    elif utility == 'mkdir':
        case['args'] += ['755', 'made'] if flag == '-m' else ['made']
    elif utility in ('cp', 'mv'):
        case['args'] += ['input', 'output']
        case['fixture'] = [{'path': 'input', 'type': 'file', 'contents_b64': 'cGF5bG9hZAo=', 'mode': '0644'}]
        case['stdin_b64'] = 'eQo='
    elif utility == 'grep':
        case['args'] += ['alpha', 'input']
        case['fixture'] = [{'path': 'input', 'type': 'file',
                            'contents_b64': 'YWxwaGEKYmV0YQo=', 'mode': '0644'}]
        case['stdin_b64'] = ''
    result = execute_case(selector, executable.read_bytes(), case)['result']
    stdout = base64.b64decode(result['stdout']['$bytes'])
    stderr = base64.b64decode(result['stderr']['$bytes'])
    expected = 2 if utility in ('sort', 'grep') else 1
    passed = (result['exit_code'] == expected and not stdout and bool(stderr)
              and not result.get('timed_out') and not result.get('signal_name'))
    return {'option': option, 'flag': flag, 'argv': case['args'],
            'exit_status': result['exit_code'], 'stdout_bytes': len(stdout),
            'stderr_bytes': len(stderr), 'rejected': passed,
            'violation': None if passed else 'did not reject future option with required status and diagnostic',
            'docker_provenance': settings(), 'execution_profile': execution_profile()}


def contract_pass(selector, flags, hidden, source, manifest):
    """Run the checkpoint's contract tests (visible or hidden set) on SOURCE.

    Only for selectors whose C manifest declares contracts (contract_tests.config);
    returns None for every other selector.
    """
    import contract_tests
    if not contract_tests.enabled(ROOT, selector):
        return None
    checkpoint = next(c['id'] for c in manifest['checkpoints'] if c['implemented_flags'] == flags)
    source = Path(source if source is not None else manifest['source_path'])
    try:
        return contract_tests.run(ROOT, selector, checkpoint, 'hidden' if hidden else 'visible',
                                  source, invoke)
    except contract_tests.ContractError as error:
        raise InfrastructureError('contract tests: ' + str(error)) from error


def judge(selector, candidate, flags, hidden=False, report_path=None, cases_override=None, *,
          calibration_native=False, contract_source=None):
    suite = suite_root(ROOT, selector)
    config = json.loads((suite / 'config.json').read_text())
    config['implemented'] = flags
    manifest = json.loads(manifest_path(ROOT, selector).read_text())
    frozen_manifest = json.loads(frozen_manifest_path(ROOT, selector).read_text())
    architecture = 'x86_64' if settings()['platform'] == 'linux/amd64' else 'aarch64'
    if frozen_manifest['environment']['architecture'] != architecture:
        raise InfrastructureError('corpus architecture has not been validated for this Docker target')
    if not any(c['implemented_flags'] == flags for c in manifest['checkpoints']):
        raise InfrastructureError('flags do not identify a canonical checkpoint')
    if cases_override is None:
        # The checkpoint's selection, exactly as the bundle shows it (visible)
        # or by the same rule (held-out): scope rules, the option-spelling
        # rule and dual consistency, neutral case ids and runtime fields only
        # (checkpoint_scope). The runner then runs every case it is given; the
        # id-to-name mapping stays with the controller (checkpoint_scope.case_names).
        import checkpoint_scope
        cases = checkpoint_scope.checkpoint_cases(selector, flags, 'hidden' if hidden else 'visible',
                                                  repo=ROOT)
        config['excluded_tags'] = []
    else:
        cases = cases_override
    name = 'c-benchmark-judge-' + uuid.uuid4().hex
    binary = candidate.read_bytes()
    proc = None
    watchdog = None
    try:
        proc = subprocess.Popen(command('judge', name), stdin=subprocess.PIPE,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        watchdog = threading.Timer(1800, cleanup, args=(name,))
        watchdog.daemon = True
        watchdog.start()
        proc.stdin.write(worker_preamble()
                         + json.dumps({'runtime': runtime(selector), 'cases': cases, 'config': config}) + '\n')
        proc.stdin.flush()
        final = None
        for line in proc.stdout:
            if line.startswith('@CASE '):
                request = json.loads(line[6:])
                answer = execute_case(selector, binary, request['case'], request['mode'],
                                      executable_kind='c' if calibration_native else None)
                proc.stdin.write(json.dumps(answer) + '\n')
                proc.stdin.flush()
            elif line.startswith('@REPORT '):
                final = json.loads(line[8:])
            elif not hidden:
                print(line, end='')
        proc.wait(timeout=30)
        if proc.returncode != 0 or final is None:
            raise InfrastructureError('trusted judge did not produce a verdict: ' + proc.stderr.read()[-1000:])
        final['report']['docker_provenance'] = settings()
        final['report']['execution_profile'] = execution_profile()
        # Function contracts (C lineage, opt-in per manifest): the visible set
        # here is repair feedback; the hidden set is only counted.
        contracts = None if cases_override is not None else contract_pass(
            selector, flags, hidden, contract_source, manifest)
        if contracts is not None:
            import contract_tests
            final['report']['contract_tests'] = contracts
            final['regression_status'] = final['status']
            final['status'] = contract_tests.combine_status(final['status'], contracts)
            if not hidden:
                print(contract_tests.feedback(contracts), end='')
        if execution_profile().get('diagnostic_only'):
            final['report'].update(diagnostic_only=True, formal_result=False)
        if report_path:
            report_path.parent.mkdir(parents=True, exist_ok=True)
            report_path.write_text(json.dumps(final['report'], indent=2) + '\n')
        if hidden:
            print('Held-out evaluation complete; counts=' + json.dumps(final['report']['counts']))
            if 'contract_tests' in final['report']:
                print('Held-out contract tests complete; counts='
                      + json.dumps(final['report']['contract_tests']['counts'], sort_keys=True))
        return final
    finally:
        if watchdog:
            watchdog.cancel()
        cleanup(name)
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
        if proc:
            for stream in (proc.stdin, proc.stdout, proc.stderr):
                stream.close()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('build', 'judge', 'check-commands', 'preflight', 'condition'))
    parser.add_argument('--utility', choices=SELECTORS, required=True)
    parser.add_argument('--candidate', type=Path)
    parser.add_argument('--hidden', action='store_true')
    parser.add_argument('--report', type=Path)
    parser.add_argument('--build-command')
    parser.add_argument('--feature-command')
    parser.add_argument('--extra-command')
    parser.add_argument('--base-command', default='')
    parser.add_argument('flags', nargs='*')
    # judge_candidate.sh passes `-- FLAGS...`. Some argparse versions (e.g.
    # CPython 3.12.3) reject a `--` that follows an option, so split it off
    # here; everything after it is the checkpoint's flag list.
    argv = list(sys.argv[1:] if argv is None else argv)
    trailing = []
    if '--' in argv:
        cut = argv.index('--')
        argv, trailing = argv[:cut], argv[cut + 1:]
    args = parser.parse_args(argv)
    args.flags = list(args.flags) + trailing
    manifest = json.loads(manifest_path(ROOT, args.utility).read_text())
    candidate = args.candidate or Path(manifest['executable_path'])
    if args.action == 'condition':
        print(json.dumps({'docker': settings(), 'execution_profile': execution_profile()}, sort_keys=True))
        return 0
    if args.action == 'preflight':
        language = language_name(args.utility)
        result = {
            'toolchain': invoke('toolchain', {'language': language}),
            'oracle': invoke('oracle-preflight', {'language': language,
                                                  'utility': utility_name(args.utility)}),
        }
        print(json.dumps(result, sort_keys=True))
        return 0
    if args.action == 'check-commands':
        features = [' '.join([manifest['judge'], manifest['executable_path'], *c['implemented_flags']])
                    for c in manifest['checkpoints']]
        if (args.build_command != manifest['build_command'] or args.feature_command not in features
                or args.extra_command != manifest['extra_test_command'] or args.base_command):
            raise InfrastructureError('Linux benchmark commands must exactly match the Docker-backed manifest')
        settings()
        return 0
    if args.action == 'build':
        return compile_source(Path(manifest['source_path']), candidate)
    report = args.report or (Path(os.environ['VALIDATION_JSON_REPORT']) if os.environ.get('VALIDATION_JSON_REPORT') else None)
    return judge(args.utility, candidate, args.flags, args.hidden, report,
                 contract_source=Path(manifest['source_path']))['status']


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (InfrastructureError, OSError, ValueError) as error:
        print('INFRASTRUCTURE ERROR: ' + str(error), file=sys.stderr)
        raise SystemExit(2)
