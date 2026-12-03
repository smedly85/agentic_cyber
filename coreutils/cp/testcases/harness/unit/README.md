# Unit tests for GNU cp's functions

Function-level tests for the GNU coreutils 9.11 cp in `../../../gnu/`. Every function in cp's six
translation units (and the `system.h`/`selinux.h`/`ioblksize.h` helpers they use) is tested
directly: return values, `errno`, filesystem effects, output, global state, and its exact
signature (a `SIGNATURE(...)` static assertion, so a rewrite that changes a signature no
longer compiles).

## Layout

This directory (`coreutils/cp/testcases/harness/unit/`) holds the build: `Makefile`,
`unit.h`, the `test_*.h` helpers and `coverage.py`. The tests themselves are the
`test_*.c` files in `../../visible/unit/` and, when it exists, `../../hidden/unit/`;
both sets share this directory's helpers. `make test` builds every set; `SET=visible`
or `SET=hidden` selects one. `PROJECT` defaults to `../../../gnu` (`coreutils/cp/gnu/`).

## Running

The tests build with the toolchain in the `agent-c` image (clang 21, the same as `../../../gnu`'s
prebuilt gnulib). From the repository root:

```bash
docker build -f docker/Dockerfile --target agent-c -t agent-c src      # once

U=coreutils/cp
docker run --rm --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD/$U:/d" -w /d/testcases/harness/unit agent-c \
  make test                                  # every test file
docker run --rm --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD/$U:/d" -w /d/testcases/harness/unit agent-c \
  make test T='test_copy-file-data_*.c'      # one area
docker run --rm --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD/$U:/d" -w /d/testcases/harness/unit agent-c \
  make coverage                              # per-function line coverage
```

`/tmp` is a tmpfs (`--tmpfs`) so sparse-file and hole tests see the same filesystem
everywhere. Run as a normal user (`--user`), as shown: several tests check permission-denied behaviour,
which root bypasses; those SKIP as root. `coreutils/run-tests cp unit` runs a user pass
and a root pass (2026-12-02: user 1154 pass, 8 xfail, 0 skip; root 1061 pass, 8 xfail, 93
skip; skipped in both 0). Against another cp tree, such as a depth-mode rewrite, pass
`PROJECT=<dir>` (mount it into the container).

Output is one line per test, `PASS`, `FAIL`, `XFAIL` (a documented GNU bug: an expected
failure only when `PROJECT` is this utility's own `gnu/` tree, where it is strict and an
unexpected pass fails; against any other tree it is an ordinary test that must pass, and a
failure is reported as `FAIL` with the bug it must not reproduce), or `SKIP` (cannot run here), then a summary per file. `make test`
exits non-zero if anything fails.

## Writing tests

- `test_<tu>_<topic>.c`, where `<tu>` is `cp`, `copy`, `copy-file-data`, `cp-hash`,
  `force-link` or `selinux`. The file `#include`s `<tu>.c` (static functions are then in
  scope) and then `unit.h`; the Makefile links every other cp object and gnulib. For cp.c,
  wrap the include in `#define main cp_main` / `#undef main`.
- `SIGNATURE(fn, ret, params...)` once per function the file tests.
- `TEST(name) { ... }` runs in its own forked process and fresh temporary directory (its
  working directory). Assertions: `CHECK`, `CHECK_INT`, `CHECK_STR`, `CHECK_ERRNO`,
  `CHECK_EXITS(status, stmt)` for functions that exit; helpers `write_file`, `read_file`,
  `exists`, `file_mode`, `make_dir`, `set_stdin`, `capture`.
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
