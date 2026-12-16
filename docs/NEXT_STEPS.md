# Next steps

Open work, picked up later. Decisions and results so far are in `DECISIONS.md`.

## Lineage function contracts: dropped (2026-12-13)

The planned rollout of function contracts to sort, mv, grep and cp is cancelled, and the mkdir pilot was removed (DECISIONS.md, "No function contracts"). Every utility is judged the same way, by its regression cases only. Still open from that list:

- Hidden duals for the white-box unit tests in `testcases/hidden/unit` (done for mkdir only).

## 5G core (`5g/`)

The lineage files exist; nothing runs yet (`5g/docs/benchmark.md`, "Status").

- Decide the per-case network isolation exception (`5g/docs/benchmark.md`, "Oracle and test isolation").
- Build and pin the NGAP codec library (`libngapcodec`, bytes ↔ JSON) and the build images for C, Rust and Python.
- Test cases: scenario engine (UERANSIM plus protocol peer), Open5GS config adapter, `5g/5gc/testcases/{gen,visible,hidden,harness}`, freeze, isolation check, validation with mutations and a free5GC cross-check.
- Register `{c,rust,py}-5gc` in `SELECTORS` with a boundary probe and the 5G case runner in `docker_benchmark.py`, then rewrite the prompts from the visible cases.
- Later: a multi-file source tree (needs `run_experiment.sh` seeding, capture and hashing for trees), and NGAP fuzzing of frozen candidates under `exploit_agent/`.

## Smaller open items

- Rerun `linux_benchmark validate` for all five utilities on the native x86_64 machine, so `validation.json` records the current selection (the code already judges it; under Rosetta every case fails).
- `coreutils/images.lock.json` is re-pinned (2026-12-15) to `agentic-linux-utilities:amd64`, the image
  judging ran in; the original freeze and oracle images are lost (see `oracle_distribution.note`).
  Its grep matches the frozen binary, and frozen cp/mv/mkdir binaries survive in
  `agentic-grep-base:30302a69`; no copy of the frozen sort binary remains. An emulated (Rosetta,
  not evidence) per-case freeze of sort with the pinned image's build (2026-12-15) matched 3086 of
  3128 frozen cases byte for byte; the other 42 (21 public/held-out pairs: closed stdin/stdout,
  `RLIMIT_NOFILE`/memory limits, huge `-S`, compress-program spawn) crash or differ because Rosetta
  holds its own descriptors and cannot reserve huge allocations. Still to do: a native x86_64
  `linux_benchmark validate` for sort (those 21 scenarios are what it must confirm; refreeze if any
  differ), re-pin `rust_compiler_image`, and publish both image archives to a registry.
- The live tests in `tests/unit/test_case_sandbox.py` now run instead of skipping. Natively (arm64
  lock) 4 of 8 pass; the other 4 are test-side: `cannot_read_harness_oracle_or_supervisor` predates
  the candidate's own readable `/tmp/candidate-home-*` (commit `d30f7681`), and
  `has_no_network_but_a_normal_proc` counts Docker Desktop's inert tunnel devices (`tunl0`, `gre0`,
  ...) present even under `--network none`. Update both tests.
- No sanitizer (ASan) target in the unit Makefiles; a few memory-safety mutants are only detectable
  with one.
- The GNU bugs found (mkdir 3, sort 6, mv 7, grep 17) have not been checked against upstream master
  or reported.
