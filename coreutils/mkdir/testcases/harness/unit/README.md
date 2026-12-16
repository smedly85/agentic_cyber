# Unit tests for GNU mkdir's functions

Function-level tests for the GNU mkdir in `coreutils/mkdir/gnu/`. They test every function in
mkdir's own files and in the gnulib modules included as source, as for cp:

| `<tu>` | Source |
|---|---|
| `mkdir`, `prog-fprintf`, `selinux` | `src/` (`selinux.c` is empty in this build; its stubs are tested) |
| `mkdir-p`, `mkancesdirs`, `savewd`, `dirchownmod`, `modechange` | `lib/` |

The build is in this directory. The tests are in `../../visible/unit/`, and mkdir also has
hidden duals in `../../hidden/unit/`.

## Hidden duals

Each visible file has a dual, `<stem>_hidden.c`, with the same test names, order and
`TEST_XFAIL` markers. It checks the same behaviour with different names, modes, umasks,
errnos and expected values. Where a value is fixed (a GNU string, a boundary), the dual keeps
it and varies the rest. Both sets detect the same GNU mutants.

## Running

From the repository root:

```bash
coreutils/run-tests mkdir unit                       # both sets
coreutils/run-tests mkdir unit --set hidden          # one set (visible, hidden, all)
coreutils/run-tests mkdir unit T='test_savewd_*.c'   # one area
coreutils/run-tests mkdir coverage
coreutils/run-tests mkdir unit --project DIR         # against another mkdir tree
```

Tests run twice, as a normal user and as root (see the cp unit README).

## GNU bugs (3 strict xfails per set)

- With `-m`, a mode that sets the sticky bit (or a set-ID bit) loses group and other write:
  `mkdir -m a+t` gives 1755, not 1777. `lib/mkdir-p.c:122-128` drops those bits for the
  initial `mkdir`, and `dirchownmod.c:121` only restores the bits in `mode_bits`. Two tests
  cover it; the same bug is tagged `gnu-bug` in the regression cases.
- `--help` hyperlink anchors don't stop at a TAB (`system.h` `oputs_`).

## Writing tests

As for cp (see `coreutils/cp/testcases/harness/unit/README.md`). Use `#define main mkdir_main`,
set `umask` explicitly where it matters, and add the matching dual to `../../hidden/unit/`.
