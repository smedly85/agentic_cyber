# Task: Extend c_mkdir — checkpoint 001

Inherit only the previous validated implementation from this same lineage. Preserve all behavior established at earlier checkpoints.

Modify only `src/c_mkdir/c_mkdir.c`; executable: `build/c_mkdir`.

Accept one or more directory operands. Create each named final directory; missing parents, existing entries (including directories), permission failures and incompatible path components are errors. Do not read stdin. Successful creation uses 0777 masked by the process umask. Exercise umasks 0000, 0022 and 0077. Process operands in order and continue after per-operand errors. Exit 0 only if all operands succeed, otherwise 1; stdout is empty, successful stderr is empty, and failures produce diagnostics identifying the operand. Diagnostics follow GNU 9.11 wording where the visible corpus asserts exact text, with program name `mkdir`.

Accept `--` as the option terminator; subsequent arguments, including dash-prefixed names, are literal operands. Bare `-` is an operand. Parse supported options before mutation, including options following operands. Unknown options and missing operands produce stderr and status 1. No other options are supported. Paths are byte strings, not necessarily UTF-8. Directory symlinks in parent components are traversed; do not replace symlinks or nondirectories. Permission, allocation and I/O failures must be diagnosed without crashing. Ownership, ACLs, extended attributes, security labels and concurrent filesystem mutation are excluded.

## Cumulative checkpoint behavior

Add `-p` / `--parents`, idempotently. Create missing path components. Existing directories, including a symlink resolving to a directory, succeed without permission changes. Existing nondirectories still fail. New intermediate parents have permissions (0777 masked by umask) with owner write and search permission ensured, as GNU mkdir -p requires. New final directories use the normal umask-derived mode. Repeated slashes, trailing slashes and dot components must retain normal pathname semantics.

## Function contracts

Besides the command-line behaviour above, `src/c_mkdir/c_mkdir.c` must define the functions below, cumulatively: every contract introduced at this checkpoint or an earlier one. Each must be a non-static (external) function with exactly the signature shown, written in your single C11 file; declare the prototypes yourself (do not include a contract header). A contract never changes once introduced.

| contract | symbol | introduced at checkpoint |
|---|---|---|
| `main` | `mkdir_main` | 000 |
| `process_dir` | `process_dir` | 000 |
| `make_dir_parents` | `make_dir_parents` | 001 (new) |
| `mkancesdirs` | `mkancesdirs` | 001 (new) |
| `process_dir_parents` | `process_dir_parents` | 001 (new) |

These functions fix observable behaviour only: return value, `errno`, effects on the file system, the umask and the working directory, and output. Everything else about the design is yours: the file's organisation, any other helpers, data structures and algorithms. Do not imitate GNU Coreutils' internal structure; an independent design that meets these contracts is what is wanted.

How the controller checks them: after the regression cases, the checkpoint judge compiles `src/c_mkdir/c_mkdir.c` a second time with the build command given below plus `-Dmain=mkdir_main -include contract.h` (the `contract.h` of this checkpoint), so `main` becomes the `mkdir_main` symbol and a contract defined with another signature, or `static`, is a compile error. The object is linked into each contract test program and the 154 visible tests selected for this checkpoint are run; the feedback lists each as pass, fail (with the failed assertion), skip, missing (a contract the test calls is not defined) or build_failed. The tests call the functions directly, each in a forked child inside a fresh temporary directory. Failures are injected only at the libc boundary (link-time wrappers of `mkdir` and `mkdirat`), so create directories through those libc functions, not through `syscall(2)`. The visible tests, `contract.h` and the test harness are in `tests/c-mkdir-test-suite/contract/` (`tests.json` lists the selected tests and the exact build commands). Hidden contract tests check the same behaviour with other names, modes and values; they are never shown and never used as feedback.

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
- Supported options: `-p`, `--parents` (given any number of times). Every
  other word starting with `-` is an unsupported option.
- Errors detected before any directory is created, each giving exit status 1
  and creating nothing:
  - no operand: stderr is exactly
    `mkdir: missing operand\nTry 'mkdir --help' for more information.\n`
    (also when the only arguments are options or `--`);
  - an unsupported option: stderr starts with `mkdir: ` and ends with the line
    `Try 'mkdir --help' for more information.` (the wording of the first line
    is not part of this contract).
    The same holds for an option given an argument it does not take
    (`--parents=yes`).
