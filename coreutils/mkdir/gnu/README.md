# GNU coreutils 9.11 mkdir (depth-mode target)

The real GNU `mkdir`, cut out of the GNU coreutils 9.11 release so depth mode can analyse,
rewrite and test it as one small project. GPLv3; see `COPYING`.

`mkdir.c` itself has only five functions; most of mkdir's behaviour (`-p` ancestor
creation, `-m` mode parsing, working-directory handling, the final chmod) lives in gnulib.
Those gnulib modules are therefore vendored **as source** here, next to mkdir's own code:

- `src/`: mkdir's three translation units, unmodified (`mkdir.c`, `prog-fprintf.c`,
  `selinux.c`), the coreutils headers they include (`system.h`, `selinux.h`,
  `prog-fprintf.h`, `version.h`), and `libver.a` (the version string). In this build there
  is no libselinux, so `selinux.c` compiles to an empty object and mkdir uses the stubs in
  `selinux.h`, `lib/smack.h` and `lib/selinux/selinux.h`.
- `lib/`: the gnulib modules that carry mkdir's behaviour, as unmodified source:
  `mkdir-p.c` (`make_dir_parents`), `mkancesdirs.c` (`mkancesdirs`), `savewd.c` (the
  `savewd_*` functions), `dirchownmod.c` (`dirchownmod`) and `modechange.c`
  (`mode_compile`, `mode_create_from_ref`, `mode_adjust`); the configured gnulib headers
  that all of the above include (`config.h` among them); and `libcoreutils.a`, the
  prebuilt rest of gnulib (debug info stripped).
