# Contract `process_dir_parents` (checkpoint 001)

```c
int process_dir_parents(const char *dir);
```

Creates one command-line operand together with its missing ancestors and
reports a failure: the unit of work `main` performs for each operand when
`-p` is given.

## Result

Returns 0 when `dir` exists afterwards as a directory (or a symlink to one),
otherwise writes exactly one diagnostic line to stderr and returns 1. Never
writes to stdout. On return the process umask and working directory are what
they were on entry. It does not depend on `main` having run (diagnostics still
start `mkdir: `).

## Effects

Exactly those of `make_dir_parents(dir)`: missing ancestors are created first,
in order from the root of the name, with `(0777 & ~umask) | 0300`; existing
ancestors (directories, or symlinks resolving to directories) are used as they
are and never changed; a missing `dir` is created with `0777 & ~umask`; an
existing directory `dir` (or a symlink to one) is success and is not changed;
any other existing entry named `dir` is a failure (`File exists`).

## Diagnostics (stderr, C locale)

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

## Unspecified

Names longer than `PATH_MAX`; concurrent changes to the file system;
ownership, ACLs, security labels; `errno` on return; diagnostics for names
that need escaping; the wording of the (single) diagnostic line when `dir` is
an existing entry that cannot be resolved, such as a symlink loop (the call
still fails).
