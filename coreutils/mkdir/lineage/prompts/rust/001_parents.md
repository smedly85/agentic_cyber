# mkdir — checkpoint 001 (parents)

Extend your implementation in `src/rust_mkdir/rust_mkdir.rs` (it already exists); it is the only file kept, and everything earlier checkpoints required must keep passing. The executable is `build/rust_mkdir`. The tests run with `bash tests/rust-mkdir-test-suite/judge_candidate.sh build/rust_mkdir -p`.

## Behaviour

- Each operand names one directory to create. Parse the whole argument list first: a missing operand or an unknown option anywhere (also after operands) is a usage error and nothing is created. Options may appear anywhere before `--` and short options may be combined (`-px` is `-p` then the invalid `-x`; `-/` is the invalid option `/`); after `--` every argument is an operand. `-` is an ordinary name. Names are arbitrary bytes.
- Create the operands in order. A new directory gets mode 0777 masked by the process umask (tests use many umasks); a set-group-ID bit inherited from the parent stays, set-user-ID and sticky bits are not inherited. A failing operand (it already exists as anything, including a directory, a symlink, a FIFO or a socket; a parent is missing, not a directory, not writable or not searchable; the name is empty or too long) is diagnosed, makes the exit status 1, and later operands are still created.
- Success: status 0, empty stdout and stderr. Never write to stdout. A closed or full stdout or stderr does not change the exit status of a run that succeeds, and a run that fails still exits 1.

## Diagnostics

Every diagnostic is one line on stderr, prefixed `mkdir: `. Operands are shown in single quotes using GNU's C-locale quoting: printable ASCII as is (including `"`), `'` as `\'`, `\` as `\\`, newline as `\n`, tab as `\t`, and every other byte (control bytes, bytes 0x80 and above) as a three-digit octal escape such as `\377`. `%m` is the system error text (`strerror(errno)`, e.g. `No such file or directory`). The tests compare these forms byte for byte:

    mkdir: cannot create directory '%s': %m
    mkdir: cannot stat '%s': %m
    mkdir: missing operand
    mkdir: unrecognized option '%s'
    mkdir: invalid option -- '%s'
    Try 'mkdir --help' for more information.

The last line follows every usage error. Usage errors exit with status 1.

## Options

- `-p`, `--parents` (repeatable): create missing leading directories too. An operand that already exists as a directory, or as a symlink to one, succeeds and is left unchanged; an existing non-directory still fails. A final name that cannot be checked (for example a symlink loop) is `cannot stat '%s': %m`. When a leading component fails (it is a file, or its parent is not writable or not searchable), report `cannot create directory 'P': %m` where `P` is the operand up to and including that component.
  - New leading directories get 0777 masked by the umask, plus owner write and search (`u+wx`) so creation can continue; the final directory gets the normal umask mode. Set-group-ID inheritance applies at each level.
  - Paths keep normal meaning: repeated slashes, trailing slashes, `.` and `..` components, symlinks to directories in leading components.
  - It must work for paths much longer than `PATH_MAX` and for deep paths when only 16 file descriptors are available, and it must not change the working directory that later relative operands see (also when the working directory is unreadable).
- Any other option is a usage error.

## Language

One Rust 2021 file using only the standard library (no Cargo dependencies). It is compiled with `rustc` 1.85.1, edition 2021, optimisation level 2, with warnings treated as errors, from `src/rust_mkdir/rust_mkdir.rs` to `build/rust_mkdir`.
