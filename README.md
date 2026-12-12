# Agentic code diversification

A configurable, plugin-based orchestrator for LLM code generation and
diversification experiments. It has two modes (full diagram with every component and
config key: [`docs/pipeline.svg`](docs/pipeline.svg)):

- **`python -m src depth`** takes a C, Rust or Python program and selects functions by their
  call-graph depth from `main`. SVF provides the C call graph; RUPTA or the MIR graph provides
  the Rust one; a static resolver built on Python's `ast` module provides the Python one. For each selected function, a mini-swe-agent session rewrites it as an
  equivalent but different implementation. The signature must stay exactly the same,
  and the visible tests must still pass. A failed attempt gets controller-driven
  repair attempts.
- **`python -m src lineage`** regenerates a coreutils utility checkpoint by checkpoint
  (000 → 001 → … → final), each stage seeded with the previous stage's accepted source.
  It drives the lineage harness (`src/harness/run_lineage_experiment.sh` →
  `src/harness/run_experiment.sh`), and the pipeline supplies the code generator:
  mini-swe-agent in a Docker container with any topology.

Every LLM agent runs in a Docker container with **no internet access**. It reaches the model only
through this run's LLM gateway (see [Agent sandbox](#agent-sandbox)). Hidden tests are never
mounted into an agent container.

Every decision and assumption is listed in [docs/DECISIONS.md](docs/DECISIONS.md).

## Repository layout

```
src/                  all source code (python -m src)
  depth/ lineage/     the two modes
  harness/            lineage pipeline: run_lineage_experiment.sh -> run_experiment.sh per
                      checkpoint, Docker build/judge, held-out judge, test bundles,
                      security evaluator, analysis
  analyzers/          call-graph code run inside the images (SVF helper, MIR driver, RUPTA adapter)
  incontainer/        agent-test, agent-build, agent sessions, LLM cache (run inside containers)
  prompts/            agent prompts (depth mode; lineage/ for lineage mode)
coreutils/            the benchmark: cp, mv, mkdir, sort, grep in C, Rust and Python
  <utility>/
    gnu/              vendored GNU source (depth-mode target), gnu.toml (its depth config)
    testcases/        regression cases shared by depth mode and lineage mode
      visible/        public corpus (cases.json.gz), its depth runner (run), unit tests (unit/)
      hidden/         held-out corpus (cases.json.gz) and its depth runner (run)
      harness/        runtime: engine.py runner.py props.py config.* MANIFEST.json
                      validation.json selfcheck.sh; unit/ (unit-test Makefile, unit.h, helpers)
      gen/            case fragments (cases/), inputs.json.gz, casekit.py (never staged)
    lineage/
      manifests/      c.json rust.json py.json   (checkpoint ladder, build/judge commands)
      prompts/        c/ rust/ py/               (000_base.md, 001_<feature>.md, ...)
      judges/         c.sh rust.sh py.sh         (checkpoint judge given to the agent)
    llm/              cp only: c_cp.c, a second depth-mode target
  lineage/shared/     automation notice and repair-continuation template used by every prompt
  run-tests           build and run a utility's unit and regression tests (see below)
  docs/               benchmark description, contract, manifest schema
  images.lock.json    pinned IDs of the benchmark images
docker/Dockerfile     every image, one stage each (agent-c, agent-rust, oracle, rust-jail)
docs/                 pipeline.svg, DECISIONS.md, methodology/
tests/                tests for src/ (pytest)
config.toml .env.example
```

A selector is `<language>-<utility>` (`c-sort`, `rust-grep`, `py-mkdir`, ...);
`src/harness/linux_utilities_catalog.py` maps it to the files above.

## Setup

```bash
docker build -f docker/Dockerfile --target agent-c -t agent-c src
docker build -f docker/Dockerfile --target agent-rust -t agent-rust src
cp .env.example .env            # then set AGENT_WORKER_MODEL etc.
python3 -m venv .venv && .venv/bin/pip install pytest   # only for the pipeline's own tests
```

The host needs Python 3.11 or newer and Docker. Nothing else is installed on the host.

## Run

```bash
# Inspect the call graph and selection without running any agent
python3 -m src depth --input path/to/prog.c --dry-run
python3 -m src depth --input path/to/crate --depth 2 --depth-rule eq --dry-run

# Full run (suites can also be set in config.toml)
python3 -m src depth --input path/to/prog --depth 2 \
    --visible-suite path/to/visible --hidden-suite path/to/hidden
```

The pipeline reads `config.toml` from the repo root (or `--config`). CLI flags override it, and
`--print-config` shows the resolved configuration. Models come from `.env`:

