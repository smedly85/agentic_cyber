#include "cfe/modules/es/fsw/src/cfe_es_resource.c"
#include "core.h"

#define ID(base, n) CFE_ResourceId_FromInteger((base) + (n))

TEST(CFE_ES_LocateAppRecordByID__finds_the_slot)
{
    CHECK(CFE_ES_LocateAppRecordByID(CFE_ES_APPID_C(ID(CFE_ES_APPID_BASE, 4))) == &CFE_ES_Global.AppTable[4]);
    CHECK(CFE_ES_LocateAppRecordByID(CFE_ES_APPID_UNDEFINED) == NULL);
    CHECK(CFE_ES_LocateAppRecordByID(CFE_ES_APPID_C(ID(CFE_ES_LIBID_BASE, 4))) == NULL);
}
TEST(CFE_ES_LocateTaskRecordByID__finds_the_slot)
{
    CHECK(CFE_ES_LocateTaskRecordByID(CFE_ES_TASKID_C(ID(CFE_ES_TASKID_BASE, 4))) == &CFE_ES_Global.TaskTable[4]);
    CHECK(CFE_ES_LocateTaskRecordByID(CFE_ES_TASKID_UNDEFINED) == NULL);
}
TEST(CFE_ES_LocateLibRecordByID__finds_the_slot)
{
    CHECK(CFE_ES_LocateLibRecordByID(CFE_ES_LIBID_C(ID(CFE_ES_LIBID_BASE, 4))) == &CFE_ES_Global.LibTable[4]); /* 10 slots */
    CHECK(CFE_ES_LocateLibRecordByID(CFE_ES_LIBID_C(ID(CFE_ES_APPID_BASE, 4))) == NULL);
}

TEST(CFE_ES_TaskId_FromOSAL__is_undone_by_the_conversion_back)
{
    osal_id_t       os = OS_ObjectIdFromInteger(0x10004);
    CFE_ES_TaskId_t id = CFE_ES_TaskId_FromOSAL(os);
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(id), CFE_ES_TASKID_BASE + 4);
    CHECK(OS_ObjectIdEqual(CFE_ES_TaskId_ToOSAL(id), os));
}

TEST(CFE_ES_CheckAppIdSlotUsed__is_true_for_used_or_invalid)
{
    CHECK(!CFE_ES_CheckAppIdSlotUsed(ID(CFE_ES_APPID_BASE, 2)));
    app_in(2, CFE_ES_AppState_RUNNING);
    CHECK(CFE_ES_CheckAppIdSlotUsed(ID(CFE_ES_APPID_BASE, 2)));
    CHECK(CFE_ES_CheckAppIdSlotUsed(ID(CFE_ES_APPID_BASE, 32 + 2))); /* the same slot */
    CHECK(!CFE_ES_CheckAppIdSlotUsed(ID(CFE_ES_APPID_BASE, 3)));
    CHECK(CFE_ES_CheckAppIdSlotUsed(CFE_RESOURCEID_UNDEFINED));
}
TEST(CFE_ES_CheckLibIdSlotUsed__is_true_for_used_or_invalid)
{
    CHECK(!CFE_ES_CheckLibIdSlotUsed(ID(CFE_ES_LIBID_BASE, 2)));
    CFE_ES_LibRecordSetUsed(&CFE_ES_Global.LibTable[2], ID(CFE_ES_LIBID_BASE, 2));
    CHECK(CFE_ES_CheckLibIdSlotUsed(ID(CFE_ES_LIBID_BASE, 2)));
    CHECK(!CFE_ES_CheckLibIdSlotUsed(ID(CFE_ES_LIBID_BASE, 3)));
    CHECK(CFE_ES_CheckLibIdSlotUsed(CFE_RESOURCEID_UNDEFINED));
}
TEST(CFE_ES_CheckCounterIdSlotUsed__is_true_for_used_or_invalid)
{
    CHECK(!CFE_ES_CheckCounterIdSlotUsed(ID(CFE_ES_COUNTID_BASE, 2)));
    CFE_ES_CounterRecordSetUsed(&CFE_ES_Global.CounterTable[2], ID(CFE_ES_COUNTID_BASE, 2));
    CHECK(CFE_ES_CheckCounterIdSlotUsed(ID(CFE_ES_COUNTID_BASE, 2)));
    CHECK(!CFE_ES_CheckCounterIdSlotUsed(ID(CFE_ES_COUNTID_BASE, 3)));
    CHECK(CFE_ES_CheckCounterIdSlotUsed(CFE_RESOURCEID_UNDEFINED));
}

