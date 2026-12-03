# Contract `mkancesdirs` (checkpoint 001)

```c
int mkancesdirs(const char *path);
```

Makes sure every ancestor directory of `path` exists; `path`'s own last
component is not created, checked or changed. Returns 0 on success, -1 with
`errno` set on failure.

## Which names are ancestors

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

## Effects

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

## Errors (return -1)

`errno` describes the first ancestor that could not be made or used:

| situation | errno |
|---|---|
| an existing ancestor is not a directory (file, symlink to a file) | `ENOTDIR` |
| a missing ancestor cannot be created | the errno of that creation, e.g. `EACCES` (unwritable parent), `EROFS`, `ENOSPC` |
| an existing ancestor cannot be searched | `EACCES` |
| an ancestor is a dangling symlink | `EEXIST` |
| an ancestor is a symlink loop | `ELOOP` or `EEXIST` |

## Unspecified

Names longer than `PATH_MAX`; concurrent changes; whether an implementation
changes directory internally (only the state on return is specified).
