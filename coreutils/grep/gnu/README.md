# GNU grep 3.12 (depth-mode target)

The real GNU `grep`, cut out of the GNU grep 3.12 release so depth mode can analyse,
rewrite and test it as one small project. GPLv3; see `COPYING`.

grep's command line, file handling and output are in its own `src/` files, but its
matchers are split between `src/` and the gnulib DFA. The library modules that carry
grep's matching and file-selection behaviour are therefore vendored **as source** here,
next to grep's own code:

- `src/`: grep's six translation units, unmodified (`grep.c`, `dfasearch.c`,
  `kwsearch.c`, `kwset.c`, `pcresearch.c`, `searchutils.c`), and grep's own headers
  (`grep.h`, `search.h`, `kwset.h`, `system.h`, `die.h`). grep has no `libver.a`: its version
  string is `VERSION` in `lib/config.h`.
- `lib/`: as unmodified source, the gnulib modules that implement matching and file
  selection, `dfa.c` (the DFA matcher behind `-G`/`-E` and the fast path of `-F`),
  `localeinfo.c` (the locale tables the DFA uses) and `exclude.c`
  (`--include`/`--exclude`/`--exclude-dir`/`--exclude-from`), plus grep's own
  `colorize.c`, which `#include`s `colorize-posix.c` (`--color=auto` and `GREP_COLORS`
  terminal handling); the configured gnulib headers all of the above include (`config.h`
  among them); `libgreputils.a`, the prebuilt rest of gnulib (debug info stripped); and
  `pcre2/` (PCRE2 10.42, see below).
- `Makefile`: builds `./grep` with the upstream compiler flags (`clang -std=gnu23
  -DHAVE_CONFIG_H -g -O2`; the `lib/` sources get upstream's `libgreputils_a_CFLAGS`
  warning switches) and links `libgreputils.a` twice and then PCRE2, as upstream's
  `grep_LDADD` does.

The four vendored library objects (`libgreputils_a-{dfa,localeinfo,exclude,colorize}.o`)
were **deleted from `libgreputils.a`** (`ar d`), so the objects built from `lib/*.c` are the
only definitions of those functions: there is no duplicate-symbol error, and a rewrite
that drops one of them fails to link instead of silently picking up the archive's copy.
(`kwset.c` lives in `src/` in grep 3.12 and was never in the archive.)

Regular expressions other than the DFA's (back-references, the `regex` fallback) use
glibc's `re_search`: this configuration does not build gnulib's `regex` module, so there
is no regex source to vendor.

**PCRE2 (`-P`).** The oracle image (`agentic-grep-oracle:latest`, built from the `oracle`
stage of `docker/Dockerfile`) configures grep with only `--prefix=/opt/gnu --disable-nls`,
but its base image (`python:3.12.8-bookworm`) ships Debian's `libpcre2-dev` 10.42-1, so
the oracle has `-P` and links `libpcre2-8.so.0` dynamically (`grep --version` ends with
`grep -P uses PCRE2 10.42 2022-12-11`). The `agent-c` image has only the PCRE2 runtime,
no headers. To get the same `-P` engine, `lib/pcre2/` holds Debian's own build of that
same package, copied out of the oracle image: `pcre2.h` (`/usr/include/pcre2.h`, sha256
`c684acf79df1d782309e2fccb05e41ea25d7a059d8a1e7d61226b73dcc23e12f`), `libpcre2-8.a`
(`/usr/lib/x86_64-linux-gnu/libpcre2-8.a`, sha256
`9afec09a94d529049bb13c19e6b70ff723623c1e82a40773cc9c563eb4bc87c7`; the static twin of
the oracle's shared library, from the same Debian build, JIT enabled) and its licence (`COPYING`, Debian's `copyright` file: BSD-3-clause). grep links it
statically, so `./grep` needs nothing beyond glibc at run time. This is the only
difference from the oracle's build besides the compiler (clang 21 here, gcc 12 there).

## Build and run

Build inside the `agent-c` image (the toolchain the prebuilt library came from). From the
repository root:

```bash
docker run --rm --network none --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/coreutils/grep/gnu:/g" -w /g agent-c make
docker run --rm --network none --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/coreutils/grep/gnu:/g:ro" -w /tmp agent-c sh -c 'printf "abc\nxyz\n" | /g/grep -n -E "b|z"'
```

`make clean` removes `./grep` and the objects. To keep this tree pristine, build in a copy
(`cp -a coreutils/grep/gnu "$(mktemp -d)"`), or use `coreutils/run-tests grep build`,
which builds in `runs/run-tests/grep/gnu`.

## Tests

The shortest path is `coreutils/run-tests` from the repository root; it wraps the Docker
commands (normal user, tmpfs `/tmp`, no network), builds in a copy and exits non-zero on
failure:

