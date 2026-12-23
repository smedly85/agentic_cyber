#include "cfe/modules/config/fsw/src/cfe_config_get.c"
#include "unit.h"

TEST(CFE_Config_GetArrayValue__gives_the_array_or_an_empty_one)
{
    static const size_t                  sizes[] = { 5, 6, 7 };
    static const CFE_Config_ArrayValue_t array   = { 3, sizes };
    CFE_ConfigId_t                       id      = CFE_CONFIGID_PLATFORM_ES_MEM_BLOCK_SIZE;
    CHECK_INT(CFE_Config_GetArrayValue(id).NumElements, 0); /* not set yet */
    CHECK(CFE_Config_GetArrayValue(id).ElementPtr == NULL);
    CFE_Config_SetArrayValue(id, &array);
    CHECK_INT(CFE_Config_GetArrayValue(id).NumElements, 3);
    CHECK(CFE_Config_GetArrayValue(id).ElementPtr == sizes);
    CFE_Config_SetValue(id, 3); /* no longer an array */
    CHECK_INT(CFE_Config_GetArrayValue(id).NumElements, 0);
    CHECK_INT(CFE_Config_GetArrayValue(CFE_CONFIGID_UNDEFINED).NumElements, 0);
}

TEST(CFE_Config_GetVersionString__describes_an_official_release)
{
    char text[100], small[10];
    CFE_Config_GetVersionString(text, sizeof text, "App", "v1.2", "Rose", "v1.0");
    CHECK_HAS(text, "App v1.2 (Rose) v1.0 Official Release, EDS ");
    CFE_Config_GetVersionString(small, sizeof small, "App", "v1.2", "x", "y");
    CHECK_STR(small, "App v1.2 ");
}

static void revision(uint8 number, size_t size, const char *expected)
{
    char text[60];
    memset(text, 'x', sizeof text);
    CFE_Config_GetMissionRevString(text, size, number, "v7.0.0");
    CHECK_STR(text, expected);
}
TEST(CFE_Config_GetMissionRevString__says_what_the_revision_means)
{
    revision(0, 60, "v7.0.0 Official Release");
    revision(0xFF, 60, "DEV BUILD, based on v7.0.0");
    revision(1, 60, "M1, based on v7.0.0");
    revision(0xFF, 10, "DEV BUILD");
}

static void seen(void *arg, CFE_ConfigId_t id, const char *name) { sprintf(strchr(arg, 0), "%s%d ", name, CFE_RESOURCEID_TEST_EQUAL(id, CFE_Config_GetIdByName(name))); }
TEST(CFE_Config_IterateAll__visits_the_entries_that_are_set)
{
    char names[200] = "";
    CFE_Config_IterateAll(names, seen);
    CHECK_STR(names, "");
    CFE_Config_SetString(CFE_CONFIGID_MISSION_NAME, "x");
    CFE_Config_SetValue(CFE_CONFIGID_CORE_VERSION_MAJOR, 0);
    CFE_Config_IterateAll(names, seen);
    CHECK_HAS(names, "MISSION_NAME1 ");
    CHECK_HAS(names, "CORE_VERSION_MAJOR1 ");
    CHECK_INT(strlen(names), strlen("MISSION_NAME1 CORE_VERSION_MAJOR1 "));
}

TEST(CFE_Config_GetString__is_never_null)
{
    CFE_Config_Global.UnknownString = "none";
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_MISSION_NAME), "none");
    CFE_Config_SetString(CFE_CONFIGID_MISSION_NAME, "Apollo");
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_MISSION_NAME), "Apollo");
    CFE_Config_SetValue(CFE_CONFIGID_MISSION_NAME, 5); /* no longer a text */
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_MISSION_NAME), "none");
    CHECK_STR(CFE_Config_GetString(CFE_CONFIGID_UNDEFINED), "none");
}
