# grep test cases

The test cases for `c-grep`, `rust-grep` and `py-grep`, frozen from GNU grep 3.12 on Linux.

| Path | What |
|---|---|
| `../visible/cases.json.gz` | public cases; agents get the selected ones as `suites/linux.json.gz` |
| `../hidden/cases.json.gz` | held-out cases; controller only |
| `../gen/` | unfrozen inputs, case fragments (`cases/*.json`) and `casekit.py`; never shown to agents |
| `engine.py`, `runner.py`, `config.json`, `props.py` | the judge's runtime |
| `MANIFEST.json`, `validation.json` | corpus hashes, and the last oracle check |

## Two kinds of case

- **Bounded** (no `mode` field): 88 public and 29 held-out cases for the lineage task, a
  fixed-string search. They are frozen through
  `src/harness/reference_generators/standard_grep_oracle.py`, which adds `-a -F`, sets
  `LC_ALL=C`, treats `-` as a filename and visits recursive files in byte order.
- **Direct** (`"mode": "direct"`): 2487 public and 2487 held-out cases where GNU grep runs with
  the arguments as written, covering every matcher, option and locale. They come from four
  fragments: `files` 293, `grammar` 580, `output` 325 and `patterns` 1289 (including GNU's
  `bre`/`ere`/`spencer1` tables). The 68 that fit the lineage task exactly are judged at
  checkpoints. The other 2419 are tagged `gnu-only` and run only against GNU grep.

A candidate always runs with the arguments as written; `mode` only changes how the oracle
runs. Per-checkpoint counts are in [benchmark.md](../../../docs/benchmark.md#utilities).

## Case format

A case has `name`, `args`, `flags`, `tags`, `check` (`golden`) and an optional `fixture`. grep
runs as `grep` with `LC_ALL=C` and stdin from `/dev/null`. The judge compares the exit status
(0, 1 or 2), stdout byte for byte, and stderr.

- **`fixture`:** `file`, `dir` and `symlink` entries, with `contents_b64`, `chunks` (repeated
  bytes for large files) and `mode`.
- **stdin:**
  - `stdin_b64`/`stdin_chunks`, run both as a pipe and as a file (`stdin_modes` narrows this);
  - `stdin_path` (a fixture as stdin).
- **Output:** `stdout_path` sends stdout to a fixture file, to test input == output.
- **Environment and placement:**
  - `env` (locale variables, `GREP_COLOR(S)`, `POSIXLY_CORRECT`, `TERM`, `TZ`; `null` unsets
    one) and `cwd`;
  - `faults` (closed, full or `/dev/null` stdout; closed or full stderr);
  - `needs_non_root`.
- **`unordered`:** compare stdout or stderr as an unordered set of records, for `-r` output
  whose order depends on the filesystem. `freeze` also runs every case with the fixture in
  reverse order to catch order dependence.
- **stderr** is checked as empty or not by default. `exact_stderr` checks it byte for byte
  (required for `gnu-only`, not allowed in c_grep's scope), and `diagnostic_subject`
  requires a substring.

## Adding cases

Same workflow as mv (see the "Adding cases" section of
`coreutils/mv/testcases/harness/README.md`), with `coreutils/grep/testcases/gen/casekit.py`.
`freeze` also checks that cases in c_grep's scope give the same result through the bounded
adapter.

Freeze and validate in the image named by `grep_oracle_image` in
`coreutils/images.lock.json`; the validator refuses a grep binary whose hash differs from
`grep_binary_sha256`. A case in c_grep's scope may spell only `-H -h -r -i` (bundled or in
full long form) and may not set `env`, `faults`, `stdin_path`, `stdout_path`, `unordered`,
`exact_stderr` or `digest_stdout`.
