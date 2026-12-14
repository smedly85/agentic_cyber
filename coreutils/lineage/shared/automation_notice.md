<!-- ===================================================================
     SHARED PROMPT BLOCK — HARNESS OPERATING INSTRUCTIONS
     ===================================================================

     This file is the single source of the automation notice that every
     checkpoint and repair template carries. It is a DELIBERATE ADDITION by
     the experiment harness, not part of any utility's task description: it
     says nothing about what to implement, only about how the session is run.

     The experimental design holds the prompt constant across every
     checkpoint and every lineage. This block is part of that constant, so
     it lives in one file and is referenced by every template through the
     [AUTOMATION_NOTICE] placeholder. Do not paste its text into a template;
     three copies would drift and the "held constant" claim would quietly
     stop being true.

     Templates that must carry it:
       prompts/checkpoint_base_template.md
       prompts/checkpoint_feature_template.md
       coreutils/lineage/shared/repair_continuation_template.md

     Changing the wording below changes an experimental condition. Treat it
     the way a temperature change is treated: it is a new configuration, not
     a fix, and results produced under the old wording are not comparable to
     results produced under the new one.
     =================================================================== -->

## Session conditions

This is an automated task: no one is available to answer questions or approve a plan. Make the source changes in this session. If something is ambiguous, choose the most reasonable reading and continue. Implement everything this checkpoint asks for, and nothing that it does not.
