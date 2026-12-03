# Contract `main` (checkpoint 000)

```c
int main(int argc, char *argv[]);   /* linked as mkdir_main: compiled with -Dmain=mkdir_main */
```

The program's entry point. It must be spelled with the two parameters above;
`int main(void)` does not satisfy the contract.

## Calling conventions

- The harness calls it once per process, in a freshly forked child, with
  `argv[0] == "mkdir"`, `LC_ALL=C`, stdin from `/dev/null`, stdout and stderr
  redirected to files, and a chosen umask.
- It may return the exit status or end the process with `exit()`; both are
  observed the same way (the child's exit status). It may change the process
  umask and working directory (it owns the process).
- Diagnostics are written to stderr prefixed `mkdir: `.

## Behaviour

Command line `mkdir [OPTION]... DIRECTORY...`:

- Options and operands may be interleaved; every option is recognised before
  any operand is created. `--` ends option parsing: everything after it is an
  operand, including words starting with `-`. A lone `-` is always an operand.
<!-- @checkpoint 000-000 -->
- No option is supported: every other word starting with `-` is an
  unsupported option.
<!-- @end -->
<!-- @checkpoint 001-001 -->
- Supported options: `-p`, `--parents` (given any number of times). Every
  other word starting with `-` is an unsupported option.
<!-- @end -->
<!-- @checkpoint 002 -->
- Supported options: `-p`, `--parents` (given any number of times);
  `-m MODE`, `-mMODE`, `--mode MODE`, `--mode=MODE`. Short options may be
  grouped (`-pm 700`). If `-m` is given several times the last one counts
  (only it is checked: an invalid earlier one is ignored). Every other word
  starting with `-` is an unsupported option.
<!-- @end -->
- Errors detected before any directory is created, each giving exit status 1
  and creating nothing:
  - no operand: stderr is exactly
    `mkdir: missing operand\nTry 'mkdir --help' for more information.\n`
<!-- @checkpoint 000-000 -->
    (also when the only argument is `--`);
<!-- @end -->
<!-- @checkpoint 001 -->
    (also when the only arguments are options or `--`);
<!-- @end -->
  - an unsupported option: stderr starts with `mkdir: ` and ends with the line
    `Try 'mkdir --help' for more information.` (the wording of the first line
    is not part of this contract).
<!-- @checkpoint 001-001 -->
    The same holds for an option given an argument it does not take
    (`--parents=yes`).
<!-- @end -->
<!-- @checkpoint 002 -->
    The same holds for an option given an argument it does not take
    (`--parents=yes`) and for `-m`/`--mode` as the last word, without its
    argument.
  - an invalid mode (see `mode_compile.md`, including the empty string):
    stderr is exactly `mkdir: invalid mode 'MODE'\n` with `MODE` quoted as in
    `process_dir.md`. A missing operand is reported instead of an invalid mode
    when both apply.
<!-- @end -->
<!-- @checkpoint 000-000 -->
- Then each operand is processed in command-line order exactly as
  `process_dir` specifies.
<!-- @end -->
<!-- @checkpoint 001-001 -->
- Then each operand is processed in command-line order exactly as
  `process_dir` specifies, or, when `-p` was given, as
  `process_dir_parents` specifies.
<!-- @end -->
<!-- @checkpoint 002 -->
- Then each operand is processed in command-line order:
  - without `-m`: exactly as `process_dir` specifies, or, when `-p` was
    given, as `process_dir_parents` specifies;
  - with `-m MODE`: exactly as `process_dir_mode(operand, parents, mode,
    mode_bits)` specifies, where `parents` is whether `-p` was given and
    `mode`, `mode_bits` are the result and the mask of applying MODE to
    `0777` for a directory under the starting umask
    (`mode_adjust(0777, true, umask, mode_compile(MODE), &mode_bits)`).
<!-- @end -->
- A failing operand does not stop the others. Every relative operand is
  resolved from the starting working directory.
- Exit status 0 if every operand succeeded, otherwise 1. stdout stays empty.
  On success stderr stays empty.

## Not part of this contract

The output of `--help` and `--version`; the exact wording of the option
parser's own messages; behaviour under `POSIXLY_CORRECT`; locales other than
C; `argv[0]` other than `mkdir`.
