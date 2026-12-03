# c-grep canonical functional corpus

This is the sole functional-corpus owner for `c-grep`, `rust-grep`, and
`py-grep`. Public cases live in `../visible/cases.json.gz` (shipped to agents as
`suites/linux.json.gz`); independently transformed held-out cases live in
`../hidden/cases.json.gz`. All
expected results are frozen in Linux/AMD64 Docker from GNU grep 3.12.

The corpus holds two kinds of case:

- **Bounded cases** (no `mode` field): the original 88 public and 29 held-out
  cases. They specify a bounded fixed-byte substring utility, not general GNU
  grep, and are frozen through
  `src/harness/reference_generators/standard_grep_oracle.py`. The adapter adds
  `-a -F`, pins `LC_ALL=C`, treats `-` as an ordinary file name and orders
  recursive files by ascending raw filename bytes (pre-order, never following
  symlinks). Bounded option rejection is specification-derived and recorded as
  such. The legacy `tests/grep-test-suite` goldens are not copied.
- **Full-grep cases** (`"mode": "direct"`): GNU grep runs with the case's
  arguments exactly as written, in freeze, in `runner.py` and in the depth
  suites, so every matcher (BRE, ERE, `-F`, `-P`), option, locale and
  environment variable is observable. A candidate is always run with the
  arguments as written; `mode` only changes how the oracle runs.

`../gen/inputs.json.gz` contains inputs only. `../gen/generate.py` delegates to the
standard Docker freezer. Agent-visible bundles contain only allowlisted runtime
files and checkpoint-eligible public cases; no generator, oracle, manifest, or
held-out case is staged.

## Checkpoints and scope

A checkpoint runs only the cases whose `flags` are all implemented and that
carry no excluded tag (`config.json`: `gnu-only`); a case listing
`absent_flags` also needs those options to be unimplemented (and is never staged
into an agent bundle). The c_grep ladder implements `-H`, `-h`, `-r`, `-i` (000
base, 001 `-H`, 002 `-h`, 003 `-r`, 004 `-i`, from
`coreutils/grep/lineage/manifests/c.json`). Since the option-spelling rule (`src/harness/checkpoint_scope.py`), a checkpoint
also drops every case whose argv, fixtures, environment or expected output spell an
option the checkpoint does not implement (a later checkpoint's, or one outside the
ladder; `--help`/`--version` exempt), together with its dual in the other corpus.
Bundle, visible judge and held-out judge share that selection and see cases under
neutral ids (`case-0001`, ...) without tags or flags. The rule drops three bounded public cases
(`-alpha` after `--`, `-Z`, `--colour`). Cases per checkpoint (bounded + full-grep
in scope; executions in brackets, stdin cases run as a pipe and as a file):

| Checkpoint | Implemented | Public | Held-out |
|---|---|---|---|
| 000 base | none | 55 (29 + 26) [75] | 32 (6 + 26) [38] |
| 001 with-filename | -H | 71 (37 + 34) [94] | 45 (11 + 34) [54] |
| 002 without-filename | -H -h | 88 (47 + 41) [112] | 55 (14 + 41) [65] |
| 003 recursive | -H -h -r | 125 (62 + 63) [149] | 83 (20 + 63) [93] |
| 004 ignore-case | -H -h -r -i | 147 (79 + 68) [181] | 97 (29 + 68) [110] |
| GNU grep (`--all-flags`, depth `grep`) | all | 2575 (2569 run; 6 `absent_flags`) | 2516 |

