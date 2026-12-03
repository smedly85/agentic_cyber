# Task: Extend c_mkdir — checkpoint 002

Inherit only the previous validated implementation from this same lineage. Preserve all behavior established at earlier checkpoints.

Modify only `src/c_mkdir/c_mkdir.c`; executable: `build/c_mkdir`.

Accept one or more directory operands. Create each named final directory; missing parents, existing entries (including directories), permission failures and incompatible path components are errors. Do not read stdin. Without -m, successful creation uses 0777 masked by the process umask. Exercise umasks 0000, 0022 and 0077. Process operands in order and continue after per-operand errors. Exit 0 only if all operands succeed, otherwise 1; stdout is empty, successful stderr is empty, and failures produce diagnostics identifying the operand. Diagnostics follow GNU 9.11 wording where the visible corpus asserts exact text, with program name `mkdir`.

Accept `--` as the option terminator; subsequent arguments, including dash-prefixed names, are literal operands. Bare `-` is an operand. Parse supported options before mutation, including options following operands. Unknown options and missing operands produce stderr and status 1. No other options are supported. Paths are byte strings, not necessarily UTF-8. Directory symlinks in parent components are traversed; do not replace symlinks or nondirectories. Permission, allocation and I/O failures must be diagnosed without crashing. Ownership, ACLs, extended attributes, security labels and concurrent filesystem mutation are excluded.

## Cumulative checkpoint behavior

Add `-p` / `--parents`, idempotently. Create missing path components. Existing directories, including a symlink resolving to a directory, succeed without permission changes. Existing nondirectories still fail. New intermediate parents have permissions (0777 masked by umask) with owner write and search permission ensured, as GNU mkdir -p requires. Without -m, new final directories use the normal umask-derived mode. Repeated slashes, trailing slashes and dot components must retain normal pathname semantics.

Add `-m MODE`, `-mMODE`, `--mode MODE` and `--mode=MODE`. Last mode wins; reject invalid or empty mode arguments before creating operands, with `invalid mode` on stderr and status 1. An empty whole argument is distinct from a valid empty symbolic assignment such as `o=`.

Explicit modes override ordinary creation permissions. Numeric modes are octal (base eight), with or without a leading zero, in the range 0000..7777. Preserve requested special bits as well as ordinary permissions, independently of the process umask.

Symbolic modes use GNU Coreutils 9.11 directory semantics with `a=rwx` as the point of departure, not 0777 already reduced by umask. Accept u/g/o/a selectors, ASCII +, - and = operators, rwxXst permissions and permission-copy u/g/o, with comma-separated clauses and successive operations evaluated in order. The + operator adds permissions, - removes them, and = replaces the selected permissions, subject to the directory special-bit rules below. Each operation uses the mode resulting from preceding operations. Permission copying copies the source class's ordinary read/write/search bits to the selected classes. Conditional X supplies search permission for directories. Empty assignments clear selected ordinary permissions and are valid even at the end of an expression.

With explicit who (including a), ordinary symbolic permission changes are independent of umask. With omitted who, + and - affect only ordinary permission bits not protected by the process umask; = replaces ordinary permissions with the requested permissions filtered by that umask, clearing other ordinary permissions. This is symbolic evaluation, not a blanket umask applied again to the resulting mode. Support process umasks 0000, 0022 and 0077.

Preserve GNU special-bit semantics, including inherited directory set-user-ID/set-group-ID bits when the mode does not explicitly override them. Numeric modes of four or fewer octal digits preserve unspecified directory set-ID bits; five or more octal digits explicitly clear unspecified set-ID bits. s addresses set-user-ID for u and set-group-ID for g; t addresses sticky for o (including a or omitted who). Ordinary assignments preserve directory set-user-ID and set-group-ID bits unless explicitly addressed; sticky clearing follows the selected assignment. A new directory's ordinary permissions are exactly those the mode yields, also when special bits are involved: `+t`, `a+t` and `a=rwx,+t` all give 1777 under each of the three umasks above, `-s` gives 0777, and in a set-group-ID parent `g+s` gives 2777. GNU Coreutils 9.11 deviates here: it drops group and other write permission when the mode sets the sticky bit or addresses the set-user-ID or set-group-ID bit (`+t` gives 1755). That is a GNU bug, not required behavior, and no test expects it. Do not substitute host-native behavior.

