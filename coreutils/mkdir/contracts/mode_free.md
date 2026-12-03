# Contract `mode_free` (checkpoint 002)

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

## Unspecified

Releasing a handle twice; releasing a pointer `mode_compile` did not return.
