# nas test cases

The test cases for `c-nas`, `rust-nas` and `py-nas`, frozen from the nas reference (the
`nas` driver over Open5GS v2.8.0 lib/nas).

| Path | What |
|---|---|
| `../visible/cases.json.gz` | public cases |
| `../hidden/cases.json.gz` | held-out cases; controller only |
| `../gen/` | case fragments (`cases/*.json`), `casekit.py` and `generate.py`; never shown to agents |
| `engine.py`, `runner.py`, `props.py`, `config.py`, `config.json` | the judge's runtime: runs a case and compares it (shipped to the agent's bundle) |
| `MANIFEST.json`, `validation.json` | corpus hashes, and the last oracle check |
| `unit/` | unit-test build ([unit/README.md](unit/README.md)) |

## Corpus

98 public and 98 held-out cases. Each public case has one held-out twin (`dual_of`) with the
same options and behaviour but different values and answers.

| Fragment | Checkpoint | Cases (each set) |
|---|---|---|
| `decode.json` | 000 base | 27 |
| `encode.json` | 001 `-e` | 25 |
| `security.json` | 002 `-k` | 23 |
| `eps.json` | 003 `-E` | 23 |

## Case format

A case has `args`, `stdin_b64` (one message or text line per line), the `flags` it uses and
`tags`. The judge compares exit status, stdout and stderr byte for byte (`exit_code`,
`stdout_b64`, `stderr_b64`) with what the reference produced.

## Adding cases

Add a fragment entry and its held-out twin to `../gen/cases/`, then from the repository root:

```bash
python3 5g/nas/testcases/gen/casekit.py check 5g/nas/testcases/gen/cases/*.json
python3 5g/nas/testcases/gen/generate.py
```
