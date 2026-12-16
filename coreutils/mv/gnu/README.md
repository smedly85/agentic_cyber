# GNU mv 9.11 (depth-mode target)

GNU `mv`, cut out of the coreutils 9.11 release so depth mode can analyse, rewrite and test it
as a small project. Unmodified; GPLv3 (`COPYING`).

- `src/`: mv's seven translation units, the headers they include and `libver.a`. They are
  `mv.c`, `remove.c` (used to delete a source directory after a cross-device copy) and the copy
  layer shared with cp (`copy.c`, `copy-file-data.c`, `cp-hash.c`, `force-link.c`,
  `selinux.c`), byte-identical to `coreutils/cp/gnu/src/`.
- `lib/`: the configured gnulib headers and the prebuilt `libcoreutils.a`. No gnulib source is
  included, so depth mode selects only mv's own functions.
- `Makefile`: builds `./mv` with upstream's flags (`clang -std=gnu23 -g -O2`).
- `gnu.toml`: the dialect and include paths depth mode needs.

## Build and test

From the repository root (everything runs in Docker, in a copy of this tree):

```bash
coreutils/run-tests mv build
coreutils/run-tests mv all        # build, unit tests, coverage, public + held-out regression
```

`coreutils/run-tests mv unit` also runs cp's copy-layer unit tests against this tree
(`make shared`). Unit tests are in `../testcases/visible/unit/` (see
`../testcases/harness/unit/README.md`).

## Provenance

Built in the `agent-c` image (Ubuntu 24.04, clang 21) from the same coreutils 9.11 tarball as
cp (sha256 `394024eda0a5955217ceda9cd1201e65dc8fa3aa29c2951135a49521d57c3cc3`), with
`CC=clang ./configure --disable-nls && make`. The files are mv's sources (`src/local.mk`) and
every header in their `src/.deps/*.Po`, plus `libcoreutils.a` and `libver.a` from that build
(debug info stripped). The prebuilt library targets x86-64 Linux with that image's glibc.
