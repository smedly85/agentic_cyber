# Unit tests for GNU mv's functions

Function-level tests for the GNU mv in `coreutils/mv/gnu/`. Every function in mv's seven
translation units (`mv`, `remove`, `copy`, `copy-file-data`, `cp-hash`, `force-link`,
`selinux`) is tested directly, as for cp. The build is in this directory; the tests are in
`../../visible/unit/`.

## Shared with cp

The copy layer (`copy.c`, `copy-file-data.c`, `cp-hash.c`, `force-link.c`, `selinux.c`) is
byte-identical to cp's, and cp's unit tests already cover it. `make shared` compiles cp's
copy-layer tests unchanged and links them with mv's objects, so a rewrite of mv's copy layer
is held to the same tests. mv's own tests cover `mv.c`, `remove.c` and the move-specific paths:
rename, `RENAME_NOREPLACE`/`RENAME_EXCHANGE`, cross-device copy and remove, backups on move,
`-n`/`-u`/`-f`/`-i`, moving a directory into itself, and hard-link and same-file checks.

## Running

From the repository root:

```bash
coreutils/run-tests mv unit                     # mv's tests, then cp's copy-layer tests
coreutils/run-tests mv unit T='test_remove_*.c' # one area (skips the shared tests)
coreutils/run-tests mv coverage
coreutils/run-tests mv unit --project DIR       # against another mv tree
```

Tests run twice, as a normal user and as root (see the cp unit README). `make shared` needs
cp's unit directory, so mount `coreutils/`, not just `coreutils/mv`.

## GNU bugs (10 strict xfails)

- `--strip-trailing-slashes` with two operands fails with "Not a directory" (`mv.c:477`).
- `--exchange` with a missing destination reports "Unknown error -1" (`copy.c:1755`; 2 tests).
- If the final rename fails after `--backup` moved the destination aside, the backup is not
  restored (`copy.c:2225`).
- `--backup=numbered` in an unreadable directory can loop forever (gnulib `backupfile.c`).
- `--help` hyperlink anchors don't stop at a TAB (`system.h:634`).
- `fts_skip_tree` on an error or cycle entry swallows the next entry (`remove.c:577`;
  3 tests).
- A declined non-directory under `rm -i` does not mark its parent directories
  (`remove.c:570`). mv never prompts this way.

## Writing tests

As for cp (see `coreutils/cp/testcases/harness/unit/README.md`). The `<tu>` names are the
seven above; the file holding `main` uses `#define main mv_main`.
