# 5G NAS benchmark

One target, `nas`, in three languages (C, Rust, Python): the selectors `c-nas`, `rust-nas` and
`py-nas`, 12 checkpoints. The program decodes 5GS NAS messages (TS 24.501) from hex to a text
form, and each checkpoint adds an option: 000 base → 001 encode (`-e`) → 002 NAS security with
128-NIA2/128-NEA2 (`-k`) → 003 EPS NAS, TS 24.301 (`-E`). Every lineage starts from no source at
000. The observable behaviour every language must match is in [contract.md](contract.md); the
expected results come from the `nas` driver over Open5GS v2.8.0 `lib/nas`.

Status: registered and calibrated on Linux/ARM64 (native); no lineage has run yet
(docs/NEXT_STEPS.md, "5G NAS").

## Target

All three languages share one set of test cases, in `5g/nas/testcases/`: `visible/cases.json.gz`
(public, shown to the agent), `hidden/cases.json.gz` (held out, never shown) and `harness/` (the
judge's runtime, its config and the validation record). Manifests, prompts and judges are in
`5g/nas/lineage/{manifests,prompts,judges}/`, laid out as in `coreutils/` (`coreutils/docs/manifests.md`).

| Checkpoint | Public | Held-out |
|---|---|---|
| 000 base | 27 of 98 | 27 of 98 |
| 001 `-e` | 53 of 98 | 53 of 98 |
| 002 `-k` | 75 of 98 | 75 of 98 |
| 003 `-E` | 98 of 98 | 98 of 98 |

Case selection is coreutils' (`src/harness/checkpoint_scope.py`): a case runs at a checkpoint
when it uses only implemented options and spells no other option of the driver, and the same
holds for its twin; no nas case is excluded by the spelling rule. Each held-out case is a twin
of a public one with other values (PLMNs, identities, causes, keys, COUNTs), and uses no
diagnostic form, message or field the public cases do not.

## Prompts

As for coreutils (`docs/DECISIONS.md`, "Prompts"): the interface, the behaviour the public cases
check, the checkpoint's options and the build facts. Each prompt carries the message table its
public cases need (message types, IEs, IEIs and formats), so the nas prompts are longer than the
coreutils ones. Every language may use OpenSSL 3.0's libcrypto for AES (C links `-lcrypto`, Rust
declares it with `extern "C"` and links `-l crypto`, Python loads `libcrypto.so.3` with `ctypes`).
The Rust and Python prompts are generated from the C prompts by `src/harness/prompt_variants.py`.

## Judging

- Each case is one command line and its standard input; it passes when exit status, stdout and
  stderr are byte for byte the frozen ones. There are no fixtures and no environment.
- Cases run as UID 1000 with locale C and TZ=UTC, input on a pipe.
- Out of scope: messages and IEs no public case uses, unknown optional IEs, and NAS security
  algorithms other than 128-NIA2/128-NEA2 (128-EIA2/128-EEA2 with `-E`).
- Bugs of the reference are kept out of the cases; the ones the unit tests found are listed in
  `testcases/harness/unit/README.md`. A case that would need one would be tagged `open5gs-bug`
  and excluded (`testcases/harness/config.json`).
- Passing finitely many cases does not prove equivalence to Open5GS.

## Isolation

nas candidates run in the coreutils case sandbox, the coreutils oracle image, under the same
rules (`coreutils/docs/benchmark.md`, "Isolation"). That image holds no nas reference; the
`nas-oracle` image, which does, is used only to freeze and validate the cases. The image already
holds `libcrypto.so.3`, and the C and Rust compiler images its headers and link library.

## Images

`5g/images.lock.json` pins the oracle image (`nas-oracle`) and the tshark cross-check image;
candidates compile and run with the images in `coreutils/images.lock.json`. To rebuild the oracle:

```bash
docker build -f docker/Dockerfile --target nas-oracle -t agentic-5g-nas 5g/nas/open5gs
```

## Calibration

As for coreutils, the judge is checked by judging the reference as a candidate. The reference
links Open5GS's shared libraries, which the case sandbox does not have, so calibration uses a
static build of the same source (Open5GS and talloc linked in, only glibc dynamic):

```bash
mkdir -p build/nas-calibration
docker run --rm --network none -v "$PWD/5g/nas/open5gs:/src:ro" NAS_ORACLE_IMAGE sh -c '
  cp -r /src /tmp/o && cd /tmp/o &&
  meson setup --buildtype=debugoptimized --default-library=static -Dprefer_static=true build >/dev/null &&
  ninja -C build driver/nas >/dev/null && cat build/driver/nas' > build/nas-calibration/nas
chmod 755 build/nas-calibration/nas
python3 src/harness/docker_benchmark.py judge --utility c-nas --candidate build/nas-calibration/nas -- -e -k -E
python3 src/harness/docker_benchmark.py judge --utility c-nas --hidden --candidate build/nas-calibration/nas -- -e -k -E
```

It must pass every case at every checkpoint (flags: none, `-e`, `-e -k`, `-e -k -E`), as it does
with `casekit.py judge` in the oracle image. The boundary gate
(`src/harness/checkpoint_boundary_gate.py`) must flag it on every later option, since it
implements all of them.

The reference is C, so it says nothing about the Rust and Python build and run. Those are
checked with hand-written smoke candidates, with no model involved. Each one answers the
visible cases from a table. In every `-k` case it also recomputes each NIA2 MAC through
libcrypto (`CMAC_*` via `extern "C"` in Rust, `ctypes` in Python). If its verdict disagrees
with the reference's, the case fails. The candidates and their generator are kept in
`build/nas-calibration/smoke/` (gitignored). Results (Linux/ARM64):

- Both compile through `docker_benchmark.py`'s compile step (Rust with `-l crypto` and
  `-D warnings`). Without `-l crypto` the Rust candidate fails to link.
- In `docker_benchmark.py judge` (`rust-nas`, `py-nas`) both pass every visible case at every
  checkpoint (27/53/75/98). On the held-out set they fail every case (0 of 27/53/75/98). That is expected,
  since the table holds only visible cases.
- 17 MAC computations agree with the reference (12 verify, 5 fail). With the BEARER bit
  deliberately wrong, 13 of them disagree, so the check is real.
- Boundary gate: stubs that reject every option pass every probe at 000–002. The smoke
  candidates at 000 are flagged on `-e` and `-E`, whose probe inputs are visible cases.

## Re-checking the corpora

From the repository root, in the pinned oracle image:

```bash
python3 5g/nas/testcases/gen/generate.py          # refreeze; the corpora must not change
5g/run-tests nas regression                       # the reference on both corpora
5g/run-tests nas unit                             # unit tests, both sets
```

`testcases/harness/validation.json` records the reference passing every checkpoint in both
sets, a mutated set of answers being detected, eight broken references being detected and the
tshark cross-check (`casekit.py validate`, `mutants`, `tshark`, `record`).

## History

This target replaces the 5G core target (`5g/5gc/`), whose prompts were written from the
specifications before any test case existed (`docs/DECISIONS.md`, "5G NAS target").
