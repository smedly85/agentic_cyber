# GNU coreutils 9.11 mv (depth-mode target)

The real GNU `mv`, cut out of the GNU coreutils 9.11 release so depth mode can analyse,
rewrite and test it as one small project. GPLv3; see `COPYING`.

- `src/`: mv's seven translation units, unmodified: mv's own `mv.c` and `remove.c` (the
  `rm` engine mv uses to delete a source directory after a cross-device copy), and the copy
  layer it shares with cp (`copy.c`, `copy-file-data.c`, `cp-hash.c`, `force-link.c`,
  `selinux.c`); the coreutils headers they include (`system.h`, `copy.h`, `remove.h`,
  `cp-hash.h`, `force-link.h`, `ioblksize.h`, `selinux.h`, `version.h`); and `libver.a`
  (the version string). The copy-layer sources and headers are byte-identical to the ones
  in `coreutils/cp/gnu/src/`. In this build there is no libselinux, so `selinux.c`
  compiles to an empty object and the copy layer uses the stubs in `selinux.h`.
- `lib/`: the configured gnulib headers they include (`config.h` among them) and
  `libcoreutils.a`, the prebuilt gnulib library (debug info stripped). No gnulib `.c`
  files are present (as for cp): `renameatu`, `fts`/`xfts`, `targetdir`, `backupfile`,
  `same-inode`, `root-dev-ino` and the rest are generic gnulib modules, so depth mode
  analyses and selects only mv's own functions.
- `Makefile`: builds `./mv` with the upstream compiler flags (`clang -std=gnu23 -g -O2`).

## Build and run

Build inside the `agent-c` image (the toolchain the prebuilt library came from). From the
repository root:

```bash
docker run --rm --network none --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/coreutils/mv/gnu:/g" -w /g agent-c make
docker run --rm --network none --tmpfs /tmp:exec --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/coreutils/mv/gnu:/g" -w /tmp agent-c sh -c 'touch a && /g/mv -v a b && ls'
```

`make clean` removes `./mv` and the objects. To keep this tree pristine, build in a copy
(`cp -a coreutils/mv/gnu "$(mktemp -d)"`), or use `coreutils/run-tests mv build`.

## Tests

The shortest path, from the repository root (Docker as the calling user, tmpfs `/tmp`, no
network; prints a summary and exits non-zero on failure):

```bash
coreutils/run-tests mv build                     # build a copy of this tree into runs/run-tests/mv/gnu
coreutils/run-tests mv unit                      # unit tests, then cp's copy-layer tests (make shared)
coreutils/run-tests mv coverage                  # both, with per-function line coverage
coreutils/run-tests mv regression --all          # public + held-out regression cases on this build
coreutils/run-tests mv regression --all --project DIR   # ... on another tree or binary directory
coreutils/run-tests mv all                       # everything above
```

- Function-level unit tests: `../testcases/visible/unit/`, built by
  `../testcases/harness/unit/` (see its README; `make test`, `make coverage`,
  and `make shared`, which runs cp's copy-layer unit tests against this tree).
- Regression corpus: `coreutils/mv/testcases/` (runtime in `harness/`) (1292 public + 1292 held-out cases), stored
  once in `../testcases/visible/cases.json.gz` and `../testcases/hidden/cases.json.gz`, whose
  `run` scripts judge `<dir>/mv` (every case) or `<dir>/c_mv` (the `-f -i` scope).
  The corpus engine itself only executes `/opt/gnu/bin/mv`, so a build can also be
  checked by mounting it there (argv[0] then matches the frozen goldens):

```bash
BUILD=$(mktemp -d) && cp -a coreutils/mv/gnu/. "$BUILD" &&
docker run --rm --network none --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$BUILD:/g" -w /g agent-c make
for s in ../visible/cases.json.gz ../hidden/cases.json.gz; do
  docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
    -v "$PWD:/r:ro" -v "$BUILD/mv:/opt/gnu/bin/mv:ro" -w /r/coreutils/mv/testcases/harness agent-c \
    python3 runner.py "$s" --all-flags -- /opt/gnu/bin/mv
done
```

This build passes 1292/1292 public and 1292/1292 held-out cases through the depth suites
(as does `/opt/gnu/bin/mv` in the oracle image; as `c_mv` it passes 230/230 on each, 1062
out of scope; `/bin/true` as mv passes 69/1292), and its `--help`, `--version`,
missing-operand and invalid-option output is byte-identical to the oracle's.

## Provenance

Built inside the `agent-c` image (Ubuntu 24.04, clang 21):

```bash
curl -fsSLO https://ftp.gnu.org/gnu/coreutils/coreutils-9.11.tar.xz
echo "394024eda0a5955217ceda9cd1201e65dc8fa3aa29c2951135a49521d57c3cc3  coreutils-9.11.tar.xz" | sha256sum -c -
tar xJf coreutils-9.11.tar.xz && cd coreutils-9.11
CC=clang ./configure --disable-nls && make -j8   # builds src/mv, lib/libcoreutils.a, src/libver.a
```

`src/local.mk` gives `src_mv_SOURCES = src/mv.c src/remove.c $(copy_sources) $(selinux_sources)`,
where `copy_sources` is `copy.c copy-file-data.c cp-hash.c force-link.c` (plus their headers)
and `selinux_sources` is `selinux.c`. The files here are those sources and every
coreutils or gnulib header listed in `src/.deps/{mv,remove,copy,copy-file-data,cp-hash,
force-link,selinux}.Po`, with `libcoreutils.a` and `libver.a` from that build (both
`strip --strip-debug`; `libver.a` is then byte-identical to cp's). Because the
configuration comes from that image, the prebuilt library targets x86-64 Linux with that
image's glibc. Run depth mode with `coreutils/mv/gnu/gnu.toml`, which supplies GNU's
dialect and include paths to the call graph and the clang AST step.