```bash
coreutils/run-tests grep build                       # this tree, built in runs/run-tests/grep/gnu
coreutils/run-tests grep unit [T='test_dfa_*.c']     # function-level unit tests (../testcases)
coreutils/run-tests grep coverage                    # unit tests + per-function line coverage
coreutils/run-tests grep regression [--heldout|--all] [--project DIR | --oracle]
coreutils/run-tests grep all                         # build, unit, coverage, regression --all
```

Current result: the full regression corpus (`../testcases/visible`, `../testcases/hidden`: 2575 public cases,
of which 6 `absent_flags` cases never run against GNU, and 2516 held-out) passes 2569/2569
and 2516/2516 with this build, and the same with `/opt/gnu/bin/grep` (`--oracle`, which
uses `agentic-grep-oracle:latest`). The unit tests: 1174 tests in 53 files, 1153 pass,
0 fail, 21 strict xfail (documented GNU bugs), 0 skip; 239/239 functions executed.

- Function-level unit tests: `../testcases/visible/unit/`, built by
  `../testcases/harness/unit/` (see its README; `make test`, `make coverage`, or
  `coreutils/run-tests grep unit` / `coverage` from the repository root).
- Regression corpus source: `coreutils/grep/testcases/` (runtime in `harness/`, inputs
  in `gen/`). Its engine executes only
  `/opt/gnu/bin/grep` (directly, or through the bounded-contract adapter
  `src/harness/reference_generators/standard_grep_oracle.py`), so a build is checked by
  mounting it there:

```bash
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r:ro" -v "$BUILD/grep:/opt/gnu/bin/grep:ro" -w /r/coreutils/grep/testcases/harness agent-c \
  sh -c 'python3 runner.py ../visible/cases.json.gz --all-flags -- "$(command -v python3)" \
    /r/src/harness/reference_generators/standard_grep_oracle.py /opt/gnu/bin/grep -H,-h,-i,-r'
```

On the original bounded corpus (88 public / 29 held-out cases), this build passed
113/113 public and 37/37 held-out executions (stdin cases run both as a pipe and as a
file). A direct differential against `/opt/gnu/bin/grep` in `agentic-grep-oracle:latest`
(134 argument vectors over every matcher including `-P`, context, output, binary,
recursion and include/exclude options, each under `LC_ALL=C` and `LC_ALL=C.UTF-8`) gave
identical exit status, stdout and stderr on all 268 runs.

## Provenance

Built inside the `agent-c` image (Ubuntu 24.04, clang 21):

```bash
curl -fsSLO https://ftp.gnu.org/gnu/grep/grep-3.12.tar.xz
echo "2649b27c0e90e632eadcd757be06c6e9a4f48d941de51e7c0f83ff76408a07b9  grep-3.12.tar.xz" | sha256sum -c -
tar xJf grep-3.12.tar.xz && cd grep-3.12
# pcre/ holds pcre2.h and libpcre2-8.a copied from the oracle image (see above)
CC=clang PCRE_CFLAGS=-I$PWD/../pcre/include PCRE_LIBS="-L$PWD/../pcre/lib -lpcre2-8" \
  ./configure --disable-nls && make -j8   # builds src/grep and lib/libgreputils.a
```

`configure` then reports `checking for pcre2_compile... yes`; the resulting `config.h`
differs from a PCRE-less configuration only in `#define HAVE_LIBPCRE 1`.

`src/Makefile.am` gives `grep_SOURCES = dfasearch.c die.h grep.c kwsearch.c kwset.c
searchutils.c` plus `pcresearch.c` (`if USE_PCRE`), and
`grep_LDADD = ../lib/libgreputils.a $(LIBINTL) ../lib/libgreputils.a ... $(PCRE_LIBS)`
(every other library variable is empty in this configuration). The files here are those
sources, `lib/{dfa,localeinfo,exclude,colorize,colorize-posix}.c`, and every header listed in
`src/.deps/{dfasearch,grep,kwsearch,kwset,pcresearch,searchutils}.Po` and
`lib/.deps/libgreputils_a-{dfa,localeinfo,exclude,colorize}.Po`, with `config.h` from the
top of the build tree and `libgreputils.a` (minus those four members, then
`strip --strip-debug`) from that build. Because the configuration comes from that image,
the prebuilt library targets x86-64 Linux with that image's glibc. The oracle is built
with gcc 12 on Debian bookworm instead, so the binaries are not bit-identical; their
behaviour is what is compared. Run depth mode with `coreutils/grep/gnu/gnu.toml`,
which supplies GNU's dialect, `-DHAVE_CONFIG_H` and the include paths (including
`lib/pcre2`) to the call graph and the clang AST step.
