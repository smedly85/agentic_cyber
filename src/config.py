"""Configuration loading and merging.

Sources, lowest to highest precedence:
  1. built-in DEFAULTS
  2. config.toml (repo root by default)
  3. environment: process environment over the .env file (model roles only)
  4. CLI overrides (dotted keys)

`.env` carries per-role model settings only:
  AGENT_<ROLE>_MODEL, AGENT_<ROLE>_API_BASE, AGENT_<ROLE>_API_KEY
with AGENT_API_BASE / AGENT_API_KEY as fallbacks for every role. Roles are the
mini-swe-agent roles (worker, planner, orchestrator). Everything else
(including sampling) lives in config.toml.

Every LLM agent runs in a Docker container; a generator that ran the agent
outside the sandbox is not supported.
"""

from __future__ import annotations

import copy
import os
import tomllib
from pathlib import Path
from typing import Any, Mapping

LLM_MODES = ("off", "record", "auto", "replay")
LLM_MATCH = ("exact", "sequence")
ROLES = ("worker", "planner", "orchestrator")  # mini-swe-agent roles (have per-role sampling)
MODEL_ROLES = ROLES
LINEAGE_GENERATORS = ("minisweagent",)
AGENT_NETWORKS = ("isolated", "auto", "bridge")  # auto = isolated
DEPTH_RULES = ("eq", "le", "ge")
ORDERS = ("shallow_first", "deep_first", "source", "random")
ACCUMULATIONS = ("cumulative", "independent")
TOPOLOGIES = ("single", "planner_worker", "orchestrator")
LANGUAGES = ("c", "rust", "python")
REASONING_EFFORTS = ("none", "minimal", "low", "medium", "high")  # LiteLLM's reasoning_effort

_SAMPLING_DEFAULTS: dict[str, Any] = {
    "temperature": None,
    "top_p": None,
    "top_k": None,
    "seed": None,
    "max_tokens": None,
    "num_ctx": None,
    "reasoning_effort": None,
}

