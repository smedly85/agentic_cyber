#!/usr/bin/env bash
# Run development traces (lineages) through one utility's checkpoints.
#
#   lineage-001: 000 -> 001 -> 002 -> ... -> final
#   lineage-002: 000 -> 001 -> 002 -> ... -> final
#
# Lineages never share source. Checkpoint 000 starts from nothing; every later
# checkpoint is seeded with the previous checkpoint's candidate of the SAME
# lineage. Each checkpoint is one src/harness/run_experiment.sh call. A
# checkpoint that fails stops its lineage; the lineage is kept, with where and
# why it stopped, and is not replaced.
#
# Everything a run records goes into <output-dir>/lineages.json, written by
# src/harness/lineage_state.py. Analysis is a separate step:
#   python3 src/harness/analyze_lineages.py --lineage-root <output-dir>

set -uo pipefail
if [[ "${ROSETTA_DIAGNOSTIC:-0}" != 0 ]]; then
    echo 'error: Rosetta diagnostics cannot run as formal development traces' >&2
    exit 2
fi

usage() {
    cat <<'EOF'
Usage:
  run_lineage_experiment.sh --utility NAME --model MODEL [options]

  --utility NAME             <language>-<utility>, e.g. c-cp
  --model MODEL              Worker model name
  --temperature T            Sampling temperature (default: 0)
  --top-p P / --top-k N / --max-tokens N / --num-ctx N
                             Optional sampling values; unset uses the server default
  --reasoning-effort E       none|minimal|low|medium|high (Ollama: none = think off)
  --sampling-seed N          Token-selection seed for every lineage
  --lineage-seed-base N      Seed = N + lineage number - 1 (excludes --sampling-seed)
  --model-provenance-json J  The pipeline's agent settings, recorded in lineages.json
  --lineages N               Lineages to run (default: 1)
  --lineage-start N          First lineage number (default: 1)
  --max-loops N              Repair sessions per checkpoint (default: 3)
  --timeout SECONDS          Per-session limit (default: 1800)
  --allow-no-progress        Keep repairing when a session changes nothing
  --repair-prompt FILE       Continuation template
  --output-dir DIR           Where kept files go
  --scratch-dir DIR          Working files; required for a real run
  --print-plan               Print the resolved plan and exit
  --dry-run                  Print every checkpoint command and exit
  --list-utilities           List utilities and exit

Output:
  <output-dir>/lineages.json         the run's settings and every lineage's outcome
  <output-dir>/lineage-NNN/<checkpoint>/
      prompt.md  repair-prompt-N.md  public-validation-N.json  heldout-validation.json
      agent/session-NN/  candidate/  session-sources/loop-N/  tampered-tests/
  <output-dir>/lineage-NNN/final/<source>   only when every checkpoint passed
EOF
}

die() { printf 'error: %s\n' "$*" >&2; exit 2; }
warn() { printf 'warning: %s\n' "$*" >&2; }

UTILITY=""
MODEL=""
TEMPERATURE="0"
TOP_P=""
TOP_K=""
SAMPLING_SEED=""
LINEAGE_SEED_BASE=""
MAX_TOKENS=""
NUM_CTX=""
REASONING_EFFORT=""
MODEL_PROVENANCE_JSON=""
LINEAGES=1
LINEAGE_START=1
MAX_LOOPS=3
TIMEOUT_SECONDS=1800
ALLOW_NO_PROGRESS=0
REPAIR_TEMPLATE=""
SCRATCH_DIR=""
OUTPUT_DIR=""
PRINT_PLAN=0
LIST_UTILITIES=0
DRY_RUN=0

PYTHON_BIN="${PYTHON_BIN:-python3}"
GENERATOR_BIN="${GENERATOR_BIN:-generator}"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --allow-no-progress) ALLOW_NO_PROGRESS=1; shift; continue ;;
        --print-plan) PRINT_PLAN=1; shift; continue ;;
        --list-utilities) LIST_UTILITIES=1; shift; continue ;;
        --dry-run) DRY_RUN=1; shift; continue ;;
        -h|--help) usage; exit 0 ;;
    esac
    [[ $# -ge 2 ]] || die "$1 requires a value"
    case "$1" in
        --utility) UTILITY="$2" ;;
        --model) MODEL="$2" ;;
        --temperature) TEMPERATURE="$2" ;;
        --top-p) TOP_P="$2" ;;
        --top-k) TOP_K="$2" ;;
        --sampling-seed) SAMPLING_SEED="$2" ;;
        --lineage-seed-base) LINEAGE_SEED_BASE="$2" ;;
        --max-tokens) MAX_TOKENS="$2" ;;
        --num-ctx) NUM_CTX="$2" ;;
        --reasoning-effort) REASONING_EFFORT="$2" ;;
        --model-provenance-json) MODEL_PROVENANCE_JSON="$2" ;;
        --lineages) LINEAGES="$2" ;;
        --lineage-start) LINEAGE_START="$2" ;;
        --max-loops) MAX_LOOPS="$2" ;;
        --timeout) TIMEOUT_SECONDS="$2" ;;
        --repair-prompt) REPAIR_TEMPLATE="$2" ;;
        --scratch-dir) SCRATCH_DIR="$2" ;;
        --output-dir) OUTPUT_DIR="$2" ;;
        *) die "unknown argument: $1" ;;
    esac
    shift 2