The corpus is the original 88 public / 29 held-out bounded cases plus four
full-grep fragments merged from `../gen/cases/` (public + an equal number of
held-out duals): `files` 293 (stdin, operands, missing and unreadable files,
directories, `-r`/`-R`, symlinks, include/exclude globs, large inputs,
input==output, devices), `grammar` 580 (option parsing, abbreviations, `-NUM`,
`POSIXLY_CORRECT`, invalid values, `--help`/`--version`, closed and full
streams), `output` 325 (`-n -b -T -o -c -l -L -m -q -s -Z -z`, context and
separators, colour and `GREP_COLORS`, binary files, encoding errors, 96 KiB buffer
boundaries) and `patterns` 1289 (BRE/ERE/`-F`/`-P`, `-X` syntaxes, `-w -x -i`,
C and C.UTF-8, warnings and errors, the upstream `bre`/`ere`/`spencer1` tables and
other upstream tests). 2419 public and 2419 held-out full-grep cases are
`gnu-only`; 68 + 68 fit the bounded contract and are selected by checkpoints.

A full-grep case is selected by a checkpoint only if it fits the bounded
contract exactly: its options are within `-H -h -r -i`, spelled as the prompts
define them (bundles of those letters, or `--with-filename`, `--no-filename`,
`--recursive`, `--ignore-case` written in full), it sets no `env`, `faults`,
`stdin_path`, `stdout_path`, `unordered`, `exact_stderr` or `digest_stdout`, and
GNU grep with the arguments as written gives the same exit status, stdout and
stderr class as the bounded adapter (checked by `casekit freeze`). Every other
full-grep case carries the tag `gnu-only` and runs only against GNU grep
(`--all-flags`, or the `grep` program of the depth suites).

## Case fields

Each case gives `name`, `args`, `flags`, `tags`, `check` (`golden`) and
optionally a `fixture`. Every observation is compared with what GNU grep 3.12
produced: the exit status (`exit_code`: 0, 1 or 2), stdout (`stdout_b64`, exact
bytes) and stderr. The program runs with argv[0] `grep`, in a fresh case
directory, with `LC_ALL=C`, `LANG=C`, `LANGUAGE=C`, no `COLUMNS`, and stdin from
`/dev/null` unless the case says otherwise. The inherited environment never
supplies a locale variable, `POSIXLY_CORRECT`, `TERM` or a `GREP_*` variable.

`flags` lists exactly the canonical options the arguments use, as GNU grep's
`getopt_long` parses them (argument permutation; `POSIXLY_CORRECT` stops at the
first operand; abbreviations; `--fixed` and `--col` are unambiguous because all
their matches are the same option): the short letter when the option has one
(`-E`, `-r`, `-n`, `-e`, `-A`, `-y`, `-u`, `-X`, ...; `--regexp=P` counts as
`-e`), `-NUM` for a context digit (`-5`), and `--<name>` for long-only options:
`--binary-files`, `--color` (also `--colour`), `--exclude`, `--exclude-from`,
`--exclude-dir`, `--include`, `--group-separator`, `--no-group-separator`,
`--label`, `--line-buffered`, `--no-ignore-case`, `--help`. Unknown and
ambiguous options are not listed.

Fixture entries (`{"path", "type", ...}`, created in list order, all inside the
case directory):

- `type`: `file`, `dir` or `symlink`. FIFOs and devices are out of scope.
- `contents_b64`: a file's contents; `chunks`: `[[base64, count], ...]`
  appended after them (long lines, large files: `[["eQ==", 200000]]`).
- `mode`: octal string `0000`-`0777` (default `0755` for directories, `0644`
  for files), applied after every entry exists, deepest first. A file the owner
  cannot read or a directory the owner cannot read and search needs
  `needs_non_root`.
- `target`: a symlink's relative target. It may dangle or loop (`d/loop -> .`),
  but it must resolve inside the case directory.

Optional case fields (all opt-in; absent means the original behaviour):

- `mode: "direct"`: run GNU grep with the arguments as written (every new case).
- `stdin_b64`, `stdin_chunks` (`[[base64, count], ...]` appended): stdin bytes,
  delivered both as a pipe and as a seekable regular file (`stdin_modes`
  restricts this to a subset of `pipe`, `redirect`, `none`).
- `stdin_path`: a fixture file opened as stdin (same inode as the fixture, so
  `grep PAT - < f > f` style cases work).
