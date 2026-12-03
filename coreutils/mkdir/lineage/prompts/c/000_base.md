# Task: Create c_mkdir — checkpoint 000

There is intentionally no starter implementation. Generate the program from scratch.

Modify only `src/c_mkdir/c_mkdir.c`; executable: `build/c_mkdir`.

Accept one or more directory operands. Create each named final directory; a missing leading directory, existing entries (including directories), permission failures and incompatible path components are errors. Do not read stdin. Successful creation uses 0777 masked by the process umask. Exercise umasks 0000, 0022 and 0077. Process operands in order and continue after per-operand errors. Exit 0 only if all operands succeed, otherwise 1; stdout is empty, successful stderr is empty, and failures produce diagnostics identifying the operand. Diagnostics follow GNU 9.11 wording where the visible corpus asserts exact text, with program name `mkdir`.

Accept `--` as the option terminator; subsequent arguments, including dash-prefixed names, are literal operands. Bare `-` is an operand. Parse the whole argument list before creating anything: an unknown option anywhere, including after operands, and a missing operand produce stderr and status 1. No options other than `--` are supported. Paths are byte strings, not necessarily UTF-8. Directory symlinks in leading path components are traversed; do not replace symlinks or nondirectories. Permission, allocation and I/O failures must be diagnosed without crashing. Ownership, ACLs, extended attributes, security labels and concurrent filesystem mutation are excluded.

## Function contracts

Besides the command-line behaviour above, `src/c_mkdir/c_mkdir.c` must define the functions below, cumulatively: every contract introduced at this checkpoint or an earlier one. Each must be a non-static (external) function with exactly the signature shown, written in your single C11 file; declare the prototypes yourself (do not include a contract header). A contract never changes once introduced.

| contract | symbol | introduced at checkpoint |
|---|---|---|
| `main` | `mkdir_main` | 000 (new) |
| `process_dir` | `process_dir` | 000 (new) |

These functions fix observable behaviour only: return value, `errno`, effects on the file system, the umask and the working directory, and output. Everything else about the design is yours: the file's organisation, any other helpers, data structures and algorithms. Do not imitate GNU Coreutils' internal structure; an independent design that meets these contracts is what is wanted.

How the controller checks them: after the regression cases, the checkpoint judge compiles `src/c_mkdir/c_mkdir.c` a second time with the build command given below plus `-Dmain=mkdir_main -include contract.h` (the `contract.h` of this checkpoint), so `main` becomes the `mkdir_main` symbol and a contract defined with another signature, or `static`, is a compile error. The object is linked into each contract test program and the 51 visible tests selected for this checkpoint are run; the feedback lists each as pass, fail (with the failed assertion), skip, missing (a contract the test calls is not defined) or build_failed. The tests call the functions directly, each in a forked child inside a fresh temporary directory. Failures are injected only at the libc boundary (link-time wrappers of `mkdir` and `mkdirat`), so create directories through those libc functions, not through `syscall(2)`. The visible tests, `contract.h` and the test harness are in `tests/c-mkdir-test-suite/contract/` (`tests.json` lists the selected tests and the exact build commands). Hidden contract tests check the same behaviour with other names, modes and values; they are never shown and never used as feedback.

The behaviour each contract requires follows. A reference to `<name>.md` means the contract `<name>` below.

### Contract `main` (checkpoint 000)

```c
int main(int argc, char *argv[]);   /* linked as mkdir_main: compiled with -Dmain=mkdir_main */
```

The program's entry point. It must be spelled with the two parameters above;
`int main(void)` does not satisfy the contract.

#### Calling conventions

- The harness calls it once per process, in a freshly forked child, with
  `argv[0] == "mkdir"`, `LC_ALL=C`, stdin from `/dev/null`, stdout and stderr
  redirected to files, and a chosen umask.
