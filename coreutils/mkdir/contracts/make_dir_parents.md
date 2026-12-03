# Contract `make_dir_parents` (checkpoint 001)

```c
int make_dir_parents(const char *path);
```

Makes sure `path` exists as a directory, creating its missing ancestors (the
work behind `mkdir -p` for one name). Returns 0 on success, -1 with `errno` set
on failure.

## Effects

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

## Errors (return -1)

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

## Unspecified

Names longer than `PATH_MAX`; concurrent changes; ownership, ACLs, security
labels; the diagnostic text, if any.
