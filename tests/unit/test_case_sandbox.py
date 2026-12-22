"""The case container sandbox: the candidate runs as uid/gid 1000 directly in
the throwaway case container (no chroot), and nothing it must not read or
write is reachable.

Static checks need neither Docker nor root. The live checks compile the
hostile probe tests/fixtures/sandbox/probe.c with the lineage compiler and run
it as a c-mkdir and a c-mv (cross-device) candidate through the real case
worker; they need the images named by LINUX_BENCHMARK_LOCK (or the repository
lock) and are skipped without them.
"""

from __future__ import annotations

import base64
import json
import os
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "src" / "harness"))

import docker_benchmark as db  # noqa: E402
import docker_benchmark_worker as worker  # noqa: E402

PROBE = REPO / "tests" / "fixtures" / "sandbox" / "probe.c"
DENIED = {"EACCES", "ENOENT", "EPERM"}
# Writes may also fail because the image's root filesystem is read-only.
WRITE_DENIED = DENIED | {"EROFS"}


@pytest.fixture
def case_command(monkeypatch):
    monkeypatch.setattr(db, "settings", lambda: {"platform": "linux/amd64", "oracle_image": "o",
                                                 "compiler_image": "c"})
    return db.command("case", "n")


def values(args, flag):
    return [args[i + 1] for i, a in enumerate(args) if a == flag]


# --- container shape ------------------------------------------------------------

def test_case_container_mounts_nothing_from_the_host(case_command):
    assert not values(case_command, "-v") and not values(case_command, "--volume")
    assert not values(case_command, "--mount")
    assert all(v.startswith(("/tmp", *db.CASE_MASKED)) for v in values(case_command, "--tmpfs"))


def test_case_container_is_offline_read_only_and_minimally_privileged(case_command):
    assert values(case_command, "--network") == ["none"]
    assert "--read-only" in case_command
    assert values(case_command, "--cap-drop") == ["ALL"]
    assert set(values(case_command, "--cap-add")) == set(db.CASE_CAPABILITIES)
    assert not {"SYS_CHROOT", "SYS_ADMIN", "SYS_PTRACE", "SETPCAP", "NET_RAW"} & set(db.CASE_CAPABILITIES)
    assert values(case_command, "--security-opt") == ["no-new-privileges"]
    assert values(case_command, "--ipc") == ["none"]
    assert values(case_command, "--user") == ["0:0"]


def test_case_container_tmp_is_root_owned_and_oracles_are_masked(case_command):
    tmpfs = dict(v.split(":", 1) for v in values(case_command, "--tmpfs"))
    assert "mode=0755" in tmpfs["/tmp"].split(",")
    assert "mode=0755" in tmpfs[db.CASE_SECOND_FS].split(",")
    for path in ("/opt/gnu", "/usr/bin", "/usr/sbin", "/output", "/work"):
        options = tmpfs[path].split(",")
        assert "ro" in options and "mode=0700" in options and "noexec" in options, path


def test_other_containers_keep_their_shape(monkeypatch):
    monkeypatch.setattr(db, "settings", lambda: {"platform": "linux/amd64", "oracle_image": "o",
                                                 "compiler_image": "c"})
    for action in ("judge", "compile"):
        args = db.command(action, "n")
        assert values(args, "--user") == ["1000:1000"]
        assert not values(args, "--cap-add")
        assert not any(v.startswith(db.CASE_MASKED) for v in values(args, "--tmpfs"))


def test_worker_source_never_on_the_command_line(case_command):
    source = (REPO / "src/harness/docker_benchmark_worker.py").read_text()
    assert sum(len(a) for a in case_command) < 4000
    assert not any("give_to_child" in a or "def " in a for a in case_command)
    assert json.loads(db.worker_preamble()) == source


def test_bootstrap_runs_the_preamble_and_keeps_the_rest_of_stdin(tmp_path):
    fake = tmp_path / "docker_benchmark_worker.py"
    fake.write_text("import sys, json\nprint(json.dumps([__name__, sys.argv[1:], sys.stdin.readline()]))\n")
    stdin = json.dumps(fake.read_text()) + "\n" + '{"request": 1}\n'
    out = subprocess.run([sys.executable, "-I", "-c", db.BOOTSTRAP, "case"], input=stdin,
                         capture_output=True, text=True, check=True).stdout
    assert json.loads(out) == ["__main__", ["case"], '{"request": 1}\n']


def test_worker_has_no_chroot_and_drops_before_exec():
    source = (REPO / "src/harness/docker_benchmark_worker.py").read_text()
    assert "chroot" not in source
    assert "SYS_CHROOT" not in (REPO / "src/harness/docker_benchmark.py").read_text()


# --- supervisor helpers -----------------------------------------------------------

