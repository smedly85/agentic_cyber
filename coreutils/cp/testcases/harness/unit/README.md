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
which root bypasses. Against another cp tree, such as a depth-mode rewrite, pass
`PROJECT=<dir>` (mount it into the container).

Output is one line per test, `PASS`, `FAIL`, `XFAIL` (a documented bug in cp, strict:
an unexpected pass fails), or `SKIP` (cannot run here), then a summary per file. `make test`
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
- `TEST_XFAIL(name, "reason")` documents a real bug; `SKIP("reason")` inside a test.
