# Contract `process_dir` (checkpoint 000)

```c
int process_dir(const char *dir);
```

Creates one command-line operand and reports a failure. This is the unit of
work `main` performs for each operand.

## Parameters

- `dir`: the operand, a byte string (not necessarily UTF-8); not modified.

## Result

Returns 0 when `dir` was created, otherwise writes exactly one diagnostic line
to stderr and returns 1. Never writes to stdout. On return the process umask
and working directory are what they were on entry. It does not depend on
`main` having run (diagnostics still start `mkdir: `).

## Effects

- `dir` is created as a directory with the permissions `0777` filtered by the
  process umask (`0777 & ~umask`); its special bits are what directory
  creation gives (on Linux: set-group-ID inherited from a set-group-ID
  parent, no set-user-ID, no sticky bit).
- Any existing entry named `dir` (directory, file, symlink, dangling symlink)
  is a failure (`File exists`), and so is a missing or non-directory
  ancestor; nothing is created then. A trailing slash and repeated slashes
  have their usual pathname meaning.

## Diagnostics (stderr, C locale)

`NAME` below is quoted with ASCII apostrophes, `'NAME'`; exact text is required
when the quoted name consists of printable ASCII other than `'` and `\`
(otherwise only the prefix up to `'` is required). `ERR` is `strerror(errno)`
of the failing operation.

- creation failed: `mkdir: cannot create directory 'NAME': ERR` with
  `NAME` = `dir`. Typical `ERR`: `File exists`, `No such file or directory`,
  `Not a directory`, `Permission denied`, and whatever errno a failing
  directory creation reports.

## Unspecified

Names longer than `PATH_MAX`; concurrent changes to the file system;
ownership, ACLs, security labels; `errno` on return; diagnostics for names
that need escaping.
