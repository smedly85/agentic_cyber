# cFS v7.0.1 (fsw reference)

NASA's core Flight System at tag v7.0.1 (commit `088b2fa8`), the parts that run on Linux.
Unmodified; Apache-2.0 (`LICENSE`). The submodule pins and per-path hashes are in `cfs.toml`.

- `cfe/`: the core Flight Executive (ES, EVS, SB, TBL, TIME, and `cfe_testcase`, NASA's functional suite).
- `osal/`, `psp/`: the operating system layer and the platform layer; Linux uses `posix` and `pc-linux`.
- `apps/{ci_lab,to_lab,sch_lab}/`: command input and telemetry output over UDP, and the scheduler.
- `apps/sample_app/`, `libs/sample_lib/`: only loaded by the functional suite, which needs them.
- `tools/elf2cfetbl/`: turns compiled tables into table files.

Ours:

- `fsw_defs/`: the mission configuration. It differs from the cFE defaults in what is built and
  linked, in the packets `to_lab` sends, and in one setting: the 1 Hz tone may be 200 ms off
  instead of 20 ms, because a busy Linux host delays timers more than a real-time system does.
- `build.sh`: builds `exe/cpu1/core-cpu1`, with a fixed build date, host and user.
- `sources.py`, `sources.json`, `gen/`: the sources the program is linked from, with the headers
  CMake generates, for the call graph. Run `sources.py` again after changing `fsw_defs/`.
- `cfs.toml`: source pins and the depth-mode configuration.
- `driver/`: `fsw.c`, the reference program of the lineage checkpoints, and its `build.sh`. It calls
  cFE's MSG, SB and SBR files as they are.
- `shim/`: what that program uses in place of the operating system and the other cFE services.

## Build and test

From the repository root (everything runs in Docker):

```bash
docker build -f docker/Dockerfile --target cfs-oracle -t agentic-cfs-fsw cfs/fsw/cfs
cfs/run-tests fsw all                                        # both suites and the checkpoint cases
python3 -m src depth --config cfs/fsw/cfs/cfs.toml --dry-run # call graph and depths
```

## Provenance

```bash
git clone --branch v7.0.1 --recurse-submodules https://github.com/nasa/cFS.git
```
