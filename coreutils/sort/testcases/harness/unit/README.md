# Unit tests for GNU sort's functions

Function-level tests for the GNU sort in `coreutils/sort/gnu/`. They test every function in
`sort.c` (the 101 compiled in this build) and in the gnulib modules included as source, as for
cp:

| `<tu>` | Source |
|---|---|
| `sort` | `src/sort.c` (all signatures are listed in `test_sort_smoke.c`) |
| `strnumcmp`, `filevercmp`, `memcoll`, `xmemcoll`, `heap`, `readtokens0` | `lib/` |

Two functions are named `numcompare`: sort.c's static one is tested under `sort`, and
`strnumcmp-in.h`'s under `strnumcmp`. There is no OpenSSL in this build, so `link_failure` and
`symbol_address` are not compiled.

## Running

From the repository root:

```bash
coreutils/run-tests sort unit                       # every test
coreutils/run-tests sort unit T='test_heap_*.c'     # one area
coreutils/run-tests sort coverage
coreutils/run-tests sort unit --project DIR         # against another sort tree
```

Tests run twice, as a normal user and as root (see the cp unit README).

## GNU bugs (9 strict xfails)

- An invalid `--sort=WORD` or `--check=WORD` exits 1, the status reserved for "input not
  sorted" (`ARGMATCH_DIE`, `lib/config.h`; 2 tests).
- `-S` with an overflowing number and a `b` or `%` suffix says "invalid suffix" rather than
  "too large".
- With blank field separators and a blank decimal point, the "treated as a decimal point"
  warning also requires a thousands separator (`sort.c:2712`).
- With stdin or stdout closed, ordinary and temporary files can be opened as descriptor 0
  or 1. Then `sort -m - in <&-` reads `in` twice, and `--compress-program` fails or
  decompresses the wrong stream (`sort.c:1000`, `1323`; 4 tests).
- `--help` hyperlink anchors don't stop at a TAB (`system.h` `oputs_`).

## Writing tests

As for cp (see `coreutils/cp/testcases/harness/unit/README.md`). Use `#define main sort_main`.

- sort keeps its configuration in globals (`keylist`, `tab`, `reverse`, ...), so set what the
  function reads.
- Call `inittables ()` before comparing with `-b -d -f -i -M`, and set the locale explicitly.
- Lines passed to `compare`/`keycompare` include the trailing delimiter in their length.
- `-R` is deterministic with `random_md5_state_init ("file")`.
- sort fails with exit 2; `-c` disorder is exit 1.
