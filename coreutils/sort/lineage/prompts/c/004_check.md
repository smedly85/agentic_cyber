# sort — checkpoint 004 (check)

Extend your implementation in `src/c_sort/c_sort.c` (it already exists); it is the only file kept, and everything earlier checkpoints required must keep passing. The executable is `build/c_sort`. The tests run with `bash tests/c-sort-test-suite/judge_candidate.sh build/c_sort -r -f -u -c`.

## Behaviour

- Read standard input (a pipe, a regular file or a redirect) and write its lines sorted to standard output. A line is any byte string ending in a newline; a final line without a newline is still a line and is written with one. Lines may be empty and may contain NUL, carriage returns and invalid UTF-8; write them back unchanged.
- Sort by unsigned bytes (`LC_ALL=C` order, `memcmp`, a shorter prefix first), keeping duplicates. Empty input gives empty output. Lines can be very long and inputs large.
- `--` ends options. Short options may be combined (`-rfu`) and repeated; their order does not matter. An unknown option is a usage error (status 2, empty stdout, a diagnostic on stderr). A file operand is not supported: report `sort: cannot read: NAME: %m` for it, with status 2.
- Success: status 0, empty stderr. If writing standard output fails, print `sort: fflush failed: 'standard output': %m` and then `sort: write error`, with status 2. Leave `SIGPIPE` at its default, so a closed output pipe ends the program.

## Diagnostics

Each diagnostic is one line on stderr, prefixed `sort: `; `%m` is the system error text (`strerror(errno)`, e.g. `No such file or directory`). The tests compare these byte for byte:

    sort: unrecognized option '%s'
    Try 'sort --help' for more information.
    sort: cannot read: %s: %m
    sort: fflush failed: '%s': %m
    sort: write error

Other usage errors need any diagnostic.

## Options

- `-r`, `--reverse`: reverse the order. Duplicates are kept.
- `-f`, `--ignore-case`: compare with lowercase ASCII letters `a`–`z` converted to uppercase (so `Z` sorts before `_` and `` ` ``); other bytes are unchanged and output keeps the original bytes. Lines that are equal after folding are ordered by their original bytes. `-r` reverses both comparisons.
- `-u`, `--unique`: output one line per group of equal lines: byte-identical lines, or with `-f` lines equal after folding (here the original-byte tie-break does not split a group). The line kept is the first of its group in input order, also with `-r`.
- `-c`, `--check`: produce no output; check that the input is already in the order the other options select. In order (including empty input and a single line): status 0, empty stderr. At the first line out of order: status 1 and a diagnostic on stderr (any wording). With `-f`, the original-byte tie-break counts, unless `-u` is given. With `-u`, two adjacent equal lines are also out of order; without it they are allowed.
- Any other option is a usage error.

## Language

One C11 file, using the C standard library and POSIX.1-2008. It is compiled with `cc -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pedantic -O2` (warnings are errors) from `src/c_sort/c_sort.c` to `build/c_sort`.
