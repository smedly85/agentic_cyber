# Unit tests for GNU mv's functions

Function-level tests for the GNU coreutils 9.11 mv in `../../../gnu/`. Every function in mv's
seven translation units (and the `system.h`/`selinux.h`/`ioblksize.h` helpers they use) is
tested directly: return values, `errno`, filesystem effects, output, global state, and its
exact signature (a `SIGNATURE(...)` static assertion, so a rewrite that changes a signature
no longer compiles).

| `<tu>` | source | functions |
|---|---|---|
| `mv` | `src/mv.c` | `rm_option_init`, `cp_option_init`, `do_move`, `usage`, `main` (as `mv_main`); `system.h`: `oputs_`, `emit_mandatory_arg_note`, `emit_update_parameters_note`, `emit_backup_suffix_note`, `emit_ancillary_info` |
| `remove` | `src/remove.c` | `cache_fstatat`, `cache_stat_init`, `write_protected_non_symlink`, `get_dir_status`, `prompt`, `nonexistent_file_errno`, `ignorable_missing`, `fts_skip_tree`, `mark_ancestor_dirs`, `excise`, `rm_fts`, `rm`; `system.h`: `dot_or_dotdot`, `readdir_ignoring_dot_and_dotdot`, `directory_status` |
| `copy` | `src/copy.c` | the 37 copy-layer functions (`copy`, `copy_internal`, `copy_dir`, `copy_reg`, `abandon_move`, `same_file_ok`, `overwrite_ok`, `create_hard_link`, `source_is_dst_backup`, ...; see `test_copy_smoke.c`); `selinux.h` stubs `ignorable_ctx_err`, `restorecon`, `defaultcon`; `system.h`: `dot_or_dotdot` |
| `copy-file-data` | `src/copy-file-data.c` | `punch_hole`, `create_hole`, `is_CLONENOTSUP`, `sparse_copy`, `write_zeros`, `lseek_copy`, `infer_scantype`, `copy_file_data`; `system.h`: `is_ENOTSUP`, `is_nul`; `ioblksize.h`: `io_blksize` |
| `cp-hash` | `src/cp-hash.c` | `src_to_dest_hash`, `src_to_dest_compare`, `src_to_dest_free`, `forget_created`, `src_to_dest_lookup`, `remember_copied`, `hash_init` |
| `force-link` | `src/force-link.c` | `samedir_template`, `try_link`, `force_linkat`, `try_symlink`, `force_symlinkat` |
| `selinux` | `src/selinux.c` (empty in this build) | `selinux.h` stubs: `ignorable_ctx_err`, `restorecon`, `defaultcon` |

## The copy layer is shared with cp