DEFAULTS: dict[str, Any] = {
    "depth": {
        "language": None,  # "c" | "rust" | "python"; inferred from the input when unset
        "input": None,  # path to a .c/.rs file or a project directory; required
        "depth": None,  # None -> select every eligible reachable function
        "rule": "le",
        "include_unreachable": False,
        "exclude": [],  # files or directories (relative to the input) whose functions are never selected; depths are unchanged
        "order": "shallow_first",
        "seed": 0,
        "accumulation": "cumulative",
        "selector": "depth",  # name or module:Class
        "output_dir": "runs/depth",
        "parallel": 1,  # functions diversified concurrently (see src/depth/runner.py)
    },
    "callgraph": {
        "c_backend": "svf",
        "rust_backend": "rupta",
        "python_backend": "ast",
        # SVF only: unpad_globals (bool) and extra_edges ([[caller, callee], ...] as "file.c::name"), see
        # src/analyzers/svf_backend.py. rupta_pta_type is RUPTA's. timeout_s applies to every backend.
        "options": {},
    },
    "edit": {
        "allow_new_helpers": True,
        "allow_new_includes": True,
        "allow_new_globals_types": True,
    },
    "agent": {
        "generator": "minisweagent",
        "topology": "single",
        "model_class": "litellm",  # mini-swe-agent model class: litellm | litellm_textbased | litellm_response | module path
        "step_limit": 0,  # 0 = harness default / unlimited
        "planner_step_limit": 0,  # planner_worker only: the planner's own cap; 0 = step_limit
        "command_timeout_s": 900,  # per bash command inside the agent session
        "context_tokens": 0,  # 0 = send the whole conversation; >0 = trim requests to about this many tokens
        "lenient_actions": False,  # text models: accept a command block closed by a tool-call tag such as </function>
        "sampling": {role: dict(_SAMPLING_DEFAULTS) for role in ROLES},
    },
    "retry": {
        "max_loops": 3,
        "session_timeout_s": 1800,
        "token_budget": {"enabled": False, "limit": 0},
    },
    "tests": {
        "visible_suite": None,  # required
        "hidden_suite": None,  # required
        "unit_dir": None,  # shared harness the suites use, mounted read-only at /src/unit; the agent sees it too
        "feedback": {"max_failures": 25, "max_detail_chars": 300},
    },
    "build": {
        "cmd": None,  # None -> the pipeline builds automatically
        "flags": [],
        # C only: a JSON file in the input, [{"file": ..., "flags": [...]}, ...], naming exactly the .c files of the
        # program with each file's own flags (added to `flags`). None -> every .c under the input. Needs `cmd`.
        "sources": None,
    },
    "lineage": {
        # Drives src/harness/run_lineage_experiment.sh -> src/harness/run_experiment.sh
        # (stage plan, test bundles, repair loop, Docker build/judge, held-out judge).
        "utility": None,  # selector <language>-<utility> (coreutils/<utility>/lineage/manifests/<language>.json); required
        "generator": "minisweagent",  # the shim runs mini-swe-agent in Docker
        "lineages": 1,
        "lineage_start": 1,
        "parallel": 1,  # lineages run concurrently (one script process each)
        "output_root": "runs/lineage",  # used when output_dir is unset
        "output_dir": None,  # explicit lineage root; reusing one overwrites it
        "allow_no_progress": False,
        "repair_prompt": None,  # continuation template; None -> the script's default
        "analyze": False,  # run src/harness/analyze_lineages.py afterwards
        "check_cmd": None,  # agent-side compile check (agent-build); None -> by source language
        "sampling": {
            # Sent with every agent role's requests; None leaves the server default.
            "temperature": 0.0,
            "top_p": None,
            "top_k": None,
            "sampling_seed": None,
            "lineage_seed_base": None,
            "max_tokens": None,
            "num_ctx": None,
            # "none" turns thinking off on Ollama (think=false); None sends nothing.
            "reasoning_effort": None,
        },
        "model_provenance": {},  # extra metadata recorded in lineages.json, never sent
    },
    "cache": {
        "enabled": True,
        "dir": "runs/cache",
        "steps": True,  # call graphs, locate, baseline/verification/hidden evaluations
        "llm": "record",  # off | record | auto | replay
        "match": "exact",  # exact | sequence (how auto/replay look responses up)
        "namespace": "",  # separates independent repeats that share a cache
    },
    "docker": {
        "c_image": "agent-c:latest",
        "rust_image": "agent-rust:latest",
        "python_image": "agent-c:latest",  # agent-c has python3, as in lineage mode
        "cpus": 2,
        "memory": "4g",
        "pids": 512,
        # Agent sessions only; every other step runs with --network none.
        # isolated: per-run internal network + LLM gateway (src/sandbox/llm_gateway.py); auto = isolated.
        # bridge: explicit opt-in with internet access (warns). Host networking is not supported.
        "agent_network": "isolated",
        "auto_build": False,  # build a missing agent/gateway image instead of failing
        "gateway_image": "agent-base:latest",  # docker/Dockerfile target agent-base
    },
    "plugins": {
        # In-container plugins, referenced by import path and loaded inside the image:
        #   language     -> module with list_functions/locate/splice (default: built-in per language)
        #   test_runner  -> "module:Class" with run(suite, project, report)
        #   feedback     -> "module:Class" with format(result)
        "language": None,
        "test_runner": None,
        "feedback": None,
    },
    # Filled from the environment, never from TOML.
    "models": {role: {"model": None, "api_base": None, "api_key": None} for role in MODEL_ROLES},
}

SECRET_KEYS = frozenset({"api_key"})


class ConfigError(ValueError):
    pass


def parse_env_file(path: Path) -> dict[str, str]:
    """Minimal .env parser: KEY=VALUE, '#' comments, optional 'export ', quotes."""
    values: dict[str, str] = {}
    if not path.is_file():
        return values
    for lineno, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("export "):
            line = line[len("export ") :].lstrip()
        if "=" not in line:
            raise ConfigError(f"{path}:{lineno}: expected KEY=VALUE")
        key, value = line.split("=", 1)
        key, value = key.strip(), value.strip()
        if len(value) >= 2 and value[0] == value[-1] and value[0] in "\"'":
            value = value[1:-1]
        elif " #" in value:
            value = value.split(" #", 1)[0].rstrip()
        values[key] = value
    return values


def deep_merge(base: dict[str, Any], override: Mapping[str, Any]) -> dict[str, Any]:
    out = copy.deepcopy(base)
    for key, value in override.items():
        if isinstance(value, Mapping) and isinstance(out.get(key), dict):
            out[key] = deep_merge(out[key], value)
        else:
            out[key] = copy.deepcopy(value)
    return out