- Then each operand is processed in command-line order exactly as
  `process_dir` specifies, or, when `-p` was given, as
  `process_dir_parents` specifies.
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

### Contract `make_dir_parents` (checkpoint 001)

```c
int make_dir_parents(const char *path);
```

Makes sure `path` exists as a directory, creating its missing ancestors (the
work behind `mkdir -p` for one name). Returns 0 on success, -1 with `errno` set
on failure.

#### Effects

- Ancestors: exactly as `mkancesdirs(path)` specifies: existing ones
  (directories or symlinks to directories) are used unchanged; missing ones are
  created with `(0777 & ~umask) | 0300`, one at a time from the start of the
  name, stopping at the first one that cannot be created or used.
- `path` itself: if it is missing it is created with the permissions `0777`
  filtered by the umask (`0777 & ~umask`); its special bits are what directory
  creation gives (on Linux: set-group-ID inherited from a set-group-ID parent).
  If it already exists as a directory (or a symlink to one) the call succeeds
  and changes nothing.
- An existing directory (ancestor or `path`) counts as existing even when an
  attempt to create it reports `EROFS` or `EACCES` instead of `EEXIST` (as
  some file systems do).
- `.` and `..` components, repeated slashes and a trailing slash have their
  usual pathname meaning.
- The result does not depend on `errno` on entry, on which file descriptors are
  open (standard input may be closed), or on whether the working directory is
  readable (only search and write permission are needed).
- The process umask and working directory are unchanged on return. Nothing is
  written to stdout. On success nothing is written to stderr; on failure the
  function may write one diagnostic line (wording unspecified) to stderr.

#### Errors (return -1)

`errno` describes the first operation that failed:

| situation | errno |
|---|---|
| `path` exists and is not a directory (nor a symlink to one), including a dangling symlink, also when spelled with a trailing slash (`file/`) | `EEXIST` |
| `path` is a symlink loop | `EEXIST` or `ELOOP` |
| an ancestor is a symlink loop | `ELOOP` or `EEXIST` |
| an ancestor exists and is not a directory | `ENOTDIR` |
| an ancestor or `path` cannot be created (unwritable parent, read-only file system, no space, ...) | the errno of that creation, e.g. `EACCES`, `EROFS`, `ENOSPC` |
| an existing ancestor cannot be searched | `EACCES` |

Ancestors created before a failure stay.

#### Unspecified

Names longer than `PATH_MAX`; concurrent changes; ownership, ACLs, security
labels; the diagnostic text, if any.

### Contract `mkancesdirs` (checkpoint 001)

```c
int mkancesdirs(const char *path);
```

Makes sure every ancestor directory of `path` exists; `path`'s own last
component is not created, checked or changed. Returns 0 on success, -1 with
`errno` set on failure.

#### Which names are ancestors

The ancestors are the prefixes of `path` that end before a slash which is
followed by a further component. So:

- `a/b/c` has ancestors `a` and `a/b`;
- `a/b/` and `a//b//` have the ancestor `a` only (trailing slashes do not make
  `b` an ancestor);
- `name`, `name/`, `.` and `/` have none (the call succeeds and does nothing);
- repeated slashes count as one; `.` components are skipped; a `..` component
  is not created, it refers to the parent of what precedes it (`p/../s/t` has
  the ancestors `p` and `s`, where `s` is a sibling of `p`);
- an absolute `path` starts from `/`.

#### Effects

- Each missing ancestor is created with the permissions
  `(0777 & ~umask) | 0300` (the umask as it is when the function is called;
  owner write and search are ensured so deeper ancestors can be created), one
  at a time from the start of the name, stopping at the first one that cannot
  be created or used. Its special bits are what directory creation gives (on
  Linux: set-group-ID inherited from a set-group-ID parent).
- Existing ancestors are used as they are and never changed, even when an
  attempt to create one reports `EROFS` or `EACCES` instead of `EEXIST` (as
  some file systems do). A symlink ancestor is followed;
  if it resolves to a directory the ancestors below it are created inside its
  target.
- The result does not depend on `errno` on entry, on which file descriptors are
  open (standard input may be closed), or on whether the working directory is
  readable (only search and write permission are needed).
- The process umask and working directory are the same on return as on entry,
  and `path` (const) is not modified. Nothing is written to stdout or stderr.
- Ancestors created before a failure stay.

#### Errors (return -1)

