# Unit tests for GNU cp's functions

Function-level tests for the GNU cp in `coreutils/cp/gnu/`. Every function in cp's six
translation units (and the `system.h`, `selinux.h`, `ioblksize.h` helpers they use) is tested
directly: return values, `errno`, filesystem effects, output, global state and its exact
signature, so a rewrite that changes a signature no longer compiles.

This directory holds the build (`Makefile`, `unit.h`, `test_*.h` helpers, `coverage.py`). The
tests are the `test_*.c` files in `../../visible/unit/`. This page is also the reference for
writing tests; the other utilities' unit READMEs link here.

## Running

From the repository root:

```bash
coreutils/run-tests cp unit                          # every test
coreutils/run-tests cp unit T='test_copy-file-data_*.c'   # one area
coreutils/run-tests cp coverage                      # with per-function line coverage
coreutils/run-tests cp unit --project DIR            # against another cp tree (a depth rewrite)
```

The tests build in the `agent-c` image, on a tmpfs `/tmp`, and run twice: as a normal user
(with a supplementary group) and as root. A test may skip in one pass but not both, and may
not fail in either. Each test prints `PASS`, `FAIL`, `XFAIL` or `SKIP`.

## GNU bugs (8 strict xfails)

- `sparse_copy` returns 0 instead of -1 when creating a hole fails, so `copy_file_data`
  reports success after "error deallocating" (`copy-file-data.c:238`; 3 tests).
- After the input shrinks mid-copy, `lseek_copy` computes a wrong hole size: -4096 instead of
  0, and with `--sparse=always` it loses a leading hole (2 tests).
- `--keep-directory-symlink` is ignored with plain `-R` (`copy.c`).
- `mv --exchange` with a missing destination reports "Unknown error -1" (`copy_internal`).
- `--help` hyperlink anchors don't stop at a TAB (`system.h` `oputs_`).

## Writing tests

- Name files `test_<tu>_<topic>.c`, where `<tu>` is the translation unit (`cp`, `copy`,
  `copy-file-data`, `cp-hash`, `force-link`, `selinux`). The file `#include`s `<tu>.c`, so
  its static functions are in scope, and then `unit.h`. For the file holding `main`, wrap the
  include in `#define main cp_main` / `#undef main`.
- Declare `SIGNATURE(fn, ret, params...)` once for each function tested.
- `TEST(name) { ... }` runs in its own process and a fresh temporary directory.
  - Assertions: `CHECK`, `CHECK_INT`, `CHECK_STR`, `CHECK_ERRNO`, and
    `CHECK_EXITS(status, stmt)` for functions that exit.
  - Helpers: `write_file`, `read_file`, `exists`, `file_mode`, `make_dir`, `set_stdin`,
    `capture`.
- **GNU bugs.** `TEST_XFAIL(name, "reason")` asserts the *correct* behaviour.
  - Against the utility's own `gnu/` tree it is a strict expected failure: an unexpected
    pass fails.
  - Against any other tree it is an ordinary test, so a rewrite must not reproduce the bug.
  - To pin GNU's buggy behaviour without binding other trees, use one of:
    `TEST_GNU_PIN(name, "xfail_test")`, `GNU_BUG(gnu_value, correct_value)`, or
    `if (UNIT_IS_GNU)`.
- **Skipping.** `SKIP("reason")` skips a test. A test that needs a normal user starts with
  `if (geteuid () == 0) SKIP ("...")`.
- **Names.** Test names must be unique within a binary.
