# cp test cases

The test cases for `c-cp`, `rust-cp` and `py-cp`, frozen from GNU cp 9.11 on Linux.

| Path | What |
|---|---|
| `../visible/cases.json.gz` | public cases; agents get the selected ones as `suites/linux.json.gz` |
| `../hidden/cases.json.gz` | held-out cases; controller only |
| `../gen/` | unfrozen inputs, case fragments (`cases/*.json`) and `casekit.py`; never shown to agents |
| `engine.py`, `runner.py`, `config.json`, `props.py` | the judge's runtime |
| `MANIFEST.json`, `validation.json` | corpus hashes, and the last oracle check |

## Corpus

979 public and 979 held-out cases. Each public case has one held-out twin (`dual_of`) with
the same options and behaviour but different names, contents and answers.

| Group | Cases (each set) |
|---|---|
| original `-f`/`-i`/`-r` ladder | 66 |
| option grammar, usage, diagnostics | 139 |
| overwrite, update, interactive, same file | 157 |
| backups (`-b`, `-S`, `--backup`, environment) | 196 |
| directories, `--parents`, recursion | 90 |
| symlinks, hard links, dereferencing | 167 |
| attributes, `--preserve`, sparse/reflink, contents | 164 |

How many cases each checkpoint runs is in
[benchmark.md](../../../docs/benchmark.md#utilities).

## Case format

A case has `args`, a `fixture`, the `flags` it uses and what to observe. The judge compares
exit status, stdout, stderr and the resulting tree (each path's type, a file's content
digest, a symlink's target) with what GNU cp produced.

- **Fixture entries:** `file`, `dir`, `symlink`, `fifo`, `socket`, `hardlink`. Files can be
  sparse (`size`, `extents`), and any entry can set `mtime_ns`/`atime_ns`.
- **Environment:** `umask` (default `0022`) and `env` (`SIMPLE_BACKUP_SUFFIX`,
  `VERSION_CONTROL`, `POSIXLY_CORRECT`).
- **Optional observations:** `mode_paths` (permission bits), `link_paths` (link count and
  shared inodes), `time_paths`/`atime_paths` (exact or `"fresh"`), `alloc_paths` (holes and
  extents).
- **stderr** is checked as empty or not (`stderr_class`), against a required message
  (`stderr_regex`) or byte for byte (`stderr_b64`).

## Adding cases

See the "Adding cases" section of `coreutils/mv/testcases/harness/README.md`; cp's
`../gen/casekit.py` takes the same commands.
