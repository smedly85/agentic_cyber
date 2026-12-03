# Next steps

Open work, picked up later. Decisions and results so far are in `DECISIONS.md`.

## Lineage function contracts for the remaining utilities (status 2026-12-03)

The mkdir pilot is complete (see DECISIONS.md, "Lineage function contracts: mkdir pilot" and the
sections after it). Roll the same design out to sort, mv, grep and cp, one utility at a time:

- Per checkpoint, contracts for the behaviour-level functions that checkpoint's flag needs, in
  `coreutils/<u>/contracts/` (`contract.h` with neutral plain-C types, one `<function>.md` each,
  `map.json`), and `coreutils/<u>/gnu/contract_gnu.c` so GNU is the reference.
- Contracts are checkpoint-local: nothing a checkpoint's agent sees names a later or out-of-ladder
  option or contract (signatures may differ per checkpoint; later checkpoints add contracts).
- Contracts and tests specify correct behaviour. A GNU bug is a strict xfail for the GNU target only;
  candidates must pass. Regression cases that freeze a GNU bug get the `gnu-bug` tag (excluded from
  lineage selection).
- Contract tests in `testcases/visible/contract` with one hidden dual each in
  `testcases/hidden/contract`, mutation-checked through the adapter (both sets kill the same mutants).
- Hidden duals for the white-box unit tests in `testcases/hidden/unit` (done for mkdir only).
- Wire the C prompts, bundles and judges; regenerate `map.json` and the prompts; run
  `checkpoint_audit.py`.
- Diversity check: an independent implementation written only from a checkpoint's bundle and prompt
  must pass everything through the real visible and hidden judges.

## Smaller open items

- `validation.json` still records oracle counts over the old, wider checkpoint scope; rerun
  `linux_benchmark validate` with the current selection.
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
- All lineage bundle fingerprints changed in this round: do not resume a lineage run started before it.