- `Makefile`: builds `./mkdir` with the upstream compiler flags (`clang -std=gnu23 -g -O2`;
  gnulib sources get upstream's `lib_libcoreutils_a_CFLAGS` warning switches).

The five vendored gnulib modules were **deleted from `libcoreutils.a`** (`ar d`), so the
objects built from `lib/*.c` are the only definitions of those functions: there is no
duplicate-symbol error, and a rewrite that drops one of them fails to link instead of
silently picking up the archive's copy.

## Build and run

Build inside the `agent-c` image (the toolchain the prebuilt library came from). From the
repository root:

```bash
docker run --rm --network none --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/coreutils/mkdir/gnu:/g" -w /g agent-c make
docker run --rm --network none --tmpfs /tmp:exec --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/coreutils/mkdir/gnu:/g" -w /tmp agent-c sh -c '/g/mkdir -pv -m 700 a/b/c && ls -ld a/b/c'
```

`make clean` removes `./mkdir` and the objects. To keep this tree pristine, build in a copy
(`cp -a coreutils/mkdir/gnu "$(mktemp -d)"`).

## Tests

The easiest way to build this tree and run every test on it is the runner at
`coreutils/run-tests` (from the repository root; it wraps the Docker commands below):

```bash
coreutils/run-tests mkdir build                    # build ./mkdir in a copy (runs/run-tests/mkdir/gnu)
coreutils/run-tests mkdir unit [T='test_savewd_*.c']
coreutils/run-tests mkdir coverage
coreutils/run-tests mkdir regression --all         # 980 public + 855 held-out cases
coreutils/run-tests mkdir contract                 # lineage contract tests, GNU as reference
coreutils/run-tests mkdir all                      # all of the above
```

- Function-level unit tests: `../testcases/visible/unit/` and their hidden duals in
  `../testcases/hidden/unit/`, built by `../testcases/harness/unit/` (see its README;
  `make test [SET=visible|hidden]`, `make coverage`).
- Lineage contract tests: `../testcases/{visible,hidden}/contract/`, built by
  `../testcases/harness/contract/` against `contract_gnu.c` (below).
- Regression cases: `../testcases/visible/run` (public) and `../testcases/hidden/run` (held-out) judge a
  directory holding `mkdir` (or `c_mkdir`) against the frozen GNU results; this build
  passes 980/980 and 855/855.
- Regression corpus source: `coreutils/mkdir/testcases/` (runtime in `harness/`, inputs
  in `gen/`). Its engine only executes
  `/opt/gnu/bin/mkdir`, so a build is checked by mounting it there (argv[0] then matches the
  frozen goldens):

```bash
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r:ro" -v "$BUILD/mkdir:/opt/gnu/bin/mkdir:ro" -w /r/coreutils/mkdir/testcases/harness agent-c \
  python3 runner.py ../visible/cases.json.gz --all-flags -- /opt/gnu/bin/mkdir
```

## Provenance

Built inside the `agent-c` image (Ubuntu 24.04, clang 21):

```bash
curl -fsSLO https://ftp.gnu.org/gnu/coreutils/coreutils-9.11.tar.xz
echo "394024eda0a5955217ceda9cd1201e65dc8fa3aa29c2951135a49521d57c3cc3  coreutils-9.11.tar.xz" | sha256sum -c -
tar xJf coreutils-9.11.tar.xz && cd coreutils-9.11
CC=clang ./configure --disable-nls && make -j8   # builds src/mkdir, lib/libcoreutils.a, src/libver.a
```

`src/local.mk` gives `src_mkdir_SOURCES = src/mkdir.c src/prog-fprintf.c $(selinux_sources)`.
The files here are those sources, the five gnulib `.c` files, and every header listed in
`src/.deps/{mkdir,prog-fprintf,selinux}.Po` and
`lib/.deps/libcoreutils_a-{mkdir-p,mkancesdirs,savewd,dirchownmod,modechange}.Po`, with
`libcoreutils.a` (minus those five members, then `strip --strip-debug`) and `libver.a` from
that build. Because the configuration comes from that image, the prebuilt library targets
x86-64 Linux with that image's glibc. The resulting `./mkdir` matches
`/opt/gnu/bin/mkdir` on the whole regression corpus. Run depth mode with
`coreutils/mkdir/gnu/gnu.toml`, which supplies GNU's dialect and include paths to the
call graph and the clang AST step.

## Contract adapter (`contract_gnu.c`)

Lineage mode (C) asks a model for ten functions with neutral plain-C signatures
(`../contracts/contract.h`), introduced checkpoint by checkpoint: 000 `main` (linked as
`mkdir_main`) and `process_dir`; 001 `mkancesdirs`, `make_dir_parents`,
`process_dir_parents`; 002 `mode_compile`, `mode_free`, `mode_adjust`,
`make_dir_parents_mode`, `process_dir_mode`. GNU is the reference implementation of
those contracts, and `contract_gnu.c` is the only file that maps them onto GNU's real
functions; nothing else in this tree is changed for it.

- The contract harness compiles this tree's sources again with
  `-Dmake_dir_parents=gnu_make_dir_parents` (and likewise `mkancesdirs`, `mode_compile`,
  `mode_adjust`), so the adapter can define the contracts under GNU names with the
  neutral signatures and call `gnu_*` inside. The `./mkdir` build and the unit-test
  objects are unaffected.
- `contract_gnu.c` `#include`s `src/mkdir.c` (its `main` becomes `mkdir_main`; its
  static `process_dir` becomes `gnu_process_dir`, called with the `mkdir_options`,
  `umask_self`/`umask_ancestor` and `savewd` set-up that `main` does). `process_dir`,
  `process_dir_parents` and `process_dir_mode` are that one function with the options
  each checkpoint allows.
- `make_dir_parents` and `make_dir_parents_mode` wrap gnulib's `make_dir_parents` with
  mkdir.c's `make_ancestor` (an existing directory is always preserved); GNU's announce
  callback is a no-op stub inside the adapter. The error GNU reports is captured with
  `-Wl,--wrap=error` and returned as errno.
- `mkancesdirs` wraps gnulib's version and restores the working directory
  (`savewd_restore`, `savewd_finish`); when `savewd` had to fork because the working
  directory is unreadable, the child's status is returned.
- `mode_compile` returns GNU's `struct mode_change` array as the opaque
  `struct contract_mode_change *`; `mode_free` releases it with `free()`; `mode_adjust`
  is a cast.
- The adapter does not hide GNU bugs: the contracts specify correct behaviour, and the
  10 tests per set where GNU 9.11 deviates (`CONTRACT_TEST_GNU_BUG`, the `-m` sticky /
  set-ID write-bit bug in `lib/mkdir-p.c`) are strict expected failures for GNU only.
- A constructor sets the program name to `mkdir`, so contracts called without `main`
  still print `mkdir:`.

GNU passes 542 of the 562 contract tests (281 visible + 281 hidden) and strictly
xfails the other 20, and does so for every per-checkpoint selection. See
`../testcases/harness/contract/README.md`.
