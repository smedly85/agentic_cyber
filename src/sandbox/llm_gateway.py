"""Per-run LLM gateway: the agent containers' only route to the model server.

    agent container  --network agentic-llm-<run>   (docker network create --internal: no internet)
         |  http://llm:11434
         v
    agentic-llm-gateway-<run>  (on agentic-llm-<run> with alias "llm", and on the default bridge)
         runs src/harness/ollama_trace_proxy.py; only ALLOWED_PATHS are forwarded, others get 403
         |
         v
    the model server: native Ollama (http://<host>:11434, e.g. on this machine as
    http://host.docker.internal:11434), or an OpenAI-compatible API such as
    https://<cluster>/api (only /chat/completions and /models are forwarded)

One gateway and one internal network per run. Both are removed when the run
ends (also on failure, Ctrl-C and SIGTERM); unused networks left by runs that
were killed hard are pruned at the start of the next run via LABEL. Traces
(raw requests and response metadata) go to <run>/pipeline/llm-trace/.
"""

from __future__ import annotations

import contextlib
import os
import signal
import subprocess
import threading
import time
import uuid
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Iterator, Mapping
from urllib.parse import urlparse, urlunparse

from src import REPO_ROOT
from src.config import ConfigError, required_roles
from src.sandbox import docker

NETWORK_PREFIX = "agentic-llm-"
GATEWAY_PREFIX = "agentic-llm-gateway-"
ALIAS = "llm"
PORT = 11434
URL = f"http://{ALIAS}:{PORT}"
GATEWAY_IMAGE = "agent-base:latest"
GATEWAY_TARGET = "agent-base"
LABEL = "agentic.llm-gateway=1"
ALLOWED_PATHS = ("/api/chat", "/api/generate", "/api/show", "/api/tags", "/api/version")
OPENAI_PATHS = ("/chat/completions", "/models")
PROXY = REPO_ROOT / "src" / "harness" / "ollama_trace_proxy.py"
CONTAINER_PROXY = "/opt/gateway/ollama_trace_proxy.py"
READY_FILE = ".gateway-ready"
LOCAL_HOSTS = {"localhost", "127.0.0.1", "0.0.0.0", "::1"}
ISOLATED_MODES = ("isolated", "auto")
READY_TIMEOUT_S = 30.0


@dataclass(frozen=True)
class Gateway:
    name: str
    network: str
    url: str
    trace_dir: Path
    upstream: str

    def for_agents(self) -> dict[str, str]:
        """What the agent sessions need: the network to join and the endpoint to call."""
        return {"network": self.network, "url": self.url}


def _docker(*args: str, check: bool = False) -> subprocess.CompletedProcess:
    try:
        proc = subprocess.run(["docker", *args], capture_output=True, text=True)
    except FileNotFoundError as exc:
        raise docker.DockerError("docker CLI not found") from exc
    if check and proc.returncode != 0:
        raise docker.DockerError(f"docker {' '.join(args[:3])} failed: {proc.stderr.strip() or proc.stdout.strip()}")
    return proc


# ------------------------------------------------------------------ config

def gateway_upstream(config: Mapping[str, Any]) -> str:
    """The one model endpoint every role of the topology uses, as the gateway reaches it."""
    roles = required_roles(config["agent"]["topology"])
    bases = {config["models"][r].get("api_base") for r in roles}
    bases.discard(None)
    if not bases:
        raise ConfigError("isolated agent network: set AGENT_API_BASE (e.g. http://localhost:11434) in .env")
    if len(bases) > 1:
        raise ConfigError("isolated agent network: every role must use the same endpoint "
                          f"(the gateway has one upstream); got {sorted(bases)}")
    base = bases.pop().rstrip("/")
    parsed = urlparse(base)
    if parsed.scheme not in ("http", "https") or not parsed.hostname or parsed.query or parsed.fragment:
        raise ConfigError(f"isolated agent network: the endpoint must be an http(s):// URL, got {base!r}")
    if parsed.hostname in LOCAL_HOSTS:
        netloc = "host.docker.internal" + (f":{parsed.port}" if parsed.port else "")
        parsed = parsed._replace(netloc=netloc)
    return urlunparse(parsed._replace(path=parsed.path.rstrip("/")))


def needed(config: Mapping[str, Any], *, mock: bool = False) -> bool:
    """True when agent sessions will call a model through the gateway."""
    if mock:
        return False
    cache = config.get("cache", {})
    if cache.get("enabled", True) and cache.get("llm") == "replay":
        return False  # replay sessions run with --network none
    return config["docker"].get("agent_network", "isolated") in ISOLATED_MODES


# ------------------------------------------------------------------ docker objects

def prune_stale_networks() -> list[str]:
    """Remove labelled networks with no containers attached (left by hard-killed runs).

    Docker refuses to remove a network that still has containers, so the
    networks of runs in progress survive; that error is ignored.
    """
    proc = _docker("network", "ls", "--filter", f"label={LABEL}", "--format", "{{.Name}}")
    removed = []
    for name in proc.stdout.split():
        if _docker("network", "rm", name).returncode == 0:
            removed.append(name)
    return removed


def ensure_network(name: str) -> None:
    if _docker("network", "inspect", name).returncode != 0:
        _docker("network", "create", "--internal", "--label", LABEL, name, check=True)


def is_openai_compatible(upstream: str) -> bool:
    """https:// or a base with a path (https://host/api) is an OpenAI-compatible
    API; a plain http:// server root is native Ollama."""
    parsed = urlparse(upstream)
    return parsed.scheme == "https" or parsed.path not in ("", "/")