def set_dotted(config: dict[str, Any], dotted: str, value: Any) -> None:
    parts = dotted.split(".")
    node = config
    for part in parts[:-1]:
        node = node.setdefault(part, {})
        if not isinstance(node, dict):
            raise ConfigError(f"cannot set {dotted}: {part} is not a table")
    node[parts[-1]] = value


def models_from_env(env: Mapping[str, str]) -> dict[str, dict[str, Any]]:
    base = env.get("AGENT_API_BASE") or None
    key = env.get("AGENT_API_KEY") or None
    models: dict[str, dict[str, Any]] = {}
    for role in MODEL_ROLES:
        prefix = f"AGENT_{role.upper()}_"
        models[role] = {
            "model": env.get(prefix + "MODEL") or None,
            "api_base": env.get(prefix + "API_BASE") or base,
            "api_key": env.get(prefix + "API_KEY") or key,
        }
    return models


def load_config(
    config_path: Path | None,
    env_path: Path | None,
    cli_overrides: Mapping[str, Any] | None = None,
    environ: Mapping[str, str] | None = None,
    require_config_file: bool = False,
) -> dict[str, Any]:
    config = copy.deepcopy(DEFAULTS)

    if config_path is not None:
        if config_path.is_file():
            with config_path.open("rb") as handle:
                data = tomllib.load(handle)
            if "models" in data:
                raise ConfigError("models are configured in .env, not in config.toml")
            config = deep_merge(config, data)
        elif require_config_file:
            raise ConfigError(f"config file not found: {config_path}")

    env: dict[str, str] = {}
    if env_path is not None:
        env.update(parse_env_file(env_path))
    env.update({k: v for k, v in (environ if environ is not None else os.environ).items() if k.startswith("AGENT_")})
    config["models"] = models_from_env(env)

    for dotted, value in (cli_overrides or {}).items():
        if value is not None:
            set_dotted(config, dotted, value)

    validate(config)
    return config


def validate(config: Mapping[str, Any]) -> None:
    depth = config["depth"]
    if depth["language"] is not None and depth["language"] not in LANGUAGES:
        raise ConfigError(f"depth.language must be one of {LANGUAGES}")
    if depth["rule"] not in DEPTH_RULES:
        raise ConfigError(f"depth.rule must be one of {DEPTH_RULES}")
    if depth["order"] not in ORDERS:
        raise ConfigError(f"depth.order must be one of {ORDERS}")
    if depth["accumulation"] not in ACCUMULATIONS:
        raise ConfigError(f"depth.accumulation must be one of {ACCUMULATIONS}")
    if depth["depth"] is not None and (not isinstance(depth["depth"], int) or depth["depth"] < 0):
        raise ConfigError("depth.depth must be a non-negative integer")
    exclude = depth.get("exclude", [])
    if not isinstance(exclude, list) or not all(isinstance(p, str) and p.strip("/") for p in exclude):
        raise ConfigError("depth.exclude must be a list of paths relative to the input")
    if config["build"].get("sources") and not config["build"].get("cmd"):
        raise ConfigError("build.sources needs build.cmd: the default build cannot apply per-file flags")
    edges = config["callgraph"].get("options", {}).get("extra_edges", [])
    if not isinstance(edges, list) or not all(isinstance(e, list) and len(e) == 2 and all(isinstance(x, str) for x in e) for e in edges):
        raise ConfigError("callgraph.options.extra_edges must be a list of [caller, callee] pairs")
    network = config["docker"].get("agent_network", "isolated")
    if network == "host":
        raise ConfigError('docker.agent_network = "host" is no longer supported: it gives the agent the '
                          'internet and the host; use "isolated" (default) or, explicitly, "bridge"')
    if network not in AGENT_NETWORKS:
        raise ConfigError(f"docker.agent_network must be one of {AGENT_NETWORKS}")
    context_tokens = config["agent"].get("context_tokens", 0)
    if not isinstance(context_tokens, int) or isinstance(context_tokens, bool) or context_tokens < 0:
        raise ConfigError("agent.context_tokens must be a non-negative integer (0 = no trimming)")
    planner_steps = config["agent"].get("planner_step_limit", 0)
    if not isinstance(planner_steps, int) or isinstance(planner_steps, bool) or planner_steps < 0:
        raise ConfigError("agent.planner_step_limit must be a non-negative integer (0 = agent.step_limit)")
    if not isinstance(config["agent"].get("lenient_actions", False), bool):
        raise ConfigError("agent.lenient_actions must be true or false")
    for role, values in config["agent"].get("sampling", {}).items():
        check_reasoning_effort(values.get("reasoning_effort"), f"agent.sampling.{role}.reasoning_effort")
    if config["agent"]["topology"] not in TOPOLOGIES:
        raise ConfigError(f"agent.topology must be one of {TOPOLOGIES}")
    retry = config["retry"]
    if not isinstance(retry["max_loops"], int) or retry["max_loops"] < 0:
        raise ConfigError("retry.max_loops must be a non-negative integer")
    if not isinstance(retry["session_timeout_s"], (int, float)) or retry["session_timeout_s"] <= 0:
        raise ConfigError("retry.session_timeout_s must be positive")
    validate_lineage(config["lineage"])
    for key in ("parallel",):
        for section in ("depth", "lineage"):
            value = config[section][key]
            if not isinstance(value, int) or value < 1:
                raise ConfigError(f"{section}.{key} must be a positive integer")
    cache = config["cache"]
    if cache["llm"] not in LLM_MODES:
        raise ConfigError(f"cache.llm must be one of {LLM_MODES}")
    if cache["match"] not in LLM_MATCH:
        raise ConfigError(f"cache.match must be one of {LLM_MATCH}")


