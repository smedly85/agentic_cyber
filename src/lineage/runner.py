"""`python -m src lineage`: resolve the config into src/harness/run_lineage_experiment.sh.

Nothing in the single-stage or lineage mechanism is reimplemented here. This
module only:

  * reads the utility manifest (to pick the agent image by source language),
  * maps config.toml [lineage]/[retry]/[agent]/[docker] and .env roles to the
    script's flags,
  * writes a private (0600) shim config and a GENERATOR_BIN wrapper (the
    containerized mini-swe-agent shim), and passes the agent settings as
    --model-provenance-json, which the script records in lineages.json,
  * starts this run's LLM gateway and internal network (src/sandbox/llm_gateway.py)
    and removes them when the script exits,
  * runs the script in a scratch folder (src/output/scratch.py) that holds every
    working file -- test bundles, workdirs, logs, gateway traces -- and is
    removed when the run ends, so the output only ever receives what is kept,
  * then prints each lineage's outcome and optionally runs
    src/harness/analyze_lineages.py.
"""

from __future__ import annotations

import json
import os
import re
import shlex
import subprocess
import sys
import time
from pathlib import Path
from typing import Any, Mapping

from src import REPO_ROOT
from src.cache import cache_root
from src.config import ConfigError, required_roles
from src.harness import linux_utilities_catalog as catalog
from src.lineage.shim import version_string
from src.output import scratch
from src.sandbox import docker, llm_gateway

LINEAGE_SCRIPT = REPO_ROOT / "src" / "harness" / "run_lineage_experiment.sh"
ANALYZE_SCRIPT = REPO_ROOT / "src" / "harness" / "analyze_lineages.py"


def slug(text: str) -> str:
    return re.sub(r"[^A-Za-z0-9._-]+", "-", text).strip("-").lower() or "x"


def temperature_slug(value: Any) -> str:
    text = repr(float(value))
    return text.replace("-", "m").replace(".", "p")


def manifest_path(selector: str) -> Path:
    """`c-sort` -> coreutils/sort/lineage/manifests/c.json; the benchmark root comes from
    src/harness/linux_utilities_catalog.py (BENCHMARK_ROOTS)."""
    return catalog.manifest_path(REPO_ROOT, selector)


def available_utilities() -> list[str]:
    """The registered selectors that have a manifest: the same list lineage_plan.py accepts."""
    return sorted(catalog.available_selectors(REPO_ROOT))


def load_manifest(utility: str) -> dict[str, Any]:
    if utility not in available_utilities():
        raise ConfigError(f"unknown utility {utility!r}; available: {', '.join(available_utilities())}")
    return json.loads(manifest_path(utility).read_text())


def source_language(manifest: Mapping[str, Any]) -> str:
    suffix = Path(manifest["source_path"]).suffix
    return {".c": "c", ".rs": "rust", ".py": "python"}.get(suffix, suffix.lstrip("."))


def image_language(language: str) -> str:
    """agent-rust for Rust; agent-c (gcc, clang, python3) for C and Python."""
    return "rust" if language == "rust" else "c"


def default_output_dir(config: Mapping[str, Any]) -> Path:
    lin = config["lineage"]
    models = config["models"]
    topology = config["agent"]["topology"]
    label = f"msa-{topology}-{slug(models['worker']['model'] or 'unset')}"
    root = Path(lin["output_root"])
    root = root if root.is_absolute() else REPO_ROOT / root
    return root / lin["utility"] / label / f"temp-{temperature_slug(lin['sampling']['temperature'])}"


