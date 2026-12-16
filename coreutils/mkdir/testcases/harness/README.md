# mkdir test cases

The test cases for `c-mkdir`, `rust-mkdir` and `py-mkdir`, frozen from GNU mkdir 9.11 on Linux.

| Path | What |
|---|---|
| `../visible/cases.json.gz` | public cases; agents get the selected ones as `suites/linux.json.gz` |
| `../hidden/cases.json.gz` | held-out cases; controller only |
| `../gen/` | unfrozen inputs, case fragments (`cases/*.json`) and `casekit.py`; never shown to agents |
| `engine.py`, `runner.py`, `config.json`, `props.py` | the judge's runtime |
| `MANIFEST.json`, `validation.json` | corpus hashes, and the last oracle check |
| `unit/` | white-box unit tests of GNU's functions (depth mode); see `unit/README.md` |

## Corpus

980 public and 855 held-out cases. In the three newer groups, each public case has one
held-out twin (`dual_of`) with the same options and behaviour but different names, contents
and answers.

| Group | Public | Held-out |
|---|---|---|
| original ladder (`-p`, `-m`, errors, adversarial names) | 150 | 25 |
| option grammar, usage, diagnostics, `--help`/`--version`, locale | 289 | 289 |
| modes (`-m` octal and symbolic, umask, special bits) | 319 | 319 |
| parents (`-p`, ancestors, symlinks, unreadable directories, descriptor limits) | 222 | 222 |

How many cases each checkpoint runs is in
[benchmark.md](../../../docs/benchmark.md#utilities). Lineage excludes the tags `selinux`, `doc`,
`gnu-only` and `gnu-bug`.

**`gnu-bug`** (16 public, 13 held-out) marks one GNU 9.11 bug. With `-m`, group/other write
permission is lost when the mode sets the sticky bit or names a set-ID bit
(`lib/mkdir-p.c`). A build with that line fixed differs on exactly these 29 cases. Depth mode
still runs them.

## Case format

A case has `args`, an optional `fixture`, the `flags` it uses, `tags` and `check` (`golden`).
mkdir runs as `mkdir` with `LC_ALL=C`, stdin from `/dev/null` and umask `0022`. The judge
compares exit status, stdout, stderr and the resulting tree (each path's type, mode including
special bits, and symlink target).

- **`fixture`:** `dir`, `file`, `symlink`, `fifo` and `socket` entries, with optional `mode`
  (applied deepest first, after everything exists), `contents_b64` and `mtime_ns`.
- **Environment and placement:**
  - `umask` and `env` (locale variables, `POSIXLY_CORRECT`, `TERM`);
  - `cwd` (run in a fixture directory);
  - `abs_targets` (pass operands as absolute paths).
- **`faults`:** `readonly_parent`, `unwritable_cwd`, `rlimit_nofile`, and closed or full
  stdout/stderr.
- **Optional observations:**
  - `time_paths` (exact or `"fresh"` mtime);
  - `snapshot_unreadable` (also record unreadable directories);
  - `needs_non_root`.
- **stderr** is checked as empty or not by default. `exact_stderr: true` checks it byte for
  byte, and `diagnostic_subject` requires a substring.

The tree is read through directory descriptors, so trees deeper than `PATH_MAX` are recorded
in full. Older cases use `check: "property:..."` instead of `golden`.

## Adding cases

Same workflow as mv (see the "Adding cases" section of
`coreutils/mv/testcases/harness/README.md`), with `coreutils/mkdir/testcases/gen/casekit.py`.
A case in c_mkdir's scope may spell only `-p`, `--parents`, `-m MODE`, `-mMODE`,
`--mode MODE` or `--mode=MODE`; anything else needs the tag `gnu-only`.
