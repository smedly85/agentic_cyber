# Linux utilities benchmark

Five GNU utilities (cp, mv, mkdir, sort, grep) in three languages (C, Rust, Python): 15 selectors
(`c-cp`, `rust-sort`, `py-grep`, ...) and 60 checkpoints. Each checkpoint adds options to the
previous one, and every lineage starts from no source at 000. The observable behaviour every
language must match is in [contract.md](contract.md); the expected results come from GNU
Coreutils 9.11 and GNU grep 3.12.

Status: validated on Linux/ARM64 (native). The earlier Linux/AMD64 key had identical expected
results; its lock is `coreutils/images.amd64.lock.json`. No grep candidate trace exists yet.

## Utilities

All three languages share one set of test cases per utility, in `coreutils/UTILITY/testcases/`:
`visible/cases.json.gz` (public, shown to the agent), `hidden/cases.json.gz` (held out, never
shown) and `harness/` (the judge's runtime). Manifests, prompts and judges are in
`coreutils/UTILITY/lineage/{manifests,prompts,judges}/` (see [manifests.md](manifests.md)).

Cases run at each checkpoint (public / held-out); the totals are the corpus sizes:

| Utility | Checkpoints | Public | Held-out |
|---|---|---|---|
| cp | 000 base, 001 `-f`, 002 `-i`, 003 `-r` | 137/161/198/301 of 979 | 137/161/198/301 of 979 |
| mv | 000 base, 001 `-f`, 002 `-i` | 151/172/229 of 1296 | 151/172/229 of 1296 |
| mkdir | 000 base, 001 `-p`, 002 `-m` | 134/274/708 of 980 | 112/235/586 of 855 |
| sort | 000 base, 001 `-r`, 002 `-f`, 003 `-u`, 004 `-c` | 35/51/65/117/186 of 1584 | 27/41/53/83/140 of 1544 |
| grep | 000 base, 001 `-H`, 002 `-h`, 003 `-r`, 004 `-i` | 75/94/112/149/181 of 2575 | 38/54/65/93/110 of 2516 |

A checkpoint runs a case only if no part of the case (argv, fixtures, environment, expected
output) spells an option the checkpoint does not implement, and the same holds for its twin in
the other corpus (`src/harness/checkpoint_scope.py`; `--help` and `--version` are exempt). The
agent's bundle, the public judge and the held-out judge use this one selection. Cases leave the
controller under neutral ids (`case-0001`, ...) with tags and flags removed.

## Prompts

Prompts are minimal (`docs/DECISIONS.md`, "Prompts"): the interface, the behaviour the public
cases check, the checkpoint's options and the build facts. They name no function, structure or
algorithm. C is one C11/POSIX file, Rust one std-only Rust 2021 file (rustc 1.85.1), Python one
std-only program (Python 3.12.8). The Rust and Python prompts are generated from the C prompts
by `src/harness/prompt_variants.py`.

## Judging

- Each case is compared on exit status, stdout and stderr (per the case's assertion policy),
  and on the resulting files: paths, types, contents, symlink targets and modes.
- Cases run as UID 1000 with a fixed umask, locale C and TZ=UTC.
- Out of scope: cross-device fallback for transfers, ownership/ACL/xattr preservation, and
  anything sort does beyond stdin, bytes and its listed options.
- A build or test failure exits 1; an infrastructure error exits 2 and stops repair. There is
  no fallback to the host.
- Held-out results stay with the controller and never reach repair feedback.
- Passing finitely many cases does not prove equivalence to GNU.

## Isolation

The host only moves bytes and orchestrates. Compilation (or Python syntax checking) runs
unprivileged in a compiler container. Every case runs in its own throwaway container that
receives only that case's inputs and the candidate, never expected results or other cases:

- no network, read-only root, `no-new-privileges`, 1 CPU, 768 MB, 64 PIDs, a wall-clock timeout;
- a root supervisor with a few setup capabilities prepares the fixtures, then drops to
  1000:1000 with no groups, no capabilities and `no_new_privs` before running the candidate;
- the harness is root-only, the worker's source arrives on stdin, and `/opt/gnu`, `/usr/bin`,
  `/home` and similar directories are hidden behind empty root-only mounts, so no oracle,
  system tool or shell can be read or run;
- the case directory and the candidate's own HOME are the only writable places;
- the candidate also has CPU, memory, file-size and descriptor limits.

`tests/unit/test_case_sandbox.py` checks all of this by running a hostile probe
(`tests/fixtures/sandbox/probe.c`) through the real case runner. Docker shares the host
kernel, so it is no defence against kernel exploits or a compromised daemon.

## Images

`coreutils/images.lock.json` pins every image by ID. The archives are kept outside the
repository (see the `*_distribution` entries in the lock). To rebuild from `docker/Dockerfile`:

```bash
docker build -f docker/Dockerfile --target oracle    -t agentic-linux-utilities      src
docker build -f docker/Dockerfile --target rust-jail -t agentic-linux-utilities-rust src
```

`oracle` holds the GNU reference binaries and is also the case sandbox; `rust-jail` compiles
Rust; C compiles in the pinned Python image. Rebuilds are not bit-identical: for new IDs,
copy the lock, change only the verified IDs, and point `LINUX_BENCHMARK_LOCK` at the copy.
The default lock is `linux/arm64`. The earlier x86_64 key's lock is kept as
`coreutils/images.amd64.lock.json`; it pairs with the corpora at commit `84dae45b`.

## Re-checking the corpora

Run the validator inside the oracle image, natively (arm64 here). Under emulation (Rosetta),
some cases fail for reasons that have nothing to do with the binaries.

```bash
mkdir oracle-check-new
docker run --rm --network none --read-only --cap-drop ALL --security-opt no-new-privileges \
  --tmpfs /tmp:exec,size=2g --tmpfs /home/benchmark -v "$PWD:/work:ro" -v "$PWD/oracle-check-new:/output" \
  -e BENCHMARK_ARCH=aarch64 -e BENCHMARK_IMAGE_ID="$(docker image inspect -f '{{.Id}}' IMAGE)" \
  IMAGE python3 src/harness/linux_benchmark.py validate \
  --utility c-cp --utility c-mv --utility c-mkdir --utility c-sort --utility c-grep \
  --output /output/validated
```

Use the lock's `oracle_image`; it holds all five GNU binaries.

Then check the output in `validated/c-UTILITY/`:

- `visible/cases.json.gz` must match the committed file byte for byte.
- `hidden/cases.json.gz` records the image ID, so compare it case by case. With the committed
  `image_id` restored and recompressed inside the image, it matches byte for byte (the host's
  zlib can compress differently).
- Copy `harness/validation.json` over the committed one. Replace `harness/MANIFEST.json` only
  after a deliberate refreeze.

## History

The original per-language suites (`tests/*-test-suite/`) and their generators are kept for
reference. The benchmark reuses their engines, runners and case definitions, but every expected
result was refrozen against the Linux oracle; none was copied from the old Darwin runs. One
deliberate difference: mv introduces `-f` before `-i` in every language. The input
hashes are in [input-provenance.json](input-provenance.json); grep's freeze is in the
[grep addendum](grep-addendum.md).
