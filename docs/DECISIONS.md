# Decisions

How the pipeline works now, and why. **(user)** marks your decisions; the rest are implementation defaults you can change. Older detail (per-utility build-out logs, mutation counts, superseded designs) is in git history.

## Pipeline

- Two modes, one package (`python -m src depth|lineage`). **Depth** rewrites the functions of an existing program one at a time. **Lineage** has a model write a utility from scratch, checkpoint by checkpoint.
- All compiling, analysis, building and testing runs in Docker. The host only orchestrates.
- **(user)** A run writes only what is kept: results, code, the prompts the model was given, and the model conversations. Working files (workdirs, test bundles, raw build and test logs, gateway traces) live in a scratch folder under `runs/tmp/` that is removed when the run ends. Nothing is pruned afterwards.
- **(user)** The coding agent (mini-swe-agent 2.4.6) runs in Docker with no internet. It reaches the model only through a per-run LLM gateway that forwards to Ollama on the host and allows only chat/generate endpoints. Ollama stays native (Metal GPU).
- Configuration: `.env` holds models only, `config.toml` everything else. CLI beats env beats TOML.
- (2026-12-16) Requests are trimmed to `agent.context_tokens` (50,000; the CRC vLLM server's window is 65,536, and `num_ctx` is an Ollama option it ignores). Command outputs older than the last 10 steps become a stub that keeps the return code, and the oldest steps are dropped if a request is still too big (`src/incontainer/agent_session.py`, `fit`). The saved trajectory stays complete. Before this, sessions hit the window after about 60 steps and every request failed with HTTP 400. This changes what the model sees, so runs before and after are not directly comparable.
- (2026-12-16) With `agent.lenient_actions` on, a text model's command block that opens with ```` ```mswea_bash_command ```` but ends with a leftover tool-call tag (`</function>`, `</parameter>`, `</invoke>`, ...) is accepted instead of counted as a format error (`lenient_actions` in `src/incontainer/agent_session.py`). Replies cut off with no closing line are still rejected, so half a command never runs. Rescues are recorded as `lenient_parses`. In runs 1–3, 33 of 52 format errors were this kind; three in a row end a session with `RepeatedFormatError`. Runs before and after are not directly comparable.
- (2026-12-16) The answer key is now native `linux/arm64`, built and validated on the arm64 machine that runs the benchmark, so judging no longer depends on Rosetta or on images built elsewhere. All five corpora were re-frozen and validated in a fresh `oracle` build (`coreutils/images.lock.json`); its GNU binaries are byte-identical to an independent arm64 build of the same Dockerfile. Every expected result matches the x86_64 key: the public corpora are byte-identical and all held-out cases match, with only the recorded provenance (architecture, image ID, binary hashes) different. It is still a different answer key and platform, so results are not directly comparable with earlier x86_64 or emulated runs (including lineage runs 1–3). The x86_64 lock is kept as `coreutils/images.amd64.lock.json`; emulated runs remain plumbing checks only.

## Depth mode

- Call graphs: C uses SVF on LLVM 21, Rust uses RUPTA (or the MIR graph), Python uses a static AST resolver. The entry is `main`. By default every reachable function is selected, shallowest first.
- The agent edits one function in its own file, which is spliced back. Signature changes and the kinds of additions (helpers, includes, globals) are checked with the compiler; additions are allowed by default. A candidate identical to the original apart from whitespace is rejected.
- The controller, not the agent, decides acceptance: it rebuilds and reruns the visible suite. The hidden suite runs only after acceptance and is never fed back.
- A function that fails all its repair sessions keeps its original code. Cumulative mode can run functions in parallel waves; every merged result is re-checked in the program it lands in.

## Lineage mode

- `python -m src lineage` runs `src/harness/run_lineage_experiment.sh`, which runs `src/harness/run_experiment.sh` once per checkpoint. The agent runs through `src/lineage/shim.py` in a fresh container; only the source file comes back.
- **(user, 2026-12-14)** A run keeps one record, `lineages.json` (`src/harness/lineage_state.py`), with every field once: the run's settings at the top, each lineage's outcome under `lineages`, and per checkpoint only whether it passed, why it stopped, the per-session visible scores and the held-out score. No `lineage.json`, `experiment.json`, `metadata.json`, invocation or summary files, and no copy of the resolved config (the commit plus `config.toml` describe it). Parallel lineages update it under a lock.
- **(user, 2026-12-14)** The Aider architect/editor interface is gone. The generator is called as `--model M --sampling-json J --message-file P --file S [--read R]…`; no architect, editor, think, edit-format, remote-endpoint or trace fields remain. The lineage security evaluation was removed with it: it was switched off for every benchmark utility.
- A checkpoint's files live directly in `lineage-NNN/<checkpoint>/`. `session-sources/loop-N/` keeps the program after every session, so any session can be re-judged.
- **(user)** Repairs continue from the latest program, not the best one. A lineage can get worse within a checkpoint; the program judged at `loop_limit` is the last one. Use `public-validation-N.json` for the best score reached.
- One case selection (`src/harness/checkpoint_scope.py`) feeds the agent's test bundle, the visible judge and the held-out judge. Cases leave the controller as `case-0001`, … with no names or tags. A case that mentions an option the checkpoint does not have is dropped.
- Visible-test failures are the repair feedback. Held-out results are recorded and never shown to the agent.
- **(user)** Nothing refuses a run or an analysis because its configuration changed. A configuration hash is still recorded in `lineages.json`. **(user)** A run always starts from an empty folder: pointing `--output-dir` at an existing lineage output overwrites it. A non-empty folder that is not a lineage output is refused.

### Prompts (user, 2026-12-13)

- Every prompt is as small as it can be while the visible tests stay passable. It contains the source file, executable and test command; the behaviour the visible tests check; the exact messages they compare; the checkpoint's options; and the build facts.
- Rules are written from visible cases only. Each held-out case is a twin of a visible case with different values, so the held-out score measures generalising to new values, not to new behaviours.
- Exact GNU messages are shown in the prompts on purpose. Whether exact wording should be required at all is still your and your advisor's call.
- Dropped: function-name anchors (`copy_path`, …), "don't copy GNU", architecture instructions, test-integrity and reporting text. Kept: implement no option beyond the checkpoint.
- The C prompts are written by hand. `src/harness/prompt_variants.py` generates the Rust and Python prompts from them. `tests/unit/test_prompt_coverage.py` fails if a prompt misses a message, option, environment variable or special file type its visible tests use, or names a later option. `coreutils/docs/contract.md` mirrors the prompts.
- The shared notice is four sentences; the repair template keeps only its placeholders and instructions.

### No function contracts (user, 2026-12-13)

- mkdir's function contracts were removed. Every utility is judged the same way, by its regression cases only, and every `coreutils/<utility>/` holds just `gnu/`, `lineage/` and `testcases/`. GNU mkdir passes all visible and held-out cases at every checkpoint without them.

## Benchmark (`coreutils/`)

- Five utilities: cp, mv, mkdir, sort, grep, each in C, Rust and Python (60 checkpoint prompts).
- Oracle: GNU Coreutils 9.11 and GNU grep 3.12, frozen on Linux arm64 (2026-12-16; earlier on x86_64, with identical expected results). Each public case has one held-out twin; `casekit isolation` checks that no held-out value appears in a public case.
- The same frozen cases serve depth mode (`testcases/{visible,hidden}/run`) and lineage mode.
- Lineage never asks a model to reproduce a GNU bug: such cases are tagged `gnu-bug` and excluded. Bugs found in GNU are pinned as strict xfails in the unit tests. Nothing has been reported upstream.
- Each test case runs in its own throwaway container: no network, read-only root, no capabilities after setup, and the oracle and system tools hidden. Details are in `coreutils/docs/benchmark.md`.

## 5G NAS target (`5g/nas/`)

- **(user)** The 5G core target (`5g/5gc/`) is removed: it had prompts written from the specifications, no cases, and flags that were not options of a reference program, so it could not be scoped or registered. `main`'s commit `dd6fc3d1` (`experiments/5g-core/`) stays superseded.
- **(user)** The new target is `5g/nas/` (selectors `c-nas`, `rust-nas`, `py-nas`), with the same layout and pipeline code as `coreutils/`. It is built in the coreutils order: reference, then test cases and function-level unit tests, then prompts written from the visible cases. No provisional prompts.
- **(user)** The program decodes and encodes NAS messages. Ladder: 000 base (decode plain 5GS NAS) → `-e` encode → `-k` security (NIA2/NEA2) → `-E` EPS (TS 24.301), EPS last. The exact options and text form are fixed with the reference driver.
- **(user)** The `common`/`5gs`/`eps` split is the grouping of the unit tests, after Open5GS's `lib/nas/{common,5gs,eps}`.
- **(user)** Dependencies, as the 5G core target had them: the standard library plus libcrypto (for NIA2/NEA2's AES), in all three languages and at every checkpoint. C links `-lcrypto`; Rust reaches it through `extern "C"` declarations the candidate writes, linked with `-l crypto`, with no Cargo dependencies; Python reaches it through `ctypes`. This is an exception to the coreutils standard-library-only rule. The prompts say so in a `nas` Language text (`prompt_variants.LANGUAGE_TEXT_BY_UTILITY`), and the candidate build images provide libcrypto.
- **(user)** Prompts are written from the visible cases only, so the held-out twins use no message or field the visible cases do not; the two that used `5gmm security-mode-reject` are rewritten to a visible message.
- **(user)** The prompts are checked (`tests/unit/test_prompt_coverage.py`) before the selectors are registered: case selection and the prompt checks take any selector with a manifest. Registration, with the boundary probe, stays a separate step. **(user)** The judge runtime came with the prompts, because case selection reads it.
- **(user)** nas candidates run in the coreutils case sandbox (the coreutils oracle image), which holds no nas reference; the `nas-oracle` image is for freezing and validation only.
- **(user)** Depth mode for nas accepts a rewritten function only if the function-level unit tests also pass on the spliced tree. Coreutils depth acceptance is not changed here. Default: the visible unit set counts for acceptance and the hidden set runs after it, as for the cases.
- Reference: pinned Open5GS `lib/nas` with a controller-side driver whose options are the flags (as GNU's are for coreutils); tshark cross-checks decoding. Each case runs in one container with no network, as for coreutils.
- The judge runtime (`testcases/harness/{engine,runner,props,config}.py`) is sort's, cut to stdin cases: one pipe run per case, exit status, stdout and stderr compared byte for byte, the same report. libcrypto is linked through the manifests' `link_libraries` (`docker_benchmark_worker.build_command`); the coreutils images already hold it. `prompt_inventory` templates line numbers and octets (`line %d`, `0x%02x`) and requires every message and field name of the accepted lines in the prompt.
- **(user)** The judge is calibrated as for coreutils, by judging the reference as a candidate: a static build of the nas driver (Open5GS and talloc linked in), because the reference's shared libraries are not in the case sandbox. Build: `meson setup --buildtype=debugoptimized --default-library=static -Dprefer_static=true` in the `nas-oracle` image (`5g/docs/benchmark.md`, "Calibration").
- Steps and their reviews: `docs/NEXT_STEPS.md`, "5G NAS".

## Caching

- One cache in `runs/cache`. Depth mode caches call graphs and test results. Both modes can record model responses and replay them (`record`, `auto`, `replay`).
- After changing the pipeline, replay with `--replay` (matches by call number). Exact matching misses as soon as any command output differs.

## Results so far (Apple Silicon, `qwen3-coder-next`, temperature 0.7)

- With the same prompt, cp checkpoint 000 reached 106, 106 and 125/137 in three runs. Variation between runs is large; one run decides nothing.
- **A/B test, 2026-12-12: negative.** Patching only cp's C 000 prompt (exact messages plus a few rules) gave 121/137, against 125 unpatched, on both visible and held-out. All three parts of the agreed success rule failed. One regression was caused by the patch, a too-broad duplicate-source rule. Six came from a test/prompt contradiction about sparse files, which the minimal prompts now resolve.
- Earlier runs scored the old prompts, which contradicted about 40% of the visible cp cases. They are not comparable with anything run on the current prompts. A new baseline is needed.

## Known issues

- Two broken sessions came from the agent misreading command output: mini-swe-agent shows it as JSON, so `'` appears as `'` and `\n` gets escaped. The model then "fixed" escape codes in a correct file. Not changed: switching to plain-text output would change what the model sees.
- The agent step limit is 600 (`agent.step_limit`).
- The grep oracle's PCRE2 comes from its base image and is not pinned.
