#!/usr/bin/env bash
# Run one checkpoint: generate, validate, repair.
#
# The checkpoint gets a fresh working directory (in --scratch-dir) holding the
# prompt, the visible test bundle (--test-dir) and the inherited source
# (--seed-file). The generator ($GENERATOR_BIN, the mini-swe-agent shim) edits
# only --source. After each session the controller runs --build-cmd and
# --feature-test-cmd itself; on failure it renders a continuation prompt
# (coreutils/lineage/shared/repair_continuation_template.md) and starts a new
# session against the same directory, up to --max-loops times. The held-out
# judge (--extra-test-cmd) runs once at the end and is never fed back.
#
# Invoked once per checkpoint by src/harness/run_lineage_experiment.sh, which
# reads the outcome from <scratch-dir>/result.json.

set -uo pipefail
if [[ "${VESSEL_DIAGNOSTIC_ROSETTA:-0}" != 0 ]]; then
    echo 'error: Rosetta diagnostics cannot run as formal checkpoints' >&2
    exit 2
fi

usage() {
    cat <<'EOF'
Usage:
  run_experiment.sh --model MODEL --prompt FILE --source PATH --output-dir DIR --scratch-dir DIR [options]

  --model MODEL              Model name, recorded and passed to the generator
  --sampling-json JSON       Sampling values for every session, e.g.
                             {"temperature": 0.7}; unset keys use the server default
  --prompt FILE              Task prompt, repo-relative or absolute
  --source PATH              Workdir-relative source the agent writes
  --source-mode MODE         new (empty start) or existing (needs --seed-file)
  --seed-file SRC:DEST       Inherited source (repeatable)
  --test-dir SRC:DEST        Visible test bundle copied to DEST (repeatable)
  --build-cmd CMD            Build command
  --feature-test-cmd CMD     Visible judge command (repair feedback)
  --extra-test-cmd CMD       Held-out judge command (never feedback)
  --max-loops N              Repair sessions after the first (default: 3)
  --repair-prompt FILE       Continuation template
  --allow-no-progress        Keep repairing when a session changes nothing
  --timeout SECONDS          Per-session limit; 0 disables (default: 1800)
  --output-dir DIR           The checkpoint folder (receives only kept files)
  --scratch-dir DIR          Working files; the caller removes it

The checkpoint folder receives:
  prompt.md  repair-prompt-N.md  public-validation-N.json  heldout-validation.json
  agent/session-NN/  candidate/  session-sources/loop-N/  tampered-tests/
EOF
}

die() { printf 'error: %s\n' "$*" >&2; exit 2; }
warn() { printf 'warning: %s\n' "$*" >&2; }

file_sha256() {
    if [[ -f "$1" ]]; then
        "$PYTHON_BIN" -c 'import hashlib,sys; print(hashlib.sha256(open(sys.argv[1],"rb").read()).hexdigest())' "$1"
    else
        printf 'absent'
    fi
}

# Usage: run_logged_command LOGFILE COMMAND -> prints the exit status.
run_logged_command() {
    local logfile="$1" command="$2"
    if [[ -z "$command" ]]; then
        : >"$logfile"
        printf '0\n'
        return
    fi
    ( set +e; export PYTHONDONTWRITEBYTECODE=1; eval "$command" ) >"$logfile" 2>&1
    printf '%s\n' "$?"
}

# Usage: run_generator PROMPT_FILE -> prints the generator's exit status.
run_generator() {
    local prompt="$1"
    local -a env_args argv
    env_args=(
        "HOME=$SCRATCH_DIR/home"
        "PATH=$PATH"
        "TMPDIR=$SCRATCH_DIR/home/tmp"
        "LINEAGE_AGENT_DIR=$OUTPUT_DIR/agent"
    )
    argv=("$GENERATOR_BIN" --model "$MODEL" --sampling-json "$SAMPLING_JSON"
          --message-file "$prompt" --file "$SOURCE_PATH"
          "${READ_ARGS[@]+"${READ_ARGS[@]}"}")
    if [[ -n "$TIMEOUT_BIN" ]]; then
        argv=("$TIMEOUT_BIN" --signal=TERM --kill-after=30 "$TIMEOUT_SECONDS" "${argv[@]}")
    fi
    ( cd "$WORKDIR" || exit 125; env -i "${env_args[@]}" "${argv[@]}" </dev/null ) \
        >"$SCRATCH_DIR/session.log" 2>&1
    local status=$?
    cat "$SCRATCH_DIR/session.log" >>"$SCRATCH_DIR/generator.log"
    printf '%s\n' "$status"
}

