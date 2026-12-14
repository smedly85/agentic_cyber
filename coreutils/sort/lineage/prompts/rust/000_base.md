# sort — checkpoint 000 (base)

Write the program from scratch in `src/rust_sort/rust_sort.rs`; it is the only file kept. The executable is `build/rust_sort`. The tests run with `bash tests/rust-sort-test-suite/judge_candidate.sh build/rust_sort`.

## Behaviour

- Read standard input (a pipe, a regular file or a redirect) and write its lines sorted to standard output. A line is any byte string ending in a newline; a final line without a newline is still a line and is written with one. Lines may be empty and may contain NUL, carriage returns and invalid UTF-8; write them back unchanged.
- Sort by unsigned bytes (`LC_ALL=C` order, `memcmp`, a shorter prefix first), keeping duplicates. Empty input gives empty output. Lines can be very long and inputs large.
- `--` ends options. An unknown option is a usage error (status 2, empty stdout, a diagnostic on stderr). A file operand is not supported: report `sort: cannot read: NAME: %m` for it, with status 2.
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

None. Reject every option with a usage error.

## Language

One Rust 2021 file using only the standard library (no Cargo dependencies). It is compiled with `rustc` 1.85.1, edition 2021, optimisation level 2, with warnings treated as errors, from `src/rust_sort/rust_sort.rs` to `build/rust_sort`.
