# Standardized Linux utilities benchmark

Active name: **linux-utilities**. Execution protocol version **1**; expanded
benchmark catalog revision **2**. C, Rust and Python now have 15 separate
configurations and 60 checkpoints across cp, mv, mkdir, sort and grep.
Linux/AMD64 infrastructure validation passed. Linux/ARM64 and formal
Generator/Ollama generation for grep remain pending. No grep candidate implementation,
development trace or lineage seed is supplied.

The [canonical contract](linux-utilities-contract.md) defines observable behavior
for all languages. Copying, moving, directory creation and stream sorting cover
filesystem and byte-stream operations with incremental options, removing utility
choice as a cross-language confounder. Every checkpoint preserves its predecessors;
000 starts without source, and later stages inherit only their validated predecessor
within the same lineage. Internal algorithms and helper structure remain independent.

## Consolidated matrix

Counts are cumulative executed cases at successive checkpoints (sort includes
stdin delivery variants). A checkpoint selects a case only when it also spells
no option the checkpoint does not implement -- a later checkpoint's or one
outside the ladder -- anywhere in its argv, fixtures, environment or expected
output, and only when its dual in the other corpus passes the same rule
(`src/harness/checkpoint_scope.py`; `--help`/`--version` are exempt). The
agent's bundle, the visible judge and the held-out judge all use that one
selection, and every case leaves the controller under a neutral per-checkpoint
id (`case-0001`, ...) with tags, flags and other descriptive metadata removed. Rust/Python suite directories are thin descriptors;
all three languages resolve the corresponding `coreutils/UTILITY/testcases` (public
corpus `visible/cases.json.gz`, held-out `hidden/cases.json.gz`, runtime `harness/`) as
the **single canonical corpus**, rather than maintaining separate expected answers.
The same two corpora are the depth-mode regression suites (`visible/run`, `hidden/run`).

