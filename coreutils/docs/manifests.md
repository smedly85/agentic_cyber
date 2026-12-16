# Utility manifests

One JSON file per selector: `coreutils/<utility>/lineage/manifests/<language>.json`
(`c-sort` reads `coreutils/sort/lineage/manifests/c.json`). The 15 selectors are listed in
`src/harness/linux_utilities_catalog.py`. `src/harness/run_lineage_experiment.sh` turns a
manifest into one `run_experiment.sh` call per checkpoint, so no utility details are
hard-coded in the controller. `--list-utilities` lists the manifests; `--print-plan` shows the
resolved plan without running anything.

## Fields

| Field | Meaning |
|---|---|
| `utility`, `program`, `language` | selector (`rust-mv`), executable name, language |
| `source_path`, `executable_path` | the candidate's source and binary, relative to the agent's working directory |
| `build_command` | build run by the controller (in Docker) |
| `test_dir`, `judge` | where the checkpoint's test bundle and judge are placed in the sandbox |
| `extra_test_command` | the held-out judge; never used as repair feedback |
| `shared_functional_suite` | the shared test cases, `coreutils/<utility>/testcases` |
| `functional_oracle` | the reference (GNU Coreutils 9.11 or grep 3.12) and its status |
| `flag_aliases` | long spellings of each flag (`-f` → `--force`) |
| `checkpoints` | ordered list of `id`, `name`, `prompt`, `source_mode`, `implemented_flags` |

- Checkpoint 000 has `source_mode: "new"`; each later checkpoint is `"existing"` and starts
  from the previous checkpoint's program in the same lineage.
- `implemented_flags` is cumulative, so every checkpoint reruns all earlier applicable cases.
- `prompt` is a repo path. The agent never sees `testcases/gen/` or `testcases/hidden/`:
  its bundle holds the runtime from `harness/`, the selected public cases (as
  `suites/linux.json.gz`) and the judge from `lineage/judges/<language>.sh`.

## Checkpoint ladders

The flags in scope follow BusyBox's option set; the benchmark does not try to reproduce BusyBox.

| Utility | Checkpoints |
|---|---|
| cp | 000 → `-f` → `-i` → `-r` |
| mv | 000 → `-f` → `-i` |
| mkdir | 000 → `-p` → `-m` |
| sort | 000 → `-r` → `-f` → `-u` → `-c` |
| grep | 000 → `-H` → `-h` → `-r` → `-i` |