| Variable | Used by |
|---|---|
| `AGENT_WORKER_MODEL` | every topology |
| `AGENT_PLANNER_MODEL` | `topology = "planner_worker"` |
| `AGENT_ORCHESTRATOR_MODEL` | `topology = "orchestrator"` |
| `AGENT_<ROLE>_API_BASE`, `AGENT_<ROLE>_API_KEY` | per-role endpoint; falls back to `AGENT_API_BASE` / `AGENT_API_KEY` |

Model names use LiteLLM syntax, for example `ollama_chat/qwen3.6:35b` or `openai/<model>`.
The defaults (`.env.example`, `config.toml`) are `topology = "planner_worker"` with
`ollama_chat/qwen3.8:27b` planning and `ollama_chat/qwen3-coder-next:latest` executing the plan,
against Ollama running natively on the host (`AGENT_API_BASE=http://localhost:11434`). If the
pipeline runs on another machine, use `http://vessel:11434` and set `OLLAMA_HOST=0.0.0.0` on vessel.

## Agent sandbox

```
agent container (mini-swe-agent)      --network agentic-llm-<run>  (docker network create --internal: no internet)
     |  http://llm:11434
     v
agentic-llm-gateway-<run>             on agentic-llm-<run> (alias "llm") and the default bridge
     runs src/harness/ollama_trace_proxy.py; forwards only /api/chat, /api/generate,
     /api/show, /api/tags, /api/version (anything else: 403, so no pull/push/create/delete/copy)
     |
     v
Ollama, native on the host (Metal GPU), via host.docker.internal
```

- `[docker] agent_network = "isolated"` (default; `auto` means the same). Each run creates its
  own internal network and gateway and removes both when it ends, including on failure, Ctrl-C
  or SIGTERM. Networks left by a hard-killed run are pruned at the next run's start.
- Every role's endpoint is rewritten to `http://llm:11434`, so all roles must share one
  endpoint (`AGENT_API_BASE`). `localhost` is rewritten to `host.docker.internal` for the gateway.
- `agent_network = "bridge"` is an explicit opt-in that gives the agent internet access (a warning
  is printed). Host networking is not supported. Mock and replay sessions run with `--network none`.
- Request metadata and raw requests are traced to `<run>/pipeline/llm-trace/`.
- `[docker] auto_build = true` builds a missing image (`agent-c`, `agent-rust`, or `agent-base`
  for the gateway) with `docker build -f docker/Dockerfile --target <stage> -t <tag> src`,
  streaming the output. Dry runs never build.

## Run output

`[output] keep = "lean"` (the `config.toml` default) prunes a finished run to its results and
the prompts behind them; `--keep-artifacts` (or `keep = "full"`) keeps everything (trajectories,
logs, test bundles, traces). Lineage mode keeps `lineages.json`, `results.json` and per lineage
`lineage.json`, `final/<source>` and `prompts/<checkpoint>/{task,plan,repair}.md` for passed
checkpoints. Depth mode keeps `final/` (or `variants/` in independent mode), `summary.json`,
`manifest.json` and, per accepted function, `record.json`, `candidate.txt` and its prompts.
Only a run that exits 0 is pruned: interrupted runs, dry runs, any non-zero exit (for example an
infrastructure failure) and still-running lineages are left as they are; `runs/cache/` is never
touched. A pruned lineage output cannot be resumed: extend a run with `--keep-artifacts`.

## Parallelism

`-j N` (`depth.parallel`, `lineage.parallel`) runs N agent sessions at once. Your model
server limits how many run at the same time: Ollama serves `OLLAMA_NUM_PARALLEL` requests
at once and queues the rest.

- **depth, independent:** up to N functions at once, each against the original program.
- **depth, cumulative:** functions run in waves of N, all against the same snapshot of
  the evolving program. Accepted candidates are then merged in selection order:
  - The first candidate in a wave is applied directly.
  - Each later candidate is re-located and re-verified in the merged program (splice,
    signature and addition checks, build, visible suite), then its hidden suite runs on
    the merged result.
  - A candidate that does not merge gets one fresh diversification against the merged
    program; its folder ends in `-rebase`.
  - With `-j 1` this is exactly the serial algorithm.
- **lineage:** one `run_lineage_experiment.sh` process per lineage, N at once, writing into
  the same output directory. Each process starts only after the previous one has written
  the shared `lineages.json`. Per-lineage logs are in `<output-dir>/pipeline/logs/`.

## Caching and replay

Everything goes in `[cache] dir` (`runs/cache`), shared by both modes.