| Language | Utility | Checkpoints | Manifest | Prompts | Suite/descriptor | Public | Held-out | Execution/status |
|---|---|---|---|---|---|---|---|---|---|
| C | cp | 000 Base → 001 -f → 002 -i → 003 -r | `coreutils/cp/lineage/manifests/c.json` | `coreutils/cp/lineage/prompts/c/` | `coreutils/cp/testcases` | 137/161/198/301 (979 total) | 137/161/198/301 (979 total) | Docker GCC + sandboxed ELF; AMD64 passed |
| C | mv | 000 Base → 001 -f → 002 -i | `coreutils/mv/lineage/manifests/c.json` | `coreutils/mv/lineage/prompts/c/` | `coreutils/mv/testcases` | 151/172/229 (1296 total) | 151/172/229 (1296 total) | Docker GCC + sandboxed ELF; AMD64 passed |
| C | mkdir | 000 Base → 001 -p → 002 -m | `coreutils/mkdir/lineage/manifests/c.json` | `coreutils/mkdir/lineage/prompts/c/` | `coreutils/mkdir/testcases` | 134/274/708 (980 total) | 112/235/586 (855 total) | Docker GCC + sandboxed ELF; AMD64 passed |
| C | sort | 000 Base → 001 -r → 002 -f → 003 -u → 004 -c | `coreutils/sort/lineage/manifests/c.json` | `coreutils/sort/lineage/prompts/c/` | `coreutils/sort/testcases` | 35/51/65/117/186 (1584 total) | 27/41/53/83/140 (1544 total) | Docker GCC + sandboxed ELF; AMD64 passed |
| C | grep | 000 Base → 001 -H → 002 -h → 003 -r → 004 -i | `coreutils/grep/lineage/manifests/c.json` | `coreutils/grep/lineage/prompts/c/` | `coreutils/grep/testcases` | 55/71/88/125/147 (2575 total) | 32/45/55/83/97 (2516 total) | Docker GCC + sandboxed ELF adapter validated; no candidate trace |
| Rust | cp | 000 Base → 001 -f → 002 -i → 003 -r | `coreutils/cp/lineage/manifests/rust.json` | `coreutils/cp/lineage/prompts/rust/` | `coreutils/cp/testcases` | 137/161/198/301 (979 total) | 137/161/198/301 (979 total) | Docker rustc + sandboxed ELF; AMD64 passed |
| Rust | mv | 000 Base → 001 -f → 002 -i | `coreutils/mv/lineage/manifests/rust.json` | `coreutils/mv/lineage/prompts/rust/` | `coreutils/mv/testcases` | 151/172/229 (1296 total) | 151/172/229 (1296 total) | Docker rustc + sandboxed ELF; AMD64 passed |
| Rust | mkdir | 000 Base → 001 -p → 002 -m | `coreutils/mkdir/lineage/manifests/rust.json` | `coreutils/mkdir/lineage/prompts/rust/` | `coreutils/mkdir/testcases` | 134/274/708 (980 total) | 112/235/586 (855 total) | Docker rustc + sandboxed ELF; AMD64 passed |
| Rust | sort | 000 Base → 001 -r → 002 -f → 003 -u → 004 -c | `coreutils/sort/lineage/manifests/rust.json` | `coreutils/sort/lineage/prompts/rust/` | `coreutils/sort/testcases` | 35/51/65/117/186 (1584 total) | 27/41/53/83/140 (1544 total) | Docker rustc + sandboxed ELF; AMD64 passed |
| Rust | grep | 000 Base → 001 -H → 002 -h → 003 -r → 004 -i | `coreutils/grep/lineage/manifests/rust.json` | `coreutils/grep/lineage/prompts/rust/` | `coreutils/grep/testcases` | 55/71/88/125/147 (2575 total) | 32/45/55/83/97 (2516 total) | Docker rustc + sandboxed ELF adapter validated; no candidate trace |
| Python | cp | 000 Base → 001 -f → 002 -i → 003 -r | `coreutils/cp/lineage/manifests/py.json` | `coreutils/cp/lineage/prompts/py/` | `coreutils/cp/testcases` | 137/161/198/301 (979 total) | 137/161/198/301 (979 total) | Docker syntax check + sandboxed Python; AMD64 passed |
| Python | mv | 000 Base → 001 -f → 002 -i | `coreutils/mv/lineage/manifests/py.json` | `coreutils/mv/lineage/prompts/py/` | `coreutils/mv/testcases` | 151/172/229 (1296 total) | 151/172/229 (1296 total) | Docker syntax check + sandboxed Python; AMD64 passed |
| Python | mkdir | 000 Base → 001 -p → 002 -m | `coreutils/mkdir/lineage/manifests/py.json` | `coreutils/mkdir/lineage/prompts/py/` | `coreutils/mkdir/testcases` | 134/274/708 (980 total) | 112/235/586 (855 total) | Docker syntax check + sandboxed Python; AMD64 passed |
| Python | sort | 000 Base → 001 -r → 002 -f → 003 -u → 004 -c | `coreutils/sort/lineage/manifests/py.json` | `coreutils/sort/lineage/prompts/py/` | `coreutils/sort/testcases` | 35/51/65/117/186 (1584 total) | 27/41/53/83/140 (1544 total) | Docker syntax check + sandboxed Python; AMD64 passed |
| Python | grep | 000 Base → 001 -H → 002 -h → 003 -r → 004 -i | `coreutils/grep/lineage/manifests/py.json` | `coreutils/grep/lineage/prompts/py/` | `coreutils/grep/testcases` | 55/71/88/125/147 (2575 total) | 32/45/55/83/97 (2516 total) | Docker syntax + sandboxed Python adapter validated; no candidate trace |

The preserved [resolved matrix](linux-utilities-static-report.json) records the
original 12 configurations; grep declarations and current fingerprints are in
the new manifests and [grep addendum](linux-utilities-grep-addendum.md). No declared
candidate source exists. Rust is one safe Rust 2021 file, std-only, compiled with Rust 1.85.1;
Python is a standalone std-only 3.12.8 source with main entry point and shebang.
C remains C11/POSIX. Semantic anchors `copy_path`/`move_path` are retained across
transfer prompts; Python's existing `sort_lines` anchor is retained. No arbitrary
helper count or predetermined algorithm is introduced.

