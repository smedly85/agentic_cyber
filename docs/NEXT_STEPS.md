# Next steps

Open work, picked up later. Decisions and results so far are in `DECISIONS.md`.

## Lineage function contracts: dropped (2026-12-13)

The planned rollout of function contracts to sort, mv, grep and cp is cancelled, and the mkdir pilot was removed (DECISIONS.md, "No function contracts"). Every utility is judged the same way, by its regression cases only. Still open from that list:

- Hidden duals for the white-box unit tests in `testcases/hidden/unit` (done for mkdir only).

## 5G NAS (`5g/nas/`)

Built the coreutils way, in this order; each step ends at a review (DECISIONS.md, "5G NAS target").

1. Reference: done. Open5GS v2.8.0 vendored and verified; the `nas` driver decodes and encodes 5GS and EPS NAS with `-e`, `-k` and `-E` (`5g/nas/open5gs/README.md`); the oracle image `nas-oracle` is pinned in `5g/images.lock.json` and archived like coreutils' images.
2. Cases: done. 98 public cases with 98 held-out twins (`5g/nas/testcases/gen/cases/`), frozen against the pinned reference; isolation passes; `harness/validation.json` records the reference self-pass at every checkpoint, eight broken references detected and the tshark cross-check (`testcases/harness/README.md`).
3. Unit tests: done. 151 tests per set with held-out duals in `5g/nas/testcases/{visible,hidden}/unit/`, grouped common/5gs/eps and reaching every function of `5gs/types.c`, `eps/types.c`, `common/*.c` and `*/conv.c`; 11 strict TEST_XFAILs document reference bugs (`harness/unit/README.md`); run with `5g/run-tests nas unit|coverage`.
4. Prompts from the visible cases; manifests and judges for C, Rust and Python; add `'5g': ('nas',)` to `BENCHMARK_ROOTS`, and let `checkpoint_scope` and `test_prompt_coverage.py` take selectors that have a manifest but are not registered, so the prompts are checked before step 5; the driver's options in `checkpoint_scope.GNU_OPTIONS`; `testcases/harness/config.json`; the `nas` Language text (libcrypto, DECISIONS.md) in `prompt_variants.py`; libcrypto in the C and Rust compiler images and in the case sandbox (the coreutils oracle image); `5g/docs/{benchmark,contract}.md`. First, the two held-out cases that use `5gmm security-mode-reject`, which no visible case uses, are rewritten to a visible message and refrozen.
5. Register `{c,rust,py}-nas` in `SELECTORS` with a boundary probe; the judge runtime in `testcases/harness/` (`engine.py`, `runner.py`, `props.py`, `config.py`); a per-utility oracle path in `linux_benchmark.py`. The first lineage runs come after this, as for coreutils (no pilot).
6. Depth mode for nas: a depth config (as `coreutils/<utility>/gnu/gnu.toml`) with `lib/nas` as the input, and `testcases/{visible,hidden}/run`. Acceptance of a rewritten function also runs the function-level unit tests against the spliced tree: the visible unit set with the visible cases, the hidden unit set with the hidden cases after acceptance, as `run-tests nas unit --project` does now (a TEST_XFAIL must then pass). nas only; coreutils depth acceptance is not changed here.

## Smaller open items

- Redo the diversity analysis (`docs/methodology/experiment_analysis_reference.md`).
- No sanitizer (ASan) target in the unit Makefiles; a few memory-safety mutants are only detectable
  with one.
- The GNU bugs pinned as unit-test xfails (cp 8, mv 10, mkdir 3, sort 9, grep 21; listed in each
  `testcases/harness/unit/README.md`) have not been checked against upstream master or reported.
- Three Open5GS QoS bugs in `lib/nas/5gs/types.c`, pinned as nas unit-test xfails, have not been
  checked against upstream master or reported: `ogs_nas_build_qos_rules` writes every rule by the
  first rule's operation code (a delete after a create gets precedence and QFI octets);
  `ogs_nas_parse_qos_rules` reads a rule whose length runs past the IE from the octets after it
  (an out-of-bounds read); `ogs_nas_parse_qos_flow_descriptions` rejects the averaging window (06H)
  and EPS bearer identity (07H) parameters. No nas case reaches them: the driver keeps QoS IEs as
  bytes. A case that parses QoS IEs would need them excluded, as `gnu-bug` cases are.
