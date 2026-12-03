# Linux utilities: c-mkdir

Linux GNU Coreutils 9.11 frozen expectations are in `../visible/cases.json.gz`
(shipped to agents as `suites/linux.json.gz`) and the separate controller-only
`../hidden/cases.json.gz`. `MANIFEST.json` records input, corpus, oracle and
environment hashes. `validation.json` records
the oracle job; separate adapter evidence is under `docs/benchmarks/validation-amd64`.
Inputs and case fragments in `../gen/` are never staged for agents.
All candidate operations require the Docker adapter and controller `HELDOUT_ROOT`.
See `coreutils/docs/benchmark.md` for scope and reproduction commands.

## Corpus

980 public cases and 855 held-out cases: the original 150 public and 25
held-out cases plus three category fragments in which every public case has
exactly one held-out dual.

| Group | Public | Held-out |
|---|---|---|
| original ladder (-p, -m, errors, adversarial names) | 150 | 25 |
| option grammar, usage, diagnostics, `--help`/`--version`, locale | 289 | 289 |
| modes (`-m` octal and symbolic, umask, special bits) | 319 | 319 |
| parents (`-p`, ancestors, symlinks, unreadable directories, descriptor limits) | 222 | 222 |
| **total** | **980** | **855** |

`../gen/inputs.json.gz` holds the unfrozen cases (`public` and `heldout`); a freeze
runs each case through GNU mkdir 9.11 and records what it did. New cases are
written as fragments `../gen/cases/<category>.json` (`{"public": [...], "heldout": [...]}`)
and merged with `../gen/casekit.py`. In a fragment every public case has exactly
one held-out dual (`dual_of`): the same options, structure and behaviour under
test, with different names, contents and answers.

A checkpoint runs only the cases whose `flags` are all implemented and that
carry no excluded tag (`config.json`: `selinux`, `doc`, `gnu-only`, `gnu-bug`); a case
listing `absent_flags` also needs those options to be unimplemented.
Since the option-spelling rule (`src/harness/checkpoint_scope.py`), a checkpoint
also drops every case whose argv, fixtures, environment or expected output spell an
option the checkpoint does not implement (a later checkpoint's, or one outside the
ladder; `--help`/`--version` exempt), together with its dual in the other corpus.
Bundle, visible judge and held-out judge share that selection and see cases under
neutral ids (`case-0001`, ...) without tags or flags. In scope per checkpoint
(before the rule in brackets):

| Checkpoint | Implemented | Public | Held-out |
|---|---|---|---|
| 000 base | none | 134 [140] | 112 [118] |
| 001 parents | -p | 274 [279] | 235 [240] |
| 002 mode | -p -m | 708 [713] | 586 [591] |
| GNU mkdir (`--all-flags`) | all | 980 | 855 |

`gnu-bug` marks a case whose frozen answer is a GNU 9.11 bug, so lineage (every
language) never asks a model to reproduce it; depth mode (`../visible/run`,
`../hidden/run`, `coreutils/run-tests mkdir regression`) still runs it against GNU
and a depth rewrite. 16 public and 13 held-out cases carry it, all `-m` cases of
one bug (group/other write lost when the mode sets the sticky bit or addresses a
set-ID bit, see `../../contracts/README.md`, "GNU 9.11 deviations"). They were
found by judging both corpora against a GNU build with that bug fixed
(`lib/mkdir-p.c` passes `mode_bits | (mode & ~mkdir_mode & S_IRWXUGO)` to
`dirchownmod`): exactly these 29 cases differ, each by the lost write bits.

## Case fields