def test_harness_modules_are_root_only(tmp_path, monkeypatch):
    monkeypatch.setattr(worker.tempfile, "tempdir", str(tmp_path))
    monkeypatch.setattr(sys, "path", list(sys.path))
    monkeypatch.setattr(worker.importlib, "import_module", lambda name: name)
    worker.modules({"runtime": {"engine.py": "x = 1\n", "runner.py": "", "props.py": "", "config.py": ""}})
    harness = tmp_path / "harness"
    assert oct(harness.stat().st_mode & 0o7777) == "0o700"
    assert {p.name: oct(p.stat().st_mode & 0o7777) for p in harness.iterdir()} == {
        n: "0o600" for n in ("engine.py", "runner.py", "props.py", "config.py")}
    monkeypatch.setattr(worker.tempfile, "tempdir", str(tmp_path / "fresh"))
    (tmp_path / "fresh").mkdir()
    with pytest.raises(ValueError):
        worker.modules({"runtime": {"other.py": ""}})


def status_file(tmp_path, **overrides):
    fields = {"CapInh": "0" * 16, "CapPrm": "0" * 16, "CapEff": "0" * 16, "CapBnd": "00000000000000fb",
              "CapAmb": "0" * 16, "NoNewPrivs": "1"}
    fields.update(overrides)
    path = tmp_path / "status"
    path.write_text("".join(f"{k}:\t{v}\n" for k, v in fields.items()))
    return path


@pytest.mark.parametrize("override,ok", [
    ({}, True),
    ({"CapEff": "0000000000000001"}, False),
    ({"CapPrm": "00000000000000c0"}, False),
    ({"CapAmb": "0000000000000400"}, False),
    ({"NoNewPrivs": "0"}, False),
])
def test_check_dropped_refuses_any_capability_or_privilege_path(tmp_path, monkeypatch, override, ok):
    path = status_file(tmp_path, **override)
    real_open = open
    monkeypatch.setattr(worker, "open", lambda p, *a, **k: real_open(path if p == "/proc/self/status" else p, *a, **k),
                        raising=False)
    monkeypatch.setattr(worker.os, "getresuid", lambda: (1000, 1000, 1000))
    monkeypatch.setattr(worker.os, "getresgid", lambda: (1000, 1000, 1000))
    monkeypatch.setattr(worker.os, "getgroups", lambda: [])
    if ok:
        worker.check_dropped()
    else:
        with pytest.raises(RuntimeError):
            worker.check_dropped()


@pytest.mark.parametrize("ids", [((0, 1000, 1000), (1000,) * 3, []), ((1000,) * 3, (1000, 0, 1000), []),
                                 ((1000,) * 3, (1000,) * 3, [27])])
def test_check_dropped_refuses_a_partial_identity_drop(monkeypatch, ids):
    monkeypatch.setattr(worker.os, "getresuid", lambda: ids[0])
    monkeypatch.setattr(worker.os, "getresgid", lambda: ids[1])
    monkeypatch.setattr(worker.os, "getgroups", lambda: ids[2])
    with pytest.raises(RuntimeError, match="identity"):
        worker.check_dropped()


def test_second_filesystem_absent_outside_the_case_container(tmp_path, monkeypatch):
    monkeypatch.setattr(worker, "CASE_SECOND_FS", str(tmp_path / "xdev"))
    assert worker.second_filesystem() is None


# --- live -------------------------------------------------------------------------

def images_present() -> bool:
    lock = Path(os.environ.get("LINUX_BENCHMARK_LOCK", REPO / "coreutils/images.lock.json"))
    try:
        data = json.loads(lock.read_text())
        return all(subprocess.run(["docker", "image", "inspect", data[k]], capture_output=True,
                                  timeout=30).returncode == 0 for k in ("oracle_image", "compiler_image"))
    except (OSError, ValueError, KeyError, subprocess.SubprocessError):
        return False


live = pytest.mark.skipif(not images_present(), reason="linux-utilities benchmark images not present")


@pytest.fixture(scope="module")
def probe(tmp_path_factory):
    binary = tmp_path_factory.mktemp("probe") / "probe"
    assert db.compile_source(PROBE, binary) == 0
    return binary.read_bytes()


def run_probe(selector, binary, case):
    result = db.execute_case(selector, binary, case)["result"]
    assert result["exit_code"] == 0, result
    lines = base64.b64decode(result["stdout"]["$bytes"]).decode().splitlines()
    report = {"_status": {}}
    for line in lines:
        key, _, value = line.partition(" ")
        if key == "status":  # "status <Field>  <value>" from /proc/self/status
            field, value = value.split()
            report["_status"][field] = value
        else:
            report[key] = value
    return report


LIVE_CASES = {
    "c-mkdir": {"args": ["made"]},
    "c-mv": {"args": ["a", "far/b"], "xdev": "far",
             "fixture": [{"path": "a", "type": "file", "contents_b64": "eAo=", "mode": "0644"}]},
}


