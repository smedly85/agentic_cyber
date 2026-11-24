"""In-container LLM cache (src/incontainer/llm_cache.py) against a fake model."""

from __future__ import annotations

import json

import pytest

from test_agents_fakes import FormatError, install

SESSION = {
    "models": {"worker": {"model": "openai/m1", "api_base": "http://x"}, "planner": {"model": "openai/p", "api_base": None}},
    "model_class": "litellm",
    "sampling": {"worker": {"temperature": 0.0, "seed": 1}},
}


@pytest.fixture(scope="module")
def mod(tmp_path_factory):
    llm_cache, _, undo = install(tmp_path_factory.mktemp("msa"))
    yield llm_cache
    undo()


@pytest.fixture
def lc(mod, tmp_path, monkeypatch):
    monkeypatch.setattr(mod, "CACHE_ROOT", tmp_path / "cache")
    monkeypatch.setattr(mod, "STATS", tmp_path / "stats.jsonl")
    return mod


class Model:
    """Scripted inner model; counts calls."""

    def __init__(self, replies=None, raise_on=None):
        self.replies = list(replies or [])
        self.calls = []
        self.raise_on = raise_on or {}
        self.attr = "inner-attr"

    def query(self, messages, **kwargs):
        n = len(self.calls)
        self.calls.append((list(messages), kwargs))
        if n in self.raise_on:
            raise self.raise_on[n]
        return {"role": "assistant", "content": self.replies[n]}


class Exploding:
    def query(self, *a, **k):  # pragma: no cover - must never run
        raise AssertionError("replay called the model")


def settings(mode, match="exact", scope="scope-A"):
    return {"mode": mode, "match": match, "scope": scope}


def session(mode, match="exact", scope="scope-A", **over):
    return {**SESSION, "llm_cache": settings(mode, match, scope), **over}


def conv(*contents):
    return [{"role": "user" if i % 2 == 0 else "assistant", "content": c} for i, c in enumerate(contents)]


def record(lc, replies, convs, scope="scope-A", label="worker"):
    model = lc.wrap(Model(replies), session("record", scope=scope), "worker", label)
    for c in convs:
        model.query(c)
    return model


def stats(lc):
    return [json.loads(l) for l in lc.STATS.read_text().splitlines()]


# ------------------------------------------------------------------ wrap

def test_wrap_is_identity_when_cache_off(lc):
    inner = Model()
    assert lc.wrap(inner, {**SESSION, "llm_cache": None}, "worker", "worker") is inner
    assert lc.wrap(inner, dict(SESSION), "worker", "worker") is inner


def test_wrap_model_id_includes_role_model_and_sampling(lc):
    m = lc.wrap(Model(), session("record"), "worker", "worker-2")
    assert m._label == "worker-2"
    assert m._model_id == {"model": "openai/m1", "model_class": "litellm", "sampling": {"temperature": 0.0, "seed": 1}}
    assert lc.wrap(Model(), session("record"), "planner", "planner")._model_id["sampling"] == {}


def test_proxy_forwards_attributes_both_ways(lc):
    inner = Model()
    m = lc.wrap(inner, session("record"), "worker", "worker")
    assert m.attr == "inner-attr"
    m.attr = "changed"  # unknown names are set on the inner model
    assert inner.attr == "changed"
    m.hits = 5  # own counters stay on the wrapper
    assert m.hits == 5 and not hasattr(inner, "hits")


# ------------------------------------------------------------------ record / replay

def test_record_calls_model_and_writes_both_keys(lc):
    m = record(lc, ["r0", "r1"], [conv("t"), conv("t", "r0", "obs")])
    assert (m.hits, m.misses) == (0, 2)
    assert len(list((lc.CACHE_ROOT / "exact").rglob("*.json"))) == 2
    assert len(list((lc.CACHE_ROOT / "seq").rglob("*.json"))) == 2
    assert [s["outcome"] for s in stats(lc)] == ["stored", "stored"]
    assert [s["call"] for s in stats(lc)] == [0, 1]


def test_record_ignores_existing_entries(lc):
    record(lc, ["old"], [conv("t")])
    inner = Model(["new"])
    m = lc.wrap(inner, session("record"), "worker", "worker")
    assert m.query(conv("t"))["content"] == "new" and len(inner.calls) == 1


@pytest.mark.parametrize("match", ["exact", "sequence"])
def test_replay_serves_without_calling_model(lc, match):
    record(lc, ["r0", "r1"], [conv("t"), conv("t", "r0", "obs")])
    m = lc.wrap(Exploding(), session("replay", match), "worker", "worker")
    first = m.query(conv("t"))
    second = m.query(conv("t", "r0", "obs"))
    assert (first["content"], second["content"]) == ("r0", "r1")
    assert first["extra"]["llm_cache"] == "hit"
    assert (m.hits, m.misses) == (2, 0)


def test_replay_miss_raises_cache_miss_and_never_calls_model(lc):
    m = lc.wrap(Exploding(), session("replay"), "worker", "worker")
    with pytest.raises(lc.CacheMiss, match=r"worker call 0 \(exact match\)"):
        m.query(conv("t"))
    assert stats(lc)[-1]["outcome"] == "miss"
    with pytest.raises(lc.CacheMiss, match="call 1"):  # the call index still advances
        m.query(conv("t"))


