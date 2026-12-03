# Linux utilities: c-mv

Linux GNU Coreutils 9.11 frozen expectations are in `../visible/cases.json.gz`
(shipped to agents as `suites/linux.json.gz`) and the separate controller-only
`../hidden/cases.json.gz`. `MANIFEST.json` records input, corpus, oracle and
environment hashes. `validation.json` records
the oracle job; separate adapter evidence is under `docs/benchmarks/validation-amd64`.
Inputs and case fragments in `../gen/` are never staged for agents.
All candidate operations require the Docker adapter and controller `HELDOUT_ROOT`.
See `coreutils/docs/benchmark.md` for scope and reproduction commands.

## Corpus

1296 public cases and 1296 held-out cases: the original 52 + 52 (the -f/-i
ladder) plus three category fragments. Every public case has exactly one
held-out dual (`dual_of`): the same options, structure and behaviour under
test, with different names, contents and answers.

| Group | Public | Held-out |
|---|---|---|
| original ladder (-f, -i, errors) | 52 | 52 |
| grammar (option spellings and values, operands, `--help`/`--version`, `-t`/`-T`, `--debug`, `--exchange`, `--no-copy`, `--strip-trailing-slashes`, `-Z`, quoting, closed and full streams, `POSIXLY_CORRECT`) | 570 | 570 |
| overwrite (`-f`/`-i`/`-n`/`-u`/`--update=`, terminal prompts, backups and suffixes, `--exchange`, cross-device replacement) | 357 | 357 |
| tree (renames, directories, symlinks, hard links, special files, into-self and same-file checks, cross-device moves of whole trees) | 317 | 317 |
| **total** | **1296** | **1296** |

New cases are written as category fragments in `../gen/cases/<category>.json` and
merged into `../gen/inputs.json.gz` with `../gen/casekit.py` (below); a freeze runs
each case through GNU mv 9.11 and records what it did.

A checkpoint runs only the cases whose `flags` are all implemented and that
carry no tag in `config.json` `excluded_tags` (a case listing `absent_flags`
also needs those options to be unimplemented; the current corpus has none).
Since the option-spelling rule (`src/harness/checkpoint_scope.py`), a checkpoint
also drops every case whose argv, fixtures, environment or expected output spell an
option the checkpoint does not implement (a later checkpoint's, or one outside the
ladder; `--help`/`--version` exempt), together with its dual in the other corpus.
Bundle, visible judge and held-out judge share that selection and see cases under
neutral ids (`case-0001`, ...) without tags or flags. In scope per checkpoint
(before the rule in brackets):

| Checkpoint | Implemented | Public | Held-out |
|---|---|---|---|
| 000 base | none | 151 [154] | 151 [154] |
| 001 force | -f | 172 [175] | 172 [175] |
| 002 interactive | -f -i | 229 [230] | 229 [230] |
| GNU mv (`--all-flags`) | all | 1296 | 1296 |

Of the public cases, 354 are tagged `gnu-only`, 1066 freeze GNU's exact stderr,
110 move across filesystems (`xdev`), 30 answer prompts on a terminal, 63 set
environment variables, 28 close or fill a standard stream, and 81 need a non-root
user (skipped as root). Five cases freeze the 9.11 `--exchange` "Unknown error -1"
diagnostic for a missing destination (`grammar-exchange-dest-missing` and
`grammar-exchange-file-and-dir`, tagged `gnu-bug`, and three `overwrite-exchange-*`
cases), and three `tree-strip-*-fails` cases freeze the 9.11
`--strip-trailing-slashes` two-operand bug; a release that fixes either must
refreeze them.

