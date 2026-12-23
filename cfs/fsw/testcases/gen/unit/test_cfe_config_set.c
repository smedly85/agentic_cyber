#include "cfe/modules/config/fsw/src/cfe_config_set.c"
#include "unit.h"

static CFE_ConfigId_t id(void) { return CFE_CONFIGID_@{MISSION_NAME|CORE_VERSION_BASELINE}@; }
static void check_others_unset(void)
{
    CHECK_INT(CFE_Config_GetValue(CFE_CONFIGID_CORE_VERSION_@{MAJOR|MINOR}@), 0);
    CHECK(CFE_Config_GetObjPointer(CFE_CONFIGID_MISSION_@{EDS|SBINTF}@_DB) == NULL);
}

TEST(CFE_Config_SetValue__stores_a_number)
{
    CFE_Config_SetValue(id(), @{77|4000000000u}@);
    CHECK_INT(CFE_Config_GetValue(id()), @{77|4000000000u}@);
    CHECK(CFE_Config_GetObjPointer(id()) == NULL); /* asked for as another type */
    check_others_unset();
    CFE_Config_SetValue(CFE_CONFIGID_UNDEFINED, 5); /* no such entry: nothing happens */
    check_others_unset();
}

TEST(CFE_Config_SetString__stores_a_text)
{
    CFE_Config_SetString(id(), "@{Apollo|Viking}@");
    CHECK_STR(CFE_Config_GetString(id()), "@{Apollo|Viking}@");
    CHECK_INT(CFE_Config_GetValue(id()), 0);
    CFE_Config_SetString(CFE_CONFIGID_UNDEFINED, "x");
    check_others_unset();
}

TEST(CFE_Config_SetObjPointer__stores_a_pointer)
{
    int thing[2];
    CFE_Config_SetObjPointer(id(), &thing[@{0|1}@]);
    CHECK(CFE_Config_GetObjPointer(id()) == &thing[@{0|1}@]);
    CHECK_INT(CFE_Config_GetValue(id()), 0);
    CFE_Config_SetObjPointer(CFE_CONFIGID_UNDEFINED, thing);
    check_others_unset();
}

TEST(CFE_Config_SetArrayValue__stores_an_array)
{
    static const size_t                  sizes[] = { 1, 2 };
    static const CFE_Config_ArrayValue_t array   = { @{2|1}@, sizes };
    CFE_Config_SetArrayValue(id(), &array);
    CHECK_INT(CFE_Config_GetArrayValue(id()).NumElements, @{2|1}@);
    CHECK(CFE_Config_GetArrayValue(id()).ElementPtr == sizes);
    CHECK(CFE_Config_GetObjPointer(id()) == NULL);
    CFE_Config_SetArrayValue(CFE_CONFIGID_UNDEFINED, &array);
    check_others_unset();
}
