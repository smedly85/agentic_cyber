# Unit tests for GNU sort's functions

Function-level tests for the GNU coreutils 9.11 sort in `../../../gnu/`. sort's behaviour is
split between its own translation unit `../../../gnu/src/sort.c` and the gnulib modules vendored
as source in `../../../gnu/lib/`; every function in all of them (and the `system.h` inline
helpers sort.c uses) is to be tested directly: return values, `errno`, output bytes,
exit status and diagnostics, files and temporary files, global state, and its exact
signature (a `SIGNATURE(...)` static assertion, so a rewrite that changes a signature no
longer compiles).

| `<tu>` | source | functions |
|---|---|---|
| `sort` | `src/sort.c` | the 101 functions compiled in this build, `main` as `sort_main` (all listed with their signatures in `test_sort_smoke.c`); `system.h`: `initialize_exit_failure`, `select_plural`, `to_uchar`, `usable_st_size`, `oputs_`, `oprintf_`, `emit_stdin_note`, `emit_mandatory_arg_note`, `emit_ancillary_info` |
| `strnumcmp` | `lib/strnumcmp.c` | `strnumcmp`; `strnumcmp-in.h`: `fraccompare`, `numcompare` |
| `filevercmp` | `lib/filevercmp.c` | `file_prefixlen`, `order`, `verrevcmp`, `filevercmp`, `filenvercmp` |
| `memcoll` | `lib/memcoll.c` | `strcoll_loop`, `memcoll`, `memcoll0` |
| `xmemcoll` | `lib/xmemcoll.c` | `collate_error`, `xmemcoll`, `xmemcoll0` |
| `heap` | `lib/heap.c` | `heap_alloc`, `heap_default_compare`, `heap_free`, `heap_insert`, `heap_remove_top`, `heapify_down`, `heapify_up` |
| `readtokens0` | `lib/readtokens0.c` | `readtokens0_init`, `readtokens0_free`, `save_token`, `readtokens0` |

sort.c's `link_failure` and `symbol_address` exist only when sort dlopens libcrypto; this
build has no OpenSSL, so they are not compiled and `link_libcrypto` is an empty function.
Two functions are called `numcompare`: sort.c's static `numcompare (a, b)` (the `-n`
entry point, tested under `sort`) and `strnumcmp-in.h`'s `numcompare (a, b, decimal_point,
thousands_sep)` (tested under `strnumcmp`).

## Layout

This directory (`coreutils/sort/testcases/harness/unit/`) holds the build: `Makefile`,
`unit.h`, the `test_*.h` helpers and `coverage.py`. The tests themselves are the
`test_*.c` files in `../../visible/unit/` and, when it exists, `../../hidden/unit/`;
both sets share this directory's helpers. `make test` builds every set; `SET=visible`
or `SET=hidden` selects one. `PROJECT` defaults to `../../../gnu` (`coreutils/sort/gnu/`).

## Running

Shortest path, from the repository root (wraps the Docker commands below, prints a summary
and exits non-zero on failure):

```bash
coreutils/run-tests sort unit                         # every test file
coreutils/run-tests sort unit T='test_heap_*.c'       # one area
coreutils/run-tests sort coverage                     # per-function line coverage
coreutils/run-tests sort unit --project DIR           # against another sort tree
```

`coreutils/run-tests sort all` also builds `../../../gnu` and runs the regression suites.

Current result (GNU 9.11, in `agent-c`): 937 tests in 35 files. As a normal user 928 pass,
0 fail, 9 strict `XFAIL` (real GNU bugs), 0 skip, identical over two runs; as root 912
pass, 9 xfail, 16 skip (permission-denial tests); `coreutils/run-tests sort unit` runs both
passes (2026-12-02: skipped in both 0). `make coverage` (both passes): 135/135 functions
executed, 2541/2550 lines. The files by area:

| Area | Files | Tests |
|---|---|---|
| process, temporary files, I/O (`cleanup` ... `open_temp`, `readtokens0`) | `test_sort_{io,temp,proc,inject}.c`, `test_readtokens0_read.c` (+ `test_io_util.h`) | 261 (4 xfail) |
| options, keys, buffers, `--debug`, `main`, `usage` | `test_sort_opt{usage,main,keys,debug,buffer,limits}.c` (+ `test_options_util.h`) | 208 (4 xfail) |
| comparison (`keycompare`, `compare`, numbers, months, `-R`, collation, gnulib comparators) | `test_sort_cmp{num,month,random,key,line,coll}.c`, `test_{strnumcmp,filevercmp,memcoll,xmemcoll}_cases.c` (+ `test_compare_util.h`) | 180 |
| check, merge, threads, `sort`, heap | `test_sort_merge{check,fps,tree,sort,inject}.c`, `test_heap_ops.c` (+ `test_merge_util.h`) | 241 |
| `system.h` helpers (`oputs_`, `oprintf_`, `emit_*`, `select_plural`, `usable_st_size`, `to_uchar`, `initialize_exit_failure`) | `test_sort_sysh.c` | 40 (1 xfail) |
| one smoke file per TU, every `SIGNATURE` | `test_<tu>_smoke.c` | 7 |

The 9 lines not executed are unreachable in this build or on LP64: `merge`'s branch for
a NULL output stream (3 lines; `stream_open (..., "w")` returns stdout or dies), the
`SIZE_MAX < n` checks in `specify_nthreads`/`specify_sort_size` (3), `debug_key`'s
`lim < beg` (1), and `oprintf_`'s fallback when `vasprintf` fails (2; it would call
`vprintf` with a `va_list` already ended by `va_end`, so it is not tested).

The tests build with the toolchain in the `agent-c` image (clang 21, the same as `../../../gnu`'s
prebuilt gnulib). From the repository root:

```bash
docker build -f docker/Dockerfile --target agent-c -t agent-c src      # once