MODEL=""
SAMPLING_JSON="{}"
PROMPT=""
SOURCE_PATH=""
SOURCE_MODE="existing"
MAX_LOOPS=3
REPAIR_TEMPLATE=""
ALLOW_NO_PROGRESS=0
OUTPUT_DIR=""
SCRATCH_DIR=""
BUILD_CMD=""
FEATURE_TEST_CMD=""
EXTRA_TEST_CMD=""
TIMEOUT_SECONDS=1800
TEST_DIRS=()
SEED_FILES=()

GENERATOR_BIN="${GENERATOR_BIN:-generator}"
PYTHON_BIN="${PYTHON_BIN:-python3}"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --allow-no-progress) ALLOW_NO_PROGRESS=1; shift; continue ;;
        -h|--help) usage; exit 0 ;;
    esac
    [[ $# -ge 2 ]] || die "$1 requires a value"
    case "$1" in
        --model) MODEL="$2" ;;
        --sampling-json) SAMPLING_JSON="$2" ;;
        --prompt) PROMPT="$2" ;;
        --source) SOURCE_PATH="$2" ;;
        --source-mode) SOURCE_MODE="$2" ;;
        --max-loops) MAX_LOOPS="$2" ;;
        --repair-prompt) REPAIR_TEMPLATE="$2" ;;
        --test-dir) TEST_DIRS+=("$2") ;;
        --seed-file) SEED_FILES+=("$2") ;;
        --build-cmd) BUILD_CMD="$2" ;;
        --feature-test-cmd) FEATURE_TEST_CMD="$2" ;;
        --extra-test-cmd) EXTRA_TEST_CMD="$2" ;;
        --timeout) TIMEOUT_SECONDS="$2" ;;
        --output-dir) OUTPUT_DIR="$2" ;;
        --scratch-dir) SCRATCH_DIR="$2" ;;
        *) die "unknown argument: $1" ;;
    esac
    shift 2
done

REPO="$(git rev-parse --show-toplevel 2>/dev/null)" || die "run this script inside the repository"
REPO="$(cd "$REPO" && pwd -P)"
export HELDOUT_ROOT="$REPO"

