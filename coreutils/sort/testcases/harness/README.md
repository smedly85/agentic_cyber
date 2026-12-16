# sort test cases

The test cases for `c-sort`, `rust-sort` and `py-sort`, frozen from GNU sort 9.11 on Linux.

| Path | What |
|---|---|
| `../visible/cases.json.gz` | public cases; agents get the selected ones as `suites/linux.json.gz` |
| `../hidden/cases.json.gz` | held-out cases; controller only |
| `../gen/` | unfrozen inputs, case fragments (`cases/*.json`) and `casekit.py`; never shown to agents |
| `engine.py`, `runner.py`, `config.json`, `props.py` | the judge's runtime |
| `MANIFEST.json`, `validation.json` | corpus hashes, and the last oracle check |

## Corpus

1584 public and 1544 held-out cases. The 70 + 30 original cases are kept as they were; in
every newer group each public case has one held-out twin (`dual_of`).

| Group | Public | Held-out |
|---|---|---|
| original `-r`/`-f`/`-u`/`-c` ladder | 70 | 30 |
| grammar: options, usage, diagnostics, locale precedence | 643 | 643 |
| keys, fields, separators, `--debug` warnings | 247 | 247 |
| orderings: `-n -g -h -M -V -R -d -i -f -b`, locales, `-s`, `-u`, `-c` | 315 | 315 |
| I/O: files, `-o`, temporary files, merges, compression, threads, faults | 309 | 309 |

Lineage runs only cases that feed stdin and carry none of the tags `debug`, `doc`,
`compress`, `files0`, `obsolete` or `gnu-only`. A case with several stdin modes runs once per
mode, so counts are runs rather than cases. Per-checkpoint counts are in
[benchmark.md](../../../docs/benchmark.md#utilities).

## Case format

A case has `args`, the `flags` it uses, `tags` and `check` (`golden`). sort runs as `sort` in
a fresh case directory with `LC_ALL=C`, `TMPDIR` set to that directory and umask `0022`. The
judge compares exit status, stdout byte for byte, stderr and, when asked, the directory
afterwards.

- **stdin:**
  - `stdin_b64`, delivered per `stdin_modes` (`pipe`, `redirect`, `file`);
  - `stdin_gen` for large generated inputs (a seeded generator, so they take a few bytes);
  - `stdin_source` (`closed` or `null`) or `stdin_path` (a fixture opened as stdin).
- **`fixture`:** `file`, `dir`, `symlink`, `fifo` entries. A fifo can be fed (`feed_b64`)
  or drained (`drain`).
- **Paths:** file arguments must stay inside the case directory or be one of `/dev/null`,
  `/dev/stdin`, `/dev/stdout`, `/dev/stderr`, `/dev/full`.
- **Environment and faults:**
  - `env` (locale variables, `POSIXLY_CORRECT`, `_POSIX2_VERSION`, `TMPDIR`, `OMP_*`) and `umask`;
  - `faults`: full, closed or broken-pipe stdout, `rlimit_nofile`, unreadable inputs, a
    missing or unwritable `TMPDIR`;
  - `needs_non_root`.
- **Observations:**
  - `observe_tree` (record the directory, e.g. for `-o`);
  - `digest_stdout` (hash large outputs);
  - stderr checked as empty or not by default, byte for byte with `exact_stderr`, or by
    required substring with `diagnostic_subject`.

Every case is frozen twice and must agree, so `--parallel` cases are kept only when their
output is deterministic.

## Adding cases

Same workflow as mv (see the "Adding cases" section of
`coreutils/mv/testcases/harness/README.md`), with `coreutils/sort/testcases/gen/casekit.py`.

Some options need a tag:

| Option | Tag |
|---|---|
| `--debug` | `debug` |
| `--help`/`--version` | `doc` |
| `--compress-program` | `compress` |
| `--files0-from` | `files0` |
| `+POS`, `-y`, `_POSIX2_VERSION` | `obsolete` |

A case in c_sort's scope may use only `-r -f -u -c` (or their long forms) and stdin.
Anything else, such as operands, fixtures, `env` or exact stderr, needs the tag `gnu-only`.