def gateway_argv(name: str, upstream: str, trace_dir: Path, image: str) -> list[str]:
    host = urlparse(upstream).hostname or ""
    argv = [
        "docker", "run", "-d", "--rm", "--init",
        "--name", name,
        "--label", LABEL,
        "--network", "bridge",
        "--add-host", "host.docker.internal:host-gateway",
        "--cap-drop", "ALL",
        "--security-opt", "no-new-privileges",
        "--read-only",
        "--tmpfs", "/tmp:rw,size=16m",
        "--user", f"{os.getuid()}:{os.getgid()}",
        "--cpus", "1", "--memory", "512m", "--pids-limit", "128",
        "--env", "PYTHONDONTWRITEBYTECODE=1",
        "--mount", docker.Mount(PROXY, CONTAINER_PROXY, True).arg(),
        "--mount", docker.Mount(trace_dir, "/trace", False).arg(),
        image,
        "python3", CONTAINER_PROXY,
        "--upstream", upstream,
        "--allow-upstream-host", host,
        "--listen-host", "0.0.0.0",
        "--listen-port", str(PORT),
        "--trace-dir", "/trace",
        "--allowed-root", "/trace",
        "--ready-file", f"/trace/{READY_FILE}",
    ]
    for path in (OPENAI_PATHS if is_openai_compatible(upstream) else ALLOWED_PATHS):
        argv += ["--allow-path", path]
    return argv


def _running(name: str) -> bool:
    proc = _docker("inspect", "--format", "{{.State.Running}}", name)
    return proc.returncode == 0 and proc.stdout.strip() == "true"


def ensure_gateway(upstream: str, trace_dir: Path, *, image: str = GATEWAY_IMAGE, run_id: str | None = None) -> Gateway:
    """Create (or reuse) this run's internal network and gateway container."""
    run_id = run_id or uuid.uuid4().hex[:8]
    network = NETWORK_PREFIX + run_id
    name = GATEWAY_PREFIX + run_id
    trace_dir = Path(trace_dir).resolve()
    gateway = Gateway(name=name, network=network, url=URL, trace_dir=trace_dir, upstream=upstream)
    ensure_network(network)
    if _running(name):
        return gateway
    trace_dir.mkdir(parents=True, exist_ok=True)
    ready = trace_dir / READY_FILE
    ready.unlink(missing_ok=True)
    try:
        subprocess.run(gateway_argv(name, upstream, trace_dir, image), capture_output=True, text=True, check=True)
    except FileNotFoundError as exc:
        raise docker.DockerError("docker CLI not found") from exc
    except subprocess.CalledProcessError as exc:
        raise docker.DockerError(f"cannot start the LLM gateway {name}: {exc.stderr.strip()}") from exc
    # Joined second, so the gateway's default route stays on the bridge.
    _docker("network", "connect", "--alias", ALIAS, network, name, check=True)
    deadline = time.monotonic() + READY_TIMEOUT_S
    while not (ready.is_file() and ready.stat().st_size > 0):
        if time.monotonic() > deadline or not _running(name):
            logs = _docker("logs", name)
            raise docker.DockerError(f"the LLM gateway {name} did not become ready:\n{(logs.stdout + logs.stderr)[-3000:]}")
        time.sleep(0.1)
    return gateway


def stop_gateway(gateway: Gateway | None = None, *, name: str | None = None, network: str | None = None) -> None:
    """Remove the gateway container, then its network. Errors are ignored; both steps always run."""
    name = name or (gateway.name if gateway else None)
    network = network or (gateway.network if gateway else None)
    for args in ((["rm", "-f", name] if name else None), (["network", "rm", network] if network else None)):
        if args:
            try:
                _docker(*args)
            except docker.DockerError:
                pass


# ------------------------------------------------------------------ run scope

class _Terminated(SystemExit):
    pass


@contextlib.contextmanager
def gateway_for_run(config: Mapping[str, Any], trace_dir: Path, *, mock: bool = False,
                    dry_run: bool = False) -> Iterator[Gateway | None]:
    """Run the body with this run's gateway up; yields None when no gateway is needed.

    The gateway and network are removed when the body exits, however it exits.
    SIGTERM is turned into SystemExit meanwhile, so `finally` blocks run.
    """
    if dry_run or not needed(config, mock=mock):
        yield None
        return
    upstream = gateway_upstream(config)
    prune_stale_networks()
    dcfg = config["docker"]
    image = dcfg.get("gateway_image", GATEWAY_IMAGE)
    docker.resolve_image(image, bool(dcfg.get("auto_build", False)), target=GATEWAY_TARGET,
                         log_path=Path(trace_dir).parent / f"docker-build-{GATEWAY_TARGET}.log")
    run_id = uuid.uuid4().hex[:8]
    previous = None
    main_thread = threading.current_thread() is threading.main_thread()
    if main_thread:
        def on_term(signum, _frame):
            raise _Terminated(128 + signum)
        previous = signal.signal(signal.SIGTERM, on_term)
    try:
        gateway = ensure_gateway(upstream, trace_dir, image=image, run_id=run_id)
        print(f"[pipeline] LLM gateway {gateway.name} on {gateway.network} -> {upstream} (traces: {gateway.trace_dir})", flush=True)
        yield gateway
    finally:
        stop_gateway(name=GATEWAY_PREFIX + run_id, network=NETWORK_PREFIX + run_id)
        if main_thread:
            signal.signal(signal.SIGTERM, previous if previous is not None else signal.SIG_DFL)
