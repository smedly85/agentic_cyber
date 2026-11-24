"""Shared fakes for the agent-layer tests (no tests here).

mini-swe-agent (and possibly jinja2 / yaml) only exist inside the agent image,
so the in-container modules are imported against small stand-ins installed in
sys.modules for the duration of a fixture and removed afterwards, so other test
files never see them.
"""

from __future__ import annotations

import importlib
import json
import sys
import types
from pathlib import Path
from typing import Any


# ---------------------------------------------------------------- minisweagent

class InterruptAgentFlow(Exception):
    def __init__(self, *messages: dict):
        self.messages = messages
        super().__init__(*messages)


class FormatError(InterruptAgentFlow):
    pass


class LimitsExceeded(InterruptAgentFlow):
    pass


class Submitted(InterruptAgentFlow):
    pass


class FakeDefaultAgent:
    """Enough of DefaultAgent: query() asks the model, run() loops until a submit."""

    def __init__(self, model, env, **kwargs):
        self.model, self.env, self.config = model, env, kwargs
        self.messages: list[dict] = []
        self.n_calls = 0
        self.cost = 0.0

    def query(self) -> dict:
        step_limit = self.config.get("step_limit", 0)
        if 0 < step_limit <= self.n_calls:
            raise LimitsExceeded({"role": "exit", "content": "LimitsExceeded", "extra": {"exit_status": "LimitsExceeded", "submission": ""}})
        self.n_calls += 1
        message = self.model.query(self.messages)
        self.messages.append(message)
        return message

    def run(self, task: str) -> dict:
        self.task = task
        self.messages = [{"role": "user", "content": task}]
        while True:
            try:
                message = self.query()
            except InterruptAgentFlow as exc:
                extra = exc.messages[0].get("extra", {}) if exc.messages else {}
                return {"exit_status": extra.get("exit_status", type(exc).__name__), "submission": extra.get("submission", "")}
            if "SUBMIT" in message.get("content", ""):
                return {"exit_status": "Submitted", "submission": message["content"]}


class FakeLocalEnvironment:
    def __init__(self, cwd: str = "", env: dict | None = None, timeout: int = 0):
        self.cwd, self.env, self.timeout = cwd, env, timeout


class FakeLitellmModel:
    """Model class returned by get_model_class; scripted via the class attribute."""

    script: list[dict] = []
    instances: list["FakeLitellmModel"] = []

    def __init__(self, model_name: str, model_kwargs: dict, cost_tracking: str = "", **extra):
        self.model_name, self.model_kwargs, self.cost_tracking, self.extra = model_name, model_kwargs, cost_tracking, extra
        self.calls: list[list[dict]] = []
        FakeLitellmModel.instances.append(self)

    def query(self, messages, **kwargs) -> dict:
        self.calls.append(list(messages))
        return dict(FakeLitellmModel.script[len(self.calls) - 1])


class FakeDeterministicModel:
    def __init__(self, outputs: list, observation_template: str = ""):
        self.outputs = list(outputs)
        self.observation_template = observation_template
        self.current_index = -1

    def query(self, messages, **kwargs) -> dict:
        self.current_index += 1
        if self.current_index >= len(self.outputs):
            raise RuntimeError("DeterministicModel ran out of outputs")
        return dict(self.outputs[self.current_index])


def get_model_class(name: str, model_class: str = "") -> type:
    FakeLitellmModel.requested = (name, model_class)
    return FakeLitellmModel


MINI_CONFIG = {
    "agent": {"system_template": "sys", "instance_template": "{{task}}", "step_limit": 250, "cost_limit": 3.0},
    "environment": {"env": {"PAGER": "cat"}},
    "model": {"observation_template": "OBS {{output.output}}", "format_error_template": "FMT", "model_kwargs": {"drop_params": True, "temperature": 0.7}},
}


def _module(name: str, **attrs: Any) -> types.ModuleType:
    mod = types.ModuleType(name)
    mod.__dict__.update(attrs)
    return mod


def fake_modules(root: Path) -> dict[str, types.ModuleType]:
    """A fake minisweagent package rooted at `root` (config/*.yaml written as JSON, which is YAML)."""
    (root / "config").mkdir(parents=True, exist_ok=True)
    for name in ("default.yaml", "mini.yaml"):
        cfg = json.loads(json.dumps(MINI_CONFIG))
        cfg["agent"]["system_template"] = name  # tells which file mini_config picked
        (root / "config" / name).write_text(json.dumps(cfg))
    mods = {
        "minisweagent": _module("minisweagent", __file__=str(root / "__init__.py"), __path__=[str(root)]),
        "minisweagent.exceptions": _module(
            "minisweagent.exceptions", InterruptAgentFlow=InterruptAgentFlow, FormatError=FormatError, LimitsExceeded=LimitsExceeded, Submitted=Submitted
        ),
        "minisweagent.agents": _module("minisweagent.agents", __path__=[]),
        "minisweagent.agents.default": _module("minisweagent.agents.default", DefaultAgent=FakeDefaultAgent),
        "minisweagent.environments": _module("minisweagent.environments", __path__=[]),
        "minisweagent.environments.local": _module("minisweagent.environments.local", LocalEnvironment=FakeLocalEnvironment),
        "minisweagent.models": _module("minisweagent.models", __path__=[], get_model_class=get_model_class),
        "minisweagent.models.test_models": _module("minisweagent.models.test_models", DeterministicModel=FakeDeterministicModel),
    }
    for name in ("jinja2", "yaml"):
        try:
            importlib.import_module(name)
        except ImportError:
            if name == "yaml":
                mods["yaml"] = _module("yaml", safe_load=json.loads)
            else:
                mods["jinja2"] = _module("jinja2", StrictUndefined=object, Template=_StubTemplate)
    return mods


class _StubTemplate:
    """Placeholder when jinja2 is missing: tests that render real prompts importorskip jinja2."""

    def __init__(self, text: str, **_: Any):
        self.text = text

    def render(self, **values: Any) -> str:
        raise RuntimeError("jinja2 is not installed")


def have_jinja2() -> bool:
    """True when the real jinja2 is importable (checked without the stub)."""
    import importlib.util

    stub = sys.modules.get("jinja2")
    if stub is not None and getattr(stub, "Template", None) is _StubTemplate:
        return False
    return importlib.util.find_spec("jinja2") is not None


IN_CONTAINER = ("src.incontainer.llm_cache", "src.incontainer.agent_session")


def install(root: Path):
    """Install the fakes and import the in-container modules; returns (llm_cache, agent_session, undo)."""
    before = set(sys.modules)
    saved = {name: sys.modules.get(name) for name in IN_CONTAINER}
    for name in IN_CONTAINER:
        sys.modules.pop(name, None)
    sys.modules.update(fake_modules(root))
    llm_cache = importlib.import_module("src.incontainer.llm_cache")
    agent_session = importlib.import_module("src.incontainer.agent_session")

    def undo() -> None:
        import src.incontainer as pkg

        for name in set(sys.modules) - before:
            sys.modules.pop(name, None)
        for name, mod in saved.items():
            short = name.rsplit(".", 1)[1]
            if mod is not None:
                sys.modules[name] = mod
                setattr(pkg, short, mod)
            elif hasattr(pkg, short):
                delattr(pkg, short)

    return llm_cache, agent_session, undo


def reply(content: str, tokens: int = 0) -> dict:
    return {"role": "assistant", "content": content, "extra": {"response": {"usage": {"total_tokens": tokens}}}}
