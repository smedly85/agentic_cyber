# Contract `mode_adjust` (checkpoint 002)

```c
mode_t mode_adjust(mode_t oldmode, bool dir, mode_t umask_value,
                   const struct contract_mode_change *changes,
                   mode_t *pmode_bits);
```

Applies a compiled mode (`mode_compile`) to `oldmode` and returns the new mode
bits. Pure: no file system access, no output, the process umask is neither read
nor changed (`umask_value` is used instead). `mkdir -m MODE` uses
`mode_adjust(0777, true, umask, mode_compile(MODE), &bits)`.

## Inputs and outputs

- `oldmode`: only its mode bits (`07777`) are used; file-type bits are ignored.
- `dir`: `oldmode` belongs to a directory (true for every mkdir use).
- Returns the new mode, containing only bits within `07777`.
- If `pmode_bits` is not `NULL`, `*pmode_bits` receives the mask of mode bits
  the expression sets or clears (see below); `NULL` is allowed.

## Semantics (GNU Coreutils 9.11 chmod rules)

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

## Unspecified

`changes == NULL`; a handle not returned by this implementation's
`mode_compile`.