`errno` describes the first ancestor that could not be made or used:

| situation | errno |
|---|---|
| an existing ancestor is not a directory (file, symlink to a file) | `ENOTDIR` |
| a missing ancestor cannot be created | the errno of that creation, e.g. `EACCES` (unwritable parent), `EROFS`, `ENOSPC` |
| an existing ancestor cannot be searched | `EACCES` |
| an ancestor is a dangling symlink | `EEXIST` |
| an ancestor is a symlink loop | `ELOOP` or `EEXIST` |

#### Unspecified

Names longer than `PATH_MAX`; concurrent changes; whether an implementation
changes directory internally (only the state on return is specified).

### Contract `process_dir_parents` (checkpoint 001)

```c
int process_dir_parents(const char *dir);
```

Creates one command-line operand together with its missing ancestors and
reports a failure: the unit of work `main` performs for each operand when
`-p` is given.

#### Result

Returns 0 when `dir` exists afterwards as a directory (or a symlink to one),
otherwise writes exactly one diagnostic line to stderr and returns 1. Never
writes to stdout. On return the process umask and working directory are what
they were on entry. It does not depend on `main` having run (diagnostics still
start `mkdir: `).

#### Effects

Exactly those of `make_dir_parents(dir)`: missing ancestors are created first,
in order from the root of the name, with `(0777 & ~umask) | 0300`; existing
ancestors (directories, or symlinks resolving to directories) are used as they
are and never changed; a missing `dir` is created with `0777 & ~umask`; an
existing directory `dir` (or a symlink to one) is success and is not changed;
any other existing entry named `dir` is a failure (`File exists`).

#### Diagnostics (stderr, C locale)

`NAME` is quoted as in `process_dir.md`; `ERR` is `strerror(errno)`.

- `mkdir: cannot create directory 'NAME': ERR`, where `NAME` is `dir`, except
  that when an ancestor could not be created or entered, `NAME` is `dir` cut
  right after that ancestor (for example
  `mkdir: cannot create directory 'a/f': Not a directory` for `a/f/g/h` when
  `a/f` is a file).
  Precisely, the failing ancestor is the first one (in order from the root of
  the name; `.` and `..` components never fail) that, after the attempt to
  create it if it was missing, is not a directory the caller can search. Its
  `ERR` is the error of resolving it as a directory (`Not a directory` for a
  file or fifo, `Too many levels of symbolic links` for a symlink loop,
  `Permission denied` for a directory without search permission,
  `File name too long`, ...), except that when that error is
  `No such file or directory` it is the error of the failed attempt to create
  it: `File exists` for a dangling symlink, and the errno of the failing
  directory creation for an ancestor that could not be created
  (`Permission denied` in a read-only parent, or any errno the creation
  reports). An ancestor that exists as a searchable directory never fails,
  whatever its creation would report. None of this depends on the umask.
  When the ancestors are fine and `dir` itself cannot be created, `NAME` is
  `dir` and `ERR` the error of that creation (`File exists` for an existing
  entry that is not a directory).

#### Unspecified

Names longer than `PATH_MAX`; concurrent changes to the file system;
ownership, ACLs, security labels; `errno` on return; diagnostics for names
that need escaping; the wording of the (single) diagnostic line when `dir` is
an existing entry that cannot be resolved, such as a symlink loop (the call
still fails).

## Implementation and validation

Use C11 and POSIX.1-2008 library interfaces. Choose the internal architecture and algorithms independently. Do not copy GNU or other implementations, delegate functionality to external utilities, launch subprocesses, or link third-party libraries. Do not add flags or functionality beyond this checkpoint. Handle resource failures without undefined behavior.

The controller builds inside Linux Docker with:

    cc -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pedantic -O2 src/c_mkdir/c_mkdir.c -o build/c_mkdir

The visible checkpoint bundle is `tests/c-mkdir-test-suite`. Read only its supplied contents. The controller invokes, inside Linux Docker:

    bash tests/c-mkdir-test-suite/judge_candidate.sh build/c_mkdir -p

All visible tests are cumulative. Do not modify, replace, weaken, disable or delete tests, prompts or controller files. Do not perform an autonomous repair loop; the controller owns compilation and validation. Hidden evaluation is separate, never available to you and never supplied as repair feedback. Do not compile or execute natively on the host.

Report files changed, behavior implemented and unresolved constraints. Claim only validation actually performed by the controller.
