# fsw test runtime

Two suites share this directory: the checkpoint cases of lineage mode, and the suite of depth mode.

## Checkpoint cases (lineage mode)

| Path | What |
|---|---|
| `../visible/cases.json.gz` | public cases |
| `../hidden/cases.json.gz` | held-out cases; controller only |
| `../gen/cases/*.json`, `../gen/casekit.py`, `../gen/generate.py` | case fragments and their tools; never shown to agents |
| `engine.py`, `runner.py`, `props.py`, `config.py`, `config.json` | the judge's runtime: runs a case and compares it (shipped to the agent's bundle) |
| `MANIFEST.json`, `validation.json` | corpus hashes, and the last oracle check |

| Fragment | Checkpoint | Cases (each set) |
|---|---|---|
| `decode.json` | 000 base | 29 |
| `encode.json` | 001 `-e` | 31 |
| `bus.json` | 002 `-b` | 36 |
| `reports.json` | 003 `-r` | 39 |

A case has `args`, `stdin_b64` (one packet, text line or script command per line), the `flags` it
uses and `tags`. The judge compares exit status, stdout and stderr byte for byte with what the
reference produced. To add one, put it and its held-out twin (`dual_of`) in a fragment, then:

```bash
python3 cfs/fsw/testcases/gen/generate.py        # check, freeze twice, build both sets
cfs/run-tests fsw checkpoints                    # the reference on both sets
```

## Depth-mode suite

`visible/run` and `hidden/run` follow the depth-mode suite contract and start `suite.py`, which
runs one set: its unit tests, its booted cases, then NASA's functional suite. A part runs only if
the one before it passed. Depth mode mounts this directory for the agent, so nothing here may
contain a held-out value.

- `flight.py`: boots cFS in its own directory, sends CCSDS commands to `ci_lab` over loopback UDP
  and collects the telemetry of `to_lab`. A step ends when its expected packets have come.
- `suite.py`: runs the cases, eight boots side by side, and reports.
- `functional.json`: how many checks of each `cfe_testcase` test pass on the reference.
- `unit/`: the unit-test harness.

### What is compared

Every event (application, ID, type, text) and every housekeeping, diagnostic and one-shot packet,
as a set per packet type and event sender, plus the files cFS writes and its exit status. Not
compared (`flight.py` lists the bytes): times, sequence counts, memory addresses and sizes,
execution counters that run with the clock, pipe IDs of the lab applications (they depend on
start-up order), and events that only report timing.

If at most three cases fail, each is flown twice more. If those runs disagree the case is
`flaky`, which does not count as a pass.

### Limits

- At most 8 suites at a time on one machine. Linux limits message-queue memory per user, across
  containers; with about 130 cFS running, `OS_QueueCreate` fails with errno 24 and cFS aborts.
- On arm64, check 38.001 of the functional suite fails on the reference too: it starts a thread
  with a 32 KB stack, and glibc needs 128 KB there (16 KB on x86-64). It is ignored on arm64 only.

### Regenerating

```bash
python3 cfs/fsw/testcases/gen/generate_unit.py   # both unit-test sets from gen/unit/
python3 cfs/fsw/testcases/gen/generate_flights.py # both case sets and functional.json, from the reference
cfs/run-tests fsw mutants                        # both sets must detect every broken reference
```

`gen/` defines each case and test once; `P(public, held-out)` in `flights.py` and
`@{public|held-out}@` in `unit/` give the values of the two sets.