- `stdout_path`: a fixture path stdout is opened onto (truncated, or appended
  with `stdout_append: true`); the observed stdout is that file's contents after
  the run. This observes input==output detection.
- `faults`: `stdout` is `"closed"` (descriptor closed before exec),
  `"/dev/full"` (every write fails with ENOSPC) or `"/dev/null"` (grep's
  `/dev/null` output shortcut); `stderr` is `"closed"` or `"/dev/full"`.
- `env`: extra environment from `LC_ALL`, `LC_CTYPE`, `LC_COLLATE`,
  `LC_MESSAGES`, `LANG`, `LANGUAGE`, `GREP_COLOR`, `GREP_COLORS`,
  `POSIXLY_CORRECT`, `TERM`, `TZ`; a `null` value unsets the variable (e.g.
  `{"LC_ALL": null, "LANG": "C.UTF-8"}`). `C` and `C.UTF-8` are the locales
  present in both the oracle image and `agent-c`. Colour is observable with
  `--color=always` (stdout is never a terminal, so `--color=auto` never
  colours; `TERM` therefore has no effect on output).
- `cwd`: run in this fixture directory instead of the case directory (e.g. `-r`
  with no file operand searches `.`).
- `needs_non_root`: skip the case when it would run as root (root ignores
  permission bits).
- `unordered`: `["stdout"]`, `["stderr"]` or both. GNU grep's `-r`/`-R` order
  follows `fts` with no sorting, i.e. directory order, which depends on the
  filesystem and creation order. Such a stream is compared as a multiset of
  records (each ending in a newline or a NUL); the frozen form is the records
  sorted bytewise. Use it only where the order is genuinely unspecified (two or
  more output-producing files, or two or more diagnostics, in one directory);
  otherwise design the fixture so each traversed directory holds at most one
  file that produces output, and keep the exact order. `casekit freeze` freezes
  every case a third time with the fixture created in reverse order and fails a
  case whose output changes without `unordered`.
- stderr: by default only whether it is empty (`stderr_class`).
  `exact_stderr: true` freezes the exact bytes (`stderr_b64`; required for
  `gnu-only` cases, not allowed in c_grep scope). `diagnostic_subject` (a
  string that must appear in stderr) is judged as a regex (`stderr_regex`).
- `digest_stdout: true`: freeze stdout as `stdout_sha256` and `stdout_size`
  instead of the bytes (very large outputs).
- `timeout` (seconds, default 10), `allow_signals`, `nondet_exit`.

Not observable here: devices and FIFOs, output to a terminal (`--color=auto`,
`--line-buffered` timing), and concurrent modification of input files.

## Case toolkit (`../gen/casekit.py`)

