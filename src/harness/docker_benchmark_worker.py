"""Trusted Docker supervisor. Never placed in an agent's visible bundle.

The judge has no candidate process. The case supervisor admits one input and
executes the binary as an unprivileged user (uid/gid 1000, no supplementary
groups, no capabilities, no_new_privs, resource limits, closed descriptors,
own session) in the throwaway case container itself. Nothing the candidate
must not read is reachable by that user: the harness modules are root-only
(0700/0600), expectations and other cases never enter the container, and the
GNU oracle and system utility directories are masked by root-only mounts
(docker_benchmark.command). Only the case's own directory (and its
second-filesystem directory) belongs to the candidate user.
"""
import base64
import contextlib
import ctypes
import dataclasses
import importlib
import io
import json
import os
from pathlib import Path
import platform
import re
import resource
import shutil
import stat
import subprocess
import sys
import tempfile


# A target's controller-supplied native libraries (manifest `link_libraries`, e.g.
# nas's libcrypto): linked by name, after the source, for C and Rust.
LIBRARY_NAME = re.compile(r'[a-z][a-z0-9_]*')


def build_command(language, source, binary, libraries=()):
    for name in libraries:
        if not isinstance(name, str) or not LIBRARY_NAME.fullmatch(name):
            raise RuntimeError('invalid link library name')
    if language == 'rust':
        return (['rustc', '--edition=2021', '-C', 'opt-level=2', '-D', 'warnings', str(source),
                 '-o', str(binary)] + [arg for name in libraries for arg in ('-l', name)])
    return (['gcc', '-std=c11', '-D_POSIX_C_SOURCE=200809L', '-Wall', '-Wextra', '-Werror',
             '-pedantic', '-O2', str(source), '-o', str(binary)] + ['-l' + name for name in libraries])


def wire(value):
    if isinstance(value, bytes):
        return {'$bytes': base64.b64encode(value).decode()}
    if isinstance(value, dict):
        return {k: wire(v) for k, v in value.items()}
    if isinstance(value, (list, tuple)):
        return [wire(v) for v in value]
    return value


def unwire(value):
    if isinstance(value, dict):
        if set(value) == {'$bytes'}:
            return base64.b64decode(value['$bytes'])
        return {k: unwire(v) for k, v in value.items()}
    if isinstance(value, list):
        return [unwire(v) for v in value]
    return value


HARNESS_NAME = 'harness'


def modules(request):
    # Root-only: the candidate user can neither list nor read the engine.
    root = Path(tempfile.gettempdir()) / HARNESS_NAME
    root.mkdir(mode=0o700)
    root.chmod(0o700)
    for name, text in request['runtime'].items():
        if name not in ('engine.py', 'runner.py', 'props.py', 'config.py'):
            raise ValueError('unexpected runtime member')
        path = root / name
        path.write_text(text)
        path.chmod(0o600)
    sys.path.insert(0, str(root))
    return importlib.import_module('engine'), importlib.import_module('runner')


def set_child_limits():
    profile = os.environ.get('BENCHMARK_EXECUTION_PROFILE', 'standard')
    diagnostic = os.environ.get('BENCHMARK_DIAGNOSTIC_ROSETTA', '0')
    if profile not in ('standard', 'emulated-8g') or diagnostic not in ('0', '1'):
        raise ValueError('invalid candidate execution profile')
    if profile == 'emulated-8g' and diagnostic != '0':
        raise ValueError('conflicting candidate execution profiles')
    address_space = (resource.RLIM_INFINITY if os.environ.get('BENCHMARK_DIAGNOSTIC_ROSETTA') == '1'
                     else 8 * 1024**3 if profile == 'emulated-8g' else 256 * 1024**2)
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    resource.setrlimit(resource.RLIMIT_CPU, (10, 10))
    resource.setrlimit(resource.RLIMIT_AS, (address_space, address_space))
    if resource.getrlimit(resource.RLIMIT_AS) != (address_space, address_space):
        raise RuntimeError('candidate address-space limit readback mismatch')
    resource.setrlimit(resource.RLIMIT_FSIZE, (64 * 1024**2, 64 * 1024**2))
    # No RLIMIT_NPROC: it counts every uid-1000 process on the Docker host
    # (other judges' containers included), so a legitimate fork (GNU mkdir -p
    # from an unreadable working directory) failed with EAGAIN under load.
    # The case container's own --pids-limit bounds the candidate's processes.
    resource.setrlimit(resource.RLIMIT_NOFILE, (256, 256))