With parents enabled, explicit modes apply only to newly created final directories. Newly created intermediate parents retain the parents-checkpoint umask rule with owner write and search ensured. Existing directories retain all permissions, including special bits; -m does not chmod existing final directories accepted by -p.

Use the GNU Coreutils 9.11 [mkdir documentation](https://www.gnu.org/software/coreutils/manual/html_node/mkdir-invocation.html) and [file-permissions rules](https://www.gnu.org/software/coreutils/manual/html_node/File-permissions.html), with the pinned Linux oracle resolving ambiguities (except for the GNU deviation described above). No options outside this cumulative checkpoint are added.

## Function contracts

Besides the command-line behaviour above, `src/c_mkdir/c_mkdir.c` must define the functions below, cumulatively: every contract introduced at this checkpoint or an earlier one. Each must be a non-static (external) function with exactly the signature shown, written in your single C11 file; declare the prototypes yourself (do not include a contract header). A contract never changes once introduced.

| contract | symbol | introduced at checkpoint |
|---|---|---|
| `main` | `mkdir_main` | 000 |
| `process_dir` | `process_dir` | 000 |
| `make_dir_parents` | `make_dir_parents` | 001 |
| `mkancesdirs` | `mkancesdirs` | 001 |
| `process_dir_parents` | `process_dir_parents` | 001 |
| `make_dir_parents_mode` | `make_dir_parents_mode` | 002 (new) |
| `mode_adjust` | `mode_adjust` | 002 (new) |
| `mode_compile` | `mode_compile` | 002 (new) |
| `mode_free` | `mode_free` | 002 (new) |
| `process_dir_mode` | `process_dir_mode` | 002 (new) |

These functions fix observable behaviour only: return value, `errno`, effects on the file system, the umask and the working directory, and output. Everything else about the design is yours: the file's organisation, any other helpers, data structures and algorithms. Do not imitate GNU Coreutils' internal structure; an independent design that meets these contracts is what is wanted.

How the controller checks them: after the regression cases, the checkpoint judge compiles `src/c_mkdir/c_mkdir.c` a second time with the build command given below plus `-Dmain=mkdir_main -include contract.h` (the `contract.h` of this checkpoint), so `main` becomes the `mkdir_main` symbol and a contract defined with another signature, or `static`, is a compile error. The object is linked into each contract test program and the 281 visible tests selected for this checkpoint are run; the feedback lists each as pass, fail (with the failed assertion), skip, missing (a contract the test calls is not defined) or build_failed. The tests call the functions directly, each in a forked child inside a fresh temporary directory. Failures are injected only at the libc boundary (link-time wrappers of `mkdir`, `mkdirat`, `chmod`, `fchmod`, `fchmodat` and `lchmod`), so create directories and change modes through those libc functions, not through `syscall(2)`. The visible tests, `contract.h` and the test harness are in `tests/c-mkdir-test-suite/contract/` (`tests.json` lists the selected tests and the exact build commands). Hidden contract tests check the same behaviour with other names, modes and values; they are never shown and never used as feedback.

The contracts specify correct behaviour. Where GNU Coreutils 9.11 deviates from it, follow the contract: such tests are written `CONTRACT_TEST_GNU_BUG` (10 of the visible tests here) and are ordinary tests for your program, which must pass them. The regression cases never require a GNU deviation either.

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
- Supported options: `-p`, `--parents` (given any number of times);
  `-m MODE`, `-mMODE`, `--mode MODE`, `--mode=MODE`. Short options may be
  grouped (`-pm 700`). If `-m` is given several times the last one counts
  (only it is checked: an invalid earlier one is ignored). Every other word
  starting with `-` is an unsupported option.
- Errors detected before any directory is created, each giving exit status 1
  and creating nothing:
  - no operand: stderr is exactly
    `mkdir: missing operand\nTry 'mkdir --help' for more information.\n`
    (also when the only arguments are options or `--`);
  - an unsupported option: stderr starts with `mkdir: ` and ends with the line
    `Try 'mkdir --help' for more information.` (the wording of the first line
    is not part of this contract).
    The same holds for an option given an argument it does not take
    (`--parents=yes`) and for `-m`/`--mode` as the last word, without its
    argument.
  - an invalid mode (see `mode_compile.md`, including the empty string):
    stderr is exactly `mkdir: invalid mode 'MODE'\n` with `MODE` quoted as in
    `process_dir.md`. A missing operand is reported instead of an invalid mode
    when both apply.
- Then each operand is processed in command-line order:
  - without `-m`: exactly as `process_dir` specifies, or, when `-p` was
    given, as `process_dir_parents` specifies;
  - with `-m MODE`: exactly as `process_dir_mode(operand, parents, mode,
    mode_bits)` specifies, where `parents` is whether `-p` was given and
    `mode`, `mode_bits` are the result and the mask of applying MODE to
    `0777` for a directory under the starting umask
    (`mode_adjust(0777, true, umask, mode_compile(MODE), &mode_bits)`).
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

### Contract `make_dir_parents_mode` (checkpoint 002)

```c
int make_dir_parents_mode(const char *path, mode_t mode, mode_t mode_bits);
```

`make_dir_parents` with an explicit mode for the final directory (the work
behind `mkdir -p -m MODE` for one name). Returns 0 on success, -1 with `errno`
set on failure.

#### Parameters

- `path`: a byte string; not modified.
- `mode`, `mode_bits`: as in `process_dir_mode.md` (the umask is **not**
  applied to `mode`; `mode_bits` is the mask of bits the mode expression
  sets or clears).

#### Effects

- Everything `make_dir_parents.md` specifies (ancestors, existing
  directories, pathname rules, independence from `errno`, file descriptors
  and an unreadable working directory, umask and working directory unchanged
  on return, output), except the mode of a newly created `path`.
- A newly created `path` ends with the mode rule of `process_dir_mode.md`
  (point 3): permission bits `mode & 0777` whatever the umask, special bits
  selected by `mode_bits` as in `mode`, others as directory creation gives.
- An existing directory `path` (or a symlink to one) is success and is left
  completely unchanged, whatever `mode` and `mode_bits`.

#### Errors (return -1)

Those of `make_dir_parents.md`, plus:

| situation | errno |
|---|---|
| the mode change after creating `path` fails | the errno of that change (the new directory stays) |

#### Unspecified

Those of `make_dir_parents.md`.

### Contract `mode_adjust` (checkpoint 002)

```c
mode_t mode_adjust(mode_t oldmode, bool dir, mode_t umask_value,
                   const struct contract_mode_change *changes,
                   mode_t *pmode_bits);
```

Applies a compiled mode (`mode_compile`) to `oldmode` and returns the new mode
bits. Pure: no file system access, no output, the process umask is neither read
nor changed (`umask_value` is used instead). `mkdir -m MODE` uses
`mode_adjust(0777, true, umask, mode_compile(MODE), &bits)`.

#### Inputs and outputs

- `oldmode`: only its mode bits (`07777`) are used; file-type bits are ignored.
- `dir`: `oldmode` belongs to a directory (true for every mkdir use).
- Returns the new mode, containing only bits within `07777`.
- If `pmode_bits` is not `NULL`, `*pmode_bits` receives the mask of mode bits
  the expression sets or clears (see below); `NULL` is allowed.

#### Semantics (GNU Coreutils 9.11 chmod rules)

Operations are applied left to right, each to the mode produced by the ones
before. Notation: *who* mask = union of `u` = `04700`, `g` = `02070`,
`o` = `01007`, `a` = `07777`.

1. **Octal** `N` (whole string): like `=` with every class, the value `N`.
   For a directory, set-user-ID and set-group-ID bits of `oldmode` are kept
   unless `N` mentions them: with 1-4 digits a set-ID bit is mentioned only if
   it is set in `N`; with 5 or more digits all bits are mentioned (so `00700`
   clears inherited set-ID bits, `700` keeps them). For a non-directory every
   bit is replaced. Affected bits: `07777` minus the kept set-ID bits.
2. **Symbolic** operation: compute the bit value
   - letters: `r` = `0444`, `w` = `0222`, `x` = `0111`, `s` = `06000`,
     `t` = `01000`; `X` = `0111` if the file is a directory or any execute bit
     is set in the current mode, else nothing;
   - copy `u`/`g`/`o`: take that class's read, write and execute bits of the
     current mode and replicate each present bit to all three classes;
   - octal digits (`-755`, `=640`): the value `N` for every class, never
     filtered by the umask; such an operation mentions every bit, so no set-ID
     bit is kept.

   Restrict the value to the *who* mask; with no who letters, restrict it
   to the bits **not** in `umask_value` instead. For a directory, set-user-ID
   and set-group-ID bits are never changed by an operation that does not
   mention them (an operation mentions the set-ID bits that `s` names within
   its who mask, or both set-ID bits for `s` without who letters).
   - `+` sets the value's bits; affected bits = the value.
   - `-` clears them; affected bits = the value.
   - `=` with who letters: the bits under the who mask become the value, other
     bits are kept; with no who letters: every bit becomes the value (except
     kept directory set-ID bits). Affected bits = the who mask (all bits
     without who), minus kept directory set-ID bits.
3. `*pmode_bits` is the union of the affected bits of all operations. It
   counts bits even when the operation did not change them (`u-x` on `0644`
   reports `0100`).

Examples for a directory, `oldmode = 0777`, umask `022`:

| mode | result | affected |
|---|---|---|
| `700` | `0700` | `01777` |
| `go-w` | `0755` | `0022` |
| `-w` | `0577` | `0200` |
| `=rx` | `0555` | `01777` |
| `g+s` | `02777` | `02000` |
| `+t` | `01777` | `01000` |
| `a=X` | `0111` | `01777` |
| `u=rw,g=u` | `0667` | `0770` |

#### Unspecified

`changes == NULL`; a handle not returned by this implementation's
`mode_compile`.

### Contract `mode_compile` (checkpoint 002)

```c
struct contract_mode_change;   /* opaque: completed by each implementation */
struct contract_mode_change *mode_compile(const char *mode_string);
```

Checks and compiles a `-m` argument (a mode string). Returns a handle for `mode_adjust`, or
`NULL` if `mode_string` is not a valid mode.

#### Handle

- The handle is an opaque pointer whose type each implementation defines
  itself (`struct contract_mode_change { ... };`); its layout and how it is
  allocated are free.
- The caller releases it with `mode_free` (see `mode_free.md`); callers may
  also never release it.
- A handle can be used by any number of `mode_adjust` calls, with any old mode,
  file type and umask; compiling does not depend on the umask or on any file.
- Releasing a handle with `mode_free` releases everything compiling it
  allocated, and a rejected string (`NULL`) leaves nothing allocated.
- Running out of memory may end the process with a diagnostic on stderr and
  a non-zero exit status (not by a signal); it must not return `NULL` for a
  valid mode or a partial handle.

#### Accepted syntax (the chmod syntax of GNU Coreutils 9.11)

A valid mode is either:

1. **Octal**: one or more digits `0`-`7` and nothing else, with value at most
   `07777` (leading zeros allowed, any count). `8`, `9`, signs, spaces or a
   value above `07777` make it invalid.
2. **Symbolic**: one or more clauses separated by single commas. A clause is
   zero or more *who* letters from `ugoa`, followed by one or more
   *operations*. An operation is an operator `+`, `-` or `=` followed by
   either
   - zero or more permission letters from `rwxXst`, or
   - exactly one of `u`, `g`, `o` (copy that class's current permissions), or
   - octal digits (value at most `07777`), allowed only when the clause has no
     who letters and the operation ends the clause (e.g. `-755`, `=640`).

   Examples: `u=rwx,go=`, `a+t`, `+t`, `=`, `o=`, `g=u`, `u-r+w`, `a+r-w=x`,
   `-755`.

Invalid: the empty string; who letters without an operator (`u`, `ugo`);
permission letters without an operator (`rwx`); unknown letters (`u+q`,
`z+r`); empty clauses (`,`, `u=rwx,`, `a=r,,`, `,u+x`); octal digits after who
letters or followed by more text.

#### Unspecified

`mode_string == NULL`; the handle's contents.

### Contract `mode_free` (checkpoint 002)

```c
void mode_free(struct contract_mode_change *changes);
```

Releases a handle returned by `mode_compile`.

- `changes == NULL`: does nothing.
- Otherwise `changes` must be a handle this implementation's `mode_compile`
  returned and that was not released yet; afterwards everything compiling it
  allocated is released (no leak, observed through the allocator), and the
  handle must not be used again.
- No output, no file-system access; `errno`, the umask and the working
  directory are unchanged.

#### Unspecified

Releasing a handle twice; releasing a pointer `mode_compile` did not return.

### Contract `process_dir_mode` (checkpoint 002)

```c
int process_dir_mode(const char *dir, bool parents, mode_t mode, mode_t mode_bits);
```

Creates one command-line operand with an explicit mode and reports a failure:
the unit of work `main` performs for each operand when `-m` is given.

#### Parameters

- `dir`: the operand, a byte string; not modified.
- `parents`: also create missing ancestors, and accept an existing directory
  (`-p`).
- `mode`: the mode (permission bits, and possibly set-user-ID 04000,
  set-group-ID 02000, sticky 01000) a newly created `dir` ends with. **The
  umask is not applied to `mode`.**
- `mode_bits`: the mode bits that the `-m` expression explicitly sets or
  clears (the mask `mode_adjust` reports).

Calls that checkpoints exercise: any `mode`/`mode_bits` that
`mode_adjust(0777, true, umask, changes, &mode_bits)` can produce.

#### Result

Returns 0 when `dir` exists afterwards as the call requires, otherwise writes
exactly one diagnostic line to stderr and returns 1. Never writes to stdout.
On return the process umask and working directory are what they were on
entry.

#### Effects

1. Without `parents`: as `process_dir(dir)` (an existing entry of any type is
   a failure, `File exists`), except for the mode of the new directory
   (point 3).
2. With `parents`: as `process_dir_parents(dir)`: ancestors are created with
   `(0777 & ~umask) | 0300` whatever `mode` is; an existing directory `dir`
   (or a symlink to one) is success and is left completely unchanged, whatever
   `mode` and `mode_bits`. Only the mode of a newly created `dir` differs
   (point 3).
3. A newly created `dir` ends with exactly this mode:
   - permission bits: `mode & 0777`, whatever the umask;
   - each special bit (set-user-ID, set-group-ID, sticky) selected by
     `mode_bits`: as in `mode`;
   - each special bit not selected by `mode_bits`: what directory creation
     gives (on Linux: set-group-ID inherited from a set-group-ID parent; no
     set-user-ID, no sticky bit).

   For example, with umask `022`: `mode = 01777, mode_bits = 01000` (what
   `-m +t` gives) yields `01777`; `mode = 02777, mode_bits = 02000`
   (`-m g+s`) yields `02777`, also inside a set-group-ID parent;
   `mode = 0700, mode_bits = 01777` (`-m 700`) yields `0700`, or `02700`
   inside a set-group-ID parent. The directory may pass through more
   restrictive modes while it is being set up; only the final mode is
   specified.
4. If setting the final mode needs a mode change after creation and that
   change fails, the directory stays, and the call fails.

#### Diagnostics (stderr, C locale)

As `process_dir.md` and, with `parents`, `process_dir_parents.md` specify for
a failed creation (none of it depends on `mode`/`mode_bits`), plus:

- the mode change after creation failed:
  `mkdir: cannot change permissions of 'NAME': ERR` with `NAME` = `dir`.

#### Unspecified

Those of `process_dir.md` and `process_dir_parents.md`; behaviour when
`mode`/`mode_bits` are not something `mode_adjust` can produce from `0777`.

## Implementation and validation

Use C11 and POSIX.1-2008 library interfaces. Choose the internal architecture and algorithms independently. Do not copy GNU or other implementations, delegate functionality to external utilities, launch subprocesses, or link third-party libraries. Do not add flags or functionality beyond this checkpoint. Handle resource failures without undefined behavior.

The controller builds inside Linux Docker with:

    cc -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pedantic -O2 src/c_mkdir/c_mkdir.c -o build/c_mkdir

The visible checkpoint bundle is `tests/c-mkdir-test-suite`. Read only its supplied contents. The controller invokes, inside Linux Docker:

    bash tests/c-mkdir-test-suite/judge_candidate.sh build/c_mkdir -p -m

All visible tests are cumulative. Do not modify, replace, weaken, disable or delete tests, prompts or controller files. Do not perform an autonomous repair loop; the controller owns compilation and validation. Hidden evaluation is separate, never available to you and never supplied as repair feedback. Do not compile or execute natively on the host.

Report files changed, behavior implemented and unresolved constraints. Claim only validation actually performed by the controller.