- **Step cache** (depth mode): call graphs, locate results and every evaluation (baseline,
  verification, hidden suite, final checks). Entries are keyed by the image ID, a content
  hash of the program and suite, the step's inputs, and a hash of the pipeline's own code. Re-running
  with an unchanged pipeline costs almost nothing, and editing the pipeline invalidates these
  entries. In lineage mode the build and judge belong to the harness, which resumes
  completed stages on their own.
- **LLM cache** (both modes): every model response, including format errors, is stored per
  agent session. The session scope does not depend on the output directory, so a run can
  be replayed into a fresh one.

| `cache.llm` | Behaviour |
|---|---|
| `record` (default) | always call the model and store the response |
| `auto` | reuse a matching response, otherwise call the model and store |
| `replay` | never call the model: sessions run offline (`--network none`), and a miss stops the agent with `CacheMiss` |

`cache.match` selects how `auto`/`replay` find a response:
- **`exact`** keys on the whole conversation plus model and sampling settings.
- **`sequence`** keys on the call index, so recorded actions are replayed even when tool
  outputs differ.

Use `sequence` to test pipeline changes without an LLM:

```bash
python3 -m src depth --input prog.c --depth 2 ...            # records responses
# ...edit the pipeline...
python3 -m src depth --input prog.c --depth 2 ... --replay   # same agent actions, new pipeline, no LLM
python3 -m src lineage --utility c-sort --replay --output-dir runs/lineage/replay-test
```

`record` never reuses responses, so repeating an experiment gives new samples. To share
a cache across repeats with `auto`, set a different `cache.namespace` for each repeat.

## Lineage mode

```bash
python3 -m src lineage --list-utilities
python3 -m src lineage --utility c-sort --dry-run          # every stage's run_experiment.sh command
python3 -m src lineage --utility c-sort --lineages 10 --temperature 0.2
python3 -m src lineage --utility c-mkdir --keep-artifacts  # keep trajectories, logs and traces
```

Settings come from `[lineage]` in `config.toml`, plus `[retry]` (max_loops, session_timeout_s),
`[agent]` (topology, model_class, step_limit) and `[docker]`.

| `lineage.generator` | Models (`.env`) | What runs per stage session |
|---|---|---|
| `minisweagent` (the only generator) | `AGENT_WORKER_MODEL`, plus `AGENT_PLANNER_MODEL`/`AGENT_ORCHESTRATOR_MODEL` per topology | `src.lineage.shim`: a mini-swe-agent session in `agent-c` (C, Python) or `agent-rust` |

A host-side generator that ran the LLM agent outside the sandbox is not supported;
`lineage.generator` must be `minisweagent` (the agent runs in Docker).

How the shim works: `run_experiment.sh` launches its generator as `$GENERATOR_BIN` with the architect/editor
flags. The pipeline points `GENERATOR_BIN` at a generated wrapper around `python -m src.lineage.shim`.

For each session, the shim:
- copies the attempt's workdir to `/work` in a fresh container;
- runs the topology, with:
  - the stage prompt or repair continuation as the task,
  - `agent-build` for a local compile check,
  - `agent-worker` for the orchestrator topology;
- copies back **only** the editable source and discards every other change.

Everything else stays in the harness: building, the checkpoint judge, the held-out
judge, the repair prompts, candidate capture, security evaluation and fingerprints. Lineage
outputs therefore keep the familiar layout, and `src/harness/analyze_lineages.py` reads them as before.

Lineage mode adds:
- `<output-dir>/pipeline/invocation-*.json` and `<output-dir>/pipeline/summary.json`;
- `lineage-NNN/<checkpoint>/agent/session-NN/` per agent session (task, trajectories,
  `agents.jsonl`, container log): the first session plus one per repair loop.

Each checkpoint's files sit directly in `lineage-NNN/<checkpoint>/` (`metadata.json`,
the build/test logs, `public-validation-N.json`, `repair-prompt-N.md`, `candidate/`,
`test-bundle/`, `experiment.json`, `prompt.md`). Runs written before 2026-12-11 nest them
in `<checkpoint>/temp-<T>/attempt-001/`; the analysis still reads those.

The build and judge steps need the linux-utilities benchmark images pinned in
`coreutils/images.lock.json`. `LINUX_BENCHMARK_LOCK` selects another lock.

### Function contracts (C, mkdir pilot)

A lineage manifest can also fix a few **function contracts**: functions the agent's single
C11 file must define, with GNU's names and meaning but neutral plain-C signatures, so they
can be tested at function level while the rest of the design stays free. Only
`coreutils/mkdir/lineage/manifests/c.json` (c-mkdir) opts in, through `contract_map` and
per-checkpoint `contracts`:

| checkpoint | flags | contracts introduced |
|---|---|---|
| 000 base | none | `main` (as `mkdir_main`), `process_dir` |
| 001 parents | `-p` | `mkancesdirs`, `make_dir_parents`, `process_dir_parents` |
| 002 mode | `-p -m` | `mode_compile`, `mode_free`, `mode_adjust`, `make_dir_parents_mode`, `process_dir_mode` |

Contracts are checkpoint-local: a checkpoint sees only the contracts introduced up to it
(its own generated `contract.h` and docs), later checkpoints add new contracts instead of
widening earlier signatures, and an exposure check rejects any later contract, option or
out-of-ladder term in what a checkpoint ships. The full source is
`coreutils/mkdir/contracts/contract.h`, one behaviour doc per contract beside it. The
contracts specify correct behaviour; where GNU 9.11 deviates (the `-m` sticky/set-ID
write-bit bug), the test is `CONTRACT_TEST_GNU_BUG`, a strict expected failure for GNU only,
and the regression cases freezing that bug are tagged `gnu-bug` and never selected by
lineage. Each prompt gets a generated `## Function contracts` section
(`src/harness/contract_tests.py render-prompts`). The bundle ships the visible contract tests
that checkpoint selects (51, 154, 281), the checkpoint judge runs them after the regression
cases (repair feedback), and the held-out judge runs their hidden duals (counts only). GNU,
through `coreutils/mkdir/gnu/contract_gnu.c`, passes every test except its 10 GNU-bug
tests per set (strict xfail); run them with
`coreutils/run-tests mkdir contract [--candidate FILE --checkpoint N]`. Rust and Python
lineage, and every other C utility, are unchanged. Details:
[coreutils/mkdir/contracts/README.md](coreutils/mkdir/contracts/README.md).

The agent's sandbox keeps the historical layout (`src/<prog>/…`, `build/<prog>`,
`tests/<selector>-test-suite/` holding that checkpoint's test bundle and judge), so
prompts and judge commands are unchanged; only the host-side sources moved into
`coreutils/`. See [coreutils/docs/manifests.md](coreutils/docs/manifests.md).

## Example: cp

`coreutils/cp/` holds two depth-mode targets that share one pair of suites,
`testcases/visible` and `testcases/hidden`, which check cp against the frozen GNU
Coreutils 9.11 expectations (979 public cases, 979 held-out cases, one held-out dual per
public case; the same corpora lineage mode uses). A target is judged only on
the cases whose `flags` it implements: GNU cp on all of them, `c_cp` (`-f -i -r`) on 306 per
suite; the report's `skipped` counts the rest:

- `gnu/`: the real GNU coreutils 9.11 cp (six translation units, configured gnulib headers
  and a prebuilt `libcoreutils.a`; provenance in `gnu/README.md`). 71 functions are
  reachable from `main`, depths 1-7.
- `llm/c_cp.c`: a one-file C cp with `-f`, `-i`, `-r`, written by a model in an earlier
  lineage run.

```bash
python3 -m src depth --config coreutils/cp/gnu/gnu.toml            # GNU cp (needs its flags)
python3 -m src depth --input coreutils/cp/llm \
    --visible-suite coreutils/cp/testcases/visible --hidden-suite coreutils/cp/testcases/hidden
```

## Test suites

The pipeline doesn't come with tests for your program. You supply two self-contained suite
directories, one visible and one hidden. Each has an executable `run`:

```
<suite>/run <project_dir> --report <report.json>
# exit 0 = all passed; report = {"passed": N, "failed": M, "cases": [{"name", "status", "detail"}]}
# (the cp suites also report "skipped": cases outside the target's implemented options)
```

The pipeline builds the program first, so a suite finds the binary inside `<project_dir>`.
`tests/fixtures/suites/` has working examples.

## Running the GNU coreutils tests

`coreutils/run-tests` builds and tests any utility vendored with the standard layout
(`coreutils/<util>/gnu` and `coreutils/<util>/testcases/{visible,hidden,harness/unit}`;
today cp, mv, mkdir, sort and GNU grep 3.12; mkdir also has lineage contract tests in
`testcases/harness/contract`). Everything runs in Docker (`agent-c`, built on first use; for `--oracle` the lock's
`<util>_oracle_image` if it has one, so `agentic-grep-oracle:latest` for grep, else
`agentic-linux-utilities:latest`; `ORACLE_IMAGE` overrides) as the calling user, with a
tmpfs `/tmp` and no network:

```bash
coreutils/run-tests list                                   # utilities and what each has
coreutils/run-tests mkdir build                            # build the vendored GNU binary (in a copy)
coreutils/run-tests mkdir unit [T='test_savewd_*.c']       # function-level unit tests (--set visible|hidden: one set)
coreutils/run-tests mkdir coverage                         # unit tests + per-function line coverage
coreutils/run-tests mkdir regression [--heldout|--all] [--project DIR | --oracle]
coreutils/run-tests mkdir contract [--set S] [--checkpoint N] [--candidate FILE]
                                                           # lineage contract tests (GNU by default)
coreutils/run-tests mkdir all                              # build, unit, coverage, contract, regression --all
coreutils/run-tests sort unit T='test_sort_cmp*.c'         # the same commands for sort (or cp)
coreutils/run-tests mv all                                 # mv: unit also runs cp's copy-layer tests
coreutils/run-tests grep unit T='test_dfa_*.c'             # grep: one area of its unit tests
coreutils/run-tests grep regression --all --oracle         # grep: corpus against GNU grep 3.12
```

`regression` judges the vendored GNU build by default; `--project DIR` judges a directory
holding `<util>` or `c_<util>` (or builds a source tree with a Makefile first). It prints a
summary and exits non-zero if anything fails; logs and JSON reports go to `runs/run-tests/`.
When a unit Makefile has a `shared` target (mv's builds cp's copy-layer tests against mv's
tree), `unit` runs it after `make test`; the container user gets a supplementary group so
group-ownership tests run (`--no-shared`, `--no-group` turn these off). Unit, coverage and
shared tests run twice in one container, as the calling user and then as root (`--user`
or `--root` keeps one pass); a test must not FAIL in either pass nor SKIP in both.
Each utility's `gnu/README.md`, `testcases/harness/README.md` and
`testcases/harness/unit/README.md` describe the parts in detail.

## What a function's agent sees

| Path in container | Contents |
|---|---|
| `/work/project` | the current program, read-only |
| `/src/edit/<fn>.c`, `.rs` or `.py` | the only file the agent edits |
| `/src/suite` | the visible suite, read-only |
| `agent-test` | splices the function file in, checks the signature and additions, builds, runs the visible suite, prints a summary |
| `agent-worker "<instructions>"` | orchestrator topology only |

(This table describes depth mode. In lineage mode the agent works in `/work`, a copy of the
stage workspace, and has `agent-build` instead of `agent-test`.)

The hidden suite is never mounted into an agent's container. Once an agent finishes,
the controller re-verifies its result in a container with no network and then runs
the hidden suite.

## Plugins

| Kind | Configured by | Built-ins |
|---|---|---|
| Call-graph backend | `callgraph.c_backend`, `callgraph.rust_backend`, `callgraph.python_backend` | `svf`, `rupta`, `mir`, `ast` |
| Selector | `depth.selector` | `depth` |
| Generator | `agent.generator` | `minisweagent` |
| Locate/splice/signature (runs in-container) | `plugins.language` (module path) | built-in C/Rust/Python |
| Test runner / feedback (runs in-container) | `plugins.test_runner`, `plugins.feedback` (`module:Class`) | `SuiteRunner`, `SummaryFormatter` |

Host-side plugins can be referenced by built-in name or by `package.module:Class`. The
interfaces are in `src/interfaces.py`.

## Outputs

Each depth run writes to `runs/<timestamp>-<input>/`:

- `manifest.json`
- `baseline.json`
- `callgraph.json`
- `selection.json`
- `functions/*/`: one folder per function with its target, its attempts (agent
  trajectories, candidate, verification result, spliced program, hidden result) and
  `record.json`
- `final/` in cumulative mode, or `variants/` in independent mode
- `summary.json`

## The pipeline's own tests

```bash
.venv/bin/python -m pytest tests/unit            # ~400 unit tests, no Docker or model, ~3 s
.venv/bin/python -m pytest tests                 # unit tests + Docker e2e with scripted models
```

The unit tests replace every boundary (Docker, clang/SVF/rustc/RUPTA output, the model,
mini-swe-agent) with fakes or recorded tool output, and cover the call-graph analyzers
(`test_analyzers_*`), language adapters and `agent-test` (`test_incontainer_*`,
`test_project`), the depth controller and sandbox (`test_depth_*`), and the agent sessions
and LLM cache (`test_agents_*`). The end-to-end tests run the real pipeline (images, SVF/MIR, mini-swe-agent sessions,
verification, hidden suites) using scripted models instead of a real LLM. They are
skipped if the images haven't been built.
