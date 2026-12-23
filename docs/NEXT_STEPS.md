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
4. Prompts: done. C prompts written from the visible cases, Rust and Python generated (`5g/nas/lineage/prompts/`), with manifests and judges; `'5g': ('nas',)` in `BENCHMARK_ROOTS`; case selection and `test_prompt_coverage.py` take unregistered selectors that have a manifest (`linux_utilities_catalog.benchmark_utility`, `laid_out_selectors`); the driver's options in `checkpoint_scope.GNU_OPTIONS`; the judge runtime in `testcases/harness/` (the reference passes every case through it); libcrypto via the manifests' `link_libraries` (no image change); `5g/docs/{benchmark,contract}.md`. The two held-out cases that used `5gmm security-mode-reject` were rewritten to a visible message and refrozen; validation is unchanged.
5. Registration: done. `{c,rust,py}-nas` are in `SELECTORS` (`linux_utilities_catalog.REGISTERED`). The boundary probe gives each later option input it would process (`docker_benchmark.NAS_PROBE_INPUT`); nas has no option outside its ladder, so the gate adds none. The judge is calibrated with a statically linked build of the reference (Open5GS and talloc linked in, only glibc dynamic), judged as the `c-nas` candidate: it passes every visible and held-out case at all four checkpoints through `docker_benchmark.py judge`, and the boundary gate flags it on every later option while a stub that rejects options passes. The bundle ships exactly the judge's selection and spells no later option, and the checkpoint audit is clean for all 12 nas checkpoints after four visible cases named exactly after their message (`identity-request`, `5gmm-status`, `pdu-session-establishment-request`, `-reject`) and their twins were renamed `decode-…` (names only; validation unchanged). `linux_benchmark.py` stays coreutils-only: nas freezes and validates with `casekit.py`. Rust and Python build and run are checked with hand-written smoke candidates (a table of visible answers, with every `-k` MAC recomputed through libcrypto): both pass every visible case and no held-out case at every checkpoint, and the gate passes rejecting stubs (`5g/docs/benchmark.md`, "Calibration"). The first lineage runs come next, as for coreutils (no pilot).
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
- 28 cFS v7.0.1 bugs, pinned as 31 fsw unit-test xfails and listed in
  `cfs/fsw/testcases/harness/unit/README.md`, have not been checked against upstream main or
  reported. The ones most worth reporting: `CFE_PSP_ReadFromCDS` and `CFE_PSP_WriteToCDS`
  (`cfe_psp_memory.c`) check `CDSOffset + NumBytes` in 32 bits, so a sum that wraps around passes
  and the copy runs outside the critical data store; `OS_ObjectIdAllocateNew` (`osapi-idmap.c`)
  deadlocks when an event handler refuses a new object; `TO_LAB_ProcessGroundCommand` does not check
  a command's length; `CFE_TBL_LoadCmd` (`cfe_tbl_task_cmds.c`) never closes the file, so each load
  command uses up a descriptor, and after a file that was too short every later load of that table is
  refused until the load is aborted; `CFE_TBL_DiscardWorkingBuffer` (`cfe_tbl_internal.c`) marks the
  only buffer of a table free after its first load, so the table cannot be dumped.
