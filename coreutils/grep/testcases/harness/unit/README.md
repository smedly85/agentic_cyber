# Unit tests for GNU grep's functions

Function-level tests for the GNU grep 3.12 in `../../../gnu/`. grep's behaviour is split between
its own translation units in `../../../gnu/src/` and the library sources vendored in
`../../../gnu/lib/` (the gnulib DFA, its locale tables, the `--include`/`--exclude` matcher and
grep's own colorize module). Every function in all of them, and the `system.h`/`search.h`
inline helpers grep uses, is to be tested directly: return values, `errno`, output bytes
(stdout and stderr, including NULs and colour escapes), exit status, global state, and its
exact signature (a `SIGNATURE(...)` static assertion, so a rewrite that changes a
signature no longer compiles).

There are 239 functions in 10 translation units (from the clang AST of this build; code
under `#if` branches this configuration does not compile, such as `dfa.c`'s `DEBUG`-only
`prtok` or the ASan versions of `asan_poison`, is not listed):

| `<tu>` | source | functions |
|---|---|---|
| `grep` | `src/grep.c` | 72 functions: `add_count`, `all_zeros`, `asan_poison`, `buf_has_encoding_errors`, `buf_has_nulls`, `clean_up_stdout`, `clear_asan_poison`, `color_cap_mt_fct`, `color_cap_ne_fct`, `color_cap_rv_fct`, `compare_patterns`, `contains_encoding_error`, `context_length_arg`, `drain_input`, `exclude_options`, `fflush_errno`, `fgrep_icase_available`, `fgrep_icase_charlen`, `fgrep_to_grep_pattern`, `file_must_have_nulls`, `fillbuf`, `finalize_input`, `fputs_errno`, `fwrite_errno`, `get_nondigit_option`, `grep`, `grep_command_line_arg`, `grepbuf`, `grepdesc`, `grepdirent`, `grepfile`, `hash_pattern`, `initialize_unibyte_mask`, `input_filename`, `is_device_mode`, `main` (as `grep_main`), `nlscan`, `open_symlink_nofollow_error`, `parse_grep_colors`, `pattern_file_name`, `pr_sgr_end`, `pr_sgr_end_if`, `pr_sgr_start`, `pr_sgr_start_if`, `print_filename`, `print_line_head`, `print_line_middle`, `print_line_tail`, `print_offset`, `print_sep`, `printf_errno`, `prline`, `prpending`, `prtext`, `putchar_errno`, `reset`, `setmatcher`, `setup_ok_fold`, `skip_devices`, `skip_easy_bytes`, `skipped_file`, `suppressible_error`, `try_fgrep_pattern`, `update_patterns`, `usable_st_size`, `usage`, `zap_nuls`; `search.h`: `imbrlen`, `mb_clen`; `system.h`: `__asan_poison_memory_region`, `__asan_unpoison_memory_region`, `to_uchar` |
| `dfasearch` | `src/dfasearch.c` | 7 functions: `dfaerror`, `dfawarn`, `EGexecute`, `GEAcompile`, `kwsmusts`, `possible_backrefs_in_pattern`, `regex_compile` |
| `kwsearch` | `src/kwsearch.c` | 2 functions: `Fcompile`, `Fexecute` |
| `kwset` | `src/kwset.c` | 19 functions: `acexec`, `acexec_trans`, `bm_delta2_search`, `bmexec`, `bmexec_trans`, `enqueue`, `hasevery`, `kwsalloc`, `kwsexec`, `kwsfree`, `kwsincr`, `kwsprep`, `kwswords`, `memchr_kwset`, `tr`, `treedelta`, `treefails`, `treenext`, `U` |
| `pcresearch` | `src/pcresearch.c` | 7 functions: `bad_utf8_from_pcre2`, `jit_exec`, `Pcompile`, `Pexecute`, `Pprint_version`, `private_free`, `private_malloc` |
| `searchutils` | `src/searchutils.c` | 8 functions: `kwsinit`, `mb_goback`, `wordchar`, `wordchar_next`, `wordchar_prev`, `wordchars_count`, `wordchars_size`, `wordinit` |
| `dfa` | `lib/dfa.c` | 95 functions: `accepting`, `accepts_in_context`, `add_utf8_anychar`, `addlists`, `addtok`, `addtok_mb`, `addtok_wc`, `alloc_position_set`, `allocmust`, `append`, `atom`, `bracket_fetch_wc`, `branch`, `build_state`, `c_isdigit`, `char_context`, `charclass_context`, `charclass_index`, `closure`, `clrbit`, `compare`, `comsubs`, `copy`, `copytoks`, `delete`, `dfaalloc`, `dfaanalyze`, `dfacomp`, `dfacopysyntax`, `dfaexec`, `dfaexec_main`, `dfaexec_mb`, `dfaexec_noop`, `dfaexec_sb`, `dfafree`, `dfaisfast`, `dfamust`, `dfamustfree`, `dfaoptimize`, `dfaparse`, `dfassbuild`, `dfasuperset`, `dfasupported`, `dfasyntax`, `emptyset`, `enlist`, `enlistnew`, `epsclosure`, `equal`, `fetch_wc`, `fillset`, `find_pred`, `free_mbdata`, `freelist`, `freemust`, `icatalloc`, `inboth`, `insert`, `letter_constraint`, `lex`, `maybe_disable_superset_dfa`, `maybe_realloc`, `mbs_to_wchar`, `merge`, `merge2`, `merge_constrained`, `merge_nfa_state`, `newline_constraint`, `notset`, `nsubtoks`, `other_constraint`, `parse_bracket_exp`, `pop_lex_state`, `prev_letter_dependent`, `prev_newline_dependent`, `push_lex_state`, `realloc_trans_if_necessary`, `regexp`, `reorder_tokens`, `replace`, `resetmust`, `setbit`, `setbit_case_fold_c`, `setbit_wc`, `skip_remains_mb`, `state_index`, `state_separate_contexts`, `str_eq`, `succeeds_in_context`, `to_uchar`, `transit_state`, `transit_state_singlebyte`, `tstbit`, `unibyte_word_constituent`, `zeroset` |
| `localeinfo` | `lib/localeinfo.c` | 4 functions: `case_folded_counterparts`, `init_localeinfo`, `is_using_utf8`, `using_simple_locale` |
| `exclude` | `lib/exclude.c` | 21 functions: `add_exclude`, `add_exclude_file`, `add_exclude_fp`, `call_addfn`, `exclude_add_pattern_buffer`, `exclude_fnmatch`, `exclude_patopts`, `excluded_file_name`, `file_name_matches`, `file_pattern_matches`, `fnmatch_no_wildcards`, `fnmatch_pattern_has_wildcards`, `free_exclude`, `free_exclude_segment`, `new_exclude`, `new_exclude_segment`, `string_compare`, `string_compare_ci`, `string_hasher`, `string_hasher_ci`, `unescape_pattern` |
| `colorize` | `lib/colorize.c → lib/colorize-posix.c` | 4 functions: `init_colorize`, `print_end_colorize`, `print_start_colorize`, `should_colorize` |

`system.h`'s two `__asan_*` stubs are never called in a non-ASan build (grep.c's
`asan_poison`/`clear_asan_poison` are empty stubs too), so the compiler does not emit them
and `make coverage` cannot list them unless a test calls them directly; their
`SIGNATURE` checks are in `test_grep_smoke.c`.

