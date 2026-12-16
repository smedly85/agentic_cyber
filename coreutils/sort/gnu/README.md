# GNU sort 9.11 (depth-mode target)

GNU `sort`, cut out of the coreutils 9.11 release so depth mode can analyse, rewrite and test
it. Unmodified; GPLv3 (`COPYING`).

`sort.c` is one large file (about 5000 lines, 101 functions in this build). The gnulib modules
that decide how sort compares and reads lines are included as source:

- `src/`: `sort.c`, its headers and `libver.a`.
- `lib/`: the gnulib sources `strnumcmp.c` (`-n`), `filevercmp.c` (`-V`), `memcoll.c` and
  `xmemcoll.c` (locale collation), `heap.c` (the merge queue for parallel sorting) and
  `readtokens0.c` (`--files0-from`); the configured headers; and the prebuilt rest of gnulib,
  `libcoreutils.a`. Those six modules were removed from the archive, so a rewrite that drops
  one fails to link instead of silently using the archive's copy.
- `Makefile`: builds `./sort` with upstream's flags (`clang -std=gnu23 -g -O2`).
- `gnu.toml`: the dialect and include paths depth mode needs.

Everything else sort calls (option parsing, `-R`'s random source and md5, memory sizing,
`--debug` widths, quoting, allocators) stays prebuilt. There are no OpenSSL headers in the
image, so `-R` uses gnulib's md5. `./sort` needs only glibc and still runs threads
(`--parallel`).

## Build and test

From the repository root (everything runs in Docker, in a copy of this tree):

```bash
coreutils/run-tests sort build
coreutils/run-tests sort unit [T='test_heap_*.c']
coreutils/run-tests sort all      # build, unit tests, coverage, public + held-out regression
```

Unit tests are in `../testcases/visible/unit/` (see `../testcases/harness/unit/README.md`).

## Provenance

Built in the `agent-c` image (Ubuntu 24.04, glibc 2.39, clang 21) from the coreutils 9.11
tarball (sha256 `394024eda0a5955217ceda9cd1201e65dc8fa3aa29c2951135a49521d57c3cc3`), with
`CC=clang ./configure --disable-nls && make`. The files are `sort.c`, the six gnulib `.c`
files and every header in their `.deps/*.Po`, plus `libcoreutils.a` (minus those six members)
and `libver.a` from that build (debug info stripped). The prebuilt library targets x86-64
Linux with that image's glibc.
