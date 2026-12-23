#include "psp/fsw/shared/src/cfe_psp_module.c"
#include "unit.h"

static uint32 ids[4];
static int    calls;
static void init(uint32 id) { ids[calls++] = id; }
static CFE_PSP_ModuleApi_t one = { .ModuleType = CFE_PSP_MODULE_TYPE_SIMPLE, .Init = init };
static CFE_PSP_ModuleApi_t off = { .ModuleType = CFE_PSP_MODULE_TYPE_INVALID, .Init = init };
static CFE_PSP_ModuleApi_t mute = { .ModuleType = CFE_PSP_MODULE_TYPE_SIMPLE };

TEST(CFE_PSP_ModuleInitList__initializes_modules_with_consecutive_ids)
{
    CFE_StaticModuleLoadEntry_t list[] = { { "a", (const void *)&one }, { "@{off|b}@", (const void *)&@{off|mute}@ }, { "c", (const void *)&one }, { "d", (const void *)&@{mute|off}@ }, { NULL } };
    CFE_PSP_ModuleListWrapper_t wrap;
    capture();
    CFE_PSP_ModuleInitList(&wrap, @{0x1100000|0x2200000}@, list);
    CHECK_INT(calls, 2); /* a module without a type or an init function is only counted */
    CHECK_INT(ids[0], @{0x1100000|0x2200000}@);
    CHECK_INT(ids[1], @{0x1100002|0x2200002}@);
    CHECK_INT(wrap.ListLen, 4);
    CHECK_INT(wrap.BaseId, @{0x1100000|0x2200000}@);
    CHECK(wrap.BasePtr == list);
}

TEST(CFE_PSP_ModuleInitList__accepts_no_list)
{
    CFE_PSP_ModuleListWrapper_t wrap;
    memset(&wrap, @{0x55|0x33}@, sizeof wrap);
    CFE_PSP_ModuleInitList(&wrap, 7, NULL);
    CHECK_INT(wrap.ListLen, 0);
    CHECK_INT(calls, 0);
}

TEST(CFE_PSP_ModuleInit__adds_the_modules_of_the_target_configuration)
{
    CFE_StaticModuleLoadEntry_t list[] = { { "@{extra|addon}@", (const void *)&one }, { NULL } };
    uint32                      id;
    capture();
    psp_up();
    memcpy(writable(&GLOBAL_CONFIGDATA.PspModuleList), &(void *) { list }, sizeof(void *));
    CFE_PSP_ModuleInit();
    CHECK_INT(calls, 1);
    CHECK_INT(CFE_PSP_Module_FindByName("@{extra|addon}@", &id), CFE_PSP_SUCCESS);
    CHECK_INT(id, ids[0]);
}

TEST(CFE_PSP_ModuleInit__makes_the_configured_modules_findable)
{
    uint32               id;
    CFE_PSP_ModuleApi_t *api = NULL;
    capture();
    psp_up();
    CFE_PSP_ModuleInit();
    CHECK_INT(CFE_PSP_Module_FindByName("@{timebase_posix_clock|soft_timebase}@", &id), CFE_PSP_SUCCESS);
    CHECK_INT(CFE_PSP_Module_GetAPIEntry(id, &api), CFE_PSP_SUCCESS);
    CHECK_INT(api->ModuleType, CFE_PSP_MODULE_TYPE_SIMPLE);
    CHECK(CFE_PSP_Module_FindByName("@{no such module|nothing}@", &id) != CFE_PSP_SUCCESS);
}
