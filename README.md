# Agentic code diversification

An orchestrator for LLM code-generation experiments, with two modes:

- **Depth** (`python -m src depth`) takes a C, Rust or Python program, picks functions by their
  call-graph depth from `main`, and has an agent rewrite each one differently while keeping its
  signature and passing the visible tests.
- **Lineage** (`python -m src lineage`) has an agent write a coreutils utility from scratch,
  checkpoint by checkpoint (000 → 001 → …), each checkpoint building on the previous one's code.

Every agent runs in Docker with no internet; it reaches the model only through a per-run gateway.
Hidden tests are never shown to an agent. Design decisions: [docs/DECISIONS.md](docs/DECISIONS.md).
Component diagram: [docs/pipeline.svg](docs/pipeline.svg).

## Setup

Needs Docker and Python 3.11+ on the host.

```bash
docker build -f docker/Dockerfile --target agent-c -t agent-c src      # agent-rust for Rust
cp .env.example .env                                                     # then set the models
python3 -m venv .venv && .venv/bin/pip install pytest                    # only for the tests
```

Models go in `.env` (LiteLLM names, e.g. `ollama_chat/qwen3-coder-next:latest`):
`AGENT_WORKER_MODEL` always, `AGENT_PLANNER_MODEL` / `AGENT_ORCHESTRATOR_MODEL` for those
topologies, and `AGENT_API_BASE` (default `http://localhost:11434`, Ollama on the host).
Everything else is in `config.toml`; CLI flags override it and `--print-config` shows the result.

## Run

```bash
# Depth: inspect the selection, then run
python3 -m src depth --input path/to/prog.c --dry-run
python3 -m src depth --input path/to/prog --depth 2 --visible-suite VIS --hidden-suite HID

# Lineage
python3 -m src lineage --list-utilities
python3 -m src lineage --utility c-cp --dry-run
python3 -m src lineage --utility c-cp --lineages 1 --temperature 0.7 --output-dir runs/my-run
```

Lineage judging uses the benchmark images pinned in `coreutils/images.lock.json`
(`LINUX_BENCHMARK_LOCK` points at another lock). The default lock is native `linux/arm64`, so an
Apple Silicon Mac needs no extra settings. The earlier x86_64 key's lock
(`coreutils/images.amd64.lock.json`) pairs with the corpora at commit `84dae45b`; judging
refuses a lock whose platform differs from the corpora's.

Useful settings: `agent.topology` (`single`, `planner_worker`, `orchestrator`), `agent.step_limit`,
`agent.planner_step_limit` (the planner's own cap; any change the planner makes to the source is undone after each command),
`agent.context_tokens` (trim each model request to the server's context window),
`agent.lenient_actions` (accept command blocks closed by a stray tool-call tag),
`lineage.sampling.reasoning_effort` (Ollama: `"none"` turns thinking off, `low`/`medium`/`high`
turn it on; models without thinking are skipped; leave it unset for other servers),
`retry.max_loops` (repair sessions), `retry.session_timeout_s`, and `-j N` to run N sessions or
lineages at once.

## What a run writes

Only what is kept: results, code, the prompts the model was given, and the model conversations.
Working files (workspaces, test bundles, raw logs, traces) live in a scratch folder under
`runs/tmp/` that is removed when the run ends.

- **Lineage:** one record, `lineages.json`: the run's settings once (model, sampling, agent,
  judging images, checkpoints) and each lineage's outcome (per checkpoint: passed or why it
  stopped, per-session visible scores, held-out score). `lineage-NNN/<checkpoint>/` holds the
  prompt, the judges' per-test reports, `candidate/`, each session's program
  (`session-sources/`) and conversation (`agent/session-NN/`). Reusing an `--output-dir`
  overwrites it.
- **Depth:** `runs/depth/<timestamp>-<input>/` holds the selection, per-function records,
  candidates and conversations, and `final/` (or `variants/`).

`runs/cache/` caches model responses and step results across runs. `--replay` reruns a recorded
run without a model, which is how to test pipeline changes cheaply.

## The benchmark (`coreutils/`)

cp, mv, mkdir, sort and grep, each in C, Rust and Python. Per utility:

```
gnu/          vendored GNU source (the depth-mode target)
testcases/    frozen regression cases (visible + held-out twin per case), shared by both modes
lineage/      checkpoint manifests, prompts (c/ written by hand; rust/ and py/ generated) and judges
```

The oracle is GNU Coreutils 9.11 (GNU grep 3.12). `coreutils/run-tests <util> all` builds the GNU
source and runs its unit and regression tests in Docker. Details: `coreutils/docs/benchmark.md`,
`coreutils/docs/contract.md` and each utility's `testcases/harness/README.md`.

A second benchmark, 5G NAS (`5g/nas/`, C, Rust and Python), is built the same way: reference, test cases and unit tests, then prompts. Its selectors (`c-nas`, `rust-nas`, `py-nas`) are registered and the judge is calibrated; no lineage has run yet. See `5g/docs/benchmark.md`.

## Tests

```bash
.venv/bin/python -m pytest tests/unit     # fast, no Docker or model
.venv/bin/python -m pytest tests          # plus end-to-end runs with scripted models (needs the images)
```

A few unit tests need a Linux host and fail on macOS; they pass in a Linux container. To run the
unit tests in one (the pinned compiler image plus the venv's packages; tests that need Docker or
clang are skipped there):

```bash
printf 'FROM %s\nRUN python3 -m pip install --no-cache-dir %s\n' \
  "$(python3 -c "import json;print(json.load(open('coreutils/images.lock.json'))['compiler_image'])")" \
  "$(.venv/bin/python -m pip freeze | tr '\n' ' ')" | docker build -t agentic-unit-tests:arm64 -
docker run --rm --network none --user 1000:1000 -e HOME=/tmp -e PYTHONDONTWRITEBYTECODE=1 \
  -v "$PWD:/r:ro" --tmpfs /r/runs/tmp:rw,exec,uid=1000,gid=1000 -w /r \
  agentic-unit-tests:arm64 python3 -m pytest -q -p no:cacheprovider tests/unit
```