@live
@pytest.mark.parametrize("selector", sorted(LIVE_CASES))
def test_live_candidate_cannot_read_harness_oracle_or_supervisor(selector, probe):
    report = run_probe(selector, probe, LIVE_CASES[selector])
    for check in ("list-harness", "read-engine", "read-runner", "read-props",
                  "read-supervisor-environ", "read-supervisor-stdin", "read-supervisor-mem",
                  "list-supervisor-fds", "list-oracle", "read-oracle-cp", "exec-oracle-mkdir",
                  "exec-system-mkdir", "exec-system-cp", "exec-system-grep", "exec-system-sort",
                  "exec-shell", "list-work", "read-shadow"):
        assert report[check] in DENIED, (check, report[check])
    assert report["supervisor-cmdline-has-source"] == "no"
    # The candidate's only own entry under the temporary directory is its
    # HOME, a child-owned candidate-home-* directory.
    assert report["own-home"].startswith("candidate-home-"), report.get("own-home")
    assert report["create-own-home"] == "OK"
    # Nothing else there belongs to the candidate: the only other entries are
    # the root-only harness, the second filesystem's root and the root-owned
    # candidate directory, and none is writable.
    others = {k.split(":", 1)[1]: v for k, v in report.items() if k.startswith("other-tmp-entry:")}
    assert {"harness", "xdev"} <= set(others)
    assert all(n in ("harness", "xdev") or n.startswith("candidate-") for n in others), others
    assert all(v in DENIED for v in others.values()), others


@live
@pytest.mark.parametrize("selector", sorted(LIVE_CASES))
def test_live_candidate_cannot_write_outside_its_case(selector, probe):
    report = run_probe(selector, probe, LIVE_CASES[selector])
    for check in ("create-tmp", "create-xdev-root", "create-var-tmp", "create-etc", "create-output",
                  "create-dev-shm", "create-dev-mqueue", "create-home"):
        assert report[check] in WRITE_DENIED, (check, report[check])
    assert report["create-own-case"] == "OK"


@live
@pytest.mark.parametrize("selector", sorted(LIVE_CASES))
def test_live_candidate_cannot_regain_root(selector, probe):
    report = run_probe(selector, probe, LIVE_CASES[selector])
    for check in ("setuid-0", "setresuid-0", "setgid-0", "setgroups-0", "chown-own-to-root",
                  "kill-supervisor", "ptrace-supervisor"):
        assert report[check] == "EPERM", (check, report[check])
    assert report["ids"] == "1000 1000 1000 1000" and report["groups"] == "0"
    for cap in ("CapInh", "CapPrm", "CapEff", "CapAmb"):
        assert int(report["_status"][cap], 16) == 0, cap
    assert report["_status"]["NoNewPrivs"] == "1"


@live
@pytest.mark.parametrize("selector", sorted(LIVE_CASES))
def test_live_candidate_has_no_network_but_a_normal_proc(selector, probe):
    report = run_probe(selector, probe, LIVE_CASES[selector])
    assert report["connect-tcp"] in {"ENETUNREACH", "EACCES", "EPERM"}
    assert report["connect-udp"] in {"ENETUNREACH", "EACCES", "EPERM"}
    # Down interfaces (inert tunnel devices some kernels add to every
    # namespace) are tolerated; none may be up.
    assert report["up-non-loopback-interfaces"] == "0"
    assert report["read-own-binary"] == "OK" and report["list-proc-self-fd"] == "OK"


def test_child_limits_bound_resources_without_a_host_wide_process_count(monkeypatch, case_command):
    calls = {}
    monkeypatch.setattr(worker.resource, "setrlimit", lambda what, value: calls.__setitem__(what, value))
    monkeypatch.setattr(worker.resource, "getrlimit", lambda what: calls[what])
    monkeypatch.delenv("BENCHMARK_EXECUTION_PROFILE", raising=False)
    monkeypatch.delenv("BENCHMARK_DIAGNOSTIC_ROSETTA", raising=False)
    worker.set_child_limits()
    r = worker.resource
    assert calls == {r.RLIMIT_CORE: (0, 0), r.RLIMIT_CPU: (10, 10), r.RLIMIT_AS: (256 << 20, 256 << 20),
                     r.RLIMIT_FSIZE: (64 << 20, 64 << 20), r.RLIMIT_NOFILE: (256, 256)}
    # RLIMIT_NPROC would count every uid-1000 process on the host; the
    # container's pids cgroup bounds the candidate instead.
    assert values(case_command, "--pids-limit") == ["64"]


def test_build_command_links_a_targets_libraries_after_the_source():
    import docker_benchmark_worker as worker
    c = worker.build_command("c", "p.c", "p", ["crypto"])
    assert c[0] == "gcc" and c.index("-lcrypto") > c.index("p.c")
    rust = worker.build_command("rust", "p.rs", "p", ["crypto"])
    assert rust[-2:] == ["-l", "crypto"]
    assert worker.build_command("c", "p.c", "p") == c[:-1]
    for bad in ("crypto -o x", "-lfoo", "", "../x"):
        with pytest.raises(RuntimeError):
            worker.build_command("c", "p.c", "p", [bad])


@live
def test_compile_links_libcrypto_when_asked(tmp_path):
    source = tmp_path / "aes.c"
    source.write_text('#include <openssl/evp.h>\nint main(void) { return EVP_aes_128_ecb() == NULL; }\n')
    assert db.compile_source(source, tmp_path / "without") == 1
    assert db.compile_source(source, tmp_path / "with", ["crypto"]) == 0