done

REPO="$(git rev-parse --show-toplevel 2>/dev/null)" || die "run this script inside the repository"
REPO="$(cd "$REPO" && pwd -P)"
export HELDOUT_ROOT="$REPO"
PLAN_TOOL="$REPO/src/harness/lineage_plan.py"
STATE_TOOL="$REPO/src/harness/lineage_state.py"
STAGE_RUNNER="$REPO/src/harness/run_experiment.sh"
# Parsed with the bash that will run it (Apple's Bash 3.2 on macOS), so a
# syntax error stops the run before any lineage starts.
bash -n "$STAGE_RUNNER" || die "$STAGE_RUNNER does not parse under $(bash --version | head -1)"

if [[ "$LIST_UTILITIES" -eq 1 ]]; then
    exec "$PYTHON_BIN" "$PLAN_TOOL" --repo "$REPO" --emit utilities
fi
[[ -n "$UTILITY" ]] || die "--utility is required"
[[ -n "$MODEL" ]] || die "--model is required"
[[ "$LINEAGES" =~ ^[1-9][0-9]*$ ]] || die "--lineages must be a positive integer"
[[ "$LINEAGE_START" =~ ^[1-9][0-9]*$ ]] || die "--lineage-start must be a positive integer"
[[ "$MAX_LOOPS" =~ ^[0-9]+$ ]] || die "--max-loops must be a non-negative integer"
[[ "$TIMEOUT_SECONDS" =~ ^[0-9]+$ ]] || die "--timeout must be a non-negative integer"
[[ -z "$LINEAGE_SEED_BASE" || "$LINEAGE_SEED_BASE" =~ ^[0-9]+$ ]] ||
    die "--lineage-seed-base must be a non-negative integer"

GENERATOR_VERSION="$({ "$GENERATOR_BIN" --version 2>/dev/null || true; } | head -1)"
[[ -n "$GENERATOR_VERSION" ]] || GENERATOR_VERSION="unknown"

plan_args=(--repo "$REPO" --utility "$UTILITY" --model "$MODEL"
           --generator-version "$GENERATOR_VERSION" --temperature "$TEMPERATURE"
           --top-p "$TOP_P" --top-k "$TOP_K" --sampling-seed "$SAMPLING_SEED"
           --lineage-seed-base "$LINEAGE_SEED_BASE" --max-tokens "$MAX_TOKENS"
           --num-ctx "$NUM_CTX" --reasoning-effort "$REASONING_EFFORT" --model-provenance-json "$MODEL_PROVENANCE_JSON"
           --max-loops "$MAX_LOOPS" --timeout-seconds "$TIMEOUT_SECONDS")
PLAN_JSON="$("$PYTHON_BIN" "$PLAN_TOOL" "${plan_args[@]}" --emit plan)" || exit 2
STAGE_TABLE="$("$PYTHON_BIN" "$PLAN_TOOL" "${plan_args[@]}" --emit stages)" || exit 2

if [[ "$PRINT_PLAN" -eq 1 ]]; then
    printf '%s\n' "$PLAN_JSON"
    exit 0
fi