TEST(CFE_ES_LocateAppRecordByName__skips_unused_records)
{
    strcpy(CFE_ES_Global.AppTable[1].AppName, "NAV"); /* left by an application that is gone */
    strcpy(app_in(5, CFE_ES_AppState_RUNNING)->AppName, "NAV");
    strcpy(app_in(3, CFE_ES_AppState_RUNNING)->AppName, "NAV2");
    CHECK(CFE_ES_LocateAppRecordByName("NAV") == &CFE_ES_Global.AppTable[5]);
    CHECK(CFE_ES_LocateAppRecordByName("NA") == NULL);
}
TEST(CFE_ES_LocateLibRecordByName__skips_unused_records)
{
    strcpy(CFE_ES_Global.LibTable[1].LibName, "MATH");
    strcpy(CFE_ES_Global.LibTable[5].LibName, "MATH");
    CFE_ES_LibRecordSetUsed(&CFE_ES_Global.LibTable[5], ID(CFE_ES_LIBID_BASE, 5));
    CHECK(CFE_ES_LocateLibRecordByName("MATH") == &CFE_ES_Global.LibTable[5]);
    CHECK(CFE_ES_LocateLibRecordByName("MAT") == NULL);
}

TEST(CFE_ES_LocateCounterRecordByID__finds_the_slot)
{
    CHECK(CFE_ES_LocateCounterRecordByID(CFE_ES_COUNTERID_C(CFE_ResourceId_FromInteger(CFE_ES_COUNTID_BASE + 4))) == &CFE_ES_Global.CounterTable[4]);
    CHECK(CFE_ES_LocateCounterRecordByID(CFE_ES_COUNTERID_C(CFE_ResourceId_FromInteger(CFE_ES_COUNTID_BASE + 8 + 1))) == &CFE_ES_Global.CounterTable[1]);
    CHECK(CFE_ES_LocateCounterRecordByID(CFE_ES_COUNTERID_C(CFE_RESOURCEID_UNDEFINED)) == NULL);
    CHECK(CFE_ES_LocateCounterRecordByID(CFE_ES_COUNTERID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + 1))) == NULL);
}

TEST(CFE_ES_TaskId_ToOSAL__keeps_type_and_serial)
{
    CHECK_INT(OS_ObjectIdToInteger(CFE_ES_TaskId_ToOSAL(CFE_ES_TASKID_C(ID(CFE_ES_TASKID_BASE, 4)))), 0x10004);
}
TEST(CFE_ES_GetTaskRecordByContext__is_the_calling_task)
{
    es_up();
    CHECK(CFE_ES_GetTaskRecordByContext() == NULL);
    as_app("A");
    CHECK(CFE_ES_GetTaskRecordByContext() == &CFE_ES_Global.TaskTable[UNIT_TASK]);
    CFE_ES_TaskRecordSetUsed(&CFE_ES_Global.TaskTable[UNIT_TASK], ID(CFE_ES_TASKID_BASE, UNIT_TASK + OS_MAX_TASKS)); /* an older task's slot */
    CHECK(CFE_ES_GetTaskRecordByContext() == NULL);
}
TEST(CFE_ES_GetAppRecordByContext__is_the_calling_application)
{
    es_up();
    CHECK(CFE_ES_GetAppRecordByContext() == NULL);
    CFE_ES_AppRecord_t *app = as_app("A");
    CHECK(CFE_ES_GetAppRecordByContext() == app);
    CFE_ES_Global.TaskTable[UNIT_TASK].AppId = CFE_ES_APPID_C(ID(CFE_ES_APPID_BASE, UNIT_APP + 32)); /* of a later application in that slot */
    CHECK(CFE_ES_GetAppRecordByContext() == NULL);
    CFE_ES_Global.TaskTable[UNIT_TASK].AppId = CFE_ES_APPID_UNDEFINED;
    CHECK(CFE_ES_GetAppRecordByContext() == NULL);
}
