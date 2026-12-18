"""One agent session inside a language image, driven by mini-swe-agent.

    /opt/agent/bin/python -m src.incontainer.agent_session run
    /opt/agent/bin/python -m src.incontainer.agent_session worker "<instructions>"   (agent-worker)

Reads /src/session/session.json (written by the host), renders the
prompts with Jinja2, builds per-role models from the session's model specs
(API keys come from AGENT_<ROLE>_API_KEY in the environment) and runs the
configured topology:

  single          worker
  planner_worker  planner -> plan.md -> worker
  orchestrator    orchestrator, which calls `agent-worker` (a nested worker)

Trajectories and a session record are written to /src/out.

session["kind"] selects the task family and its prompt set:
  "depth"    (default) one function file, checked with `agent-test`
             (src/prompts/*.md)
  "lineage"  one checkpoint of a utility lineage, driven through the generator
             shim by src/harness/run_experiment.sh; the agent edits the source
             in /work and may compile it with `agent-build`
             (src/prompts/lineage/*.md)
"""

from __future__ import annotations

import json
import os
import re
import subprocess
import sys
import time
import urllib.request
from pathlib import Path
from typing import Any

import yaml
from jinja2 import StrictUndefined, Template

import minisweagent
from minisweagent.agents.default import DefaultAgent
from minisweagent.environments.local import LocalEnvironment
from minisweagent.exceptions import FormatError, LimitsExceeded
from minisweagent.models import get_model_class

SESSION = Path("/src/session/session.json")
OUT = Path("/src/out")
PROMPTS = Path(os.environ.get("PYTHONPATH", "/agent-src").split(":")[0]) / "src" / "prompts"


def load_session() -> dict[str, Any]:
    return json.loads(SESSION.read_text())


def render(name: str, **values: Any) -> str:
    text = (PROMPTS / _prompt_prefix() / name).read_text()
    return Template(text, undefined=StrictUndefined, trim_blocks=False).render(**values).strip() + "\n"


_KIND: list[str] = []


def _prompt_prefix() -> str:
    return "lineage" if _KIND and _KIND[0] == "lineage" else ""


def mini_config(model_class: str) -> dict[str, Any]:
    name = "default.yaml" if model_class.endswith("textbased") or model_class == "mock" else "mini.yaml"
    return yaml.safe_load((Path(minisweagent.__file__).parent / "config" / name).read_text())


# ------------------------------------------------------------------ models

def make_model(session: dict[str, Any], role: str):
    spec = session["models"][role]
    cfg = mini_config(session["model_class"])
    model_cfg = dict(cfg.get("model", {}))
    if session["model_class"] == "mock":
        from minisweagent.models.test_models import DeterministicModel

        outputs = session["mock_outputs"].get(role, [])  # empty: replay tests (any real call fails)
        state_file = OUT / f".mock-{role}.idx"
        start = int(state_file.read_text()) if state_file.is_file() else 0  # nested workers continue the script
        model = DeterministicModel(outputs=outputs[start:], observation_template=_obs_template(model_cfg))
        model._session_state = (state_file, start)
        return model
    kwargs = dict(model_cfg.get("model_kwargs", {}))
    kwargs.update({k: v for k, v in session["sampling"].get(role, {}).items() if v is not None})
    if "num_ctx" in kwargs:
        kwargs["num_ctx"] = int(kwargs["num_ctx"])
    if spec.get("api_base"):
        kwargs["api_base"] = spec["api_base"]
    effort_dropped = drop_unsupported_thinking(spec["model"], kwargs)
    key = os.environ.get(f"AGENT_{role.upper()}_API_KEY")
    if key:
        kwargs["api_key"] = key
    model_class = get_model_class(spec["model"], session["model_class"])
    extra = {k: v for k, v in model_cfg.items() if k in ("observation_template", "format_error_template")}
    model = model_class(model_name=spec["model"], model_kwargs=kwargs, cost_tracking="ignore_errors", **extra)
    if hasattr(model, "_query"):
        model._query = streamed(model._query)
    model.reasoning_effort_dropped = effort_dropped
    if (session.get("lenient_actions") and session["model_class"].endswith("textbased")
            and hasattr(model, "_parse_actions")):
        lenient_parsing(model)
    return model


# ------------------------------------------------------------------ thinking

OLLAMA_PREFIXES = ("ollama_chat/", "ollama/")
OLLAMA_DEFAULT_BASE = "http://localhost:11434"