IFS=$'\x1f' read -r SOURCE_PATH SOURCE_BASENAME BUILD_CMD EXECUTABLE_PATH TEST_DIR EXTRA_TEST_CMD < <(
    "$PYTHON_BIN" -c '
import json, sys
p = json.loads(sys.argv[1])
print("\x1f".join(p[k] for k in ("source_path", "source_basename", "build_command",
                                 "executable_path", "test_dir", "extra_test_command")))
' "$PLAN_JSON")
[[ -n "$SOURCE_PATH" ]] || die "cannot read the plan"

STAGE_IDS=() STAGE_NAMES=() STAGE_PROMPTS=() STAGE_MODES=() STAGE_CMDS=()
while IFS=$'\x1f' read -r id name prompt mode cmd _flags; do
    [[ -n "$id" ]] || continue
    STAGE_IDS+=("$id"); STAGE_NAMES+=("$name"); STAGE_PROMPTS+=("$prompt")
    STAGE_MODES+=("$mode"); STAGE_CMDS+=("$cmd")
done <<<"$STAGE_TABLE"
STAGE_COUNT=${#STAGE_IDS[@]}
[[ "$STAGE_COUNT" -gt 0 ]] || die "$UTILITY resolved to zero checkpoints"

if [[ -z "$OUTPUT_DIR" ]]; then
    OUTPUT_DIR="$REPO/runs/lineages/$UTILITY"
elif [[ "$OUTPUT_DIR" != /* ]]; then
    OUTPUT_DIR="$REPO/$OUTPUT_DIR"
fi

# The sampling values one lineage sends: the plan's, with a per-lineage seed.
sampling_json() {
    "$PYTHON_BIN" -c '
import json, sys
s = dict(json.loads(sys.argv[1])["sampling"])
if sys.argv[2]:
    s["seed"] = int(sys.argv[2])
print(json.dumps({k: v for k, v in s.items() if v is not None and v != "per_lineage"},
                 sort_keys=True, separators=(",", ":")))
' "$PLAN_JSON" "$1"
}

lineage_seed() {
    if [[ -n "$LINEAGE_SEED_BASE" ]]; then
        printf '%s' "$((10#$LINEAGE_SEED_BASE + $1 - 1))"
    fi
}

# Build the candidate in a throwaway tree and check it implements no later
# checkpoint's flags. Never fed back to the agent (that would name the flag).
# 0 = within its checkpoint, 1 = implemented a later flag, 2 = could not run.
boundary_gate() {
    local candidate="$1" checkpoint="$2" work="$3/gate" status
    mkdir -p "$work/$(dirname "$SOURCE_PATH")" || return 2
    cp "$candidate" "$work/$SOURCE_PATH" || return 2
    ( cd "$work" && eval "$BUILD_CMD" ) >"$3/gate-build.log" 2>&1 || return 2
    "$PYTHON_BIN" "$REPO/src/harness/checkpoint_boundary_gate.py" --repo "$REPO" \
        --utility "$UTILITY" --checkpoint "$checkpoint" \
        --executable "$work/$EXECUTABLE_PATH" --report "$3/boundary-gate.json" >/dev/null 2>&1
    status=$?
    rm -rf "$work"
    return "$status"
}

if [[ "$DRY_RUN" -eq 0 ]]; then
    [[ -n "$SCRATCH_DIR" ]] || die "--scratch-dir is required (working files never go in --output-dir)"
    command -v "$GENERATOR_BIN" >/dev/null 2>&1 || die "$GENERATOR_BIN was not found"
    "$PYTHON_BIN" "$REPO/src/harness/docker_benchmark.py" preflight --utility "$UTILITY" || exit 4
    JUDGING_JSON="$("$PYTHON_BIN" "$REPO/src/harness/docker_benchmark.py" condition --utility "$UTILITY")" || exit 4
    mkdir -p "$OUTPUT_DIR" "$SCRATCH_DIR"
    OUTPUT_DIR="$(cd "$OUTPUT_DIR" && pwd -P)"
    SCRATCH_DIR="$(cd "$SCRATCH_DIR" && pwd -P)"
    RECORD="$OUTPUT_DIR/lineages.json"
    state() { "$PYTHON_BIN" "$STATE_TOOL" --path "$RECORD" --lock "$SCRATCH_DIR/lineages.lock" "$@"; }
    planned=""
    for (( n = LINEAGE_START; n < LINEAGE_START + LINEAGES; n++ )); do
        planned+="$(printf 'lineage-%03d' "$n"),"
    done
    state run --plan-json "$PLAN_JSON" --judging-json "$JUDGING_JSON" --lineage-ids "$planned" \
        --repository-commit "$(git -C "$REPO" rev-parse HEAD 2>/dev/null)" ||
        die "cannot write $RECORD"
fi

printf 'Utility:     %s (%s checkpoints)\n' "$UTILITY" "$STAGE_COUNT"
printf 'Model:       %s  sampling %s\n' "$MODEL" "$(sampling_json "$(lineage_seed "$LINEAGE_START")")"
printf 'Lineages:    %s..%s, max %s repairs per checkpoint\n' \
    "$LINEAGE_START" "$((LINEAGE_START + LINEAGES - 1))" "$MAX_LOOPS"
printf 'Output:      %s\n\n' "$OUTPUT_DIR"

overall_status=0
for (( n = LINEAGE_START; n < LINEAGE_START + LINEAGES; n++ )); do
    lineage_id="$(printf 'lineage-%03d' "$n")"
    lineage_dir="$OUTPUT_DIR/$lineage_id"
    seed_value="$(lineage_seed "$n")"
    sampling="$(sampling_json "$seed_value")"
    printf '=== %s ===\n' "$lineage_id"
    [[ "$DRY_RUN" -eq 1 ]] || state init --lineage-id "$lineage_id" --sampling-seed "$seed_value" ||
        die "cannot record $lineage_id"

    seed=""
    completed=true
    for (( index = 0; index < STAGE_COUNT; index++ )); do
        stage_id="${STAGE_IDS[index]}"
        stage_dir="$lineage_dir/$stage_id"
        stage_scratch="${SCRATCH_DIR:-/nonexistent}/$lineage_id/$stage_id"
        candidate="$stage_dir/candidate/$SOURCE_BASENAME"

        runner_args=(
            --model "$MODEL" --sampling-json "$sampling"
            --max-loops "$MAX_LOOPS" --timeout "$TIMEOUT_SECONDS"
            --prompt "${STAGE_PROMPTS[index]}"
            --source "$SOURCE_PATH" --source-mode "${STAGE_MODES[index]}"
            --test-dir "$stage_scratch/test-bundle:$TEST_DIR"
            --build-cmd "$BUILD_CMD"
            --feature-test-cmd "${STAGE_CMDS[index]}"
            --output-dir "$stage_dir" --scratch-dir "$stage_scratch/run"
        )
        [[ -n "$EXTRA_TEST_CMD" ]] && runner_args+=(--extra-test-cmd "$EXTRA_TEST_CMD")
        [[ "$ALLOW_NO_PROGRESS" -eq 1 ]] && runner_args+=(--allow-no-progress)
        [[ -n "$REPAIR_TEMPLATE" ]] && runner_args+=(--repair-prompt "$REPAIR_TEMPLATE")
        [[ -n "$seed" ]] && runner_args+=(--seed-file "$seed:$SOURCE_PATH")

        if [[ "$DRY_RUN" -eq 1 ]]; then
            printf '  [%s %s] bash src/harness/run_experiment.sh' "$stage_id" "${STAGE_NAMES[index]}"
            printf ' %q' "${runner_args[@]}"
            printf '\n'
            seed="$candidate"
            continue
        fi

        # The agent sees only this checkpoint's visible cases: a bundle built
        # for it, mounted at the suite's own path.
        mkdir -p "$stage_scratch"
        "$PYTHON_BIN" "$REPO/src/harness/stage_test_bundle.py" --repo "$REPO" --utility "$UTILITY" \
            --checkpoint "$stage_id" --output "$stage_scratch/test-bundle" --emit fingerprint >/dev/null ||
            die "failed to build the test bundle for $lineage_id checkpoint $stage_id"

        printf '  [%s %s] %s\n' "$stage_id" "${STAGE_NAMES[index]}" "${STAGE_PROMPTS[index]}"
        bash "$STAGE_RUNNER" "${runner_args[@]}"
        runner_exit=$?
        [[ "$runner_exit" -eq 0 ]] || { warn "$lineage_id $stage_id: run_experiment.sh exited $runner_exit"; overall_status=1; }

        gate_failure=""
        if [[ -f "$candidate" ]] && "$PYTHON_BIN" -c \
                'import json,sys; sys.exit(json.load(open(sys.argv[1])).get("stop_reason") != "success")' \
                "$stage_scratch/run/result.json" 2>/dev/null; then
            boundary_gate "$candidate" "$stage_id" "$stage_scratch"
            case $? in
                0) ;;
                1) gate_failure="premature_feature_implementation" ;;
                *) gate_failure="boundary_gate_error" ;;
            esac
        fi

        stop="$(state stage --lineage-id "$lineage_id" --checkpoint-id "$stage_id" \
            --checkpoint-dir "$stage_dir" --result "$stage_scratch/run/result.json" \
            --source-basename "$SOURCE_BASENAME" --runner-exit "$runner_exit" \
            --gate-failure "$gate_failure")" || die "cannot record $lineage_id $stage_id"
        if [[ "$stop" != success ]]; then
            printf '  [%s %s] STOP: %s\n' "$stage_id" "${STAGE_NAMES[index]}" "$stop"
            completed=false
            break
        fi
        printf '  [%s %s] pass\n' "$stage_id" "${STAGE_NAMES[index]}"
        seed="$candidate"
    done
    [[ "$DRY_RUN" -eq 1 ]] && { printf '\n'; continue; }

    final_source=""
    if [[ "$completed" == true ]]; then
        mkdir -p "$lineage_dir/final"
        cp -p "$seed" "$lineage_dir/final/$SOURCE_BASENAME"
        final_source="final/$SOURCE_BASENAME"
        printf '  lineage complete: %s\n\n' "$final_source"
    else
        printf '  lineage stopped\n\n'
    fi
    state finish --lineage-id "$lineage_id" --completed "$completed" --final-source "$final_source" ||
        die "cannot record $lineage_id"
done

[[ "$DRY_RUN" -eq 1 ]] && { printf 'Dry run: nothing was executed.\n'; exit 0; }
printf 'Analyze with:\n  %s src/harness/analyze_lineages.py --lineage-root %s\n' \
    "$PYTHON_BIN" "${OUTPUT_DIR#"$REPO"/}"
exit "$overall_status"