resolve_repo_path() {
    if [[ "$1" == /* ]]; then printf '%s' "$1"; else printf '%s' "$REPO/$1"; fi
}

[[ -n "$MODEL" ]] || die "--model is required"
[[ -n "$PROMPT" ]] || die "--prompt is required"
[[ -n "$SOURCE_PATH" && "$SOURCE_PATH" != /* && "$SOURCE_PATH" != *..* ]] ||
    die "--source must be a relative path without '..'"
[[ -n "$OUTPUT_DIR" ]] || die "--output-dir is required"
[[ -n "$SCRATCH_DIR" ]] || die "--scratch-dir is required (working files never go in --output-dir)"
[[ "$MAX_LOOPS" =~ ^[0-9]+$ ]] || die "--max-loops must be a non-negative integer"
[[ "$TIMEOUT_SECONDS" =~ ^[0-9]+$ ]] || die "--timeout must be a non-negative integer"
[[ "$SOURCE_MODE" == new || "$SOURCE_MODE" == existing ]] || die "--source-mode must be new or existing"
"$PYTHON_BIN" -c 'import json,sys; sys.exit(0 if isinstance(json.loads(sys.argv[1]), dict) else 1)' \
    "$SAMPLING_JSON" 2>/dev/null || die "--sampling-json must be a JSON object"
command -v "$GENERATOR_BIN" >/dev/null 2>&1 || die "$GENERATOR_BIN was not found"

PROMPT_ABS="$(resolve_repo_path "$PROMPT")"
[[ -f "$PROMPT_ABS" ]] || die "prompt not found: $PROMPT_ABS"
REPAIR_TEMPLATE="$(resolve_repo_path "${REPAIR_TEMPLATE:-coreutils/lineage/shared/repair_continuation_template.md}")"
[[ "$MAX_LOOPS" -eq 0 || -f "$REPAIR_TEMPLATE" ]] || die "continuation template not found: $REPAIR_TEMPLATE"

SEED_SOURCE=""
for spec in "${SEED_FILES[@]+"${SEED_FILES[@]}"}"; do
    src="$(resolve_repo_path "${spec%%:*}")"
    [[ -f "$src" ]] || die "--seed-file source not found: $src"
    [[ "${spec#*:}" == "$SOURCE_PATH" ]] && SEED_SOURCE="$src"
done
[[ "$SOURCE_MODE" == new || -n "$SEED_SOURCE" ]] ||
    die "--source-mode existing requires a --seed-file whose destination is $SOURCE_PATH"
[[ "$SOURCE_MODE" == existing || -z "$SEED_SOURCE" ]] ||
    die "--source-mode new conflicts with a --seed-file targeting $SOURCE_PATH"

# The Linux benchmark judges only its canonical Docker commands.
selector="$(basename "$(dirname "$SOURCE_PATH")")"
selector="${selector/_/-}"
"$PYTHON_BIN" "$REPO/src/harness/docker_benchmark.py" check-commands \
    --utility "$selector" --build-command "$BUILD_CMD" \
    --feature-command "$FEATURE_TEST_CMD" --extra-command "$EXTRA_TEST_CMD" \
    --base-command "" || die "the Linux benchmark requires its canonical Docker commands"
if [[ "$SOURCE_PATH" == *.py ]]; then
    PYTHON_BIN="$("$PYTHON_BIN" -c 'import sys; print(sys.executable)')"
    export PYTHON_BIN PYTHON_CONTROLLER_ROOT="$REPO"
fi

TIMEOUT_BIN=""
if [[ "$TIMEOUT_SECONDS" -gt 0 ]]; then
    TIMEOUT_BIN="$(command -v timeout || command -v gtimeout || true)"
    [[ -n "$TIMEOUT_BIN" ]] || warn "no timeout or gtimeout found; sessions run without a time limit"
fi

mkdir -p "$OUTPUT_DIR" "$SCRATCH_DIR/home/tmp"
OUTPUT_DIR="$(cd "$OUTPUT_DIR" && pwd -P)"
SCRATCH_DIR="$(cd "$SCRATCH_DIR" && pwd -P)"
WORKDIR="$SCRATCH_DIR/workdir"
SOURCE_FLAT="$(basename "$SOURCE_PATH")"

# The prompt the model is sent, with the shared automation notice expanded
# (src/harness/prompt_render.py). The kept copy is exactly that text.
"$PYTHON_BIN" "$REPO/src/harness/prompt_render.py" --repo "$REPO" --prompt "$PROMPT_ABS" \
    --output "$OUTPUT_DIR/prompt.md" || die "cannot render $PROMPT_ABS"

# The working directory: everything the agent can see.
mkdir -p "$WORKDIR/$(dirname "$SOURCE_PATH")"
WORKDIR_PROMPT="$(basename "$PROMPT_ABS")"
cp "$OUTPUT_DIR/prompt.md" "$WORKDIR/$WORKDIR_PROMPT"
TEST_DESTS=()
for spec in "${TEST_DIRS[@]+"${TEST_DIRS[@]}"}"; do
    src="${spec%:*}"
    dest="${spec##*:}"
    [[ -d "$(resolve_repo_path "$src")" ]] || die "--test-dir source not found: $src"
    [[ -n "$dest" && "$dest" != /* && "$dest" != *..* ]] || die "bad --test-dir destination: $dest"
    mkdir -p "$(dirname "$WORKDIR/$dest")"
    cp -R "$(resolve_repo_path "$src")" "$WORKDIR/$dest"
    TEST_DESTS+=("$dest")
done
for spec in "${SEED_FILES[@]+"${SEED_FILES[@]}"}"; do
    dest="${spec#*:}"
    mkdir -p "$(dirname "$WORKDIR/$dest")"
    cp -p "$(resolve_repo_path "${spec%%:*}")" "$WORKDIR/$dest"
done

# Read-only context: the visible text files other than the source and the prompt.
READ_ARGS=()
while IFS= read -r file; do
    [[ "$file" == "$SOURCE_PATH" || "$file" == "$WORKDIR_PROMPT" ]] && continue
    case "$file" in
        *.c|*.h|*.rs|*.py|*.sh|*.json|*.md|*.txt|*.toml|*.yaml|*.yml) READ_ARGS+=(--read "$file") ;;
    esac
done < <(cd "$WORKDIR" && find . -type f -print | sed 's#^./##' | LC_ALL=C sort)

printf 'checkpoint %s: model=%s sampling=%s\n' "$(basename "$OUTPUT_DIR")" "$MODEL" "$SAMPLING_JSON"

export HELDOUT_JSON_REPORT="$OUTPUT_DIR/heldout-validation.json"
current_prompt="$OUTPUT_DIR/prompt.md"
previous_sha=""
stop_reason=""
success_session=null
sessions=0

# Loop 0 is the first session; loops 1..MAX_LOOPS are repairs.
for (( loop = 0; loop <= MAX_LOOPS; loop++ )); do
    export VALIDATION_JSON_REPORT="$OUTPUT_DIR/public-validation-$loop.json"
    before_sha="$(file_sha256 "$WORKDIR/$SOURCE_PATH")"
    agent_exit="$(run_generator "$current_prompt")"
    sessions=$((sessions + 1))
    source_sha="$(file_sha256 "$WORKDIR/$SOURCE_PATH")"

    candidate_present=false
    [[ -s "$WORKDIR/$SOURCE_PATH" ]] && candidate_present=true
    if [[ "$candidate_present" == true ]]; then
        # Each session's program is kept, so any session can be judged later.
        mkdir -p "$OUTPUT_DIR/session-sources/loop-$loop"
        cp -p "$WORKDIR/$SOURCE_PATH" "$OUTPUT_DIR/session-sources/loop-$loop/$SOURCE_FLAT"
    fi
    changed=false
    [[ "$before_sha" != "$source_sha" ]] && changed=true
    timed_out=false
    [[ "$agent_exit" -eq 124 ]] && timed_out=true
    # A session that ran out of time but left a new source is still judged and
    # repaired; any other failed session stops the checkpoint after judging.
    agent_failed=false
    if [[ "$agent_exit" -ne 0 && ! ( "$timed_out" == true && "$candidate_present" == true ) ]]; then
        agent_failed=true
    fi

    build_exit="$(cd "$WORKDIR" && run_logged_command "$SCRATCH_DIR/build.log" "$BUILD_CMD")"
    feature_exit="$(cd "$WORKDIR" && run_logged_command "$SCRATCH_DIR/feature-tests.log" "$FEATURE_TEST_CMD")"
    printf '    session %s: agent=%s build=%s checkpoint=%s\n' "$loop" "$agent_exit" "$build_exit" "$feature_exit"

    passed=false
    if [[ "$build_exit" -eq 0 && "$feature_exit" -eq 0 && "$candidate_present" == true &&
          "$agent_failed" == false && ! ( "$timed_out" == true && "$changed" == false ) ]]; then
        passed=true
    fi

    if [[ "$agent_failed" == true ]]; then
        stop_reason="agent_execution_failure"; break
    fi
    if [[ "$build_exit" -eq 2 || ( "$build_exit" -eq 0 && "$feature_exit" -eq 2 ) ]]; then
        stop_reason="infrastructure_failure"; break
    fi
    if [[ "$passed" == true ]]; then
        stop_reason="success"; success_session="$loop"; break
    fi
    if [[ "$loop" -ge "$MAX_LOOPS" ]]; then
        stop_reason="loop_limit"; break
    fi
    if [[ "$ALLOW_NO_PROGRESS" -eq 0 &&
          ( ( -n "$previous_sha" && "$source_sha" == "$previous_sha" ) ||
            ( "$timed_out" == true && "$changed" == false ) ) ]]; then
        stop_reason="no_progress"
        printf '    stopping: source unchanged since the previous session\n'
        break
    fi
    previous_sha="$source_sha"

    next=$((loop + 1))
    candidate_state=missing
    [[ -f "$WORKDIR/$SOURCE_PATH" ]] && candidate_state=empty
    [[ -s "$WORKDIR/$SOURCE_PATH" ]] && candidate_state=available
    repair_args=(
        --template "$REPAIR_TEMPLATE"
        --original-prompt "$PROMPT_ABS"
        --program "${SOURCE_FLAT%.*}"
        --source-path "$SOURCE_PATH"
        --candidate-state "$candidate_state"
        --loop-number "$next"
        --max-loops "$MAX_LOOPS"
        --build-command "$BUILD_CMD"
        --build-log "$SCRATCH_DIR/build.log"
        --build-exit "$build_exit"
        --feature-test-log "$SCRATCH_DIR/feature-tests.log"
        --feature-test-exit "$feature_exit"
        --feature-json-report "$OUTPUT_DIR/public-validation-$loop.json"
    )
    for dest in "${TEST_DESTS[@]+"${TEST_DESTS[@]}"}"; do
        repair_args+=(--test-dir "$dest")
    done
    for cmd in "$BUILD_CMD" "$FEATURE_TEST_CMD"; do
        [[ -n "$cmd" ]] && repair_args+=(--validation-command "$cmd")
    done
    if ! "$PYTHON_BIN" "$REPO/src/harness/repair_prompt.py" "${repair_args[@]}" \
            >"$OUTPUT_DIR/repair-prompt-$next.md"; then
        warn "failed to render the continuation prompt; stopping repair"
        stop_reason="repair_prompt_failed"; break
    fi
    current_prompt="$OUTPUT_DIR/repair-prompt-$next.md"
done

# Held-out judging: once, after the loop, never fed back.
heldout_exit="$(cd "$WORKDIR" && run_logged_command "$SCRATCH_DIR/heldout.log" "$EXTRA_TEST_CMD")"
if [[ "$stop_reason" == success && "$heldout_exit" -eq 2 ]]; then
    stop_reason="infrastructure_failure"
fi

# The candidate (flattened sources) and any tampered visible test.
capture_args=(--workdir "$WORKDIR" --attempt-dir "$OUTPUT_DIR" --repository "$REPO"
              --keep-glob "*.c" --keep-glob "*.h" --keep-glob "$SOURCE_FLAT")
for spec in "${TEST_DIRS[@]+"${TEST_DIRS[@]}"}"; do
    capture_args+=(--test-dir "$spec")
done
capture_status=0
"$PYTHON_BIN" "$REPO/src/harness/capture_candidate.py" "${capture_args[@]}" >/dev/null || {
    warn "candidate capture failed"
    capture_status=1
}

"$PYTHON_BIN" -c '
import json, sys
stop, sessions, success_session, heldout = sys.argv[2:6]
json.dump({"stop_reason": stop, "sessions": int(sessions),
           "success_session": json.loads(success_session),
           "heldout_exit_code": int(heldout)}, open(sys.argv[1], "w"))
' "$SCRATCH_DIR/result.json" "$stop_reason" "$sessions" "$success_session" "$heldout_exit"

printf '  sessions=%s stop=%s held-out=%s\n' "$sessions" "$stop_reason" "$heldout_exit"
exit "$capture_status"