# The case container mounts a second tmpfs here (docker_benchmark.command) for
# cases that need another filesystem (mv's cross-device moves). Outside that
# container there is none and engines that need one refuse.
CASE_SECOND_FS = '/tmp/xdev'
CHILD_UID = 1000
CHILD_GID = 1000
# Deterministic environment the candidate may receive besides the case's
# own (engine-validated) variables. Controller/Docker variables never pass.
CHILD_ENV = ('LC_ALL', 'LANG', 'LANGUAGE', 'TZ', 'TMPDIR', 'POSIXLY_CORRECT', '_POSIX2_VERSION')
PR_SET_NO_NEW_PRIVS = 38
# Resolved before any fork: the child only calls it.
try:
    _prctl = ctypes.CDLL(None, use_errno=True).prctl
except (OSError, AttributeError):  # not Linux/glibc; the container check refuses later
    _prctl = None


def lock_down_container():
    """Case container only: shared writable places the candidate could use
    outside its case directory are closed before anything runs. /tmp itself
    is mounted 0755 root (docker_benchmark.command); POSIX message queues are
    the one remaining world-writable filesystem."""
    for path in ('/dev/mqueue',):
        if os.path.isdir(path):
            os.chmod(path, 0o755)
    temp = Path(tempfile.gettempdir())
    info = os.stat(temp)
    if info.st_uid != 0 or stat.S_IMODE(info.st_mode) & 0o022:
        raise RuntimeError('case container temporary directory is writable by the candidate')


def second_filesystem():
    """The case container's second filesystem, checked fresh, or None."""
    second = Path(CASE_SECOND_FS)
    if not os.path.ismount(second):
        return None
    if any(second.iterdir()):
        raise RuntimeError('second filesystem is not fresh')
    temp = Path(tempfile.gettempdir())
    unexpected = set(os.listdir(temp)) - {second.name, HARNESS_NAME}
    if unexpected or second.parent != temp:
        raise RuntimeError('case container is not fresh')
    return second


def case_root(cwd, trusted=()):
    """The engine's whole per-case directory: the top-level temporary
    directory containing the child's working directory. The child's working
    directory may be any directory inside it (a case's `cwd`), and operands
    may reach anywhere in it (`../sibling`), so all of it goes to the child."""
    temp = Path(tempfile.gettempdir()).resolve()
    cwd = Path(os.path.abspath(cwd))
    try:
        relative = cwd.relative_to(temp)
    except ValueError:
        raise RuntimeError('case working directory outside the temporary directory') from None
    if not relative.parts or '..' in relative.parts:
        raise RuntimeError('case working directory is not inside a case directory')
    root = temp / relative.parts[0]
    refused = {temp / HARNESS_NAME, temp / Path(CASE_SECOND_FS).name, *map(Path, trusted)}
    if root.is_symlink() or not root.is_dir() or root in refused:
        raise RuntimeError('refusing to give a non-case directory to the candidate')
    return root


