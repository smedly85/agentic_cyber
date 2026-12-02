# GNU coreutils 9.11 sort (depth-mode target)

The real GNU `sort`, cut out of the GNU coreutils 9.11 release so depth mode can analyse,
rewrite and test it as one project. GPLv3; see `COPYING`.

`sort.c` is one large translation unit (about 5000 lines, 101 functions compiled in this
build). The gnulib modules that decide how sort compares and reads lines are vendored
**as source** next to it, the same way mkdir's are:

- `src/`: sort's only translation unit, unmodified (`sort.c`; `src_sort_SOURCES =
  src/sort.c` in the 9.11 `Makefile`), the coreutils headers it includes (`system.h`,
  `term-sig.h`, `version.h`) and `libver.a` (the version string).
- `lib/`: the gnulib modules that carry sort's comparison and input behaviour, as
  unmodified source: `strnumcmp.c` with `strnumcmp-in.h` (`-n` comparison: `strnumcmp`,
  `numcompare`, `fraccompare`), `filevercmp.c` (`-V`: `filevercmp`, `filenvercmp`),
  `memcoll.c` and `xmemcoll.c` (locale collation: `memcoll`, `memcoll0`, `xmemcoll`,
  `xmemcoll0`), `heap.c` (the merge-node priority queue used by multithreaded sorting)
  and `readtokens0.c` (`--files0-from`); the configured gnulib headers that all of the
  above include (`config.h` among them); and `libcoreutils.a`, the prebuilt rest of
  gnulib (debug info stripped).
- `Makefile`: builds `./sort` with the upstream compiler flags (`clang -std=gnu23 -g -O2`;
  gnulib sources get upstream's `lib_libcoreutils_a_CFLAGS` warning switches, sort.c the
  `src/` flags, and the link uses upstream's `-Wl,--as-needed`).

The six vendored gnulib modules were **deleted from `libcoreutils.a`** (`ar d`), so the
objects built from `lib/*.c` are the only definitions of those functions: there is no
duplicate-symbol error, and a rewrite that drops one of them fails to link instead of
silently picking up the archive's copy.

Everything else sort calls stays prebuilt in `libcoreutils.a`: option and number parsing
(`xstrtoumax`, `argmatch`, `posix2_version`), the process table (`hash_*`), `-R`
(`randread_*` and gnulib's `md5_*`), sizing (`physmem_*`, `nproc`), `--debug` widths
(`mbsnwidth`), `--compress-program` lookup (`find_in_given_path`), `xnanosleep`,
`hard_locale`, quoting, `close_stdout`, `fadvise` and the allocators. `-R` is
deterministic with `--random-source=FILE`, so randread and md5 were not vendored.

Libraries. `src/local.mk` adds `$(EUIDACCESS_LIBGEN) $(CLOCK_TIME_LIB) $(NANOSLEEP_LIB)
$(LIB_DL) $(LIB_CRYPTO) $(LIBPMULTITHREAD) $(PTHREAD_SIGMASK_LIB)` to sort's link; in this
build every one of them is empty (glibc 2.39 has pthreads, `clock_gettime`, `nanosleep`
and `dlopen` in libc), so the upstream link line is just `src/sort.o src/libver.a
lib/libcoreutils.a`. The image has no OpenSSL headers, so `HAVE_OPENSSL_MD5` and
`DLOPEN_LIBCRYPTO` are undefined: `link_libcrypto` compiles to an empty function,
`link_failure` and `symbol_address` are not compiled at all, and `-R` uses gnulib's md5.
`./sort` depends only on `libc.so.6`, like `/opt/gnu/bin/sort` in the oracle image. sort
still uses threads (`--parallel`, default up to 8) through glibc.

## Build and run

Build inside the `agent-c` image (the toolchain the prebuilt library came from). From the
repository root:

```bash
docker run --rm --network none --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/coreutils/sort/gnu:/g" -w /g agent-c make
docker run --rm --network none --tmpfs /tmp:exec --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/coreutils/sort/gnu:/g" -w /tmp agent-c sh -c 'printf "10\n9\nb\na\n" | /g/sort -n'
```

`make clean` removes `./sort` and the objects. To keep this tree pristine, build in a copy
(`cp -a coreutils/sort/gnu "$(mktemp -d)"`), or use the runner below, which does.

## Tests

The easiest way to build this tree and run its tests is the runner at
`coreutils/run-tests` (from the repository root; it wraps the Docker commands below):

```bash
coreutils/run-tests sort build                    # build ./sort in a copy (runs/run-tests/sort/gnu)
coreutils/run-tests sort unit [T='test_heap_*.c']
coreutils/run-tests sort coverage
coreutils/run-tests sort regression --all         # public and held-out regression suites
coreutils/run-tests sort all                      # build, unit, coverage, regression --all
```

- Function-level unit tests: `../testcases/visible/unit/`, built by
  `../testcases/harness/unit/` (see its README; `make test`, `make coverage`).
- Regression corpus: `coreutils/sort/testcases/` (runtime in `harness/`). Its engine only executes
  `/opt/gnu/bin/sort`, so a build is checked by mounting it there (argv[0] then matches
  the frozen goldens):

```bash
BUILD=runs/run-tests/sort/gnu      # from `coreutils/run-tests sort build`
for s in ../visible/cases.json.gz ../hidden/cases.json.gz; do
  docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
    -v "$PWD:/r:ro" -v "$PWD/$BUILD/sort:/opt/gnu/bin/sort:ro" -w /r/coreutils/sort/testcases/harness agent-c \
    python3 runner.py "$s" --all-flags -- /opt/gnu/bin/sort
done
```

This build passes the whole frozen corpus (1570 public + 1530 held-out cases): with the
depth runner (`coreutils/run-tests sort regression --all`) 1922/1922 public and 1868/1868
held-out runs (cases with their stdin delivery variants), and with `runner.py --all-flags`
as above the same 1922/1922 and 1868/1868, as `/opt/gnu/bin/sort` in the oracle image does.
As `c_sort` it passes the 186 public and 140 held-out runs in c_sort scope. A differential
run against a copy of the oracle binary (31 option sets on a mixed input, 18 option sets on
200 000 lines in the C and C.UTF-8 locales, including `-S 64k` temporary-file merges and
`--parallel`) gave byte-identical output and exit status.

## Provenance

Built inside the `agent-c` image (Ubuntu 24.04, glibc 2.39, clang 21):

```bash
curl -fsSLO https://ftp.gnu.org/gnu/coreutils/coreutils-9.11.tar.xz
echo "394024eda0a5955217ceda9cd1201e65dc8fa3aa29c2951135a49521d57c3cc3  coreutils-9.11.tar.xz" | sha256sum -c -
tar xJf coreutils-9.11.tar.xz && cd coreutils-9.11
CC=clang ./configure --disable-nls && make -j16   # builds src/sort, lib/libcoreutils.a, src/libver.a
```

The files here are `src/sort.c`, the six gnulib `.c` files, and every header listed in
`src/.deps/sort.Po` and
`lib/.deps/libcoreutils_a-{strnumcmp,filevercmp,memcoll,xmemcoll,heap,readtokens0}.Po`,
with `libcoreutils.a` (minus `libcoreutils_a-{strnumcmp,filevercmp,memcoll,xmemcoll,heap,
readtokens0}.o`, then `strip --strip-debug`) and `libver.a` from that build. Because the
configuration comes from that image, the prebuilt library targets x86-64 Linux with that
image's glibc. Run depth mode with `coreutils/sort/gnu/gnu.toml`, which supplies GNU's
dialect and include paths to the call graph and the clang AST step.