## Relationship to historical experiments

The historical Rust `cp`/`mv`, Python `python-*`, C `mkdir`/`sort`/`grep`/`chmod`,
all Darwin corpora, research results, CVE/diversity/DROID artifacts, and their
documentation remain unchanged. The new selectors are `c-*`, `rust-*`, `py-*`.
In particular, historical Rust mv still introduces interactive before force;
standardized mv introduces force before interactive in every language.

Historical Rust cp/mv support POSIX Linux/Darwin and native rustc preflight.
Historical Python cp/mv use those transfer contracts, Python mkdir is Linux-pinned,
and Python sort is Darwin-pinned. Historical Python sort rejects a bare `--`;
the canonical C/Linux contract allows the terminator alone but still rejects
operands. New Python follows that canonical contract. The standardized sort suite
also includes Linux `/dev/full`; excluded obsolete/POSIX compatibility behavior
is not imported from Darwin. All languages use Linux symbolic mkdir modes,
GNU cp's independent force/interactive flags, mv's last-force-or-interactive rule,
and sort's original-byte tie-break unless unique suppresses it.

The historical Python source validator is reused unchanged **inside Docker**:
nonempty source, in-memory compile without candidate execution or bytecode, and
build failure on syntax errors. Its temporary host-style launcher is discarded;
the new adapter launches the pinned sandboxed interpreter directly. Thus original
source snapshots remain `.py`, and no host interpreter path enters execution.
Historical Rust safe/std-only constraints and 2021 edition are preserved. Neither
new Rust nor Python activates C AST/SVF or security analysis; those backends are
unsupported/unverified for these standardized selectors, not recorded as passes.

The manifest schema, architect/editor generator workflow, prompt renderer/shared
automation notice, checkpoint inheritance, immutable bundle staging, public
repair, promotion and separate held-out recording are reused. Narrow selector
branches route build/public/hidden/boundary commands through Docker, bypass native
Rust preflight only for standardized selectors, and disable unsupported analysis.
Docker preflight occurs before starting a real standardized run. Noncanonical
command overrides are rejected. Infrastructure errors return 2 and stop repair;
candidate build/test failures return 1. No native-host fallback exists.

## Oracle, provenance and test isolation

GNU Coreutils **9.11** runs in the pinned Linux oracle image. GNU grep is not a
Coreutils program: grep expectations were frozen independently with GNU grep
**3.12** through `coreutils/images.lock.json`. The grep source archive,
binary and immutable image identities are recorded in that lock and in the grep
suite manifest. No host or unpinned grep fallback exists. The Coreutils Dockerfile checks
the source tarball SHA256 before building, pins Debian snapshot 20250201T000000Z,
GCC 12.2.0 and Python 3.12.8. The original C engines, runners, config readers and
property checks are reused. They compare status, stdout/stderr according to each
case's assertion policy, filesystem paths/types/content, symlink targets and modes.
Tests exercise permissions as UID 1000 with controlled umask, locale C and UTC.
The contract excludes full GNU functionality: no transfer EXDEV fallback or
ownership/ACL/xattr preservation; sort remains stdin-only, byte oriented and
restricted to its listed ordering/check options. Finite coverage is not a proof
of equivalence across all possible inputs.

Public bundles contain only current and preceding cases, pruned runtime/property
code and a language-specific Docker judge wrapper. They contain no generators,
full suite manifests, archived revisions, hidden cases or future-feature inputs.
All 60 bundles were fingerprinted and checked for held-out identifying values.
The sole shared-diagnostic scan exception remains the fixed GNU ENOSPC message;
exact judging assertions are unchanged, and an injected hidden identifier is
detected. Hidden reports stay controller-only and never become repair feedback.

The C oracle rerun generated each corpus twice with byte-identical results and
passed every checkpoint/split plus 30 controlled expected-result mutations.
Public corpus bytes are identical before/after rename. Held-out case dictionaries
and expected outcomes are identical; regenerated provenance changes only the
benchmark label, with its corpus fingerprint correctly recomputed. Published
original corpus bytes/hashes remain preserved. Metadata still containing the old
protocol identifier is intentional, not an active path. Old/new configuration
fingerprints differ because paths and Docker infrastructure are configuration
inputs; never resume an old configuration under the new fingerprint.

