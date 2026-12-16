# GNU grep 3.12 (depth-mode target)

GNU `grep`, cut out of the grep 3.12 release so depth mode can analyse, rewrite and test it as
a small project. Unmodified; GPLv3 (`COPYING`).

grep's matchers are split between its own code and gnulib, so the library modules that carry
matching and file selection are included as source:

- `src/`: grep's six translation units (`grep.c`, `dfasearch.c`, `kwsearch.c`, `kwset.c`,
  `pcresearch.c`, `searchutils.c`) and their headers. The version string is in
  `lib/config.h`.
- `lib/`: the sources `dfa.c` (the `-G`/`-E` matcher), `localeinfo.c`, `exclude.c`
  (`--include`/`--exclude`) and `colorize.c` (`--color`); the configured headers;
  `libgreputils.a`, the prebuilt rest of gnulib; and `pcre2/`. The four modules were removed
  from the archive, so a rewrite that drops one fails to link. Other regular expressions use
  glibc's `re_search`.
- `lib/pcre2/`: for `-P`. The oracle links Debian's PCRE2 10.42 dynamically. The `agent-c`
  image has no PCRE2 headers, so this folder holds Debian's static build of the same package,
  copied from the oracle image: `pcre2.h`, `libpcre2-8.a` and its BSD licence. `./grep` links
  it statically and needs only glibc.
- `Makefile`: builds `./grep` with upstream's flags and link order.
- `gnu.toml`: the dialect, `-DHAVE_CONFIG_H` and include paths depth mode needs.

## Build and test

From the repository root (everything runs in Docker, in a copy of this tree):

```bash
coreutils/run-tests grep build
coreutils/run-tests grep unit [T='test_dfa_*.c']
coreutils/run-tests grep all      # build, unit tests, coverage, public + held-out regression
coreutils/run-tests grep regression --all --oracle    # the same cases against the oracle's grep
```

Unit tests are in `../testcases/visible/unit/` (see `../testcases/harness/unit/README.md`).

## Provenance

Built in the `agent-c` image (Ubuntu 24.04, clang 21):

```bash
curl -fsSLO https://ftp.gnu.org/gnu/grep/grep-3.12.tar.xz
echo "2649b27c0e90e632eadcd757be06c6e9a4f48d941de51e7c0f83ff76408a07b9  grep-3.12.tar.xz" | sha256sum -c -
tar xJf grep-3.12.tar.xz && cd grep-3.12
CC=clang PCRE_CFLAGS=-I$PWD/../pcre/include PCRE_LIBS="-L$PWD/../pcre/lib -lpcre2-8" \
  ./configure --disable-nls && make -j8     # ../pcre holds the files in lib/pcre2
```

The files are grep's sources (`src/Makefile.am`), the four library `.c` files plus
`colorize-posix.c`, and every header in their `.deps/*.Po`, plus `libgreputils.a` (minus those
four members, debug info stripped). The prebuilt library targets x86-64 Linux with that image's
glibc. The oracle is built with gcc 12 on Debian bookworm, so the two binaries differ; their
behaviour is what is compared.
