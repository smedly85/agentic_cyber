# Contract `process_dir_mode` (checkpoint 002)

```c
int process_dir_mode(const char *dir, bool parents, mode_t mode, mode_t mode_bits);
```

Creates one command-line operand with an explicit mode and reports a failure:
the unit of work `main` performs for each operand when `-m` is given.

## Parameters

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

## Result

Returns 0 when `dir` exists afterwards as the call requires, otherwise writes
exactly one diagnostic line to stderr and returns 1. Never writes to stdout.
On return the process umask and working directory are what they were on
entry.

## Effects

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

## Diagnostics (stderr, C locale)

As `process_dir.md` and, with `parents`, `process_dir_parents.md` specify for
a failed creation (none of it depends on `mode`/`mode_bits`), plus:

- the mode change after creation failed:
  `mkdir: cannot change permissions of 'NAME': ERR` with `NAME` = `dir`.

## Unspecified

Those of `process_dir.md` and `process_dir_parents.md`; behaviour when
`mode`/`mode_bits` are not something `mode_adjust` can produce from `0777`.