def test_exact_match_misses_when_observation_differs_but_sequence_hits(lc):
    record(lc, ["r0", "r1"], [conv("t"), conv("t", "r0", "obs-A")])
    exact = lc.wrap(Exploding(), session("replay", "exact"), "worker", "worker")
    exact.query(conv("t"))
    with pytest.raises(lc.CacheMiss):
        exact.query(conv("t", "r0", "obs-B"))
    seq = lc.wrap(Exploding(), session("replay", "sequence"), "worker", "worker")
    seq.query(conv("t"))
    assert seq.query(conv("t", "r0", "obs-B"))["content"] == "r1"


def test_exact_key_ignores_message_extras_but_not_kwargs(lc):
    record(lc, ["r0"], [conv("t")])
    m = lc.wrap(Exploding(), session("replay"), "worker", "worker")
    noisy = [{"role": "user", "content": "t", "timestamp": 123.0, "extra": {"x": 1}}]
    assert m.query(noisy)["content"] == "r0"
    other = lc.wrap(Exploding(), session("replay"), "worker", "worker")
    with pytest.raises(lc.CacheMiss):
        other.query(conv("t"), temperature=0.5)


def test_exact_key_depends_on_model_and_sampling(lc):
    record(lc, ["r0"], [conv("t")])
    renamed = {**session("replay"), "models": {"worker": {"model": "openai/other"}}}
    with pytest.raises(lc.CacheMiss):
        lc.wrap(Exploding(), renamed, "worker", "worker").query(conv("t"))
    resampled = {**session("replay"), "sampling": {"worker": {"temperature": 1.0}}}
    with pytest.raises(lc.CacheMiss):
        lc.wrap(Exploding(), resampled, "worker", "worker").query(conv("t"))
    # sequence keys do not include the model, so a model-less replay still works
    seq = {**session("replay", "sequence"), "models": {"worker": {"model": "src/replay-only"}}}
    assert lc.wrap(Exploding(), seq, "worker", "worker").query(conv("t"))["content"] == "r0"


@pytest.mark.parametrize("match", ["exact", "sequence"])
def test_namespace_scope_isolates_entries(lc, match):
    record(lc, ["r0"], [conv("t")], scope="scope-A")
    with pytest.raises(lc.CacheMiss):
        lc.wrap(Exploding(), session("replay", match, scope="scope-B"), "worker", "worker").query(conv("t"))


@pytest.mark.parametrize("match", ["exact", "sequence"])
def test_agent_label_isolates_entries(lc, match):
    record(lc, ["r0"], [conv("t")], label="worker-1")
    with pytest.raises(lc.CacheMiss):
        lc.wrap(Exploding(), session("replay", match), "worker", "worker-2").query(conv("t"))


def test_auto_hits_then_calls_and_stores_on_miss(lc):
    record(lc, ["r0"], [conv("t")])
    inner = Model(["fresh"])
    m = lc.wrap(inner, session("auto"), "worker", "worker")
    assert m.query(conv("t"))["content"] == "r0"
    assert m.query(conv("t", "r0", "obs"))["content"] == "fresh"
    assert (m.hits, m.misses) == (1, 1) and len(inner.calls) == 1
    # the new response is now cached for a later replay
    replay = lc.wrap(Exploding(), session("replay"), "worker", "worker")
    replay.query(conv("t"))
    assert replay.query(conv("t", "r0", "obs"))["content"] == "fresh"
    assert [s["outcome"] for s in stats(lc)][-4:] == ["hit", "stored", "hit", "hit"]


def test_format_errors_are_cached_and_reraised_on_replay(lc):
    err = FormatError({"role": "user", "content": "bad format"})
    inner = Model(["unused"], raise_on={0: err})
    m = lc.wrap(inner, session("record"), "worker", "worker")
    with pytest.raises(FormatError):
        m.query(conv("t"))
    assert stats(lc)[-1]["outcome"] == "stored-exception"
    replay = lc.wrap(Exploding(), session("replay", "sequence"), "worker", "worker")
    with pytest.raises(FormatError) as info:
        replay.query(conv("t"))
    assert info.value.messages == ({"role": "user", "content": "bad format"},)
    assert replay.hits == 1


def test_other_model_errors_are_not_cached(lc):
    inner = Model(["unused", "ok"], raise_on={0: ConnectionError("down")})
    m = lc.wrap(inner, session("record"), "worker", "worker")
    with pytest.raises(ConnectionError):
        m.query(conv("t"))
    assert not lc.CACHE_ROOT.exists() or not list(lc.CACHE_ROOT.rglob("*.json"))
    assert m.query(conv("t"))["content"] == "ok"  # call index advanced past the failure
    assert stats(lc)[-1]["call"] == 1


def test_entries_are_sharded_and_atomic(lc):
    record(lc, ["r0"], [conv("t")])
    files = list(lc.CACHE_ROOT.rglob("*"))
    assert not any(p.name.startswith(".tmp-") for p in files)
    for p in (f for f in files if f.is_file()):
        assert p.parent.name == p.stem[:2] and len(p.stem) == 64
        assert json.loads(p.read_text()) == {"message": {"role": "assistant", "content": "r0"}}


def test_digest_and_strip_helpers(lc):
    assert lc._digest({"a": 1, "b": 2}) == lc._digest({"b": 2, "a": 1})
    assert lc._digest("x") != lc._digest("y")
    msgs = [{"role": "assistant", "content": "c", "extra": {"t": 1}, "timestamp": 2, "tool_calls": None, "name": "n"}]
    assert lc._strip(msgs) == [{"role": "assistant", "content": "c", "name": "n"}]
