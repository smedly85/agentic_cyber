# Contract tests for mkdir (lineage mode, C)

Black-box, function-level tests of the ten function contracts in
`../../../contracts/` (`contract.h` and one `.md` per contract; the design is in
`../../../contracts/README.md`). They run against two kinds of implementation:

- **GNU, the reference**: the vendored GNU source in `../../../gnu/`, reached
  through the adapter `../../../gnu/contract_gnu.c`. GNU must pass every test
  except the `CONTRACT_TEST_GNU_BUG` ones, which it must fail (strict xfail).
- **A lineage candidate**: the single C11 file `src/c_mkdir/c_mkdir.c` a model
  writes, compiled exactly like the lineage controller compiles it.

The tests live in `../../visible/contract/` and `../../hidden/contract/`
(28 files and 281 tests per set). Every visible test has exactly one hidden
dual with the same name, the same tags and the same behaviour under test, but
other names, modes, umasks, errnos and expected answers.

## Files

| file | role |
|---|---|
| `Makefile` | builds GNU or a candidate plus the selected tests, runs them, writes `$(OUT)/results.json` |
| `contract_unit.h` | fork-per-test runner (`CONTRACT_TEST`, `CONTRACT_TEST_GNU_BUG`, `CHECK_*`), exact-name selection, `--list`, JSON-lines results; knows the contracts only through `contract.h`'s `CONTRACT_LIST` |
| `contract_util.h` | helpers: run `mkdir_main` with captured stdout/stderr (`MK`), file-system probes |
| `contract_fault.h`, `contract_wrap.c` | libc-boundary fault injection: `-Wl,--wrap=` for `mkdir`, `mkdirat`, `chmod`, `fchmod`, `fchmodat`, `lchmod` (a lineage checkpoint whose selected tests use no chmod fault gets them pruned to `mkdir`/`mkdirat`) |
| `contract_map.py` | generates `../../../contracts/map.json` from `contract.h`, the contract docs, `lineage/manifests/c.json` and the `CONTRACT_TEST[_GNU_BUG]` lines (and `contract.h`'s `CONTRACT_LIST`); `--check` fails when either is stale or anything a checkpoint ships exposes later material |
| `contract_header.py` | per-checkpoint generator, from `map.json` alone: `contract.h` (`render_header`, `header --checkpoint N`), contract docs (`render_doc`, `checkpoint_docs`, `doc`), exposure check (`exposure_problems`, `check`) |
| `contract_select.py` | the selection rule (command line for the Makefile, `select_tests()` for the lineage controller) |
| `contract_results.py` | turns the JSON lines into `results.json` (pass, fail, skip, missing, xfail, xpass, not_run, build_failed) |

## Running

Shortest path, from the repository root (Docker, normal user, no network,
tmpfs `/tmp`):

```bash
coreutils/run-tests mkdir contract                                   # GNU, every test, both sets
coreutils/run-tests mkdir contract --checkpoint 001 --set hidden     # GNU, what 001 selects
coreutils/run-tests mkdir contract --candidate "$WORK/src/c_mkdir/c_mkdir.c" --checkpoint 002
coreutils/run-tests mkdir contract T='test_mode_*'                   # some test files only
```

`run-tests` copies `results.json` to
`runs/run-tests/mkdir/contract/results-<gnu|candidate>-<checkpoint>-<set>.json`
and keeps the full log next to it. The same thing without the wrapper:

```bash
H=/r/coreutils/mkdir/testcases/harness/contract
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r:ro" -w $H agent-c make test                         # GNU, CHECKPOINT=all SET=all
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r:ro" -v "$WORK:/w:ro" -w $H agent-c \
  make test CANDIDATE=/w/src/c_mkdir/c_mkdir.c CHECKPOINT=001 SET=visible
```

Make variables: `SET=visible|hidden|all`, `CHECKPOINT=000|001|002|all`
(default `all`), `T='glob'`,
`CANDIDATE=`, `CANDIDATE_CC=` (default `cc`), `PROJECT=` (another GNU tree),
`OUT=` (default `/tmp/mkdir-contract-build/<gnu|candidate-CHECKPOINT>`).
`make list CHECKPOINT=002` prints the selection; `make header CHECKPOINT=001`
prints the header that checkpoint sees; `make map` regenerates
`map.json` (needs a writable checkout; on the host:
`python3 coreutils/mkdir/testcases/harness/contract/contract_map.py --write`).

Exit status: 0 only when every selected test passed, skipped or (GNU only)
failed as an expected GNU bug (xfail). An xpass fails the run.

## How a build works

- **GNU**: the `gnu/` sources are compiled again (clang, `-std=gnu23 -O2`) with
  `-Dmake_dir_parents=gnu_make_dir_parents` and the same for `mkancesdirs`,
  `mode_compile`, `mode_adjust`, so the adapter can define the contracts under
  their real names with neutral signatures. `contract_gnu.c` includes `mkdir.c`
  (whose `main` becomes `mkdir_main`) and links with `libver.a`,
  `libcoreutils.a` and `-Wl,--wrap=error` (to capture the errno that GNU's
  `make_dir_parents` reports). Test programs get `-DCONTRACT_TARGET_GNU`. The
  depth-mode objects are not touched.
- **Candidate**: `cc -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror
  -pedantic -O2 -Dmain=mkdir_main -include $(OUT)/include/contract.h`, the
  header `contract_header.py` generates for `CHECKPOINT` (`all`: the last).
  A contract defined with another signature, or `static`, fails to compile.
  The object is always rebuilt, and the output directory includes the
  checkpoint.
- **Tests**: clang `-std=gnu11 -DCONTRACT_WEAK_REFS` against the full
  `contracts/contract.h`, linked with the implementation, `contract_wrap.o` and
  the `--wrap` flags. Contracts are weak references, so a contract the
  candidate has not defined yet makes its tests `missing` instead of breaking
  the link. The implementation is built first (failure: every test
  `build_failed`); then test programs are built with `make -k`, and a file
  that does not compile makes only its own tests `build_failed`.

The lineage controller does not use this Makefile: `src/harness/contract_tests.py`
sends the checkpoint's selected tests of one set to the Docker worker, which
compiles them with the pinned compiler image's gcc using the same flags
(`tests/unit/test_contract_lineage.py` checks that the two recipes agree). It
must compile the candidate with `contract_header.render_header(cmap, cp)`,
ship that header and `checkpoint_docs(cmap, cp)` (never `contracts/*.md` or
`contract.h` raw), and recognise `CONTRACT_TEST_GNU_BUG` lines when selecting
and pruning.

## Writing tests

- One line per test: `CONTRACT_TEST (name, "contract1,contract2", "flags")`.
  List every contract the test calls; flags are `""`, `-p`, `-m` or `-p,-m`.
  Nothing outside the ladder (`-v`, `-Z`) is tested.
- Assert the CORRECT behaviour the `.md` specifies, also where GNU 9.11
  differs (`../../../contracts/README.md`, "GNU 9.11 deviations"). Such a test
  is declared `CONTRACT_TEST_GNU_BUG (name, "contracts", "flags", "reason")`
  (reason: GNU file:line and what GNU does); its hidden dual is marked the
  same way. With `-DCONTRACT_TARGET_GNU` it is a strict expected failure
  (`xfail`; a pass is `xpass`, a failure); for a candidate it is an ordinary
  test. Do not pin GNU's wrong result in another test.
- Assert only what the contract `.md` promises: return value, errno, file
  system (existence, type, mode bits), umask and working directory, stdout and
  stderr, exit status. Never the number or order of system calls, the file
  descriptors used, or GNU's helpers.
- Fault injection only through `contract_fault.h`. Target an injected `mkdir`
  failure at one name, not a call count. Inject `chmod` failures only where
  every correct design must call chmod: set-user-ID/set-group-ID modes, or a
  mode change on an existing directory.
- Tests that need a normal user (permission denial) SKIP as root; tests that
  need a set-group-ID directory SKIP when `chmod g+s` is refused.
- Add the hidden dual in the same commit, with the same name and tags, then
  run `contract_map.py --write` and `src/harness/contract_tests.py
  render-prompts` (the prompts quote the visible test counts). `make test`
  refuses to run with a stale map.

## Current results (2026-12-02, agent-c, normal user)

Interim, after the contract redesign (ten checkpoint-local contracts) and
before the tests are rewritten for it: GNU, `CHECKPOINT=all SET=all`: 282
pass in the 15 files that call only unchanged contracts (`main`,
`mkancesdirs`, `mode_compile`, `mode_adjust`), 266 `build_failed` in the 9
files written for the old `process_dir`/`make_dir_parents` signatures. The
tests are being rewritten against the new contracts.
