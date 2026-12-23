#include "cfe/modules/config/fsw/src/cfe_config_init.c"
#include "unit.h"

static CFE_ConfigName_t     first[] = { { "es" }, { "tbl" }, { NULL } }, second[] = { { "ci_lab" }, { "sb" }, { NULL } };
static CFE_ConfigKeyValue_t pairs[] = { { "es", "v8" }, { "SB", "v2" }, { "tbl", "v3" }, { "ci_lab", NULL }, { "es", "again" }, { "evs", "v5" }, { NULL, NULL } };

TEST(CFE_Config_FindStaticModName__searches_every_list_whatever_the_case)
{
    CFE_ConfigName_t *lists[] = { first, NULL, second };
    CHECK(CFE_Config_FindStaticModName(lists, 3, "Es") == first[0].Name);
    CHECK(CFE_Config_FindStaticModName(lists, 3, "CI_LAB") == second[0].Name);
    CHECK(CFE_Config_FindStaticModName(lists, 1, "CI_LAB") == NULL);
    CHECK(CFE_Config_FindStaticModName(lists, 3, "E") == NULL);
    CHECK(CFE_Config_FindStaticModName(lists, 0, "ES") == NULL);
}

TEST(CFE_Config_FindTargetKeyValue__gives_the_first_match)
{
    CHECK_STR(CFE_Config_FindTargetKeyValue(pairs, "es"), "v8");
    CHECK_STR(CFE_Config_FindTargetKeyValue(pairs, "TBL"), "v3");
    CHECK(CFE_Config_FindTargetKeyValue(pairs, "ci_lab") == NULL);
    CHECK(CFE_Config_FindTargetKeyValue(pairs, "esx") == NULL);
    CHECK(CFE_Config_FindTargetKeyValue(pairs, NULL) == NULL);
    CHECK(CFE_Config_FindTargetKeyValue(NULL, "es") == NULL);
}

TEST(CFE_Config_SetupModuleVersions__covers_modules_that_are_linked_in)
{
    CFE_ConfigName_t *lists[] = { first, second };
    CFE_Config_Global.UnknownString = "none";
    CFE_Config_SetupModuleVersions(lists, 2, pairs);
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_MOD_SRCVER_ES), "v8");
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_MOD_SRCVER_SB), "v2");
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_MOD_SRCVER_EVS), "none");    /* has a version, is in no list */
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_MOD_SRCVER_CI_LAB), "none"); /* in a list, has no version */
}

static void check_build_info(void)
{
    char build[40];
    CHECK_INT(CFE_Config_GetValue(CFE_CONFIGID_CORE_VERSION_MAJOR), 7);
    CHECK_INT(CFE_Config_GetValue(CFE_CONFIGID_CORE_VERSION_MINOR), 0);
    CHECK_INT(CFE_Config_GetValue(CFE_CONFIGID_CORE_VERSION_REVISION), 1);
    CHECK_INT(CFE_Config_GetValue(CFE_CONFIGID_CORE_VERSION_MISSION_REV), 0);
    CHECK_INT(CFE_Config_GetValue(CFE_CONFIGID_CORE_VERSION_BUILDNUM), 0);
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_CORE_VERSION_BASELINE), "v7.0.1");
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_MISSION_NAME), GLOBAL_CONFIGDATA.MissionName);
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_CORE_BUILDINFO_USER), "fsw");
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_CORE_BUILDINFO_HOST), "fsw");
    snprintf(build, sizeof build, "%s", CFE_Config_GetString(CFE_CONFIGID_CORE_BUILDINFO_DATE));
    CHECK_STR(build, "202601010000");
}
TEST(CFE_Config_SetupBasicBuildInfo__names_this_version_and_build) { CFE_Config_SetupBasicBuildInfo(); check_build_info(); }

/* SetString keeps the pointer it is given; here that is a local array, gone when the function returns. */
TEST_XFAIL(CFE_Config_SetupBasicBuildInfo__describes_this_version, "the description is kept in a local array")
{
    char other[200];
    CFE_Config_SetupBasicBuildInfo();
    memset(other, 'o', sizeof other);
    CHECK_HAS(CFE_Config_GetString(CFE_CONFIGID_CORE_VERSION_DESCRIPTION), "cFE v7.0.1+dev0 (Draco) v7.0.1 Official Release");
}

TEST(CFE_Config_Init__takes_versions_from_the_target_configuration)
{
    static CFE_ConfigKeyValue_t versions[] = { { "MISSION", "m2" }, { "ES", "e2" }, { "CI_LAB", "c2" }, { NULL, NULL } };
    memcpy(writable(&GLOBAL_CONFIGDATA.ModuleVersionList), &(void *) { versions }, sizeof(void *));
    CHECK_INT(CFE_Config_Init(), CFE_SUCCESS);
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_MISSION_SRCVER), "m2");
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_MOD_SRCVER_ES), "e2");         /* a core module */
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_MOD_SRCVER_CI_LAB), "c2"); /* an application */
}

TEST(CFE_Config_Init__fills_the_whole_table)
{
    CFE_Config_SetValue(CFE_CONFIGID_MOD_SRCVER_SAMPLE_LIB, 5); /* a leftover */
    CHECK_INT(CFE_Config_Init(), CFE_SUCCESS);
    check_build_info();
    CHECK_INT(CFE_Config_GetValue(CFE_CONFIGID_MOD_SRCVER_SAMPLE_LIB), 0);
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_MOD_SRCVER_SAMPLE_LIB), "[unknown]");
    CHECK_INT(CFE_Config_GetArrayValue(CFE_CONFIGID_PLATFORM_SB_MEM_BLOCK_SIZE).NumElements, 17);
}

TEST(CFE_Config_StrCaseEq__ignores_case_only)
{
    CHECK(CFE_Config_StrCaseEq("osal", "OSAL"));
    CHECK(CFE_Config_StrCaseEq("", ""));
    CHECK(!CFE_Config_StrCaseEq("osal", "osa"));
    CHECK(!CFE_Config_StrCaseEq("osa", "osal"));
    CHECK(!CFE_Config_StrCaseEq("osal", "osbl"));
    CHECK(!CFE_Config_StrCaseEq("a@b", "a`b"));
}
TEST(CFE_Config_IsModuleInList__gives_the_name_as_it_is_in_the_list)
{
    CFE_ConfigName_t list[] = { { "es" }, { "Evs" }, { "psp" }, { NULL } };
    CHECK(CFE_Config_IsModuleInList(list, "EVS") == list[1].Name);
    CHECK(CFE_Config_IsModuleInList(list, "PSP") == list[2].Name);
    CHECK(CFE_Config_IsModuleInList(list, "evs2") == NULL);
    CHECK(CFE_Config_IsModuleInList(list + 3, "psp") == NULL);
    CHECK(CFE_Config_IsModuleInList(NULL, "psp") == NULL);
}