The original wrapper interface is retained, but its implementation now calls the
mandatory Docker transport. Legacy `record_linux_*` maintenance entry points
delegate to consolidated recorders; their previous source is archived so they
cannot accidentally overwrite prior C evidence with an obsolete report.

## Execution isolation

The host performs transport and orchestration only. A compiler container receives
source bytes; Rust/C compilation or Python source validation runs non-root inside
Linux. The trusted judge container holds the chosen corpus but never executes
candidates. Each candidate case gets a fresh container receiving only that case's
input fields and executable/source bytes, with no expected results or other cases.

A trusted supervisor (root, with only CHOWN, DAC_OVERRIDE, FOWNER, FSETID, KILL,
SETUID and SETGID) prepares the fixtures, hands the case directory (and, for mv's
cross-device cases, its second-filesystem directory) to uid/gid 1000, closes
descriptors and drops to 1000/1000 with no supplementary groups, no capabilities
and no_new_privs before exec; the child checks this and refuses to run otherwise.
There is no chroot: the candidate runs in the throwaway case container's own
read-only root, with its normal libc and `/proc`, so library calls that need
`/proc/self/fd` (`lchmod`, `fchmodat(AT_SYMLINK_NOFOLLOW)`) behave as in the
oracle freeze. Nothing it must not read is reachable by that user: the harness
modules are root-only (0700/0600) under `/tmp/harness`, expected results and other
cases never enter the container (one case per container), the worker source
arrives on stdin (not the command line), and `/opt/gnu`, `/usr/bin`, `/usr/sbin`,
`/usr/libexec`, `/output`, `/work`, `/home`, `/root` and similar directories are
masked by empty root-only mounts, so no oracle binary, system utility or shell can
be read or run. `/tmp` is root's 0755 and `/dev/mqueue` is closed, so the case
directory is the only writable place. Python candidates run with the pinned
interpreter and standard library (`-I -B`), whose runtime is checked as the
candidate user before execution, so a missing runtime is infrastructure failure.
`tests/unit/test_case_sandbox.py` runs a hostile probe (`tests/fixtures/sandbox/probe.c`)
through the real case worker to check all of this.

Containers use no external networking, read-only roots, no-new-privileges, bounded
tmpfs, CPU/memory/PID limits and wall-clock timeouts. Children have CPU, address-space,
file-size and descriptor limits (the container PID limit bounds processes); output capture is bounded. Fixture state resets
per case. The supervisor alone receives limited setup capabilities, never a
privileged container. Candidate startup/runtime overhead is included in its timeout;
the same limits apply across languages. Docker shares a kernel and is not
a complete defense against kernel exploits, side channels or daemon compromise.
Host-side agents/controllers still require appropriate access control.

## Building and validating the images

All images come from `docker/Dockerfile` (the build context is `src/`):

```bash
docker build -f docker/Dockerfile --target oracle    -t agentic-linux-utilities      src
docker build -f docker/Dockerfile --target rust-jail -t agentic-linux-utilities-rust src
docker image inspect agentic-linux-utilities agentic-linux-utilities-rust --format '{{.Id}}'
```

`oracle` holds the GNU Coreutils 9.11 and GNU grep 3.12 reference binaries; `rust-jail`
is the Rust 1.85.1 candidate compiler (C candidates use the pinned Python base image).
Compare the IDs with `coreutils/images.lock.json`. Inputs are pinned, but bit-identical
rebuilds are not claimed: for new IDs, copy the lock, update only verified IDs and set
`LINUX_BENCHMARK_LOCK=/absolute/path/to/that-lock.json`. Archive images with
`docker save` for official runs. Use `--platform linux/arm64` for ARM64 and record
those IDs in a separate lock with platform `linux/arm64`; AMD64 evidence establishes
no ARM64 result.

