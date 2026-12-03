# mkdir function contracts (lineage mode, C)

Lineage mode asks a model to write `c_mkdir` as one C11 file,
`src/c_mkdir/c_mkdir.c`, checkpoint by checkpoint (000 base, 001 `-p`, 002 `-m`;
`lineage/manifests/c.json`). The regression corpus judges the whole program.
Contracts add **function-level** checks without dictating the design: at each
checkpoint the implementation must also define a few named functions with
fixed signatures and fixed observable behaviour, and black-box tests call them.

## Design rules

- **Behaviour, not structure.** A contract says what a function returns, which
  errno it sets, what it does to the file system (modes, umask, working
  directory) and what it writes; never how. GNU's file split, its helpers
  (`savewd_*`, `dirchownmod`, `make_ancestor`, `octal_to_mode`, help
  formatting) and its data structures are not contracted.
- **GNU names, neutral types.** Contracts keep the name and meaning of the GNU
  function they correspond to where one exists, with plain C/POSIX types only:
  no option structs, no gnulib types, no callbacks; the compiled mode is an
  opaque handle (`struct contract_mode_change`) that each implementation
  completes itself and releases with its own `mode_free` (no memory-layout
  rule).
- **Checkpoint-local.** A checkpoint's contracts mention only that
  checkpoint's features. 000 knows no option at all; 001 adds parent creation
  with no mode parameters; 002 adds the mode machinery and mode-taking
  variants. A later checkpoint extends the program by adding contracts (and
  by `main`'s behaviour), never by parameters reserved for later options.
  Introduced contracts stay required, with unchanged signatures and
  behaviour.
- **Nothing outside the ladder.** `-v`, `-Z`, their callbacks and security
  contexts appear nowhere in contract material (checked).
- **Correct, not GNU-exact.** The docs specify correct behaviour (POSIX and
  the GNU manual's documented intent). Where GNU 9.11 deviates, the contract
  states the correct result, the test asserts it and is marked
  `CONTRACT_TEST_GNU_BUG`: a strict expected failure for the GNU reference
  only; every candidate must pass it. See "GNU 9.11 deviations".

## The contracts

| contract | introduced | signature |
|---|---|---|
| `main` | 000 | `int mkdir_main(int argc, char *argv[])` (the program's `main`, compiled with `-Dmain=mkdir_main`) |
| `process_dir` | 000 | `int process_dir(const char *dir)` |
| `mkancesdirs` | 001 | `int mkancesdirs(const char *path)` |
| `make_dir_parents` | 001 | `int make_dir_parents(const char *path)` |
| `process_dir_parents` | 001 | `int process_dir_parents(const char *dir)` |
| `mode_compile` | 002 | `struct contract_mode_change *mode_compile(const char *mode_string)` |
| `mode_free` | 002 | `void mode_free(struct contract_mode_change *changes)` |
| `mode_adjust` | 002 | `mode_t mode_adjust(mode_t oldmode, bool dir, mode_t umask_value, const struct contract_mode_change *changes, mode_t *pmode_bits)` |
| `make_dir_parents_mode` | 002 | `int make_dir_parents_mode(const char *path, mode_t mode, mode_t mode_bits)` |
| `process_dir_mode` | 002 | `int process_dir_mode(const char *dir, bool parents, mode_t mode, mode_t mode_bits)` |

Each has `<name>.md`. [contract.h](contract.h) is the full header and the
single source of the declarations: one block per contract starting
`/* @contract <name> <checkpoint> <symbol>`, then `/* @end-contracts */` and a
generated `CONTRACT_LIST(X)` macro (X-macro over the declared contracts, used
by the test harness instead of naming contracts itself).

## Per-checkpoint material

No checkpoint may see a later contract, option or behaviour.

- **Header.** The bundle and the candidate build get the header generated for
  the checkpoint: the preamble, the blocks of contracts introduced up to it
  and a `CONTRACT_LIST` of exactly those (no later declaration, not even
  behind `#if`). 000: 49 lines (`main`, `process_dir`); 001: 73; 002: 117.
- **Docs.** Only introduced contracts' docs, each rendered for the
  checkpoint. A doc may contain checkpoint fragments,
  `<!-- @checkpoint A-B -->` ... `<!-- @end -->` (included at A..B) or
  `<!-- @checkpoint A -->` ... `<!-- @end -->` (A and later); text outside
  markers is always included. `main.md` uses them for the options and the
  per-operand dispatch.
- **Generator.** `../testcases/harness/contract/contract_header.py` renders
  both from `map.json` alone (`render_header(cmap, cp)`,
  `render_doc(cmap, name, cp)`, `checkpoint_docs(cmap, cp)`; CLI
  `contract_header.py header --checkpoint 001`). `contract_map.py` stores
  everything it needs in `map.json` (`header_source`, `docs`,
  `flag_aliases`, `outside_ladder`, `contracts.*.declaration`).
- **Exposure check.** `contract_header.exposure_problems(cmap, cp, texts)`
  rejects text naming a later contract or symbol, a flag the checkpoint does
  not implement (or its long alias), or `-v`/`--verbose`/`-Z`/`--context`/
  announce/SELinux/SMACK. `contract_map.py --check` (and `make test`) runs it
  on every checkpoint's header and docs and on the harness files shipped at
  every checkpoint (`contract_unit.h`, `contract_util.h`, `contract_fault.h`,
  `contract_wrap.c`). `src/harness/contract_tests.py` runs it again on
  everything it produces for a checkpoint and refuses on any problem: the
  whole prompt (hand-written prose included), the bundled contract.h,
  harness files, pruned visible tests and tests.json, and the judges'
  contract.h and pruned tests of either set.
- **Per-checkpoint fault layer and reasons.** When none of the tests a
  checkpoint selects (in the set being built) arms or counts chmod faults
  (000 and 001), `contract_fault.h` and `contract_wrap.c` are shipped and
  compiled without the chmod family and the tests are linked with
  `--wrap=mkdir,--wrap=mkdirat` only (`contract_tests.prune_fault_layer`).
  GNU source locations (`lib/mkdir-p.c:122-128`) are removed from
  `CONTRACT_TEST_GNU_BUG` reasons in every shipped or judged test
  (`contract_tests.scrub_gnu_locations`); the full reasons stay in the
  repository's test sources.

## GNU 9.11 deviations affecting the ladder

Found by comparing `mkdir [-p] -m MODE d` with `chmod MODE` applied to a fresh
`0777` directory (245 mode/umask combinations, plus 92 in a set-group-ID
parent, `/opt/gnu/bin/mkdir` 9.11 in `agentic-linux-utilities`), and from the
bug lists in `docs/DECISIONS.md`.

1. **Group/other write lost when special bits are involved** (checkpoint 002,
   `-m`, with or without `-p`). `lib/mkdir-p.c:122-128` creates the directory
   without `S_IWGRP|S_IWOTH` whenever `mode` has the sticky bit or `mode_bits`
   selects set-user-ID/set-group-ID, and the later chmod
   (`lib/mkdir-p.c`, condition `((dir_mode ^ mode) | indeterminate) &
   mode_bits`, as in `lib/dirchownmod.c:121`) runs only when a bit selected
   by `mode_bits` differs, so write bits outside `mode_bits` never come back.
   Triggers (any umask): `-m +t`, `a+t`, `o+t`, `+1000`, `+rwxt` (umask with
   g/o write), `u=rwx,+t`, `a+X,+t` give 1755 (correct 1777); `o=t` gives 1750
   (1770); `u-w,+t` 1555 (1577); `u=,+t` 1055 (1077). In a set-group-ID
   parent: `-m g+s` and `u=rwx,g+s` give 2755 (2777), `g+s,o-w` 2755 (2775),
   `+t` and `g+s,+t` 3755 (3777), `u-s` 2755 (2777). Also any umask: `-m -s`
   gives 0755 (0777). Correct (process_dir_mode.md point 3): the
   new directory's permission bits are exactly `mode & 0777`.
2. **Outside the ladder:** `oputs_` (`src/system.h:634`) does not end the
   `--help` option anchor at a TAB. `--help` output is not contracted.

No deviation was found in base or `-p` behaviour. Regression cases whose
frozen answer is deviation 1 are tagged `gnu-bug` (16 public, 13 held-out, e.g.
`modes-sym-t-plus-umask-0000-drops-gw`, `modes-sym-s-minus`,
`modes-setgid-parent-sym-u-minus-s`); `gnu-bug` is in the suite's
`config.json` `excluded_tags`, so no lineage checkpoint (any language) selects
them, while depth mode still runs them (`../testcases/harness/README.md`).

## How an implementation is checked

`../testcases/harness/contract/Makefile` compiles the candidate exactly like
the lineage controller (`cc -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra
-Werror -pedantic -O2`) plus `-Dmain=mkdir_main -include <generated
contract.h for CHECKPOINT>`, so a contract defined with another signature, or
as `static`, fails to compile or link. The object is linked into each test
program; tests reference contracts weakly, so a missing contract makes its
tests `missing`. Test programs are compiled against the full header (a test
file may hold tests of several checkpoints; only the selected ones run), and
with `-DCONTRACT_TARGET_GNU` for the GNU reference.

Tests are black-box: they call the contract functions in a forked child inside
a fresh temporary directory and check return values, errno, the file system,
stdout/stderr and exit status. Fault injection happens only at the libc
boundary (`-Wl,--wrap=mkdir,--wrap=mkdirat,--wrap=chmod,--wrap=fchmod,--wrap=fchmodat,--wrap=lchmod`,
`contract_fault.h`).

## Tags, map and selection

```c
CONTRACT_TEST (name, "contract1,contract2", "flags")
CONTRACT_TEST_GNU_BUG (name, "contract1,contract2", "flags", "reason")
```

on one line each, with every contract the test calls and every command-line
flag whose behaviour it exercises (`""`, `-p`, `-m`). A checkpoint runs a test
when all its contracts are introduced and all its flags implemented by then.
`CONTRACT_TEST_GNU_BUG` asserts the correct behaviour; with
`-DCONTRACT_TARGET_GNU` a failure is `xfail` and a pass `xpass` (a failure:
strict); without it, it is an ordinary test. Every visible test has one hidden
dual with the same name, tags and GNU-bug marking.

`contract_map.py` writes `map.json`: `contracts` (checkpoint, symbol, doc,
declaration), `checkpoints` (implemented_flags, introduces, cumulative
contracts), `tests` (set, file, contracts, flags, `gnu_bug` reason or null,
dual, first_checkpoint), and the generator inputs above. `make test` refuses
a stale map (`make map` regenerates it, also the `CONTRACT_LIST` in
`contract.h`).

## Running

```bash
coreutils/run-tests mkdir contract                                 # GNU, every test, both sets
coreutils/run-tests mkdir contract --checkpoint 001 --set hidden   # GNU, one selection
coreutils/run-tests mkdir contract --candidate "$WORK/src/c_mkdir/c_mkdir.c" --checkpoint 002
python3 coreutils/mkdir/testcases/harness/contract/contract_header.py header --checkpoint 000
```

Docker (normal user, no network), from the repository root:

```bash
H=/r/coreutils/mkdir/testcases/harness/contract
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r:ro" -w $H agent-c make test
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r:ro" -v "$WORK:/w:ro" -w $H agent-c \
  make test CANDIDATE=/w/src/c_mkdir/c_mkdir.c CHECKPOINT=001 SET=visible
```

Statuses: pass, fail, skip, missing, xfail (GNU only), xpass (GNU only, a
failure), build_failed (the implementation, or that test file, did not
compile), not_run.

## What contracts deliberately leave free

- GNU's file split, `savewd`, `dirchownmod`, `make_ancestor`, the option
  struct and the help text are uncontracted; so are the handle's layout and
  allocation.
- No test counts system calls, depends on their order or on which file
  descriptors are open; the one call count checked is that `mode_adjust`
  makes no `mkdir`/`chmod` call at all.
- Intermediate modes while a directory is set up are free; only the final
  mode is specified.