def ollama_capabilities(model: str, api_base: str | None, timeout: float = 30.0) -> list[str] | None:
    """The capabilities Ollama reports for a model (e.g. "tools", "thinking"),
    or None when they can't be read."""
    name = next(model[len(p):] for p in OLLAMA_PREFIXES if model.startswith(p))
    request = urllib.request.Request(
        (api_base or OLLAMA_DEFAULT_BASE).rstrip("/") + "/api/show",
        data=json.dumps({"model": name}).encode(), headers={"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            capabilities = json.loads(response.read()).get("capabilities")
    except (OSError, ValueError):
        return None
    return capabilities if isinstance(capabilities, list) else None


def drop_unsupported_thinking(model: str, kwargs: dict[str, Any]) -> bool:
    """Remove reasoning_effort for an Ollama model that has no thinking mode.

    LiteLLM sends low/medium/high to Ollama as think=true, which such a model
    rejects ("does not support thinking"); "none" (think=false) is accepted
    but means nothing to it. If the capabilities can't be read the setting is
    kept, so a real problem still shows up as Ollama's own error. Returns
    whether the setting was removed (recorded in agents.jsonl).
    """
    if kwargs.get("reasoning_effort") is None or not model.startswith(OLLAMA_PREFIXES):
        return False
    capabilities = ollama_capabilities(model, kwargs.get("api_base"))
    if capabilities is None or "thinking" in capabilities:
        return False
    del kwargs["reasoning_effort"]
    print(f"{model} has no thinking mode; reasoning_effort is not sent to it")
    return True


# ------------------------------------------------------------------ lenient actions

_OPENER = re.compile(r"```mswea_bash_command[ \t]*\n")
TOOL_TAG_CLOSE = re.compile(
    r"^[ \t]*</(?:function|parameter|invoke|tool_call|mswea_bash_command)>[ \t]*$", re.M)


def lenient_actions(content: str) -> list[dict[str, str]] | None:
    """The one command in a block the model closed with a tool-call tag, or None.

    Some models open ```mswea_bash_command correctly but end the block with a
    leftover tag such as </function> instead of the closing fence. This accepts
    exactly that: one opener, then a line holding only such a tag. A reply with
    no closing line was cut off and is never accepted, since running half a
    command (say, half of a heredoc that rewrites the source) does damage.
    """
    openers = list(_OPENER.finditer(content))
    if len(openers) != 1:
        return None
    body = content[openers[0].end():]
    close = TOOL_TAG_CLOSE.search(body)
    if close is None:
        return None
    command = body[:close.start()].strip()
    if not command or "```" in command:
        return None
    return [{"command": command}]


def lenient_parsing(model: Any) -> Any:
    """Make `model` fall back to `lenient_actions` when its own parser finds no action."""
    strict = model._parse_actions
    model.lenient_parses = 0

    def parse(response, *args, **kwargs):
        try:
            return strict(response, *args, **kwargs)
        except FormatError:
            actions = lenient_actions(response.choices[0].message.content or "")
            if actions is None:
                raise
            model.lenient_parses += 1
            return actions

    model._parse_actions = parse
    return model


def streamed(query):
    """Request the reply as a stream and reassemble it into one response.

    A proxy in front of the model server may cut a request that sends nothing
    for too long: the CRC cluster's nginx returns 504 after about 90 seconds,
    which a reply of more than ~1,700 tokens needs when it is not streamed.
    Streaming keeps data flowing; the reassembled response is the same one a
    non-streamed request returns, and mini-swe-agent's retries still wrap it.
    """
    import litellm

    def _query(messages, **kwargs):
        chunks = list(query(messages, stream=True, stream_options={"include_usage": True}, **kwargs))
        return litellm.stream_chunk_builder(chunks, messages=messages)

    return _query


def _obs_template(model_cfg: dict[str, Any]) -> str:
    return model_cfg.get(
        "observation_template",
        "<returncode>{{output.returncode}}</returncode>\n<output>\n{{output.output}}</output>",
    )


# ------------------------------------------------------------------ context window

_RETURNCODE = re.compile(r"<returncode>(-?\d+)</returncode>")
OBSERVATION_ROLES = ("user", "tool")


def _text(message: dict[str, Any]) -> str:
    content = message.get("content")
    if content is None:
        return ""
    return content if isinstance(content, str) else json.dumps(content, default=str)


def estimate_tokens(messages: list[dict[str, Any]]) -> int:
    """A conservative token estimate: about 3 characters per token for code and output."""
    return sum(len(_text(m)) for m in messages) // 3


def _masked(message: dict[str, Any]) -> dict[str, Any]:
    text = _text(message)
    code = _RETURNCODE.search(text)
    stub = ((f"<returncode>{code.group(1)}</returncode>\n" if code else "")
            + f"<output omitted: {len(text)} characters from an earlier step; "
            "rerun the command if you need it again>")
    if len(stub) >= len(text):
        return message
    return {**message, "content": stub}


def fit(messages: list[dict[str, Any]], budget_tokens: int,
        keep_recent: int = 10) -> tuple[list[dict[str, Any]], bool]:
    """The copy of the conversation sent to the model, and whether it was trimmed.

    The system message, the task (the first user message) and everything the
    model wrote are kept. Command outputs older than the last `keep_recent`
    steps are replaced by a stub that keeps the return code; if the request is
    still over `budget_tokens`, the oldest steps are dropped and one note says
    so. The task and the last step are never dropped. `messages` itself is
    never changed. A budget of 0 turns all of this off.
    """
    if budget_tokens <= 0:
        return messages, False
    task = next((i for i, m in enumerate(messages) if m.get("role") == "user"), None)
    if task is None:
        return messages, False
    head, rest = list(messages[:task + 1]), messages[task + 1:]
    # A step is one assistant message and the observations that follow it.
    steps: list[list[dict[str, Any]]] = []
    for message in rest:
        if message.get("role") == "assistant" or not steps:
            steps.append([])
        steps[-1].append(message)
    trimmed = False
    for step in steps[:-keep_recent] if keep_recent > 0 else steps:
        for i, message in enumerate(step):
            if message.get("role") in OBSERVATION_ROLES:
                masked = _masked(message)
                if masked is not message:
                    step[i] = masked
                    trimmed = True
    dropped = 0
    note = lambda n: {"role": "user", "content": (
        f"<note>{n} earlier steps were removed to fit the context window.</note>")}
    while len(steps) > 1 and estimate_tokens(
            head + ([note(dropped)] if dropped else []) + [m for s in steps for m in s]) > budget_tokens:
        steps.pop(0)
        dropped += 1
    if dropped:
        head.append(note(dropped))
        trimmed = True
    return head + [m for s in steps for m in s], trimmed


class ContextWindow:
    """Model wrapper that sends `fit(messages)` instead of the whole conversation.

    The agent keeps its complete history (and its saved trajectory); only the
    request is trimmed. It sits outside the response cache, so cached entries
    are keyed on what was actually sent.
    """

    def __init__(self, inner: Any, budget_tokens: int, keep_recent: int = 10):
        self.__dict__.update(_inner=inner, budget_tokens=budget_tokens, keep_recent=keep_recent,
                             trimmed_calls=0)

    def __getattr__(self, name: str) -> Any:
        return getattr(self.__dict__["_inner"], name)

    def __setattr__(self, name: str, value: Any) -> None:
        if name in self.__dict__:
            self.__dict__[name] = value
        else:
            setattr(self.__dict__["_inner"], name, value)

    def query(self, messages: list[dict[str, Any]], **kwargs) -> dict:
        sent, trimmed = fit(messages, self.budget_tokens, self.keep_recent)
        if trimmed:
            self.__dict__["trimmed_calls"] += 1
        return self.__dict__["_inner"].query(sent, **kwargs)


class SessionAgent(DefaultAgent):
    """DefaultAgent + optional token budget; records token usage."""

    def __init__(self, *args, token_limit: int = 0, **kwargs):
        super().__init__(*args, **kwargs)
        self.token_limit = token_limit
        self.tokens = 0

    def query(self) -> dict:
        if self.token_limit and self.tokens >= self.token_limit:
            raise LimitsExceeded({"role": "exit", "content": "TokenBudgetExceeded", "extra": {"exit_status": "TokenBudgetExceeded", "submission": ""}})
        message = super().query()
        usage = (message.get("extra", {}).get("response") or {}).get("usage") or {}
        self.tokens += int(usage.get("total_tokens") or 0)
        model = self.model
        if hasattr(model, "_session_state"):
            state_file, start = model._session_state
            state_file.write_text(str(start + model.current_index + 1))
        return message


def make_agent(session: dict[str, Any], role: str, label: str) -> SessionAgent:
    cfg = mini_config(session["model_class"])
    agent_cfg = dict(cfg["agent"])
    agent_cfg.update(
        step_limit=session.get("step_limit", 0),
        cost_limit=0,
        wall_time_limit_seconds=int(session.get("wall_time_s", 0)),
        output_path=OUT / f"trajectory-{label}.json",
    )
    env_cfg = dict(cfg.get("environment", {}).get("env", {}))
    env = LocalEnvironment(cwd=session.get("cwd", "/src/edit"), env=env_cfg, timeout=int(session.get("command_timeout_s", 900)))
    budget = session.get("token_budget", {})
    from src.incontainer.llm_cache import wrap

    model = wrap(make_model(session, role), session, role, label)
    context_tokens = int(session.get("context_tokens", 0) or 0)
    if context_tokens > 0:
        model = ContextWindow(model, context_tokens)
    return SessionAgent(model, env, token_limit=int(budget.get("limit", 0)) if budget.get("enabled") else 0, **agent_cfg)


def agent_record(agent: SessionAgent, result: dict[str, Any], label: str, started: float) -> dict[str, Any]:
    return {
        "label": label,
        "exit_status": result.get("exit_status"),
        "submission": result.get("submission", "")[-4000:],
        "api_calls": agent.n_calls,
        "tokens": agent.tokens,
        "cost": agent.cost,
        "elapsed_s": round(time.time() - started, 3),
        "cache_hits": getattr(agent.model, "hits", 0),
        "cache_misses": getattr(agent.model, "misses", 0),
        "context_tokens": agent.model.budget_tokens if isinstance(agent.model, ContextWindow) else 0,
        "trimmed_calls": agent.model.trimmed_calls if isinstance(agent.model, ContextWindow) else 0,
        "lenient_parses": getattr(agent.model, "lenient_parses", 0),
        "reasoning_effort_dropped": getattr(agent.model, "reasoning_effort_dropped", False),
    }


def run_role(session: dict[str, Any], role: str, label: str, task: str) -> dict[str, Any]:
    agent = make_agent(session, role, label)
    started = time.time()
    try:
        result = agent.run(task)
    except Exception as exc:  # recorded; the controller decides what it means
        result = {"exit_status": f"error:{type(exc).__name__}", "submission": str(exc)}
    return agent_record(agent, result, label, started)


def base_task(session: dict[str, Any]) -> str:
    v = session["prompt_vars"]
    if session.get("kind") == "lineage":
        # The message already is the full task (or the controller's repair
        # continuation, which embeds the task and the failures).
        return render("task.md", **v)
    task = render("task.md", **v)
    if session.get("repair"):
        task = render("repair.md", task=task, **v, **session["repair"])
    return task


def append_record(record: dict[str, Any]) -> None:
    with (OUT / "agents.jsonl").open("a") as fh:
        fh.write(json.dumps(record) + "\n")


def cmd_run() -> int:
    session = load_session()
    task = base_task(session)
    (OUT / "task.md").write_text(task)
    topology = session["topology"]
    if topology == "single":
        append_record(run_role(session, "worker", "worker", task))
    elif topology == "planner_worker":
        v = session["prompt_vars"]
        append_record(run_role(session, "planner", "planner", render("planner.md", task=task, **v)))
        plan_path = Path("/src/session/plan.md")
        plan = plan_path.read_text() if plan_path.is_file() else "(the planner produced no plan)"
        (OUT / "plan.md").write_text(plan)
        append_record(run_role(session, "worker", "worker", render("worker_with_plan.md", task=task, plan=plan, **v)))
    elif topology == "orchestrator":
        v = session["prompt_vars"]
        append_record(run_role(session, "orchestrator", "orchestrator", render("orchestrator.md", task=task, **v)))
    else:
        print(f"unknown topology {topology}", file=sys.stderr)
        return 2
    return 0


def cmd_worker(instructions: str) -> int:
    session = load_session()
    count_file = OUT / ".worker-count"
    n = int(count_file.read_text()) + 1 if count_file.is_file() else 1
    count_file.write_text(str(n))
    task = render("worker_delegated.md", task=base_task(session), instructions=instructions)
    record = run_role(session, "worker", f"worker-{n}", task)
    append_record(record)
    print(f"WORKER {n} finished: exit_status={record['exit_status']}")
    check = session.get("check_command", "agent-test")
    test = subprocess.run([check], capture_output=True, text=True, cwd=session.get("cwd", "/src/edit"))
    print(f"Latest {check}:\n" + (test.stdout + test.stderr)[-4000:])
    return 0


def main(argv: list[str] | None = None) -> int:
    argv = list(sys.argv[1:] if argv is None else argv)
    OUT.mkdir(parents=True, exist_ok=True)
    if SESSION.is_file():
        _KIND[:] = [load_session().get("kind", "depth")]
    if argv[:1] == ["run"]:
        return cmd_run()
    if argv[:1] == ["worker"]:
        return cmd_worker(" ".join(argv[1:]))
    print("usage: agent_session run | worker <instructions>", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