def give_to_child(top):
    """Fixtures must belong to the actual non-root child, not the supervisor.

    Walks by changing directory one component at a time, holding no
    descriptor per level and never building a long path, so trees deeper
    than PATH_MAX or the descriptor limit (mkdir -p cases) are handled.
    """
    def own(name):
        info = os.lstat(name)
        os.chown(name, CHILD_UID, CHILD_GID, follow_symlinks=False)
        if not stat.S_ISLNK(info.st_mode):
            os.chmod(name, stat.S_IMODE(info.st_mode))  # chown may clear set-id bits
        return stat.S_ISDIR(info.st_mode)

    def entries():
        # O_NOATIME: listing a fixture directory must not change the access
        # time a case observes (atime_paths).
        fd = os.open('.', os.O_RDONLY | os.O_DIRECTORY | getattr(os, 'O_NOATIME', 0))
        try:
            return sorted(os.listdir(fd))
        finally:
            os.close(fd)

    home = os.open('.', os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.chdir(top.parent)
        if not own(top.name):
            return
        os.chdir(top.name)
        stack = [entries()]
        while stack:
            if not stack[-1]:
                stack.pop()
                if stack:
                    os.chdir('..')
                continue
            name = stack[-1].pop()
            if own(name):
                os.chdir(name)
                stack.append(entries())
    finally:
        os.fchdir(home)
        os.close(home)


def check_dropped():
    """In the child after dropping: refuse to exec unless the process is
    exactly the candidate user with no capabilities and no_new_privs."""
    ids = (CHILD_UID,) * 3, (CHILD_GID,) * 3
    if (os.getresuid(), os.getresgid()) != ids or os.getgroups():
        raise RuntimeError('candidate identity not dropped')
    with open('/proc/self/status') as status:
        fields = dict(line.split(':', 1) for line in status if ':' in line)
    for name in ('CapInh', 'CapPrm', 'CapEff', 'CapAmb'):
        if int(fields[name].strip(), 16):
            raise RuntimeError('candidate keeps capabilities')
    if fields['NoNewPrivs'].strip() != '1':
        raise RuntimeError('candidate may gain privileges')


def drop_privileges():
    os.setgroups([])
    os.setresgid(CHILD_GID, CHILD_GID, CHILD_GID)
    os.setresuid(CHILD_UID, CHILD_UID, CHILD_UID)
    if _prctl is None or _prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0:
        raise RuntimeError('cannot set no_new_privs')
    check_dropped()


def sandboxed_executor(engine, utility, binary, language='c', case_env=()):
    second = second_filesystem()
    if second is not None and hasattr(engine, 'XDEV_PARENT'):
        # Second-filesystem directories are made where the candidate can see
        # them, at the same absolute path for supervisor and candidate.
        engine.XDEV_PARENT = str(second)
    # The candidate program: root-owned and read/execute only.
    candidate_dir = Path(tempfile.mkdtemp(prefix='candidate-'))
    executable = candidate_dir / ('program.py' if language == 'py' else 'program')
    executable.write_bytes(binary)
    executable.chmod(0o555)
    candidate_dir.chmod(0o755)
    python = Path(sys.executable).resolve()
    real_popen = subprocess.Popen
    child_env = set(CHILD_ENV) | {name for name in case_env if not name.startswith('LD_')}
    trusted = (candidate_dir,)

    class SandboxedPopen:
        def __init__(self, argv, **kwargs):
            cwd = Path(os.path.abspath(kwargs['cwd']))
            # The whole case directory (working directory, sibling fixtures,
            # TMPDIR) and the second-filesystem directories go to the child;
            # nothing else in the container is writable or owned by it.
            give_to_child(case_root(cwd, trusted))
            if second is not None:
                for entry in second.iterdir():
                    give_to_child(entry)
            original_preexec = kwargs.pop('preexec_fn', None)
            env = kwargs.get('env') or {}
            # Only deterministic case environment; no controller/Docker secrets.
            kwargs['env'] = {k: v for k, v in env.items() if k in child_env}
            # HOME is an empty child-owned directory outside the case tree, not
            # the case directory: under Rosetta emulation the runtime writes
            # $HOME/.cache/rosetta, which would otherwise show up in every
            # observed tree. No utility in scope reads HOME, so natively this
            # changes nothing a case can observe.
            self.home = Path(tempfile.mkdtemp(prefix='candidate-home-'))
            os.chown(self.home, CHILD_UID, CHILD_GID)
            self.home.chmod(0o700)
            kwargs['env'].update(HOME=str(self.home), PATH='/nonexistent', TZ='UTC')
            if language == 'py':
                kwargs['env']['LD_LIBRARY_PATH'] = '/usr/local/lib'
            kwargs['cwd'] = str(cwd)
            kwargs['executable'] = str(python) if language == 'py' else str(executable)
            kwargs['close_fds'] = True
            kwargs['start_new_session'] = True
            kwargs.pop('pass_fds', None)
            if kwargs.get('stdin') is None:
                # Never the supervisor's own stdin (the request channel).
                kwargs['stdin'] = subprocess.DEVNULL
            # Regular files bound output via RLIMIT_FSIZE; communicate() cannot
            # allocate unbounded memory in response to a flooding candidate.
            self.captures = {}
            for stream in ('stdout', 'stderr'):
                if kwargs.get(stream) == subprocess.PIPE:
                    self.captures[stream] = tempfile.TemporaryFile()
                    kwargs[stream] = self.captures[stream]
            # Preserve GNU-compatible argv[0] without revealing host paths.
            argv = ([str(python), '-I', '-B', str(executable), *argv[1:]]
                    if language == 'py' else [utility, *argv[1:]])

            def enter():
                drop_privileges()
                set_child_limits()
                if original_preexec:
                    original_preexec()

            kwargs['preexec_fn'] = enter
            if language == 'py':
                # A missing interpreter/library is infrastructure, never a
                # candidate failure. Check the runtime as the candidate user.
                probe = real_popen([str(python), '-I', '-B', '-c', 'pass'],
                                   executable=str(python), cwd=kwargs['cwd'],
                                   env=kwargs['env'], preexec_fn=enter,
                                   stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, close_fds=True)
                _, diagnostic = probe.communicate(timeout=10)
                if probe.returncode:
                    raise RuntimeError('candidate Python runtime unavailable: '+diagnostic.decode(errors='replace'))
            self.proc = real_popen(argv, **kwargs)

        def communicate(self, *args, **kwargs):
            result = self.proc.communicate(*args, **kwargs)
            # Kill any surviving descendants before inspecting filesystem state.
            try:
                os.killpg(self.proc.pid, 9)
            except ProcessLookupError:
                pass
            shutil.rmtree(self.home, ignore_errors=True)
            output = list(result)
            for index, stream in enumerate(('stdout', 'stderr')):
                if stream in self.captures:
                    self.captures[stream].seek(0)
                    output[index] = self.captures[stream].read(64 * 1024**2)
                    self.captures[stream].close()
            return tuple(output)

        def __getattr__(self, name):
            return getattr(self.proc, name)

    # Permission checks refer to the child UID, not the trusted supervisor.
    engine.EXECUTION_UID = CHILD_UID
    engine.EXECUTABLE_PATH = str(executable)
    engine.subprocess.Popen = SandboxedPopen
    return engine._original_execute


def check_compiler_result(result):
    diagnostic = result.stderr.decode(errors='replace').lower()
    # Ordinary GCC/rustc source diagnostics exit 1. Signals, driver crashes and
    # identifiable resource/toolchain failures are not candidate verdicts.
    infrastructure = ('internal compiler error', 'the compiler unexpectedly panicked',
                      'error while loading shared libraries', 'cannot execute',
                      'killed signal terminated program', 'no space left on device',
                      'cannot allocate memory', 'memory allocation of', 'out of memory',
                      'disk quota exceeded', 'read-only file system',
                      'resource temporarily unavailable')
    if result.returncode not in (0, 1) or (result.returncode and any(
            marker in diagnostic for marker in infrastructure)):
        raise RuntimeError('compiler infrastructure failure (status %s): %s' %
                           (result.returncode, result.stderr.decode(errors='replace')))


def main():
    if (platform.system() != 'Linux' or os.uname().sysname != 'Linux'
            or not Path('/.dockerenv').is_file()):
        raise RuntimeError('Docker Linux required')
    if platform.machine() != os.environ['BENCHMARK_ARCH']:
        raise RuntimeError('wrong container architecture')
    if platform.python_version() != '3.12.8':
        raise RuntimeError('trusted Python runtime version mismatch')
    request = json.loads(sys.stdin.readline())
    action = sys.argv[1]
    if action == 'toolchain':
        language=request['language']
        version = (subprocess.check_output(['rustc','--version'],text=True).strip() if language=='rust'
                   else subprocess.check_output(['gcc','-dumpfullversion'],text=True).strip() if language=='c'
                   else platform.python_version())
        expected={'rust':'rustc 1.85.1 ', 'c':'12.2.0','py':'3.12.8'}[language]
        if not version.startswith(expected): raise RuntimeError('toolchain version mismatch')
        print(json.dumps({'os':platform.system(),'uname':os.uname().sysname,'architecture':platform.machine(),
                          'language':language,'version':version,'uid':os.geteuid(),'python':platform.python_version()}))
        return
    if action == 'oracle-preflight':
        versions = {}
        requested = request.get('utility')
        # Candidate execution uses the original, immutable Coreutils runtime.
        # grep expectations are frozen separately in the independently locked
        # grep-oracle image; case containers mask /opt/gnu from candidates.
        for utility in ('cp', 'mv', 'mkdir', 'sort'):
            line = subprocess.check_output(['/opt/gnu/bin/' + utility, '--version'],
                                           text=True).splitlines()[0]
            if not line.endswith(' 9.11'):
                raise RuntimeError('GNU oracle version mismatch: ' + line)
            versions[utility] = line
        print(json.dumps({'os': platform.system(), 'architecture': platform.machine(),
                          'coreutils': '9.11', 'versions': versions,
                          'requested_utility': requested,
                          'grep_oracle_scope': ('separate frozen-corpus trust domain'
                                                if requested == 'grep' else None)}))
        return
    if action == 'compile':
        if os.geteuid() == 0:
            raise RuntimeError('compiler must be non-root')
        language = request.get('language','c')
        if platform.python_version() != '3.12.8':
            raise RuntimeError('compiler/runtime version mismatch')
        if language == 'c' and subprocess.check_output(['gcc','-dumpfullversion'],text=True).strip() != '12.2.0':
            raise RuntimeError('C compiler version mismatch')
        if language == 'rust' and not subprocess.check_output(['rustc','--version'],text=True).startswith('rustc 1.85.1 '):
            raise RuntimeError('Rust compiler version mismatch')
        with tempfile.TemporaryDirectory() as temp:
            source, binary = Path(temp) / ('program.'+{'c':'c','rust':'rs','py':'py'}[language]), Path(temp) / 'program'
            source.write_bytes(base64.b64decode(request['source']))
            if language == 'py':
                # Reuse the historical nonempty/in-memory compile check in Docker.
                # Its temporary launcher is discarded; the case adapter pins the
                # interpreter directly, so no host-interpreter path can escape.
                validator={ '__name__':'python_candidate_validator' }
                exec(compile(request['python_validator'],'python_candidate.py','exec'),validator)
                try:
                    validator['prepare'](source,binary)
                except (SyntaxError,ValueError) as error:
                    print(json.dumps({'status':1,'stderr':str(error),'binary':None})); return
                print(json.dumps({'status':0,'stderr':'','binary':base64.b64encode(source.read_bytes()).decode()})); return
            build = build_command(language, source, binary, request.get('libraries') or ())
            result = subprocess.run(build, capture_output=True, timeout=60)
            check_compiler_result(result)
            print(json.dumps({'status': result.returncode, 'stderr': result.stderr.decode(errors='replace'),
                              'binary': base64.b64encode(binary.read_bytes()).decode() if result.returncode == 0 else None}))
        return
    if action == 'case':
        if os.geteuid() != 0:
            raise RuntimeError('case supervisor must start as root to drop the candidate')
        lock_down_container()
    engine, runner = modules(request)
    if action == 'case':
        execute = sandboxed_executor(engine, request['utility'], base64.b64decode(request['binary']),
                                  request.get('language', 'c'), (request['case'].get('env') or {}))
        kwargs = {'stdin_mode': request['mode']} if request['utility'] == 'sort' else {}
        result = execute(request['case'], [engine.EXECUTABLE_PATH], **kwargs)
        print(json.dumps({'result': wire(dataclasses.asdict(result))}))
        return
    if action == 'judge':
        # Current-case request/response protocol. No candidate runs here.
        def remote(case, cmd, **kwargs):
            print('@CASE ' + json.dumps({'case': case, 'mode': kwargs.get('stdin_mode', 'pipe')}), flush=True)
            response = json.loads(sys.stdin.readline())
            if 'infrastructure_error' in response:
                raise RuntimeError(response['infrastructure_error'])
            return engine.Result(**unwire(response['result']))
        engine.execute = remote
        Path('/tmp/corpus.json').write_text(json.dumps({'cases': request['cases']}))
        Path('/tmp/config.json').write_text(json.dumps(request['config']))
        sys.argv = ['runner.py', '/tmp/corpus.json', '--config', '/tmp/config.json',
                    '--jobs', '1', '--json-report', '/tmp/report.json', '--', '/candidate/program']
        try:
            runner.main()
        except SystemExit as finished:
            status = finished.code or 0
        report = json.loads(Path('/tmp/report.json').read_text())
        print('@REPORT ' + json.dumps({'status': status, 'report': report}), flush=True)
        return
    raise ValueError('unknown worker action')


if __name__ == '__main__':
    try:
        main()
    except BaseException as error:
        print('@INFRA ' + str(error), file=sys.stderr, flush=True)
        raise SystemExit(2)
