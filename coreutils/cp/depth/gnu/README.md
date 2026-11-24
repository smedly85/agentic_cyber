# GNU coreutils 9.11 cp (depth-mode target)

The real GNU `cp`, cut out of the GNU coreutils 9.11 release so depth mode can analyse,
rewrite and test it as one small project. GPLv3; see `COPYING`.

- `src/`: cp's six translation units, unmodified (`cp.c`, `copy.c`, `copy-file-data.c`,
  `cp-hash.c`, `force-link.c`, `selinux.c`), the coreutils headers they include, and
  `libver.a` (the version string).
- `lib/`: the configured gnulib headers they include (`config.h` among them) and
  `libcoreutils.a`, the prebuilt gnulib library (debug info stripped). No gnulib `.c`
  files are present, so depth mode analyses and selects only cp's own functions.
- `Makefile`: builds `./cp` with the upstream compiler flags (`clang -std=gnu23 -g -O2`).

Provenance. Built inside the `agent-c` image (Ubuntu 24.04, clang 21):

```bash
curl -fsSLO https://ftp.gnu.org/gnu/coreutils/coreutils-9.11.tar.xz
echo "394024eda0a5955217ceda9cd1201e65dc8fa3aa29c2951135a49521d57c3cc3  coreutils-9.11.tar.xz" | sha256sum -c -
tar xJf coreutils-9.11.tar.xz && cd coreutils-9.11
CC=clang ./configure --disable-nls && make -j8     # builds src/cp, lib/libcoreutils.a, src/libver.a
```

The files here are cp's sources plus every header listed in `src/.deps/{cp,copy,copy-file-data,
cp-hash,force-link,selinux}.Po`, with `libcoreutils.a` and `libver.a` from that build. Because
the configuration comes from that image, the prebuilt library targets x86-64 Linux with
that image's glibc. Run it with `coreutils/cp/depth/gnu.toml`, which supplies GNU's dialect
and include paths to the call graph and the clang AST step.
