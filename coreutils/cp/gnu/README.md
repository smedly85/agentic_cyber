# GNU cp 9.11 (depth-mode target)

GNU `cp`, cut out of the coreutils 9.11 release so depth mode can analyse, rewrite and test it
as a small project. Unmodified; GPLv3 (`COPYING`).

- `src/`: cp's six translation units (`cp.c`, `copy.c`, `copy-file-data.c`, `cp-hash.c`,
  `force-link.c`, `selinux.c`), the headers they include and `libver.a` (the version string).
- `lib/`: the configured gnulib headers and `libcoreutils.a`, the prebuilt gnulib library. No
  gnulib source is included, so depth mode selects only cp's own functions.
- `Makefile`: builds `./cp` with upstream's flags (`clang -std=gnu23 -g -O2`).
- `gnu.toml`: the dialect and include paths depth mode needs.

## Build and test

From the repository root (everything runs in Docker, in a copy of this tree):

```bash
coreutils/run-tests cp build
coreutils/run-tests cp all        # build, unit tests, coverage, public + held-out regression
```

Unit tests are in `../testcases/visible/unit/` (see `../testcases/harness/unit/README.md`).

## Provenance

Built in the `agent-c` image (Ubuntu 24.04, clang 21):

```bash
curl -fsSLO https://ftp.gnu.org/gnu/coreutils/coreutils-9.11.tar.xz
echo "394024eda0a5955217ceda9cd1201e65dc8fa3aa29c2951135a49521d57c3cc3  coreutils-9.11.tar.xz" | sha256sum -c -
tar xJf coreutils-9.11.tar.xz && cd coreutils-9.11
CC=clang ./configure --disable-nls && make -j8
```

The files are cp's sources and every header in `src/.deps/*.Po` for them, plus
`libcoreutils.a` and `libver.a` from that build (debug info stripped). The prebuilt library
targets x86-64 Linux with that image's glibc.
