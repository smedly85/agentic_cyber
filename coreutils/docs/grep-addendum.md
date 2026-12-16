# grep

grep was added to the benchmark after the four Coreutils programs. It works the same way;
this page covers only what is specific to grep.

## Scope

The lineage task is a bounded fixed-string search, not regular expressions or full GNU grep
([contract.md](contract.md)). It covers stdin and multiple operands, binary and NUL content,
empty patterns and input, a final unterminated line, filename prefixes, permission errors,
symlinks, exit status 0/1/2, sorted bounded recursion and ASCII-only case folding under
`LC_ALL=C`. A filename `-` is an ordinary file, by design.

Ladder (all languages): 000 base, 001 `-H`, 002 `-h`, 003 `-r`, 004 `-i`.

## Corpus

`coreutils/grep/testcases/` has two kinds of case:

- **bounded:** 88 public and 29 held-out cases written for the lineage task;
- **direct:** 2487 cases converted from GNU grep 3.12's own test suite (`"mode": "direct"`, run
  with their arguments as written; see `coreutils/grep/testcases/harness/README.md`). 2419 of
  them use features outside the lineage task and are tagged `gnu-only`, which lineage
  judging excludes.

That gives 2575 public and 2516 held-out cases in total. Per-checkpoint counts are in
[benchmark.md](benchmark.md#utilities).

## Oracle

| | |
|---|---|
| GNU grep | 3.12, from `https://ftp.gnu.org/gnu/grep/grep-3.12.tar.xz` |
| Source sha256 | `2649b27c0e90e632eadcd757be06c6e9a4f48d941de51e7c0f83ff76408a07b9` |
| Binary sha256 | `8a50f60b5917c897d078d2ee083e4c85cf5892ef4862e087f171887bc34bbdfa` |
| Platform | Linux x86_64, GCC 12.2.0, Python 3.12.8 |

The grep binary is built in the `oracle` stage of `docker/Dockerfile`, which checks the source
checksum. The build fails if the binary's hash differs. PCRE2 comes from the Debian base image
and is not pinned separately. The freeze ran in an image that no longer exists
(`sha256:48cb5ef3…`). The lock now pins a surviving image (`grep_oracle_image`) holding the
same grep binary. Re-validating there reproduced every committed case.

grep's expectations come only from this binary. Missing or wrong grep fails the run;
the host's grep is never used.