Each case gives `args`, an optional `fixture`, the `flags` it uses, `tags` and
`check` (`golden` for new cases). Every observation is compared with what GNU
mkdir 9.11 produced: exit status (`exit_code`), stdout (`stdout_b64`), stderr
and the resulting tree (`tree`: every path under the case directory with its
`type`, permission bits `mode` (including set-user-ID, set-group-ID and sticky)
and a symlink's `target`). The program runs with argv[0] `mkdir`, `LC_ALL=C`,
stdin from `/dev/null` and umask `0022` unless the case says otherwise.

`flags` lists exactly the canonical options the arguments use: `-p`, `-m`,
`-v`, `-Z`, `--context`, `--help`, `--version` (an abbreviation such as
`--par`, a bundle such as `-pm` or `--mode=...` counts as the option it spells).

Fixture entries (`{"path", "type", ...}`, created in list order):

- `type`: `dir`, `file`, `symlink`, `fifo` or `socket`.
- `mode`: octal string `0000`-`7777` (default `0755` for directories, `0644`
  otherwise). Modes are applied after every entry exists, deepest first, so a
  `0555` or `0000` directory can hold entries and a set-group-ID parent
  (`2755`) can be set up. A directory that denies its owner access needs
  `needs_non_root`.
- `target`: a symlink's relative target. It may dangle or loop, but it must stay
  inside the case directory, both as written and as resolved.
- `contents_b64`: a regular file's contents.
- `mtime_ns`: modification time in nanoseconds since the epoch, set after
  every entry exists.

Optional case fields:

- `umask`: octal string, default `0022`.
- `env`: extra environment, from `POSIXLY_CORRECT`, `LC_ALL`, `LC_CTYPE`,
  `LC_MESSAGES`, `LANG`, `LANGUAGE` (`C.utf8` is the only UTF-8 locale in the
  oracle image) and `TERM` (GNU `--help` adds hyperlink and bold escapes when
  `TERM` is set and not `dumb`). The inherited environment never carries these.
- `cwd`: run in this directory of the fixture instead of the case directory.
  Operands resolve from there; the tree is still recorded from the case
  directory.
- `abs_targets`: arguments that are passed as `<case dir>/<arg>` (absolute).
- `faults`: `readonly_parent` (a path made `0500`), `unwritable_cwd` (the case
  directory made `0500`), `rlimit_nofile` (an `RLIMIT_NOFILE` value), and
  `stdout` / `stderr`, each `"closed"` (the descriptor is closed before exec)
  or `"/dev/full"` (every write fails with ENOSPC).
- `needs_non_root`: skip the case when it would run as root (root ignores
  permission bits).
- `time_paths`: tree paths whose entry also records `mtime_ns`: the exact
  value, or `"fresh"` if it was set while the case ran (a directory mkdir made,
  or a parent it added an entry to).
- `snapshot_unreadable`: also record the contents of directories that are not
  readable or searchable (their `mode` is recorded before the snapshot gives
  the owner access). Without it such a directory is recorded but not entered,
  and an entry inside a readable but unsearchable directory is recorded as
  `"type": "inaccessible"`.
- stderr: by default only whether it is empty (`stderr_class`).
  `exact_stderr: true` freezes the exact bytes (`stderr_b64`).
  `diagnostic_subject` (a string that must appear in stderr) is judged as a
  regex (`stderr_regex`).
- `timeout` (seconds, default 10), `allow_signals`, `nondet_exit`.

The tree is recorded through directory file descriptors, so a tree deeper than
PATH_MAX (`mkdir -p` on a very long operand) is recorded in full.

Older cases also use `check: "property:created" | "property:idempotent_p" |
"property:partial"` (with `targets`, `preserve_mode`, `targets_ok`) and
`check: "none"`. New cases are always `golden`.

## Case toolkit (`../gen/casekit.py`)

Run from the repository root (`C` is the fragment's category):

```bash
# static rules: names unique across the corpus and all fragments, dual structure,
# isolation (no held-out value in any public case or agent-visible file),
# sandbox containment, flags, c_mkdir scope
python3 coreutils/mkdir/testcases/gen/casekit.py check coreutils/mkdir/testcases/gen/cases/C.json

# freeze twice with GNU mkdir 9.11 (oracle image), fail on any difference, then
# self-judge the frozen cases with the depth runner
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r" -w /r agentic-linux-utilities:latest \
  python3 coreutils/mkdir/testcases/gen/casekit.py freeze coreutils/mkdir/testcases/gen/cases/C.json \
  coreutils/mkdir/testcases/gen/frozen/C.json

# judge frozen cases against <dir>/mkdir (every case) and/or <dir>/c_mkdir
# (cases within -p -m and without an excluded tag); options --json, --verbose
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r" -w /r agentic-linux-utilities:latest sh -c 'mkdir /tmp/o && ln -s /opt/gnu/bin/mkdir /tmp/o/mkdir \
  && python3 coreutils/mkdir/testcases/gen/casekit.py judge coreutils/mkdir/testcases/gen/frozen/C.json /tmp/o'
docker run --rm --network none --tmpfs /tmp:exec,size=2g --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD:/r" -w /r agent-c sh -c 'cp -r /r/coreutils/mkdir/gnu /tmp/g && make -s -C /tmp/g >/dev/null \
  && python3 coreutils/mkdir/testcases/gen/casekit.py judge coreutils/mkdir/testcases/gen/frozen/C.json /tmp/g'

# merge fragments into a new inputs file (--in-place to write ../gen/inputs.json.gz)
python3 coreutils/mkdir/testcases/gen/casekit.py merge /tmp/inputs.json.gz coreutils/mkdir/testcases/gen/cases/*.json

# frozen corpora: no held-out value (frozen output included) in any public case
python3 coreutils/mkdir/testcases/gen/casekit.py isolation coreutils/mkdir/testcases/visible/cases.json.gz \
  coreutils/mkdir/testcases/hidden/cases.json.gz
```

A case that the c_mkdir target would run (flags within `-p -m`, no excluded tag)
may only use what the c_mkdir prompts define: `-p`, `--parents`, `-m MODE`,
`-mMODE`, `--mode MODE`, `--mode=MODE`. Abbreviations, bundles and `env` need the
tag `gnu-only`; a case about rejecting an unknown or ambiguous option is tagged
`unknown-option`.

After merging, `src/harness/linux_benchmark.py validate --utility c-mkdir` (see
`selfcheck.sh`) refreezes the whole corpus and checks it. The depth suites
`coreutils/mkdir/testcases/{visible,hidden}/run` read the frozen public and
held-out corpora (`cases.json.gz`) stored beside them, the only copy of each.

## Other harnesses in this directory

- `unit/`: the white-box unit tests of GNU's own functions (depth mode), built from
  `../visible/unit/` and `../hidden/unit/`; see `unit/README.md`.
- `contract/`: the black-box function-contract tests of lineage mode (C), built from
  `../visible/contract/` and `../hidden/contract/` against GNU (through
  `../../gnu/contract_gnu.c`) or a candidate `c_mkdir.c`; see `contract/README.md` and
  `../../contracts/README.md`.

`coreutils/run-tests mkdir all` runs the GNU build, both unit sets with coverage, every
contract test against GNU and both regression corpora.
