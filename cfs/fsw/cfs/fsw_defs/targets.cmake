# Mission configuration of the fsw target: one Linux processor, cFE with the three lab apps.
# Derived from cFS v7.0.1 sample_defs/targets.cmake.
SET(MISSION_NAME "SampleMission")
SET(SPACECRAFT_ID 0x42)
SET(FT_INSTALL_SUBDIR "host/functional-test")
SET(MISSION_CPUNAMES cpu1)

SET(cpu1_PROCESSORID 1)
SET(cpu1_SYSTEM native)
# Loadable modules, used only by NASA's functional suite (cfe_testcase shares a sample_app table).
# They are not part of the program under test: sources.json lists what core-cpu1 links.
SET(cpu1_APPLIST sample_app sample_lib)
# The apps of the program, linked into core-cpu1 so the call graph covers them.
SET(cpu1_STATIC_APPLIST ci_lab to_lab sch_lab)
SET(cpu1_STATIC_SYMLIST SCH_LAB_AppMain,SCH_LAB CI_LAB_AppMain,CI_LAB TO_LAB_AppMain,TO_LAB)
