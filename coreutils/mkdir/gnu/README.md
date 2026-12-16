# GNU mkdir 9.11 (depth-mode target)

GNU `mkdir`, cut out of the coreutils 9.11 release so depth mode can analyse, rewrite and test
it as a small project. Unmodified; GPLv3 (`COPYING`).

`mkdir.c` has only five functions; most of mkdir's behaviour (`-p`, `-m` parsing, the final
chmod) is in gnulib, so those gnulib modules are included as source:

- `src/`: `mkdir.c`, `prog-fprintf.c`, `selinux.c`, their headers and `libver.a`. There is no
  libselinux in this build, so `selinux.c` compiles to nothing and stubs are used.
- `lib/`: the gnulib sources `mkdir-p.c`, `mkancesdirs.c`, `savewd.c`, `dirchownmod.c` and
  `modechange.c`; the configured headers; and the prebuilt rest of gnulib, `libcoreutils.a`.
  Those five modules were removed from the archive, so a rewrite that drops one fails to link
  instead of silently using the archive's copy.
- `Makefile`: builds `./mkdir` with upstream's flags (`clang -std=gnu23 -g -O2`).
- `gnu.toml`: the dialect and include paths depth mode needs.

## Build and test

From the repository root (everything runs in Docker, in a copy of this tree):

```bash
coreutils/run-tests mkdir build
coreutils/run-tests mkdir unit [T='test_savewd_*.c']
coreutils/run-tests mkdir all     # build, unit tests, coverage, public + held-out regression
```

Unit tests are in `../testcases/{visible,hidden}/unit/` (see `../testcases/harness/unit/README.md`).

## Provenance

Built in the `agent-c` image (Ubuntu 24.04, clang 21) from the coreutils 9.11 tarball (sha256
`394024eda0a5955217ceda9cd1201e65dc8fa3aa29c2951135a49521d57c3cc3`), with
`CC=clang ./configure --disable-nls && make`. The files are mkdir's sources (`src/local.mk`),
the five gnulib `.c` files and every header in their `.deps/*.Po`, plus `libcoreutils.a`
(minus those five members) and `libver.a` from that build (debug info stripped). The prebuilt
library targets x86-64 Linux with that image's glibc.
