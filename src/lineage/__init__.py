"""`python -m src lineage`: checkpoint-by-checkpoint utility regeneration.

The stage plan, per-checkpoint test bundles, the repair loop, Docker
build/judge and the held-out judge stay in src/harness/run_lineage_experiment.sh
and src/harness/run_experiment.sh. The pipeline resolves its config into that
script's flags and supplies the generator, src.lineage.shim: one mini-swe-agent
session (any topology) in a hardened per-session container. Everything a run
records goes into <output-dir>/lineages.json (src/harness/lineage_state.py).
"""