def provenance(config: Mapping[str, Any], image: str | None, image_id: str | None) -> dict[str, Any]:
    lin = config["lineage"]
    data = dict(lin["model_provenance"])
    agent = config["agent"]
    data["pipeline"] = {
        "generator": "minisweagent",
        "harness": version_string({"topology": agent["topology"]}),
        "topology": agent["topology"],
        "model_class": agent["model_class"],
        "roles": {r: config["models"][r]["model"] for r in required_roles(agent["topology"])},
        "step_limit": agent["step_limit"],
        "planner_step_limit": agent.get("planner_step_limit", 0),
        "command_timeout_s": agent["command_timeout_s"],
        "context_tokens": agent.get("context_tokens", 0),
        "lenient_actions": agent.get("lenient_actions", False),
        "token_budget": config["retry"]["token_budget"],
        "check_cmd": lin["check_cmd"],
        "agent_network": config["docker"].get("agent_network", "isolated"),
        "image": {"tag": image, "id": image_id},
    }
    return data


def script_args(config: Mapping[str, Any], output_dir: Path, image: str | None = None, image_id: str | None = None) -> tuple[list[str], dict[str, str]]:
    """Return (argv tail for run_lineage_experiment.sh, extra environment)."""
    lin = config["lineage"]
    sampling = lin["sampling"]
    models = config["models"]
    env: dict[str, str] = {}
    args = ["--utility", lin["utility"]]

    # The worker's model names the run; every role's model is in
    # --model-provenance-json (agent.roles in lineages.json).
    args += ["--model", models["worker"]["model"]]

    args += ["--temperature", str(sampling["temperature"])]
    flag_for = {
        "top_p": "--top-p",
        "top_k": "--top-k",
        "sampling_seed": "--sampling-seed",
        "lineage_seed_base": "--lineage-seed-base",
        "max_tokens": "--max-tokens",
        "num_ctx": "--num-ctx",
        "reasoning_effort": "--reasoning-effort",
    }
    for key, flag in flag_for.items():
        value = sampling.get(key)
        if value is not None:
            args += [flag, str(value).lower() if isinstance(value, bool) else str(value)]
    prov = provenance(config, image, image_id)
    if prov:
        args += ["--model-provenance-json", json.dumps(prov, sort_keys=True, separators=(",", ":"))]

    args += [
        "--lineages", str(lin["lineages"]),
        "--lineage-start", str(lin["lineage_start"]),
        "--max-loops", str(config["retry"]["max_loops"]),
        "--timeout", str(int(config["retry"]["session_timeout_s"])),
        "--output-dir", str(output_dir),
    ]
    if lin["allow_no_progress"]:
        args.append("--allow-no-progress")
    if lin["repair_prompt"]:
        args += ["--repair-prompt", str(lin["repair_prompt"])]
    return args, env


def shim_config(config: Mapping[str, Any], llm_gateway: Mapping[str, str] | None = None) -> dict[str, Any]:
    agent, dock = config["agent"], config["docker"]
    roles = required_roles(agent["topology"])
    return {
        "topology": agent["topology"],
        "model_class": agent["model_class"],
        "models": {r: dict(config["models"][r]) for r in roles},
        "step_limit": agent["step_limit"],
        "planner_step_limit": agent.get("planner_step_limit", 0),
        "command_timeout_s": agent["command_timeout_s"],
        "context_tokens": agent.get("context_tokens", 0),
        "lenient_actions": agent.get("lenient_actions", False),
        "token_budget": config["retry"]["token_budget"],
        "session_timeout_s": config["retry"]["session_timeout_s"],
        "check_cmd": config["lineage"]["check_cmd"],
        "c_image": dock["c_image"],
        "rust_image": dock["rust_image"],
        "agent_network": dock.get("agent_network", "isolated"),
        "llm_gateway": dict(llm_gateway) if llm_gateway else None,
        "limits": {k: dock[k] for k in ("cpus", "memory", "pids")},
        "utility": config["lineage"]["utility"],
        "llm_cache": llm_cache_config(config),
        "cache_dir": str(cache_root(config)),
    }


def llm_cache_config(config: Mapping[str, Any]) -> dict[str, Any] | None:
    c = config["cache"]
    if not c["enabled"] or c["llm"] == "off":
        return None
    return {"mode": c["llm"], "match": c["match"], "namespace": c["namespace"]}