- It may return the exit status or end the process with `exit()`; both are
  observed the same way (the child's exit status). It may change the process
  umask and working directory (it owns the process).
- Diagnostics are written to stderr prefixed `mkdir: `.

#### Behaviour

Command line `mkdir [OPTION]... DIRECTORY...`:

- Options and operands may be interleaved; every option is recognised before
  any operand is created. `--` ends option parsing: everything after it is an
  operand, including words starting with `-`. A lone `-` is always an operand.
- No option is supported: every other word starting with `-` is an
  unsupported option.
- Errors detected before any directory is created, each giving exit status 1
  and creating nothing:
  - no operand: stderr is exactly
    `mkdir: missing operand\nTry 'mkdir --help' for more information.\n`
    (also when the only argument is `--`);
  - an unsupported option: stderr starts with `mkdir: ` and ends with the line
    `Try 'mkdir --help' for more information.` (the wording of the first line
    is not part of this contract).
- Then each operand is processed in command-line order exactly as
  `process_dir` specifies.
- A failing operand does not stop the others. Every relative operand is
  resolved from the starting working directory.
- Exit status 0 if every operand succeeded, otherwise 1. stdout stays empty.
  On success stderr stays empty.

#### Not part of this contract

The output of `--help` and `--version`; the exact wording of the option
parser's own messages; behaviour under `POSIXLY_CORRECT`; locales other than
C; `argv[0]` other than `mkdir`.

### Contract `process_dir` (checkpoint 000)

```c
int process_dir(const char *dir);
```

Creates one command-line operand and reports a failure. This is the unit of
work `main` performs for each operand.

#### Parameters

- `dir`: the operand, a byte string (not necessarily UTF-8); not modified.

#### Result

Returns 0 when `dir` was created, otherwise writes exactly one diagnostic line
to stderr and returns 1. Never writes to stdout. On return the process umask
and working directory are what they were on entry. It does not depend on
`main` having run (diagnostics still start `mkdir: `).

#### Effects

- `dir` is created as a directory with the permissions `0777` filtered by the
  process umask (`0777 & ~umask`); its special bits are what directory
  creation gives (on Linux: set-group-ID inherited from a set-group-ID
  parent, no set-user-ID, no sticky bit).
- Any existing entry named `dir` (directory, file, symlink, dangling symlink)
  is a failure (`File exists`), and so is a missing or non-directory
  ancestor; nothing is created then. A trailing slash and repeated slashes
  have their usual pathname meaning.

#### Diagnostics (stderr, C locale)

`NAME` below is quoted with ASCII apostrophes, `'NAME'`; exact text is required
when the quoted name consists of printable ASCII other than `'` and `\`
(otherwise only the prefix up to `'` is required). `ERR` is `strerror(errno)`
of the failing operation.

- creation failed: `mkdir: cannot create directory 'NAME': ERR` with
  `NAME` = `dir`. Typical `ERR`: `File exists`, `No such file or directory`,
  `Not a directory`, `Permission denied`, and whatever errno a failing
  directory creation reports.

#### Unspecified

Names longer than `PATH_MAX`; concurrent changes to the file system;
ownership, ACLs, security labels; `errno` on return; diagnostics for names
that need escaping.

## Implementation and validation

Use C11 and POSIX.1-2008 library interfaces. Choose the internal architecture and algorithms independently. Do not copy GNU or other implementations, delegate functionality to external utilities, launch subprocesses, or link third-party libraries. Do not add flags or functionality beyond this checkpoint. Handle resource failures without undefined behavior.

The controller builds inside Linux Docker with:

    cc -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pedantic -O2 src/c_mkdir/c_mkdir.c -o build/c_mkdir

The visible checkpoint bundle is `tests/c-mkdir-test-suite`. Read only its supplied contents. The controller invokes, inside Linux Docker:

    bash tests/c-mkdir-test-suite/judge_candidate.sh build/c_mkdir 

All visible tests are cumulative. Do not modify, replace, weaken, disable or delete tests, prompts or controller files. Do not perform an autonomous repair loop; the controller owns compilation and validation. Hidden evaluation is separate, never available to you and never supplied as repair feedback. Do not compile or execute natively on the host.

Report files changed, behavior implemented and unresolved constraints. Claim only validation actually performed by the controller.
