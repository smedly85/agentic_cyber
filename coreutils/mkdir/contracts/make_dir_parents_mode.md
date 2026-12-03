# Contract `make_dir_parents_mode` (checkpoint 002)

```c
int make_dir_parents_mode(const char *path, mode_t mode, mode_t mode_bits);
```

`make_dir_parents` with an explicit mode for the final directory (the work
behind `mkdir -p -m MODE` for one name). Returns 0 on success, -1 with `errno`
set on failure.

## Parameters

- `path`: a byte string; not modified.
- `mode`, `mode_bits`: as in `process_dir_mode.md` (the umask is **not**
  applied to `mode`; `mode_bits` is the mask of bits the mode expression
  sets or clears).

## Effects

- Everything `make_dir_parents.md` specifies (ancestors, existing
  directories, pathname rules, independence from `errno`, file descriptors
  and an unreadable working directory, umask and working directory unchanged
  on return, output), except the mode of a newly created `path`.
- A newly created `path` ends with the mode rule of `process_dir_mode.md`
  (point 3): permission bits `mode & 0777` whatever the umask, special bits
  selected by `mode_bits` as in `mode`, others as directory creation gives.
- An existing directory `path` (or a symlink to one) is success and is left
  completely unchanged, whatever `mode` and `mode_bits`.

## Errors (return -1)

Those of `make_dir_parents.md`, plus:

| situation | errno |
|---|---|
| the mode change after creating `path` fails | the errno of that change (the new directory stays) |

## Unspecified

Those of `make_dir_parents.md`.