def write_shim(private_dir: Path, config: Mapping[str, Any], mock_outputs: Mapping[str, Any] | None = None,
               llm_gateway: Mapping[str, str] | None = None) -> Path:
    """Write the 0600 shim config (it holds API keys) and the GENERATOR_BIN wrapper."""
    cfg = shim_config(config, llm_gateway)
    if mock_outputs is not None:
        cfg["mock_outputs"] = mock_outputs
    cfg_path = private_dir / "shim-config.json"
    fd = os.open(cfg_path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as fh:
        json.dump(cfg, fh)
    lines = ["#!/bin/sh", f"export PYTHONPATH={shlex.quote(str(REPO_ROOT))}", "export PYTHONDONTWRITEBYTECODE=1"]
    for var in ("DOCKER_HOST", "DOCKER_CONTEXT", "DOCKER_CONFIG"):
        if os.environ.get(var):  # run_experiment.sh runs the generator under `env -i`
            lines.append(f"export {var}={shlex.quote(os.environ[var])}")
    lines.append(f"exec {shlex.quote(sys.executable)} -m src.lineage.shim --agent-config {shlex.quote(str(cfg_path))} \"$@\"")
    wrapper = private_dir / "generator"
    wrapper.write_text("\n".join(lines) + "\n")
    wrapper.chmod(0o700)
    return wrapper


def clear_output_dir(output_dir: Path, image: str) -> None:
    """Overwrite: empty an existing lineage output folder before a run starts.

    Only a folder that looks like a lineage output (it holds lineages.json or
    lineage-*) is emptied; any other non-empty folder is refused,
    so a mistyped --output-dir cannot wipe unrelated files. Files the Docker
    daemon's user wrote (the gateway's traces) cannot be deleted by the host
    user, so whatever is left is removed through a container.
    """
    if not output_dir.is_dir():
        return
    entries = list(output_dir.iterdir())
    if not entries:
        return
    if not ((output_dir / "lineages.json").exists() or any(output_dir.glob("lineage-*"))):
        raise ConfigError(f"{output_dir} is not empty and is not a lineage output folder; "
                          "refusing to overwrite it")
    scratch.empty_dir(output_dir, image)
    left = sorted(output_dir.iterdir())
    if left:
        raise ConfigError(f"could not empty {output_dir} for the new run: {left[0]} remains")


def run_lineage(config: dict[str, Any], mode: str = "run", mock_outputs: Mapping[str, Any] | None = None) -> int:
    """mode: run | dry-run (print every stage command) | print-plan."""
    lin = config["lineage"]
    manifest = load_manifest(lin["utility"])
    language = source_language(manifest)
    output_dir = Path(lin["output_dir"]) if lin["output_dir"] else default_output_dir(config)
    output_dir = output_dir if output_dir.is_absolute() else (Path.cwd() / output_dir)
    if mode == "run":
        # A run always starts from an empty folder: reusing a folder overwrites it.
        clear_output_dir(output_dir, config["docker"].get("gateway_image", "agent-base:latest"))

    gateway_image = config["docker"].get("gateway_image", "agent-base:latest")
    with scratch.run_scratch("lineage", gateway_image) as work:
        image = config["docker"][f"{image_language(language)}_image"]
        if mode == "run":
            image_id = docker.resolve_image(image, bool(config["docker"].get("auto_build", False)),
                                            log_path=work / f"docker-build-{image.split(':')[0]}.log")
        else:
            image_id = docker.image_id(image)  # dry-run / print-plan never build
            if image_id is None:
                print(f"[pipeline] image {image} not found (not built in {mode} mode): "
                      + " ".join(docker.build_command(image)), file=sys.stderr, flush=True)

        args, extra_env = script_args(config, output_dir, image, image_id)
        if mode == "run":
            args += ["--scratch-dir", str(work / "stages")]
        elif mode == "dry-run":
            args.append("--dry-run")
        elif mode == "print-plan":
            args.append("--print-plan")

        env = dict(os.environ)
        env.update(extra_env)
        # The script and the judges it starts make bind-mounted temp dirs
        # (mktemp -d, tempfile): keep them inside this run's scratch folder.
        (work / "tmp").mkdir()
        env["TMPDIR"] = str(work / "tmp")
        private = work / "private"
        private.mkdir(mode=0o700)
        with llm_gateway.gateway_for_run(config, work / "llm-trace", mock=mock_outputs is not None,
                                         dry_run=mode != "run") as gateway:
            status = _run_script(config, mode, args, env, private, output_dir, language, image, image_id,
                                 mock_outputs, gateway.for_agents() if gateway else None)

    if mode == "run":
        summarize(output_dir)
        if lin["analyze"] and status == 0:
            status = subprocess.run([sys.executable, str(ANALYZE_SCRIPT), "--lineage-root", str(output_dir)], cwd=REPO_ROOT).returncode
    return status


def _run_script(config: Mapping[str, Any], mode: str, args: list[str], env: dict[str, str], private: Path,
                output_dir: Path, language: str, image: str, image_id: str | None,
                mock_outputs: Mapping[str, Any] | None, gateway: Mapping[str, str] | None) -> int:
    lin = config["lineage"]
    env["GENERATOR_BIN"] = str(write_shim(private, config, mock_outputs, gateway))
    argv = ["bash", str(LINEAGE_SCRIPT), *args]
    if mode == "run":
        print(f"[pipeline] lineage {lin['utility']} ({language}) generator={lin['generator']} -> {output_dir}", flush=True)

    if mode == "run" and lin["parallel"] > 1 and lin["lineages"] > 1:
        return run_parallel(argv, env, private.parent / "logs", lin["lineage_start"], lin["lineages"], lin["parallel"])
    return subprocess.run(argv, cwd=REPO_ROOT, env=env).returncode


def with_lineages(argv: list[str], start: int, count: int) -> list[str]:
    out = list(argv)
    out[out.index("--lineage-start") + 1] = str(start)
    out[out.index("--lineages") + 1] = str(count)
    return out


def run_parallel(argv: list[str], env: Mapping[str, str], logs: Path, start: int, count: int, parallel: int) -> int:
    """One script process per lineage, at most `parallel` at once.

    They share <output-dir>/lineages.json; src/harness/lineage_state.py locks
    it for every update.
    """
    logs.mkdir(parents=True, exist_ok=True)  # raw console output: in the run's scratch folder
    queue = list(range(start, start + count))
    running: dict[int, tuple[subprocess.Popen, Any]] = {}
    status = 0
    print(f"[pipeline] {count} lineages, {parallel} in parallel; per-lineage logs in {logs}", flush=True)

    def reap() -> None:
        nonlocal status
        for number, (proc, fh) in list(running.items()):
            code = proc.poll()
            if code is not None:
                fh.close()
                status = status or code
                del running[number]
                print(f"[pipeline] lineage-{number:03d} finished (exit {code})", flush=True)

    while queue or running:
        reap()
        if queue and len(running) < parallel:
            number = queue.pop(0)
            log_path = logs / f"lineage-{number:03d}.log"
            fh = log_path.open("w")
            proc = subprocess.Popen(with_lineages(argv, number, 1), cwd=REPO_ROOT, env=dict(env), stdout=fh, stderr=subprocess.STDOUT)
            running[number] = (proc, fh)
            print(f"[pipeline] lineage-{number:03d} started", flush=True)
            continue
        time.sleep(1)
    return status


def summarize(output_dir: Path) -> None:
    """Print one line per lineage from lineages.json."""
    try:
        record = json.loads((output_dir / "lineages.json").read_text())
    except (OSError, json.JSONDecodeError):
        return
    count = len(record.get("checkpoints") or [])
    for lineage, data in sorted((record.get("lineages") or {}).items()):
        detail = f" at {data['failure_stage']} ({data['failure_reason']})" if data.get("failure_stage") else ""
        print(f"[pipeline] {lineage}: {data.get('state')} {data.get('checkpoints_completed')}/{count}{detail}", flush=True)