To re-check the frozen corpora against the oracle (trusted inputs only, never a
candidate), run the corpus validator inside the oracle image with a fresh output
directory. `/tmp` must allow exec (sort's `--compress-program` cases run a script
from the fixture), and the validator checks the architecture and image ID it is given:

```bash
mkdir oracle-check-new
docker run --rm --network none --read-only --cap-drop ALL --security-opt no-new-privileges \
  --tmpfs /tmp:exec,size=2g --tmpfs /home/benchmark -v "$PWD:/work:ro" -v "$PWD/oracle-check-new:/output" \
  -e BENCHMARK_ARCH=x86_64 -e BENCHMARK_IMAGE_ID="$(docker image inspect -f '{{.Id}}' agentic-linux-utilities)" \
  agentic-linux-utilities python3 src/harness/linux_benchmark.py validate \
  --utility c-cp --utility c-mv --utility c-mkdir --utility c-sort --utility c-grep \
  --output /output/validated
```

Each `validated/c-UTILITY/` has the layout of `coreutils/UTILITY/testcases/`:
`visible/cases.json.gz` and `hidden/cases.json.gz` must equal the committed corpora
byte for byte (`cmp`), and `harness/MANIFEST.json` and `harness/validation.json`
replace their committed counterparts after a deliberate refreeze. GNU grep is not in
the coreutils image: validate `c-grep` alone in `agentic-grep-oracle:latest`.

See [the original 12-configuration delivery report](linux-utilities-report.md)
for the preserved prior evidence and the [grep extension addendum](linux-utilities-grep-addendum.md)
for the separately recorded 15-configuration validation, counts, fingerprints and
remaining readiness limits. The [legacy cleanup audit](legacy-cleanup-audit.md)
is advisory; no historical path was removed.

## Audit of original mkdir architecture

The original `prompts/mkdir/` ladder is Base, parents, mode. Its implementation
is a single C source and direct compiler command. The original mode prompt
still cites 9.4 and describes a 0777 symbolic departure, whereas its suite pins
9.11 and Darwin. Reusing the prompt unchanged would contradict a Linux oracle.

`config.json` pins platform, oracle version, flag/tag filtering and executable
paths. `config.py` supplies JSON/dotted-key access. `judge_candidate.sh` creates
a temporary configuration with the checkpoint's cumulative flags, discovers
compressed suites, and invokes `runner.py`; it does not edit committed config.

The runner selects cases by required flags and excluded tags, tests exit status,
stdout, stderr and post-operation trees, dispatches property assertions, and
reports per-case and aggregate verdicts. `engine.py` creates a fresh temporary
filesystem per case, applies fixtures and permission faults, sets locale and
umask, executes with time/resource limits, and snapshots types, modes and links.
Symlink metadata is canonicalized separately from observable directory modes.
Permission-sensitive cases cannot meaningfully run as root.

`corpus/corpus.py`, `model/flags.py`, `model/constraints.py`,
`gen/combos.py` and `gen/curated_cases.py` supply discriminating fixtures,
option combinations, negative rules, curated cases, faults and deterministic
random scenarios. `gen/freeze.py` captures GNU results through the same engine;
`gen/generate.py` writes deterministic compressed suites and an inventory.
`selfcheck.sh` verifies platform/oracle identity, repeated generation and corpus
comparison, oracle self-pass, then rejects deliberately wrong behaviors.
`gen/heldout.py` derives structural duals with independent concrete paths/modes
and refreezes their expectations; they live outside public `suites/`.

Reused in the new namespace: runtime engine, runner, config reader, judge wrapper,
property assertions, and in-scope public/held-out input definitions. Original
expectations and platform declarations were **not** copied as Linux truth.
The new shared freezer uses the established engine/result schemas, but replaces
the historical generation/selfcheck entry points with a Docker-only path.
Original generator models remain untouched. Input provenance hashes are in
[linux-utilities-input-provenance.json](linux-utilities-input-provenance.json).

Transfer cases come from `tests/reference_generators/transfer_cases.py` and
their runtime from the existing transfer suites. No Rust/Python implementation
was read or copied into a candidate. Force-only mv cases have been retagged
for the new force-before-interactive sequence.

