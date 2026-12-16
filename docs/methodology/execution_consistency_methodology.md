# Behavioral consistency (optional diagnostic)

`src/harness/measure_execution_consistency.py` asks: among the successful candidates of one
condition, how often does repeated generation produce the same **observed behaviour**? The
structural diversity measures ([experiment_analysis_reference.md](experiment_analysis_reference.md))
compare source code; this compares what the programs do. It is a read-only, after-the-fact
diagnostic, not a paper metric. It never reruns the agent or changes a success verdict.

## Method

1. Take the successful candidates of one condition (one model, temperature and checkpoint),
   the same population as the diversity analysis. Repeated identical candidates count
   separately.
2. Rebuild each one with the recorded build command and judge it with the utility's own
   `runner.py`. It is judged twice, on the public corpus and on the held-out corpus
   (`coreutils/<utility>/testcases/{visible,hidden}/`), and the two are reported separately:
   agreement on cases the agent could see is the weaker claim.
3. The verdict on every case forms the candidate's **behavioural fingerprint** (public,
   held-out and combined).

## Metrics

- **Pairwise disagreement:** the share of cases on which two candidates' verdicts differ,
  averaged over all pairs; 0 means identical behaviour.
- **Exact convergence:** distinct fingerprints / N, and the share of the largest group. It uses
  the same function as source-hash convergence (`diversity_metrics.exact_repetition_summary`).
- **Structure vs. behaviour:** the adjusted Rand index between behavioural groups and the
  architecture and strategy families. It is reported only with at least two shared candidates
  and at least two groups on each side; otherwise it is null, with the reason.

Anything that can't be computed is null with a reason, never zero.

## Running

`analyze_experiment.py` must have run first, because this reads its population and family
labels. For a lineage run, `analyze_lineages.py` does that for each population it writes to
`<lineage-root>/analysis/populations/<label>/`; point this script at one of those.

```bash
python3 src/harness/measure_execution_consistency.py --experiment DIR [--output-dir OUT] [--clean-output]
```

Output (default `DIR/analysis/execution_consistency/`):

| File | Contents |
|---|---|
| `summary.json` | population and coverage, corpus identities, the metrics above |
| `behavioral_fingerprints.csv` | one row per candidate: case and failure counts, fingerprints, family ids |
| `behavioral_verdict_traces.json` | per-case verdicts |
| `pairwise_behavioral_distances.csv` | disagreement for each pair |

## Limits

- Identical fingerprints mean agreement on a finite corpus, not equivalence.
- The judging is the suite's own, not an independent oracle.
- Behavioural agreement says nothing about whether vulnerabilities are shared.
- Rebuilding re-runs the recorded build on the analysis host; it does not reproduce the
  original toolchain.
