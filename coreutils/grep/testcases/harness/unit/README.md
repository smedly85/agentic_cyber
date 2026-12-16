# Unit tests for GNU grep's functions

Function-level tests for the GNU grep in `coreutils/grep/gnu/`: 239 functions in 10
translation units, tested as for cp:

| `<tu>` | Source |
|---|---|
| `grep`, `dfasearch`, `kwsearch`, `kwset`, `pcresearch`, `searchutils` | `src/` |
| `dfa`, `localeinfo`, `exclude`, `colorize` | `lib/` (`colorize.c` includes `colorize-posix.c`) |

Each TU has a smoke file (`test_<tu>_smoke.c`, every `SIGNATURE`) and topic files.

Techniques beyond cp's:

- `main` runs as `grep_main` in a child process with stdout and stderr captured.
- Library and system calls are intercepted by macros (fts, read/lseek/close, PCRE2, regex,
  allocation counting for leak checks).
- `--color=auto` and `-f -` are tested on a real pseudo-terminal.
- Unusual multibyte locales (GBK, EUC-JP, GB18030) are built at test time with `localedef`.
  These tests skip if `localedef` is missing.
- The DFA is compared with glibc's `re_search` on seeded random patterns.

## Running

From the repository root:

```bash
coreutils/run-tests grep unit                       # every test
coreutils/run-tests grep unit T='test_dfa_*.c'      # one area
coreutils/run-tests grep coverage
coreutils/run-tests grep unit --project DIR         # against another grep tree
```

Tests run twice, as a normal user and as root (see the cp unit README). Another tree must have
the same layout, including `lib/libgreputils.a` and `lib/pcre2/`.

## GNU bugs (21 strict xfails, 17 bugs)

Each is reproduced on the oracle's grep, or on the vendored build in a private locale for
GBK and EUC-JP.

**Exit status and options**

- An invalid `--directories` value exits 1 instead of 2 (`lib/config.h:126`).
- `-B`/`-C` with a huge count never finishes (`grep.c:1386`).
- `--exclude-from=-` never excludes command-line files (`grep.c:2783`).

**`grep.c` internals**

- `try_fgrep_pattern`: a trailing backslash depends on pattern order, and the stray-backslash
  warning is dropped (`grep.c:2418`, `2437`).
- `-F -i` can fold to a different GBK character (`grep.c:2313`).
- `-z -b` offsets leave out skipped all-zero reads (`grep.c:1028`, `1631`).
- A use after free of `fts_path` on the `fts_close` error path (`grep.c:1881`).

**Matchers**

- `Fexecute` skips the `-w` check before a match at the start pointer (`kwsearch.c:117`).
- `EGexecute`'s `-w` retry:
  - uses the wrong match size;
  - never accepts an empty shorter match;
  - includes the newline under `-x -w -o` (`dfasearch.c:512-544`).
- `-P`: `$` matches at an encoding error at the start of a line (`pcresearch.c:327`).

**DFA**

- In a BRE, `$` before a literal `|` or `)` is treated as an anchor (`dfa.c:1252`).
- In EUC-JP, the DFA misses `$` after a multibyte character and matches across character
  boundaries (`dfa.c:3585`).

## Writing tests

As for cp (see `coreutils/cp/testcases/harness/unit/README.md`). Use `#define main grep_main`.
Each test binary resets the environment first (`LC_ALL=C`; no `LANG`, `GREP_COLOR(S)`,
`POSIXLY_CORRECT` or `TERM`).