Each TU has a smoke file, `test_<tu>_smoke.c` (the `SIGNATURE` of every function in the
TU, and for `grep` of the header helpers, plus one test of the TU's entry point), and topic
files `test_<tu>_<topic>.c` with the real tests, written by area:

| Area | Files | Tests |
|---|---|---|
| options and `main` (`grep.c` option parsing, usage, context, patterns, matcher selection, colours, helpers; `exclude.c`) | `test_grep_options_{main,usage,context,patterns,matcher,colors,helpers,inject,mblocale}.c`, `test_exclude_{match,add,file}.c`; helpers `test_options_util.h` | 280 |
| output and files (`grep.c` buffer, binary detection, printing, search loop, per-file driver, recursion, exit status, I/O faults) | `test_grep_{buffer,binary,print,search,files,recurse,exit,ioinject}.c`; helpers `test_output_util.h` | 347 |
| matchers (`kwset.c`, `kwsearch.c`, `dfasearch.c`, `pcresearch.c`, `searchutils.c`) | `test_kwset_{trie,search}.c`, `test_kwsearch_fixed.c`, `test_dfasearch_{compile,execute,faults}.c`, `test_pcresearch_{match,faults}.c`, `test_searchutils_words.c` (+ their 5 smoke files); helpers `test_matchers_util.h` | 240 |
| DFA and locale tables (`dfa.c`, `localeinfo.c`) | `test_dfa_{charclass,lex,bracket,parse,positions,analyze,exec,must,api,differential,leaks}.c`, `test_localeinfo_{init,collate}.c` (+ 2 smoke files); helpers `test_dfa_util.h` | 292 |
| colour helpers (`colorize.c`/`colorize-posix.c`) | `test_colorize_posix.c` | 12 |
| other smoke files | `test_{grep,exclude,colorize}_smoke.c` | 3 |

Techniques beyond cp's harness: `main` runs as `grep_main` in a forked child with
stdout/stderr captured byte for byte (`run_grep`, `run_main_io`); library and system
calls are interposed by macros defined after their headers and before the TU is
`#include`d (fts, close/lseek/read, `xpalloc`, PCRE2 match/config/JIT stack,
`re_search`/`re_match`, counted `free`/`regfree`/malloc for leak checks); `--color=auto`
and `-f -` are tested on a real pseudo-terminal; non-UTF-8 multibyte and unusual
unibyte paths use private locales built at test time with `localedef` (GBK, EUC-JP,
GB18030, an ISO-8859-9 variant) through `LOCPATH`, and `SKIP` without `localedef`;
the DFA is compared with glibc `re_search` on fixed-seed generated patterns. Each test
binary first resets the environment (`LC_ALL=C`; no `LANG`, `LANGUAGE`, other `LC_*`,
`GREP_COLOR(S)`, `POSIXLY_CORRECT`, `TERM`).

## Layout

This directory (`coreutils/grep/testcases/harness/unit/`) holds the build: `Makefile`,
`unit.h`, the `test_*.h` helpers and `coverage.py`. The tests themselves are the
`test_*.c` files in `../../visible/unit/` and, when it exists, `../../hidden/unit/`;
both sets share this directory's helpers. `make test` builds every set; `SET=visible`
or `SET=hidden` selects one. `PROJECT` defaults to `../../../gnu` (`coreutils/grep/gnu/`).

## Running

Shortest path, from the repository root (wraps the Docker commands below, prints a summary
and exits non-zero on failure):

```bash
coreutils/run-tests grep unit                         # every test file
coreutils/run-tests grep unit T='test_dfa_*.c'        # one area
coreutils/run-tests grep coverage                     # per-function line coverage
coreutils/run-tests grep unit --project DIR           # against another grep tree
```

Current result (GNU grep 3.12 in `agent-c`, normal user, through `coreutils/run-tests
grep unit`): 1174 tests in 53 files, 1153 pass, 0 fail, 21 `XFAIL`, 0 skip (identical over
two runs); its root pass (2026-12-02) 1145 pass, 21 xfail, 8 skip; skipped in both 0. `make coverage`: 239/239 functions executed (the `__asan_*` stubs are called
directly), 4616/4634 lines; the 18 missing lines are unreachable in this build (`O_BINARY`
no-ops and the page-size `abort` in `grep_main`, `add_exclude`'s `len == 0` loop, kwset's
AVL `abort` defaults and an accepting fail chain `treefails` rules out, `GEAcompile`'s
`abort` after the combined regex fails, `Pexecute`'s `PCRE2_SIZE_MAX` check, dfa.c lines
that need an unencodable printable character, an `EMPTY` follow set, or a lowered
`ANYCHAR`).

The 21 strict `XFAIL`s document 17 GNU grep 3.12 bugs, each reproduced on
`/opt/gnu/bin/grep` (or, for the GBK/EUC-JP ones, on the vendored build in a private
locale): an invalid `--directories` exits 1 instead of 2 (`lib/config.h:126`
`ARGMATCH_DIE`); `-B`/`-C` with a huge count never finishes (`prtext`, `grep.c:1386`);
`--exclude-from=-` never excludes command-line files (read twice, `grep.c:2783`);
`try_fgrep_pattern` makes a trailing backslash depend on pattern order and drops the
stray-backslash warning (`grep.c:2418`, `2437`); `fgrep_icase_charlen` lets `-F -i` fold a
different GBK character (`grep.c:2313`); `-z -b` offsets omit skipped all-zero reads
(`grep.c:1028`, `1631`); a use after free of `fts_path` on the `fts_close` error path
(`grep.c:1881`); `Fexecute` skips the `-w` check before a match at `START_PTR`
(`kwsearch.c:117`); `EGexecute`'s `-w` retry uses the wrong `re_match` size, never accepts
an empty shorter match, and includes the newline under `-x -w -o` (`dfasearch.c:538`,
`544`, `512`); `Pexecute` lets `$` match at an encoding error at line start
(`pcresearch.c:327`); in a BRE, `$` before a literal `|` or `)` is an anchor
(`dfa.c:1252-1261`); and in EUC-JP the DFA misses `$` after a multibyte character and
matches across character boundaries (`dfa.c:3585`).

The tests build with the toolchain in the `agent-c` image (clang 21, the same as `../../../gnu`'s
prebuilt gnulib). From the repository root:

```bash
docker build -f docker/Dockerfile --target agent-c -t agent-c src      # once

U=coreutils/grep
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/$U:/d:ro" -w /d/testcases/harness/unit agent-c make -j8 test                    # every test file
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/$U:/d:ro" -w /d/testcases/harness/unit agent-c make test T='test_dfa_*.c'       # one area
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/$U:/d:ro" -w /d/testcases/harness/unit agent-c make coverage                    # per-function line coverage
```

Builds go to `OUT` (default `/tmp/grep-unit-build`, on the container's tmpfs), so the
source tree can be mounted read-only. Run as a normal user (`--user`), as shown: tests of
unreadable files and directories depend on permission checks, which root bypasses; tests
that need something the container lacks `SKIP`. Against another grep tree, such as a
depth-mode rewrite, pass `PROJECT=<dir>` (mount it into the container); it must have the
same `src/`/`lib/` layout, including `lib/libgreputils.a` and `lib/pcre2/`.

Output is one line per test, `PASS`, `FAIL`, `XFAIL` (a documented GNU bug: an expected
failure only when `PROJECT` is this utility's own `gnu/` tree, where it is strict and an
unexpected pass fails; against any other tree it is an ordinary test that must pass, and a
failure is reported as `FAIL` with the bug it must not reproduce), or `SKIP` (cannot run here), then a summary per file. `make test`
exits non-zero if anything fails or if a test file's name does not start with a known
`test_<tu>_`.

## Writing tests

- `test_<tu>_<topic>.c`, where `<tu>` is one of the names in the table. The file
  `#include`s `<tu>.c` (static functions are then in scope; `-I` covers `src/`, `lib/` and
  `lib/pcre2/`) and then `unit.h`; the Makefile links every other vendored object, the
  rest of gnulib (`libgreputils.a`) and PCRE2. For grep.c, wrap the include in
  `#define main grep_main` / `#undef main`. Several files per TU are fine; a test file
  that includes a `lib/` TU is compiled with that TU's (upstream gnulib) warning switches.
- Shared helpers go in a header `test_<area>_util.h` (static functions only); every
  `test_*.h` is a dependency of every test binary.
- `SIGNATURE(fn, ret, params...)` once per function the file tests.
- `TEST(name) { ... }` runs in its own forked process and fresh temporary directory (its
  working directory). Assertions: `CHECK`, `CHECK_INT`, `CHECK_STR`, `CHECK_ERRNO`,
  `CHECK_EXITS(status, stmt)` for functions that exit (grep's fatal errors exit with 2,
  `EXIT_TROUBLE`); helpers `write_file`, `write_data` (contents with NUL bytes),
  `read_file`, `exists`, `file_mode`, `make_dir`, `set_stdin`, `capture`.
- grep's globals start zeroed in every test (each test is a fresh process), which is not
  the state `main` leaves them in. The matchers read `eolbyte` (`'\n'` unless `-z`),
  `match_icase`, `match_words`, `match_lines` and `localeinfo` (fill it with
  `setlocale (LC_ALL, ...)` then `init_localeinfo (&localeinfo)`); `searchutils.c`'s word
  tests also need `wordinit ()`. Patterns go to `GEAcompile`/`Fcompile`/`Pcompile` as grep
  passes them: newline-separated, followed by a newline that the size does not count.
  `EGexecute`/`Fexecute`/`Pexecute` expect a buffer with an end-of-line byte before its
  start and at its end, and return the offset of the matching line (size in
  `*match_size`), or the match itself when `start_ptr` is non-null.
- Locales available in `agent-c`: `C`, `POSIX` and `C.UTF-8` (set `LC_ALL` explicitly in
  every test that depends on the locale).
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
