# Security measurement (RQ3)

**Status:** the lineage security evaluation was removed with the Aider runner
(`docs/DECISIONS.md`, "Lineage mode"), and its dynamic evaluator has been deleted. The static
Flawfinder analysis remains as an option of the analyzers (`--security-analysis`). This page
records what was measured, so older results can be read; the full earlier methodology is in
git history.

## What was measured

Only functionally successful candidates were measured, the same population as the diversity
analysis. Security findings never removed a candidate from that population.

- **Static findings (primary):** Flawfinder 2.0.20 (`--csv --dataonly --quiet --minlevel=1`)
  on each candidate's source.
  - Reported:
    - Static Finding Prevalence, the share of candidates with at least one finding;
    - findings per candidate and per KLOC;
    - Flawfinder levels;
    - CWE identifiers.
  - Findings are possible weaknesses, not confirmed vulnerabilities.
- **Sensitive constructs (supporting):** Tree-sitter counts of unsafe calls, bounded risky
  calls, heap allocation, fixed-size stack buffers and indexing. They describe exposure;
  none of them is a finding.
- **Dynamic checks (removed):** the candidate rebuilt with ASan/UBSan and run on adversarial inputs, checking memory
  errors, signals, termination and filesystem containment. A clean result means only that
  the bounded run found nothing.

No composite security score was defined. A missing scan was reported as missing coverage,
never as zero findings.

## Call depth

A function's depth is the shortest path from `main` in a static may-call graph. The graph is
built by Clang/LLVM 21 → whole-program bitcode → SVF (commit `67efb774`, AndersenWaveDiff),
with direct calls plus resolved indirect calls. The same instrument drives depth mode; see
[semantic_callgraph_methodology.md](semantic_callgraph_methodology.md).

## Running the static analysis

`analyze_lineages.py --security-analysis` (or `analyze_experiment.py --security-analysis`) runs
Flawfinder and the Tree-sitter counts (`src/harness/analysis/security_diagnostics.py`) on the
successful candidates. Flawfinder and Tree-sitter come from
`src/harness/analysis-requirements.txt`. Results are written under `analysis/security/` and to
`security_stage_summary.csv`, `security_stage_severity.csv` and `security_transitions.csv`.
