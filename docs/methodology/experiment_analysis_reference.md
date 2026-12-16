# Analysing a lineage run

`python -m src lineage ... --analyze`, or afterwards
`python3 src/harness/analyze_lineages.py --lineage-root RUN`, writes `RUN/analysis/`. It
reports four things separately, because each needs its own population and baseline:

| Question | Population | Baseline |
|---|---|---|
| A. Reliability | every lineage started | none |
| B. Diversity of the final programs | lineages that passed every checkpoint and their final held-out check | empty file |
| C. Change per checkpoint | each successful step N-1 → N | the same lineage's previous program |
| D. Total change | each completed lineage | the same lineage's checkpoint 000 program |

For B, `analyze_lineages.py` writes the population as an experiment folder under
`analysis/populations/<label>/` and runs `src/harness/analyze_experiment.py` on it.
`--checkpoint-diversity` does the same for each intermediate checkpoint, using every
program that passed it, including lineages that stopped later. Populations from different
checkpoints, models or temperatures are never pooled.

## A. Reliability

- **Counts:** lineages started, publicly completed (every checkpoint passed) and functionally
  successful (also passed the final held-out check), and where and why each stopped. Infrastructure failures, agent failures and test failures are kept apart.
- **Per checkpoint:** public completion, held-out scores and repair sessions used.
- **pass@k:** the unbiased estimator (Chen et al., 2021).

A stopped lineage is never replaced.

## B. Structural diversity

Each successful program is one observation. Identical programs are kept, because how often
the model repeats itself is part of the result. Two representations, each compared with
cosine distance and grouped into families by average-linkage clustering at a fixed threshold
(default 0.30, `--cluster-threshold`, `--strategy-threshold`):

- **Architecture:** Clang AST, Tree-sitter and GumTree features of the whole source.
- **Implementation strategy:** Clang and Tree-sitter features of the functions that carry
  behaviour (including `main`; parser and usage helpers are excluded).

For each:

- **Primary:** effective family count (`exp` of the Shannon entropy of family shares),
  dominant family share and mean pairwise distance.
- **Supporting:**
  - raw family count;
  - DF@K, the expected number of families in a random sample of K (adapted from Lee et al.,
    2025), and its normalized area up to `--diversity-k-max`;
  - exact source convergence: distinct SHA-256 / N, and the largest group's share;
  - source size.
- **Robustness:** Vendi score, silhouette, a threshold-sensitivity grid with ARI against the
  primary cut, and representation ablations. These never choose the threshold.
- **Construct checks:** Levenshtein, token-winnowing, tree-edit and API-set distances,
  correlated with the two structural distances.

A missing measurement shrinks the population (coverage is reported) and is never filled in.
Size and churn against an empty baseline mean nothing as "maintenance", so B reports them
as NA; C and D cover change.

For confirmatory numbers, freeze the settings in a JSON file and pass
`--analysis-config FILE --formal-analysis`. Formal mode refuses missing values instead of using
defaults.

## C and D. Change

For each step and for each whole lineage: lines added, deleted and edited; functions edited,
created and deleted; and GumTree edit size. Churn describes effort, not diversity.

## Outputs (`RUN/analysis/`)

| File | Contents |
|---|---|
| `summary.md`, `lineage_report.json` | human and machine summary |
| `lineage_outcomes.csv`, `lineage_stages.csv` | per lineage, per stage |
| `lineage_transitions.csv`, `lineage_change_summary.csv`, `lineage_total_change.csv` | C and D |
| `lineage_paper_metrics.csv`, `lineage_paper_metrics_row.json` | one row per run for the paper |
| `populations/<label>/analysis/` | `analyze_experiment.py` output: `summary.json`, `per_run_metrics.csv`, `paper_metrics.*`, `architecture_clusters.csv`, `strategy_clusters.csv`, family-discovery curves, `exact_repetition.csv`, `uncertainty.csv` |

Behavioural consistency is a separate, optional step:
[execution_consistency_methodology.md](execution_consistency_methodology.md).

## Limits

Structural distance is evidence of different code, not of different behaviour or of
independent failures. Families are clusters of features, not distinct algorithms.

## References

- Chen et al. (2021), "Evaluating Large Language Models Trained on Code", arXiv:2107.03374.
- Lee et al. (2025), "How Diversely Can Language Models Solve Problems?", Findings of EMNLP.
- Hubert and Arabie (1985), "Comparing Partitions", *Journal of Classification* 2.
- Hill (1973), "Diversity and Evenness", *Ecology* 54; Jost (2006), "Entropy and Diversity", *Oikos* 113.