def validate_lineage(lineage: Mapping[str, Any]) -> None:
    if lineage["generator"] not in LINEAGE_GENERATORS:
        raise ConfigError(f"lineage.generator must be one of {LINEAGE_GENERATORS}")
    for key in ("lineages", "lineage_start"):
        if not isinstance(lineage[key], int) or lineage[key] < 1:
            raise ConfigError(f"lineage.{key} must be a positive integer")
    sampling = lineage["sampling"]
    if sampling["sampling_seed"] is not None and sampling["lineage_seed_base"] is not None:
        raise ConfigError("lineage.sampling.sampling_seed and lineage_seed_base are mutually exclusive")
    check_reasoning_effort(sampling.get("reasoning_effort"), "lineage.sampling.reasoning_effort")
    if not isinstance(lineage["model_provenance"], Mapping):
        raise ConfigError("lineage.model_provenance must be a table")


def check_reasoning_effort(value: Any, label: str) -> None:
    if value is not None and value not in REASONING_EFFORTS:
        raise ConfigError(f"{label} must be one of {REASONING_EFFORTS} (or unset)")


def required_roles(topology: str) -> tuple[str, ...]:
    return {
        "single": ("worker",),
        "planner_worker": ("planner", "worker"),
        "orchestrator": ("orchestrator", "worker"),
    }[topology]


def check_ready_for_run(config: Mapping[str, Any]) -> list[str]:
    """Problems that block a real (non-dry) run."""
    problems = []
    depth = config["depth"]
    if not depth["input"]:
        problems.append("depth.input is not set")
    for key in ("visible_suite", "hidden_suite"):
        if not config["tests"][key]:
            problems.append(f"tests.{key} is not set")
    replay = config["cache"]["enabled"] and config["cache"]["llm"] == "replay"
    for role in required_roles(config["agent"]["topology"]):
        if not config["models"][role]["model"] and not replay:
            problems.append(f"AGENT_{role.upper()}_MODEL is not set in .env")
    return problems


def lineage_roles(config: Mapping[str, Any]) -> tuple[str, ...]:
    return required_roles(config["agent"]["topology"])


def check_ready_for_lineage(config: Mapping[str, Any]) -> list[str]:
    problems = []
    if not config["lineage"]["utility"]:
        problems.append("lineage.utility is not set")
    replay = config["cache"]["enabled"] and config["cache"]["llm"] == "replay"
    for role in lineage_roles(config):
        if not config["models"][role]["model"] and not replay:
            problems.append(f"AGENT_{role.upper()}_MODEL is not set in .env")
    return problems


def redacted(config: Mapping[str, Any]) -> dict[str, Any]:
    def walk(node: Any) -> Any:
        if isinstance(node, Mapping):
            return {
                k: ("<redacted>" if k in SECRET_KEYS and v else walk(v)) for k, v in node.items()
            }
        if isinstance(node, list):
            return [walk(v) for v in node]
        return node

    return walk(config)
