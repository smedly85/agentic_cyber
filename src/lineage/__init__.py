"""`python -m src lineage`: checkpoint-by-checkpoint utility regeneration.

The stage plan, per-checkpoint test bundles, the controller-driven repair loop,
Docker build/judge, held-out judge, security evaluation, candidate capture and
configuration fingerprints all stay in src/harness/run_lineage_experiment.sh and
src/harness/run_experiment.sh. The pipeline resolves its config into that script's flags
and supplies the code generator:

  generator = "minisweagent"  src.lineage.shim, the only generator: an
                              executable that speaks the script's
                              architect/editor CLI but runs a mini-swe-agent
                              session (any topology) in a hardened per-session
                              container. It is the only supported generator; a
                              host-side generator that ran the agent outside the
                              sandbox is rejected as a config error.
"""
