# Linux utilities: c-cp

Linux GNU Coreutils 9.11 frozen expectations are in `../visible/cases.json.gz`
(shipped to agents as `suites/linux.json.gz`) and the separate controller-only
`../hidden/cases.json.gz`. `MANIFEST.json` records input, corpus, oracle and
environment hashes. `validation.json` records
the oracle job; separate adapter evidence is under `docs/benchmarks/validation-amd64`.
Inputs and case fragments in `../gen/` are never staged for agents.
All candidate operations require the Docker adapter and controller `HELDOUT_ROOT`.
See `coreutils/docs/benchmark.md` for scope and reproduction commands.

## Corpus

979 public cases and 979 held-out cases. Every public case has exactly one
held-out dual (`dual_of`): the same options, structure and behaviour under test,
with different names, contents, sizes, suffixes and answers.

| Group | Public | Held-out |
|---|---|---|
| original -f/-i/-r ladder | 66 | 66 |
| option grammar, usage and diagnostics | 139 | 139 |
| overwrite, update, interactive, same-file | 157 | 157 |
| backups (-b, -S, --backup, environment) | 196 | 196 |
| directories, --parents, recursion | 90 | 90 |
| symlinks, hard links, dereference modes | 167 | 167 |
| attributes, preserve, sparse/reflink, content | 164 | 164 |
| **total** | **979** | **979** |

A checkpoint runs only the cases whose `flags` are all implemented (a case
listing `absent_flags` also needs those options to be unimplemented; the
current corpus has none). Since the option-spelling rule (`src/harness/checkpoint_scope.py`), a checkpoint
also drops every case whose argv, fixtures, environment or expected output spell an
option the checkpoint does not implement (a later checkpoint's, or one outside the
ladder; `--help`/`--version` exempt), together with its dual in the other corpus.
Bundle, visible judge and held-out judge share that selection and see cases under
neutral ids (`case-0001`, ...) without tags or flags. In scope per checkpoint
(before the rule in brackets):

| Checkpoint | Implemented | Public | Held-out |
|---|---|---|---|
| 000 base | none | 137 [148] | 137 [148] |
| 001 force | -f | 161 [172] | 161 [172] |
| 002 interactive | -f -i | 198 [209] | 198 [209] |
| 003 recursive | -f -i -r | 301 [306] | 301 [306] |
| GNU cp (`--all-flags`) | all | 979 | 979 |

## Case fields

Each case gives `args`, a `fixture`, the `flags` it uses and what to observe.
Every observation is compared with what GNU cp 9.11 produced: exit status,
stdout, stderr and the resulting tree (`expected_tree`: the type of every path, plus a
file's contents digest and a symlink's target).

Fixture entries are `file`, `dir`, `symlink`, `fifo`, `socket` and `hardlink`
(`target` is the root-relative path of an earlier non-directory entry). Regular
files may set `size` (unwritten bytes are holes), `dense`, `fill_b64` and
`extents`; any entry may set `mtime_ns`/`atime_ns`. A case may set `umask`
(default `0022`) and `env` (`SIMPLE_BACKUP_SUFFIX`, `VERSION_CONTROL`,
`POSIXLY_CORRECT`).

Optional observations:

- `mode_paths`: permission bits of the listed paths.
- `link_paths`: `nlink` and `inode_peers` (other paths sharing the inode).
- `time_paths` / `atime_paths`: `mtime_ns` / `atime_ns`, exact or `"fresh"`
  (set by cp during the run).
- `alloc_paths`: `allocation` (`empty`, `hole`, `sparse`, `dense`) and
  `data_extents` (4 KiB granular on tmpfs).
- stderr: `stderr_class` (empty or not), `stderr_regex` (a required message),
  or `stderr_b64` (the exact bytes).
