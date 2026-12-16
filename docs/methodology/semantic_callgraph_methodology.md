# Call graphs and call depth

Depth mode picks functions by their **call depth**: the shortest path from the entry function
(`main`, depth 0) in a static may-call graph. Every call edge adds one, and cycles never
shorten a path. Depth is reported raw, never normalized, and a depth that can't be computed
is never filled in.

## Backends

| Language | Backend | Code |
|---|---|---|
| C | Clang/LLVM 21 bitcode per file → `llvm-link` → SVF pointer analysis | `src/analyzers/svf_backend.py`, `src/analyzers/native/semantic_callgraph_svf.cpp` |
| Rust | RUPTA pointer analysis, or the MIR call graph | `src/analyzers/rupta_adapter.py`, `src/analyzers/mir_graph.py`, `mir_driver.rs` |
| Python | static resolver over the stdlib `ast` | `src/analyzers/py_callgraph.py` |

All three run in Docker (`docker/Dockerfile` pins LLVM 21 and SVF commit
`67efb7745ce47b2b6853fd5696fc22c83d701e6c`).

## C (SVF)

- **Edges:** direct calls plus indirect calls that SVF resolves. SVF runs AndersenWaveDiff
  with `-ff-eq-base` (a struct's first field shares its base address in opaque-pointer IR)
  and `-stat=false` (keeps stdout for JSON).
- **Indirect calls:** a call through a pointer with several possible targets keeps all of
  them. An edge means the call is possible, not that it happens on every run.
- **Provenance:** every edge records its call site and the backend configuration.
- **Explicit statuses** instead of guessed values: unreachable from `main`, unresolved
  indirect call sites, external or missing definitions, missing builds, and analysis
  failure.
- **Tree-sitter:** used only for source spans and descriptors, never for edges.

## Program scope

The files analysed change the result: extra translation units can add address-taken
functions and shorten a path. The vendored GNU trees (`coreutils/*/gnu/`) therefore include as
source only the files the program links, plus the gnulib modules that carry its behaviour
(see each `gnu/README.md`). `gnu.toml` gives the dialect and include paths.

## Historical use

The same instrument measured the call depth of functions involved in historical CVEs
(`docs/security/historical/cve_census.md`). That work's scope audits and query ledgers are in
git history.