New cases are written as fragments `../gen/cases/<category>.json`
(`{"public": [...], "heldout": [...]}`). Every public case has exactly one
held-out dual (`dual_of`, name `heldout-<...>`, the public tags plus
`heldout`): the same options, structure and behaviour under test (option
spellings, operand count, fixture types and modes, stdin kind, env keys and
locale, faults, observations), with different names, contents and answers.
A dual's frozen exit status, stdout and stderr equal its public case's only
when the behaviour fixes them (usage and `--version` text, diagnostics, the
`(standard input)` name, no output, or a count of 0 on empty or non-matching
input); a count or printed line that could differ is made to differ.
Run from the repository root (`C` is the fragment's category):

```bash
# static rules: names unique across ../gen/inputs.json.gz and every fragment in ../gen/cases,
# dual structure, isolation (no held-out value in any public case, other fragments'
# public cases or an agent-visible file), sandbox containment, flags, c_grep scope
python3 coreutils/grep/testcases/gen/casekit.py check coreutils/grep/testcases/gen/cases/C.json

# freeze twice with GNU grep 3.12 (oracle image), fail on any difference, again with the
# fixture in reverse order, compare c_grep-scope cases with the bounded adapter, then
# self-judge the frozen cases with the depth runner
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r" -w /r agentic-grep-oracle:latest \
  python3 coreutils/grep/testcases/gen/casekit.py freeze coreutils/grep/testcases/gen/cases/C.json \
  coreutils/grep/testcases/gen/frozen/C.json

# judge frozen cases against <dir>/grep (every case) and/or <dir>/c_grep (cases within
# -H -h -r -i and without an excluded tag); options --json, --verbose
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r" -w /r agentic-grep-oracle:latest sh -c 'mkdir /tmp/o && ln -s /opt/gnu/bin/grep /tmp/o/grep \
  && python3 coreutils/grep/testcases/gen/casekit.py judge coreutils/grep/testcases/gen/frozen/C.json /tmp/o'
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r" -w /r agent-c sh -c 'cp -r /r/coreutils/grep/gnu /tmp/g && make -s -C /tmp/g >/dev/null \
  && python3 coreutils/grep/testcases/gen/casekit.py judge coreutils/grep/testcases/gen/frozen/C.json /tmp/g'

# merge fragments into a new inputs file; the first argument is always the output, so to
# write ../gen/inputs.json.gz itself name it and add --in-place:
python3 coreutils/grep/testcases/gen/casekit.py merge /tmp/inputs.json.gz coreutils/grep/testcases/gen/cases/*.json
python3 coreutils/grep/testcases/gen/casekit.py merge --in-place coreutils/grep/testcases/gen/inputs.json.gz \
  coreutils/grep/testcases/gen/cases/*.json

# frozen corpora: no held-out value (frozen output included) in any public case
python3 coreutils/grep/testcases/gen/casekit.py isolation coreutils/grep/testcases/visible/cases.json.gz \
  coreutils/grep/testcases/hidden/cases.json.gz
```

The oracle image is `agentic-grep-oracle:latest`, built from the `oracle` stage
of `docker/Dockerfile` (`/opt/gnu/bin/grep`, GNU grep 3.12 with PCRE2 10.42).
The `agentic-linux-utilities` image has no GNU grep and is never used here.

After merging, `selfcheck.sh` (`src/harness/linux_benchmark.py validate --utility
c-grep`, run in the oracle image as below) refreezes the whole corpus and checks it (two identical freezes, frozen-bundle
isolation, an oracle self-pass with assertion mutation at every checkpoint).
The depth suites `coreutils/grep/testcases/{visible,hidden}/run` read the frozen
public and held-out corpora (`cases.json.gz`) stored beside them, the only copy of
each. They run `c_grep` on the cases within `-H -h -r -i` without an
excluded tag, and GNU `grep` on every case (bounded cases through a copy of the
bounded adapter, full-grep cases as written).

```bash
mkdir -p /tmp/grep-validate
docker run --rm --network none --read-only --cap-drop ALL --security-opt no-new-privileges \
  --tmpfs /tmp:exec,size=2g --tmpfs /home/benchmark --user "$(id -u):$(id -g)" -e HOME=/home/benchmark \
  -e LC_ALL=C -e TZ=UTC -e BENCHMARK_ARCH=x86_64 \
  -e BENCHMARK_IMAGE_ID="$(docker image inspect -f '{{.Id}}' agentic-grep-oracle:latest)" \
  -v "$PWD:/work:ro" -v /tmp/grep-validate:/output -w /work agentic-grep-oracle:latest \
  bash coreutils/grep/testcases/harness/selfcheck.sh --output /output/validated   # output dir must be new
# validated/c-grep/ has the layout of coreutils/grep/testcases/: copy its
# {visible,hidden}/cases.json.gz and harness/{MANIFEST,validation}.json over these
```

The validator refuses a grep binary whose sha256 differs from
`coreutils/images.lock.json` `grep_binary_sha256`. Judge the depth suites with
`coreutils/run-tests grep regression --all` (vendored build) or `--oracle`
(`/opt/gnu/bin/grep` in `agentic-grep-oracle:latest`, the lock's
`grep_oracle_image`).
