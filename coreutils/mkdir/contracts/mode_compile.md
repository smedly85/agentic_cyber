# Contract `mode_compile` (checkpoint 002)

```c
struct contract_mode_change;   /* opaque: completed by each implementation */
struct contract_mode_change *mode_compile(const char *mode_string);
```

Checks and compiles a `-m` argument (a mode string). Returns a handle for `mode_adjust`, or
`NULL` if `mode_string` is not a valid mode.

## Handle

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

## Accepted syntax (the chmod syntax of GNU Coreutils 9.11)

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

## Unspecified

`mode_string == NULL`; the handle's contents.
