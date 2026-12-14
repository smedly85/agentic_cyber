# Next steps

Open work, picked up later. Decisions and results so far are in `DECISIONS.md`.

## Lineage function contracts: dropped (2026-12-13)

The planned rollout of function contracts to sort, mv, grep and cp is cancelled, and the mkdir pilot was removed (DECISIONS.md, "No function contracts"). Every utility is judged the same way, by its regression cases only. Still open from that list:

- Hidden duals for the white-box unit tests in `testcases/hidden/unit` (done for mkdir only).

## Smaller open items

- Rerun `linux_benchmark validate` for all five utilities on the native x86_64 machine, so `validation.json` records the current selection (the code already judges it; under Rosetta every case fails).
- Three cp cases outside the ladder assert the oracle's program path in the usage hint
  (`usage-extra-operand-try`, `heldout-usage-extra-operand-try`, `heldout-usage-parents-try`); make
  them argv0-independent at the next cp refreeze.
- mv's `excluded_tags` does not list `gnu-bug` (its two such cases are out of the ladder by flags).
- `checkpoint_audit.py` covers the C prompts only; extend it to the Rust and Python prompts.
- The pinned oracle image digests in `coreutils/images.lock.json` are not on this host; judges ran
  with scratch locks pointing at the local `agentic-linux-utilities:latest` and
  `agentic-grep-oracle:latest`. Publish or re-pin the images.
- No sanitizer (ASan) target in the unit Makefiles; a few memory-safety mutants are only detectable
  with one.
- The GNU bugs found (mkdir 3, sort 6, mv 7, grep 17) have not been checked against upstream master
  or reported.
