# mv test cases

The test cases for `c-mv`, `rust-mv` and `py-mv`, frozen from GNU mv 9.11 on Linux.

| Path | What |
|---|---|
| `../visible/cases.json.gz` | public cases; agents get the selected ones as `suites/linux.json.gz` |
| `../hidden/cases.json.gz` | held-out cases; controller only |
| `../gen/` | unfrozen inputs, case fragments (`cases/*.json`) and `casekit.py`; never shown to agents |
| `engine.py`, `runner.py`, `config.json`, `props.py` | the judge's runtime |
| `MANIFEST.json`, `validation.json` | corpus hashes, and the last oracle check |

## Corpus

1296 public and 1296 held-out cases. Each public case has one held-out twin (`dual_of`) with
the same options and behaviour but different names, contents and answers.

| Group | Cases (each set) |
|---|---|
| original `-f`/`-i` ladder and errors | 52 |
| grammar: option spellings, operands, `--help`/`--version`, `-t`/`-T`, `--exchange`, closed and full streams | 570 |
| overwrite: `-f`/`-i`/`-n`/`-u`, terminal prompts, backups, cross-device replacement | 357 |
| tree: renames, directories, links, special files, into-self, cross-device moves | 317 |

How many cases each checkpoint runs is in
[benchmark.md](../../../docs/benchmark.md#utilities).

Tags:

- **`gnu-only`** (354 per set): within `-f -i`, but depends on something the prompts leave out
  (bundled or abbreviated options, environment, a terminal, a second filesystem, special
  files or bits, timestamps, inode identity, GNU's exact wording). Lineage skips these;
  they still run against GNU.
- **`gnu-bug`** (2 per set): `--exchange` with a missing destination prints "Unknown error
  -1" in 9.11. Lineage excludes them.
- **`unknown-option`:** the case checks that an unknown option is rejected.

## Case format

A case has `args`, a `fixture`, the `flags` it uses, `tags` and what to observe. mv runs as
`mv` in a fresh case directory with `LC_ALL=C`, `TZ=UTC` and umask 022. The judge compares
exit status, stdout, stderr and the resulting tree with what GNU mv produced.

- **`fixture`:** `file`, `dir`, `symlink`, `fifo`, `socket` and `hardlink` entries, with
  optional `mode`, `mtime_ns`/`atime_ns` and sparse-file layout.
- **Input:**
  - `stdin_b64` gives stdin bytes (answers for `-i`).
  - `stdin_tty: true` makes stdin a terminal.
- **`xdev: "N"`:** `N` is a symlink to a directory on another filesystem, so moves into
  or out of `N/` cross devices.
- **Environment and faults:** `env`, `umask`, `faults` (closed or full stdout/stderr) and
  `needs_non_root`.
- **Optional observations:**
  - `mode_paths`, `link_paths`, `time_paths`/`atime_paths` and `alloc_paths`;
  - `origin_paths`, which tells a rename (same inode) from a copy.
- **stderr** is checked as empty or not by default. `exact_stderr: true` checks it byte for
  byte, and `diagnostic_subject` requires a substring.

Sticky-directory EPERM, ownership, xattrs, ACLs, SELinux and mid-copy I/O errors can't be
observed here; the unit tests in `../visible/unit/` cover them.

## Adding cases

Write a fragment `../gen/cases/<name>.json` (`{"public": [...], "heldout": [...]}`; held-out
names start with `heldout-` and carry `dual_of`). Then, from the repository root:

```bash
K=coreutils/mv/testcases/gen/casekit.py
python3 $K check coreutils/mv/testcases/gen/cases/NAME.json   # names, duals, flags, isolation, scope
python3 $K freeze coreutils/mv/testcases/gen/cases/NAME.json /tmp/NAME.json   # freezes twice; must agree
python3 $K judge /tmp/NAME.json DIR     # judges DIR/mv on every case, DIR/c_mv on its scope
python3 $K merge --in-place coreutils/mv/testcases/gen/inputs.json.gz coreutils/mv/testcases/gen/cases/*.json
python3 $K isolation coreutils/mv/testcases/visible/cases.json.gz coreutils/mv/testcases/hidden/cases.json.gz
```

`freeze` and the judging of GNU mv need `/opt/gnu/bin/mv`, so run them in the oracle image
(`docker run --rm --network none --tmpfs /tmp:exec,size=2g -v "$PWD:/r" -w /r IMAGE ...`).
After merging, refreeze and validate the whole corpus with `selfcheck.sh`, which runs
`linux_benchmark.py validate --utility c-mv` (see
[benchmark.md](../../../docs/benchmark.md#re-checking-the-corpora)).