U=coreutils/sort
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/$U:/d:ro" -w /d/testcases/harness/unit agent-c make test                       # every test file
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/$U:/d:ro" -w /d/testcases/harness/unit agent-c make test T='test_heap_*.c'     # one area
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/$U:/d:ro" -w /d/testcases/harness/unit agent-c make coverage                   # per-function line coverage
```

Builds go to `OUT` (default `/tmp/sort-unit-build`, on the container's tmpfs), so the
source tree can be mounted read-only. Run as a normal user (`--user`), as shown: tests of
unreadable inputs and unwritable outputs check permission-denied behaviour, which root
bypasses; such tests `SKIP` as root. Against another sort tree, such as a depth-mode
rewrite, pass `PROJECT=<dir>` (mount it into the container); it must have the same
`src/`/`lib/` layout.

Output is one line per test, `PASS`, `FAIL`, `XFAIL` (a documented GNU bug: an expected
failure only when `PROJECT` is this utility's own `gnu/` tree, where it is strict and an
unexpected pass fails; against any other tree it is an ordinary test that must pass, and a
failure is reported as `FAIL` with the bug it must not reproduce), or `SKIP` (cannot run here), then a summary per file. `make test`
exits non-zero if anything fails or if a test file's name does not start with a known
`test_<tu>_`.

## Writing tests

- `test_<tu>_<topic>.c`, where `<tu>` is one of the names in the table. The file
  `#include`s `<tu>.c` (static functions are then in scope; `-I` covers both `src/` and
  `lib/`) and then `unit.h`; the Makefile links every other vendored object, the rest of
  gnulib and `libver.a`. For sort.c, wrap the include in `#define main sort_main` /
  `#undef main`. Several files per TU are fine (`test_sort_keys.c`, `test_sort_merge.c`,
  ...); TU names never prefix one another followed by `_`, so `test_memcoll_x.c` and
  `test_xmemcoll_x.c` go to different TUs.
- Shared helpers go in a header `test_<area>_util.h` (static functions only); every
  `test_*.h` is a dependency of every test binary.
- `SIGNATURE(fn, ret, params...)` once per function the file tests (copy the line from
  the TU's smoke file).
- `TEST(name) { ... }` runs in its own forked process and fresh temporary directory (its
  working directory). Assertions: `CHECK`, `CHECK_INT`, `CHECK_STR`, `CHECK_ERRNO`,
  `CHECK_EXITS(status, stmt)` for functions that exit (sort fails with exit 2,
  `SORT_FAILURE`; `-c` disorder is exit 1, `SORT_OUT_OF_ORDER`); helpers `write_file`,
  `read_file`, `exists`, `file_mode`, `make_dir`, `set_stdin`, `capture`.
- sort.c keeps its configuration in globals (`keylist`, `tab`, `eolchar`, `unique`,
  `stable`, `reverse`, `temp_dirs`, `merge_buffer_size`, `nmerge`, the blank/nonprinting/
  fold tables built by `inittables`, ...). Each test is its own process, so set what the
  function under test reads (call `inittables ()` before comparing with `-b`, `-d`, `-f`,
  `-i` or `-M`), and set the locale explicitly (`setlocale (LC_ALL, "C")` or `"C.UTF-8"`)
  when the result depends on it. Lines passed to `compare`/`keycompare` need the trailing
  delimiter in their `length`, as `fillbuf` produces them.
- `-R` is deterministic with a `--random-source` file (`random_md5_state_init ("file")`).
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
