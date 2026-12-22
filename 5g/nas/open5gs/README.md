# Open5GS v2.8.0 lib/nas (nas reference)

The NAS library of Open5GS v2.8.0 (commit `157f611a`), cut out of the release so the nas
target has a reference to freeze cases against and to unit-test. Unmodified; AGPL-3.0
(`LICENSE`). The pin and per-path hashes are in `open5gs.toml`.

- `lib/nas/{common,5gs,eps}/`: NAS security, and the TS 24.501 and TS 24.301 encoders and decoders.
- `lib/core/`, `lib/crypt/`, `lib/ipfw/`, `lib/proto/`: what `lib/nas` includes.
- `driver/`: the `nas` program the cases run (decode; `-e` encode; `-k KNASINT,KNASENC,COUNT,ul|dl`
  security; `-E` EPS), with field tables generated from `lib/nas/*/support/cache/`.
- `meson.build`: builds the libraries and the driver.

## Build and test

From the repository root (everything runs in Docker):

```bash
docker build -f docker/Dockerfile --target nas-oracle -t agentic-5g-nas 5g/nas/open5gs
5g/run-tests nas all          # unit tests, coverage, public + held-out regression
```

Unit tests are in `../testcases/visible/unit/` (see `../testcases/harness/unit/README.md`).

## Provenance

```bash
git clone --branch v2.8.0 https://github.com/open5gs/open5gs.git
```

The files are `lib/{core,crypt,ipfw,proto,nas}` and `LICENSE` at commit
`157f611a530e292e40ec50f9d23f0ef5d4fcd6a6`, identical to upstream (`open5gs.toml` lists each
path's git object ID).
