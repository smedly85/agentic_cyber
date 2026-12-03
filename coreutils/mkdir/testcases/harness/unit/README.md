# Unit tests for GNU mkdir's functions

Function-level tests for the GNU coreutils 9.11 mkdir in `../../../gnu/`. mkdir's behaviour is
split between its own translation units in `../../../gnu/src/` and the gnulib modules vendored as
source in `../../../gnu/lib/`; every function in all of them (and the `system.h`, `selinux.h`,
`savewd.h` and `smack.h` inline helpers they use) is tested directly: return values,
`errno`, filesystem effects (existence, type, mode bits including setuid/setgid/sticky,
ownership, working directory), output, global state, and its exact signature (a
`SIGNATURE(...)` static assertion, so a rewrite that changes a signature no longer compiles).

| `<tu>` | source | functions |
|---|---|---|
| `mkdir` | `src/mkdir.c` | `usage`, `announce_mkdir`, `make_ancestor`, `process_dir`, `main` (as `mkdir_main`); `system.h`: `oputs_`, `emit_mandatory_arg_note`, `emit_ancillary_info` |
| `prog-fprintf` | `src/prog-fprintf.c` | `prog_fprintf` |
| `selinux` | `src/selinux.c` (empty in this build) | stubs: `ignorable_ctx_err`, `restorecon`, `defaultcon` (`selinux.h`), `is_smack_enabled`, `smack_set_label_for_self`, `smack_new_label_from_self` (`lib/smack.h`), `setfscreatecon` (`lib/selinux/selinux.h`) |
| `mkdir-p` | `lib/mkdir-p.c` | `make_dir_parents` |
| `mkancesdirs` | `lib/mkancesdirs.c` | `mkancesdirs` |
| `savewd` | `lib/savewd.c` | `savewd_save`, `savewd_chdir`, `savewd_restore`, `savewd_finish`, `savewd_delegating`, `savewd_process_files`; `savewd.h`: `savewd_init`, `savewd_errno` |
| `dirchownmod` | `lib/dirchownmod.c` | `dirchownmod` |
| `modechange` | `lib/modechange.c` | `octal_to_mode`, `make_node_op_equals`, `mode_compile`, `mode_create_from_ref`, `mode_adjust` |

## Layout

This directory (`coreutils/mkdir/testcases/harness/unit/`) holds the build: `Makefile`,
`unit.h`, the `test_*.h` helpers and `coverage.py`. The tests themselves are the
`test_*.c` files in `../../visible/unit/` and, when it exists, `../../hidden/unit/`;
both sets share this directory's helpers. `make test` builds every set; `SET=visible`
or `SET=hidden` selects one. `PROJECT` defaults to `../../../gnu` (`coreutils/mkdir/gnu/`).

## Running

Shortest path, from the repository root (wraps the Docker commands below, prints a summary
and exits non-zero on failure):

```bash
coreutils/run-tests mkdir unit                         # every test file
coreutils/run-tests mkdir unit T='test_savewd_*.c'     # one area
coreutils/run-tests mkdir coverage                     # per-function line coverage
coreutils/run-tests mkdir unit --project DIR           # against another mkdir tree
coreutils/run-tests mkdir unit --root                  # only the root pass (--user: only the user pass)
coreutils/run-tests mkdir unit --set hidden            # one set (visible, hidden, all)
```

`unit` and `coverage` run each test twice in one container, as the calling user (with a
supplementary group) and then as root; a test may SKIP in one pass, never in both, and
must not FAIL in either. Both passes, both sets, 2026-12-02: user 944 pass, 6 xfail, 10
skip (they need root); root 828 pass, 6 xfail, 126 skip (permission denials); skipped in
both: 0. Coverage counts both passes. Earlier single-pass figures: per set
480 tests in 35 files, 472 pass, 0 fail, 3 strict xfail, 5 skip (they need root to change
ownership); both sets 960 tests in 70 files, 944 pass, 6 xfail, 10 skip. Without a
supplementary group (`--no-group`) one more test per set skips. As root (visible set, earlier
run) 414 pass, 3 xfail, 63 skip. `make coverage`: 31/31 functions executed, 657/660 lines,
for each set alone and for both.

## Hidden duals

`../../hidden/unit/` holds one dual per visible file, named `<visible stem>_hidden.c`
(the Makefile rejects a file name present in both sets). A dual has the same test names,
in the same order, with the same `TEST_XFAIL` markers, and checks the same behaviour with
other names, modes, umasks, errnos and expected values. Where the behaviour leaves no room
(a fixed GNU string, a boundary such as pid 1 or the digit '8'), the dual keeps the value
and varies the rest. Both sets kill the same GNU mutants: main area 169/175, `mkdir-p`/
`mkancesdirs`/`savewd`/`dirchownmod` 333/369, `modechange` 371/418 (each set alone).

The tests build with the toolchain in the `agent-c` image (clang 21, the same as `../../../gnu`'s
prebuilt gnulib). From the repository root:

```bash
docker build -f docker/Dockerfile --target agent-c -t agent-c src      # once

U=coreutils/mkdir
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/$U:/d:ro" -w /d/testcases/harness/unit agent-c make test                       # every test file
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/$U:/d:ro" -w /d/testcases/harness/unit agent-c make test T='test_savewd_*.c'   # one area
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/$U:/d:ro" -w /d/testcases/harness/unit agent-c make coverage                   # per-function line coverage
```

Builds go to `OUT` (default `/tmp/mkdir-unit-build`, on the container's tmpfs), so the
source tree can be mounted read-only. Run as a normal user (`--user`), as shown: several
tests check permission-denied behaviour, which root bypasses; tests that need privileges
(e.g. a real `chown` to another user) `SKIP`. Against another mkdir tree, such as a
depth-mode rewrite, pass `PROJECT=<dir>` (mount it into the container); it must have the
same `src/`/`lib/` layout.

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
  gnulib and `libver.a`. For mkdir.c, wrap the include in `#define main mkdir_main` /
  `#undef main`. Several files per TU are fine.
- Shared helpers go in a header `test_<area>_util.h` (static functions only); every
  `test_*.h` is a dependency of every test binary.
- `SIGNATURE(fn, ret, params...)` once per function the file tests.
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