`copy.c`, `copy-file-data.c`, `cp-hash.c`, `force-link.c` and `selinux.c` (and their
headers) are byte-identical to the files in `coreutils/cp/gnu/src/`, and cp's unit
tests in `coreutils/cp/testcases/visible/unit/` already test every function in them, including
mv's use of `copy()` (`test_copy_core_move.c`). Those tests are not duplicated here:
`make shared` compiles each of cp's `test_{copy,copy-file-data,cp-hash,force-link,selinux}_*.c`
unchanged (with cp's `unit.h` and helper headers) against this tree's sources (`PROJECT`)
and links it with **mv's** objects (`mv.o`, `remove.o`, ...) instead of cp's. Passing
them shows the shared files behave identically inside mv, and a depth rewrite of mv's copy
layer is held to the same 961 tests. mv's own tests (`../../visible/unit/`) then cover what cp's do
not: `mv.c`, `remove.c`, and the move-mode paths of the copy layer as mv drives them
(`test_copy_<topic>.c` files here: rename, `renameat2` `RENAME_NOREPLACE`/`RENAME_EXCHANGE`,
the cross-device fallback to copy + remove, backups on move, `-n`/`-u`/`-f`/`-i`, a
directory into itself, hard-link and same-file checks).

`make shared` needs cp's unit directory at `CP_UNIT` (default `../../../../cp/testcases/visible/unit` and `hidden/unit`, with cp's helpers from `CP_HELPERS`,
i.e. mount `coreutils/`, not just `coreutils/mv`). `make coverage` merges the shared
tests into the report when `CP_UNIT` exists and skips them otherwise, or when `T=` selects
files (the report then shows that area's tests alone).

## Layout

This directory (`coreutils/mv/testcases/harness/unit/`) holds the build: `Makefile`,
`unit.h`, the `test_*.h` helpers and `coverage.py`. The tests themselves are the
`test_*.c` files in `../../visible/unit/` and, when it exists, `../../hidden/unit/`;
both sets share this directory's helpers. `make test` builds every set; `SET=visible`
or `SET=hidden` selects one. `PROJECT` defaults to `../../../gnu` (`coreutils/mv/gnu/`).

## Running

Shortest path, from the repository root (wraps the Docker commands below, prints a summary
and exits non-zero on failure). It mounts all of `coreutils/` read-only, so `unit` runs
`make test` and then `make shared` (cp's copy-layer tests), and `coverage` merges both; it
also gives the container user a supplementary group (`RUN_TESTS_GROUP`, `--no-group` to
drop it), so the three group-ownership tests run instead of skipping:

```bash
coreutils/run-tests mv unit                          # every test file, then make shared
coreutils/run-tests mv unit T='test_remove_*.c'      # one area (T= skips the shared tests)
coreutils/run-tests mv unit --no-shared              # mv's own tests only
coreutils/run-tests mv unit --root                   # only the root pass (--user: only the user pass)
coreutils/run-tests mv coverage                      # per-function line coverage (both;
                                                     # with T= only the matching files)
coreutils/run-tests mv unit --project DIR            # against another mv tree
```

The tests build with the toolchain in the `agent-c` image (clang 21, the same as `../../../gnu`'s
prebuilt gnulib). From the repository root:

```bash
docker build -f docker/Dockerfile --target agent-c -t agent-c src      # once

D='docker run --rm --network none --tmpfs /tmp:exec,size=2g -e HOME=/tmp'
U="--user $(id -u):$(id -g) -v $PWD/coreutils:/c:ro -w /c/mv/testcases/harness/unit"
$D $U agent-c make test                        # every test file of mv
$D $U agent-c make test T='test_remove_*.c'    # one area
$D $U agent-c make shared                      # cp's copy-layer tests on mv's tree
$D $U agent-c make coverage                    # both, with per-function line coverage
```

Builds go to `OUT` (default `/tmp/mv-unit-build`, on the container's tmpfs; the shared
tests under `$OUT/shared`), so the source can be mounted read-only. `/tmp` is a tmpfs so
sparse-file and hole tests see the same filesystem everywhere. Run as a normal user
(`--user`), as shown: several tests check permission-denied behaviour, which root
bypasses; tests that need privileges `SKIP`. Against another mv tree, such as a depth-mode
rewrite, pass `PROJECT=<dir>` (mount it into the container); it must have the same
`src/`/`lib/` layout. `-j8` builds in parallel.

Output is one line per test, `PASS`, `FAIL`, `XFAIL` (a documented GNU bug: an expected
failure only when `PROJECT` is this utility's own `gnu/` tree, where it is strict and an
unexpected pass fails; against any other tree it is an ordinary test that must pass, and a
failure is reported as `FAIL` with the bug it must not reproduce), or `SKIP` (cannot run here), then a summary per file. `make test`
exits non-zero if anything fails or if a test file's name does not start with a known
`test_<tu>_`.

Current result (GNU 9.11, `agent-c`, normal user with a supplementary group, identical over
two runs): `make test` 611 tests in 22 files, 600 pass, 0 fail, 10 strict xfail, 1 skip
(`wpns_as_root_is_always_zero` needs root). Without a supplementary group 597 pass and 4
skip. By area:

| Area | Files | Tests | Pass | Xfail | Skip |
|---|---|---|---|---|---|
| `mv.c` and its `system.h` help helpers (`test_mv_*.c`) | 6 | 169 | 166 | 3 | 0 |
| `remove.c` and its `system.h` helpers (`test_remove_*.c`) | 6 | 186 | 181 | 4 | 1 |
| move-mode copy layer (`test_copy_move*.c`) | 3 | 249 | 246 | 3 | 0 |
| smoke (`SIGNATURE` of all 88 functions, one file per TU) | 7 | 7 | 7 | 0 | 0 |

`make shared` 961 tests in 34 files, 954 pass, 0 fail, 7 strict xfail (the copy-layer bugs
documented in cp's tests), 0 skip (1 skip without a supplementary group). `make coverage`
(both): 1572 tests, 88/88 functions executed, 2039/2062 lines. The missed lines are
unreachable or compiled out in this build: `remove.c:247` (`prompt`), `copy_internal` 3,
`copy_reg` 7 and `same_file_ok` 2 lines (xattr/ACL, `fclonefileat` and impossible default
cases), `copy_debug_string`/`copy_debug_sparse_string` 2 each (default cases), and
`system.h` `is_nul` 6 (dead code: `word` is `unsigned char`). `coreutils/run-tests mv unit` runs `make test` and `make shared`
twice, as the user and then as root (2026-12-02): `make test` user 600 pass, 10 xfail, 1
skip; root 515 pass, 8 xfail, 88 skip (permission and terminal tests skip); `make shared`
user 954 pass, 7 xfail, 0 skip; root 871 pass, 7 xfail, 83 skip (cp's tests that need a
normal user now SKIP as root); skipped in both passes: 0.

The 10 strict xfails are real GNU 9.11 bugs, each paired with a GNU-only pin of the current
behaviour (`TEST_GNU_PIN`, or `GNU_BUG` for one value), which never binds another tree:

- `flag_strip_trailing_slashes_two_operands` (`mv.c:477-480`, `517-519`): with two operands
  main renames the unstripped operands first and copy() reuses that errno, so
  `mv --strip-trailing-slashes l/ x` fails with "Not a directory".
- `flag_exchange_missing_destination`, `mvr_exchange_missing_dest` (`copy.c:1755-1756`,
  `2239`): `mv --exchange a b` with `b` missing reports "Unknown error -1".
- `mvr_backup_then_rename_fails_restores_dest` (`copy.c:2225-2262`): when the final rename
  fails after `--backup` renamed the destination aside, the backup is not restored.
- `mvr_backup_numbered_unreadable_dir_loops` (gnulib `backupfile.c`, prebuilt): `--backup=numbered`
  in an unreadable directory whose guessed `F.~1~` exists loops forever.
- `oputs_tab_separated_description` (`system.h:634`): the help anchor does not stop at TAB.
- `rm_traversal_error_keeps_processing_next_argument`, `rm_fts_cycle_skip_keeps_next_entry`,
  `rm_fts_traversal_error_skip_keeps_next_entry` (`remove.c:577`, `585`): `fts_skip_tree`
  on an `FTS_DC`/`FTS_ERR` entry swallows the next entry.
- `rm_interactive_declined_file_keeps_parents` (`remove.c:570-571`): a declined
  non-directory does not mark its ancestors (rm -i only; mv uses `RMI_NEVER`).

## Writing tests

- `test_<tu>_<topic>.c`, where `<tu>` is one of the names in the table. The file
  `#include`s `<tu>.c` (static functions are then in scope) and then `unit.h`; the
  Makefile links every other mv object, gnulib and `libver.a`. For mv.c, wrap the include
  in `#define main mv_main` / `#undef main`. Several files per TU are fine.
- Shared helpers go in a header `test_<area>_util.h` (static functions only); every
  `test_*.h` is a dependency of every test binary.
- `SIGNATURE(fn, ret, params...)` once per function the file tests (`test_<tu>_smoke.c`
  already asserts every function of its TU).
- `TEST(name) { ... }` runs in its own forked process and fresh temporary directory (its
  working directory). Set `umask` explicitly in tests that depend on it. Assertions:
  `CHECK`, `CHECK_INT`, `CHECK_STR`, `CHECK_ERRNO`, `CHECK_EXITS(status, stmt)` for
  functions that exit; helpers `write_file`, `read_file`, `exists`, `file_mode`,
  `make_dir`, `set_stdin`, `capture`.
- `TEST_XFAIL(name, "reason")` documents a real GNU bug: the test asserts the CORRECT
  behaviour. The Makefile defines `UNIT_REFERENCE_GNU` only when `PROJECT` is this
  utility's own `gnu/` tree (`REFERENCE=gnu`; detected from `PROJECT`, or set
  `REFERENCE=gnu` for a pristine copy mounted elsewhere); then the test is a strict expected
  failure. Against any other tree (`REFERENCE=other`, e.g. a depth rewrite) it must pass:
  a rewrite must not reproduce GNU's bugs.
- A test that pins GNU's actual, buggy behaviour (so the GNU run notices if it changes)
  must never bind another tree: `TEST_GNU_PIN(name, "xfail_test")` for a whole test (not
  run, reported `SKIP (GNU-only: ...)`, against another tree), `GNU_BUG(gnu_value,
  correct_value)` for one expected value, or `if (UNIT_IS_GNU)` around an assertion whose
  correct result is open.
- `SKIP("reason")` inside a test. `coreutils/run-tests <util> unit` runs every test twice
  in one container, as the calling user (with a supplementary group) and then as root, and
  fails if a test FAILs in either pass or SKIPs in both (GNU-only pins aside). A test that
  needs a normal user (a permission denial, which root bypasses) starts with
  `if (geteuid () == 0) SKIP ("...")`; a test that needs root skips otherwise.
- Test names must be unique within one binary (they are C identifiers).
- Do not copy cp's copy-layer tests here (they already run on mv through `make shared`);
  copy-layer tests here are the move-mode cases cp's tests do not reach, as
  `test_copy_<topic>.c`.
