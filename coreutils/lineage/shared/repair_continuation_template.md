<!-- SHARED BLOCK — harness addition, not part of the task description.
     Expand [AUTOMATION_NOTICE] below from coreutils/lineage/shared/automation_notice.md.
     src/harness/repair_prompt.py rewrites the first three sentences after the
     title when the previous session left no program; keep them verbatim. -->

[AUTOMATION_NOTICE]

# Task: Continue [PROGRAM]

Your previous session returned an implementation that did not pass validation.

Continue the current implementation in this working directory.

Do not restart the task. Do not revert to an earlier version. Do not redesign
work that already passes.

Repair attempt [LOOP_NUMBER] of [MAX_LOOPS]. Your implementation so far:

    [SOURCE_PATH]

Fix every failure below, not only the first, and keep what already passes working. Fix the behaviour, not individual test inputs.

## Original task

===== BEGIN QUOTED ORIGINAL TASK =====

[ORIGINAL_PROMPT]

===== END QUOTED ORIGINAL TASK =====

## Validation that failed

Build: exit [BUILD_EXIT_CODE]. Base tests: exit [BASE_TEST_EXIT_CODE]. Checkpoint tests: exit [FEATURE_TEST_EXIT_CODE].

### Failing tests

[STRUCTURED_FAILURES]

### Raw output

[RAW_OUTPUT_TAILS]

The visible tests are in:

    [TEST_DIR_PATHS]

After this session the controller builds with:

    [BUILD_COMMAND]

and then runs:

    [VALIDATION_COMMANDS]