A case whose flags are within `-f -i` but which depends on something the c_mv
prompts leave out (option bundles or abbreviations, environment, a terminal,
a second filesystem, special files, special permission bits, timestamps, hard
links or inode identity, GNU's exact wording) is tagged `gnu-only`: the
checkpoints and the c_mv depth target skip it, GNU mv runs it. A case about
rejecting an unknown option in c_mv scope is tagged `unknown-option`.

## Case fields

Each case gives `args`, a `fixture`, the `flags` it uses and what to observe.
Every observation is compared with what GNU mv 9.11 produced: exit status,
stdout, stderr and the resulting tree (`expected_tree`: the type of every path,
plus a file's contents digest and a symlink's target). mv runs with argv[0]
`mv`, in a fresh case directory, with `LC_ALL=C`, `TZ=UTC` and umask 022.

Case fields (all optional except `name`, `args`, `fixture`, `flags`, `tags`):

- `fixture`: entries `{path, type, ...}` created in order. Types: `file`
  (`contents_b64`; `size` with unwritten bytes as holes, `dense`, `fill_b64`,
  `extents` for sparse and large files), `dir`, `symlink` (`target`: relative,
  may dangle, must stay in the case), `fifo`, `socket`, `hardlink` (`target`:
  the path of an earlier non-directory entry). Any entry may set `mode` (octal
  `0000`-`7777`, special bits included; applied after every entry exists,
  deepest first) and `mtime_ns`/`atime_ns` (integer ns, in the past).
- `stdin_b64`: bytes on stdin (a pipe), e.g. answers for `-i`.
- `stdin_tty`: `true` makes stdin a pseudo-terminal; `stdin_b64` is typed into
  it, then end-of-file. GNU mv asks before replacing a write-protected
  destination only when stdin is a terminal. At most 1024 bytes, no control
  characters but tab and newline.
- `xdev`: a single name `N`. The case gets a second directory on another
  filesystem (`/dev/shm`, a separate tmpfs in every Docker container) and the
  symlink `N` -> that directory, so `N/...` operands and fixture entries are
  on another device: a move between `N/...` and any other path is a
  cross-device move (rename fails with EXDEV; mv copies, then removes the
  source; `--no-copy` fails). The tree records that directory as `N/` and its
  contents as `N/<path>`; a symlink to it is recorded with target `<xdev>`.
- `env`: `SIMPLE_BACKUP_SUFFIX`, `VERSION_CONTROL`, `POSIXLY_CORRECT`, `TERM`,
  `LC_ALL`, `LC_CTYPE`, `LC_MESSAGES`, `LANG`, `LANGUAGE`. Nothing else is
  inherited.
- `umask`: octal string, default `0022`.
- `faults`: `{"stdin": "closed"}`, `{"stdout"|"stderr": "closed"|"/dev/full"}`
  (the descriptor is closed before exec, or every write fails with ENOSPC).
- `needs_non_root`: skipped when run as root (permission-denial fixtures).
- `timeout` (seconds, default 10), `nondet_exit`, `allow_signals`.

Optional observations:

- `mode_paths`: permission bits (including set-ID and sticky bits) of the listed paths.
- `link_paths`: `nlink` and `inode_peers` (other tree paths sharing the inode).
- `origin_paths`: `origin`, the fixture paths whose inode (before the run) the
  path has now; `[]` for a new inode. A rename keeps the inode, a copy (a
  cross-device move) does not.
- `time_paths` / `atime_paths`: `mtime_ns` / `atime_ns`, exact or `"fresh"`
  (set during the run).
- `alloc_paths`: `allocation` (`empty`, `hole`, `sparse`, `dense`) and
  `data_extents` (4 KiB granular on tmpfs).
- stderr: `stderr_class` (empty or not) by default; `exact_stderr: true`
  freezes the exact bytes (`stderr_b64`); `diagnostic_subject` freezes a
  required substring (`stderr_regex`).

Not observable here, so left to the unit tests in `../visible/unit`: EPERM in a
sticky directory and ownership changes (the containers have one uid and gid),
extended attributes, ACLs and SELinux contexts (the GNU builds have no support,
so only their diagnostics are visible), mid-copy I/O errors and filesystems
without `renameat2` flags, and a terminal on stdout or stderr.

## Writing cases

`../gen/casekit.py` checks, freezes, judges and merges fragments
(`{"public": [...], "heldout": [...]}`; held-out names start with `heldout-`,
carry `dual_of` and the public case's tags). Run from the repository root
(C = category):

```bash
# static rules: names unique across the corpus and every fragment, flags equal to
# the options the args use (parsed as mv's getopt_long), dual structure, held-out
# isolation, sandbox containment, c_mv scope
python3 coreutils/mv/testcases/gen/casekit.py check coreutils/mv/testcases/gen/cases/C.json

# freeze twice with GNU mv 9.11 (must agree), then self-judge with the depth runner
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r" -w /r agentic-linux-utilities:latest \
  python3 coreutils/mv/testcases/gen/casekit.py freeze coreutils/mv/testcases/gen/cases/C.json coreutils/mv/testcases/gen/frozen/C.json

# judge frozen cases against <dir>/mv (every case) and/or <dir>/c_mv (its scope)
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r" -w /r agentic-linux-utilities:latest sh -c 'mkdir /tmp/o && ln -s /opt/gnu/bin/mv /tmp/o/mv \
  && python3 coreutils/mv/testcases/gen/casekit.py judge coreutils/mv/testcases/gen/frozen/C.json /tmp/o'
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r" -w /r agent-c sh -c 'cp -r /r/coreutils/mv/gnu /tmp/g && make -s -C /tmp/g >/dev/null \
  && python3 coreutils/mv/testcases/gen/casekit.py judge coreutils/mv/testcases/gen/frozen/C.json /tmp/g'

# merge fragments into a new inputs file (../gen/inputs.json.gz itself needs --in-place)
python3 coreutils/mv/testcases/gen/casekit.py merge /tmp/inputs.json.gz coreutils/mv/testcases/gen/cases/*.json

# frozen corpora: no held-out value in any public case
python3 coreutils/mv/testcases/gen/casekit.py isolation coreutils/mv/testcases/visible/cases.json.gz \
  coreutils/mv/testcases/hidden/cases.json.gz
```

After a merge, `selfcheck.sh` (`linux_benchmark.py validate --utility c-mv`, in
the oracle image) freezes the corpus twice, checks bundle isolation and runs the
oracle self-pass at every checkpoint; the frozen corpora
`../{visible,hidden}/cases.json.gz` are also the depth suites' corpora, run
with `coreutils/run-tests mv regression`. The vendored `../../gnu` build and
`/opt/gnu/bin/mv` pass 1296/1296 on each; as `c_mv`, 229/229 at 002.
