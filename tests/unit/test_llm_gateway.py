"""LLM gateway (src/sandbox/llm_gateway.py), proxy allowlist, image auto-build. Docker is faked."""

from __future__ import annotations

import http.client
import json
import subprocess
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import pytest

from src.config import ConfigError, load_config
from src.harness import ollama_trace_proxy as proxy
from src.sandbox import docker, llm_gateway as lg


def make_config(cli=None, environ=None):
    env = {"AGENT_WORKER_MODEL": "ollama_chat/w", "AGENT_API_BASE": "http://localhost:11434"}
    env.update(environ or {})
    return load_config(None, None, cli or {}, environ=env)


# ------------------------------------------------------------------ proxy allowlist

class FakeOllama(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    paths: list[str] = []

    def log_message(self, *a):
        return

    def _reply(self):
        FakeOllama.paths.append(self.path)
        length = int(self.headers.get("Content-Length", "0"))
        if length:
            self.rfile.read(length)
        body = json.dumps({"models": [{"name": "w"}], "path": self.path}).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    do_GET = do_POST = do_DELETE = _reply


@pytest.fixture
def proxied(tmp_path):
    """Start a fake upstream and a trace proxy in front of it; yield a request function."""
    servers = []

    def start(allowed, prefix=""):
        FakeOllama.paths = []
        upstream = ThreadingHTTPServer(("127.0.0.1", 0), FakeOllama)
        store = proxy.TraceStore(tmp_path / f"trace-{len(servers)}")
        front = proxy.OllamaTraceServer(("127.0.0.1", 0), f"http://127.0.0.1:{upstream.server_address[1]}{prefix}",
                                        store, allowed_paths=allowed)
        for server in (upstream, front):
            threading.Thread(target=server.serve_forever, kwargs={"poll_interval": 0.05}, daemon=True).start()
            servers.append(server)

        def request(method, path, body=None):
            conn = http.client.HTTPConnection("127.0.0.1", front.server_address[1], timeout=10)
            conn.request(method, path, body=body, headers={"Content-Type": "application/json"} if body else {})
            response = conn.getresponse()
            data = response.read()
            conn.close()
            return response.status, data
        return request

    yield start
    for server in servers:
        server.shutdown()
        server.server_close()


def test_proxy_refuses_pull_with_403(proxied):
    request = proxied(set(lg.ALLOWED_PATHS))
    status, body = request("POST", "/api/pull", json.dumps({"model": "evil"}))
    assert status == 403 and b"path not allowed: /api/pull" in body
    for path in ("/api/push", "/api/create", "/api/delete", "/api/copy", "/"):
        assert request("POST", path, "{}")[0] == 403
    assert FakeOllama.paths == []  # nothing refused ever reached the upstream


def test_proxy_forwards_allowed_paths(proxied):
    request = proxied(set(lg.ALLOWED_PATHS))
    status, body = request("GET", "/api/tags")
    assert status == 200 and json.loads(body)["models"] == [{"name": "w"}]
    assert request("POST", "/api/chat", json.dumps({"model": "w", "messages": []}))[0] == 200
    assert FakeOllama.paths == ["/api/tags", "/api/chat"]


def test_proxy_without_allowlist_forwards_everything(proxied):
    request = proxied(None)  # run_experiment.sh's loopback use is unchanged
    assert request("POST", "/api/pull", "{}")[0] == 200


def test_proxy_forwards_under_an_openai_base_path(proxied):
    request = proxied(set(lg.OPENAI_PATHS), prefix="/api")
    assert request("POST", "/chat/completions", "{}")[0] == 200
    assert request("POST", "/api/chat", "{}")[0] == 403
    assert FakeOllama.paths == ["/api/chat/completions"]


def test_proxy_upstream_host_must_be_allowed(tmp_path):
    common = ["--trace-dir", str(tmp_path / "t"), "--allowed-root", str(tmp_path), "--ready-file", str(tmp_path / "r")]
    with pytest.raises(SystemExit, match="allow-upstream-host"):
        proxy.main(["--upstream", "http://host.docker.internal:11434", *common])


# ------------------------------------------------------------------ images

class FakePopen:
    calls: list[list[str]] = []
    returncode = 0

    def __init__(self, argv, **kwargs):
        FakePopen.calls.append(argv)
        self.stdout = iter(["Step 1/3\n", "done\n"])

    def wait(self):
        return FakePopen.returncode


@pytest.fixture
def fake_build(monkeypatch, tmp_path):
    FakePopen.calls, FakePopen.returncode = [], 0
    docker._built.clear()
    monkeypatch.setattr(docker.subprocess, "Popen", FakePopen)
    monkeypatch.setattr(docker.tempfile, "gettempdir", lambda: str(tmp_path))
    yield
    docker._built.clear()


def test_ensure_image_does_not_build_an_existing_image(fake_build, monkeypatch):
    monkeypatch.setattr(docker, "image_id", lambda tag: "sha256:have")
    assert docker.ensure_image("agent-c:latest") == "sha256:have"
    assert FakePopen.calls == []


def test_ensure_image_builds_only_when_missing(fake_build, monkeypatch, tmp_path, capsys):
    ids = iter([None, None, "sha256:new"])  # before lock, after lock, after build
    monkeypatch.setattr(docker, "image_id", lambda tag: next(ids))
    log = tmp_path / "build.log"
    assert docker.ensure_image("agent-c:latest", log_path=log) == "sha256:new"
    assert FakePopen.calls == [["docker", "build", "-f", "docker/Dockerfile", "--target", "agent-c", "-t", "agent-c:latest", "src"]]
    out = capsys.readouterr().out
    assert "image agent-c:latest not found; building it now (first build can take 30+ minutes)" in out
    assert "Step 1/3" in out and log.read_text() == "Step 1/3\ndone\n"
    # Once per process: a second call neither inspects nor builds.
    assert docker.ensure_image("agent-c:latest") == "sha256:new" and len(FakePopen.calls) == 1


def test_ensure_image_failure_names_the_manual_command(fake_build, monkeypatch):
    monkeypatch.setattr(docker, "image_id", lambda tag: None)
    FakePopen.returncode = 1
    with pytest.raises(docker.DockerError, match=r"(?s)failed \(exit 1\).*Step 1/3.*docker build -f docker/Dockerfile --target agent-base -t agent-base:latest src"):
        docker.ensure_image("agent-base:latest")


def test_resolve_image_never_builds_in_a_dry_run(fake_build, monkeypatch):
    monkeypatch.setattr(docker, "image_id", lambda tag: None)
    with pytest.raises(docker.DockerError, match="dry run never builds"):
        docker.resolve_image("agent-c:latest", True, dry_run=True)
    with pytest.raises(docker.DockerError, match="not found; build it with"):
        docker.resolve_image("agent-c:latest", False)
    assert FakePopen.calls == []


# ------------------------------------------------------------------ upstream / needed

def test_gateway_upstream_rewrites_localhost():
    assert lg.gateway_upstream(make_config()) == "http://host.docker.internal:11434"
    assert lg.gateway_upstream(make_config(environ={"AGENT_API_BASE": "http://gpu-host:11434/"})) == "http://gpu-host:11434"


def test_gateway_upstream_openai_compatible_base():
    upstream = lg.gateway_upstream(make_config(environ={"AGENT_WORKER_MODEL": "openai/m",
                                                        "AGENT_API_BASE": "https://cluster.example.edu/api/"}))
    assert upstream == "https://cluster.example.edu/api" and lg.is_openai_compatible(upstream)
    assert not lg.is_openai_compatible("http://host.docker.internal:11434")
    argv = lg.gateway_argv("g", upstream, Path("/t"), "img")
    assert [argv[i + 1] for i, a in enumerate(argv) if a == "--allow-path"] == list(lg.OPENAI_PATHS)
    assert argv[argv.index("--allow-upstream-host") + 1] == "cluster.example.edu"


@pytest.mark.parametrize("environ", [
    {"AGENT_PLANNER_MODEL": "p", "AGENT_PLANNER_API_BASE": "http://other:11434"},  # two endpoints
    {"AGENT_API_BASE": "ftp://api.example.com"},  # not http(s)
    {"AGENT_API_BASE": "https://api.example.com/api?x=1"},  # a query
    {"AGENT_API_BASE": ""},  # none
])
def test_gateway_upstream_rejects(environ):
    with pytest.raises(ConfigError):
        lg.gateway_upstream(make_config({"agent.topology": "planner_worker"}, {"AGENT_PLANNER_MODEL": "p", **environ}))


def test_needed():
    assert lg.needed(make_config())
    assert lg.needed(make_config({"docker.agent_network": "auto"}))
    assert not lg.needed(make_config(), mock=True)
    assert not lg.needed(make_config({"cache.llm": "replay"}))
    assert not lg.needed(make_config({"docker.agent_network": "bridge"}))


def test_unknown_generator_is_rejected():
    with pytest.raises(ConfigError, match="must be one of"):
        make_config({"lineage.generator": "nonexistent"})


# ------------------------------------------------------------------ docker objects (faked CLI)

class FakeDockerCLI:
    """Records every `docker ...` argv; answers inspect/ls the way a fresh daemon would."""

    def __init__(self, tmp_path, stale=(), in_use=()):
        self.calls: list[list[str]] = []
        self.networks: set[str] = set(stale)
        self.in_use = set(in_use)
        self.running: set[str] = set()

    def __call__(self, argv, capture_output=True, text=True, check=False):
        self.calls.append(list(argv))
        args = argv[1:]
        rc, out = 0, ""
        if args[:2] == ["network", "ls"]:
            out = "\n".join(sorted(self.networks))
        elif args[:2] == ["network", "inspect"]:
            rc = 0 if args[2] in self.networks else 1
        elif args[:2] == ["network", "create"]:
            self.networks.add(args[-1])
        elif args[:2] == ["network", "rm"]:
            rc = 1 if args[2] in self.in_use else 0
            if rc == 0:
                self.networks.discard(args[2])
        elif args[:2] == ["run", "-d"]:
            name = args[args.index("--name") + 1]
            self.running.add(name)
            trace = next(a for a in args if a.startswith("type=bind") and a.endswith("target=/trace"))
            src = Path(trace.split("source=")[1].split(",")[0])
            (src / lg.READY_FILE).write_text("http://127.0.0.1:11434\n")  # the proxy came up
        elif args[:1] == ["inspect"]:
            rc, out = (0, "true") if args[-1] in self.running else (1, "")
        elif args[:2] == ["rm", "-f"]:
            self.running.discard(args[2])
        if check and rc != 0:
            raise subprocess.CalledProcessError(rc, argv, out, "error")
        return subprocess.CompletedProcess(argv, rc, out, "error" if rc else "")

    def verbs(self):
        return [" ".join(c[1:3]) for c in self.calls]


@pytest.fixture
def cli(monkeypatch, tmp_path):
    fake = FakeDockerCLI(tmp_path, stale=("agentic-llm-dead0001", "agentic-llm-live0002"), in_use=("agentic-llm-live0002",))
    monkeypatch.setattr(lg.subprocess, "run", fake)
    monkeypatch.setattr(docker, "resolve_image", lambda *a, **k: "sha256:base")
    return fake


def test_ensure_gateway_argv(cli, tmp_path):
    gw = lg.ensure_gateway("http://host.docker.internal:11434", tmp_path / "trace", image="agent-base:latest", run_id="ab12cd34")
    assert gw.network == "agentic-llm-ab12cd34" and gw.name == "agentic-llm-gateway-ab12cd34" and gw.url == "http://llm:11434"
    create = next(c for c in cli.calls if c[1:3] == ["network", "create"])
    assert "--internal" in create and create[create.index("--label") + 1] == lg.LABEL
    run = next(c for c in cli.calls if c[1:3] == ["run", "-d"])
    assert run[run.index("--label") + 1] == lg.LABEL
    assert run[run.index("--cap-drop") + 1] == "ALL" and "--read-only" in run
    assert run[run.index("--add-host") + 1] == "host.docker.internal:host-gateway"
    assert run[run.index("--network") + 1] == "bridge" and "host" not in [run[i + 1] for i, a in enumerate(run) if a == "--network"]
    assert [run[i + 1] for i, a in enumerate(run) if a == "--allow-path"] == list(lg.ALLOWED_PATHS)
    assert run[run.index("--upstream") + 1] == "http://host.docker.internal:11434"
    assert run[run.index("--allow-upstream-host") + 1] == "host.docker.internal"
    connect = next(c for c in cli.calls if c[1:3] == ["network", "connect"])
    assert connect[3:] == ["--alias", "llm", "agentic-llm-ab12cd34", "agentic-llm-gateway-ab12cd34"]
    # Idempotent: a second call reuses the running gateway.
    n = len(cli.calls)
    lg.ensure_gateway("http://host.docker.internal:11434", tmp_path / "trace", run_id="ab12cd34")
    assert not any(c[1:3] == ["run", "-d"] for c in cli.calls[n:])


def test_prune_stale_networks_ignores_networks_in_use(cli):
    assert lg.prune_stale_networks() == ["agentic-llm-dead0001"]
    ls = cli.calls[0]
    assert ls[1:3] == ["network", "ls"] and ls[ls.index("--filter") + 1] == f"label={lg.LABEL}"
    assert "agentic-llm-live0002" in cli.networks  # docker refused: a live run still uses it


def test_gateway_for_run_prunes_first_and_cleans_up(cli, tmp_path):
    cfg = make_config()
    with lg.gateway_for_run(cfg, tmp_path / "run" / "pipeline" / "llm-trace") as gw:
        assert gw is not None and gw.network in cli.networks and gw.name in cli.running
        assert gw.for_agents() == {"network": gw.network, "url": "http://llm:11434"}
    verbs = cli.verbs()
    assert verbs.index("network rm") < verbs.index("network create")  # stale networks pruned before creating
    assert verbs.index("network ls") < verbs.index("network create")
    assert gw.name not in cli.running and gw.network not in cli.networks
    assert verbs[-2:] == ["rm -f", "network rm"]  # gateway first, then its network


def test_gateway_for_run_cleans_up_when_the_body_raises(cli, tmp_path):
    with pytest.raises(RuntimeError):
        with lg.gateway_for_run(make_config(), tmp_path / "trace") as gw:
            raise RuntimeError("session crashed")
    assert gw.name not in cli.running and gw.network not in cli.networks
    assert cli.verbs()[-2:] == ["rm -f", "network rm"]


@pytest.mark.parametrize("cli_cfg, mock", [({}, True), ({"cache.llm": "replay"}, False), ({"docker.agent_network": "bridge"}, False)])
def test_gateway_for_run_skipped(cli, tmp_path, cli_cfg, mock):
    with lg.gateway_for_run(make_config(cli_cfg), tmp_path / "trace", mock=mock) as gw:
        assert gw is None
    assert cli.calls == []
