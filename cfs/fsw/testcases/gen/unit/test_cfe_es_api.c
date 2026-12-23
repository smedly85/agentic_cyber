#include "cfe/modules/es/fsw/src/cfe_es_api.c"
#define UNIT_RESTARTS
#include "core.h"

TEST(CFE_ES_ProcessAsyncEvent__wakes_the_background_task)
{
    osal_up();
    CHECK_INT(OS_BinSemCreate(&CFE_ES_Global.BackgroundTask.WorkSem, "BG", 0, 0), OS_SUCCESS);
    CHECK_INT(OS_BinSemTimedWait(CFE_ES_Global.BackgroundTask.WorkSem, 10), OS_SEM_TIMEOUT);
    for (int i = 0; i < @{1|2}@; i++)
    {
        CFE_ES_ProcessAsyncEvent();
        CHECK_INT(OS_BinSemTimedWait(CFE_ES_Global.BackgroundTask.WorkSem, 1000), OS_SUCCESS);
    }
    CHECK_INT(OS_BinSemTimedWait(CFE_ES_Global.BackgroundTask.WorkSem, 10), OS_SEM_TIMEOUT);
}

TEST(CFE_ES_WriteToSysLog__appends_a_formatted_line)
{
    es_up();
    uint32 entries = CFE_ES_Global.ResetDataPtr->SystemLogEntryNum;
    CHECK_INT(CFE_ES_WriteToSysLog("%s is %d", "@{level|rate}@", @{31|-6}@), CFE_SUCCESS);
    CHECK_INT(CFE_ES_WriteToSysLog("next\n"), CFE_SUCCESS);
    CHECK_HAS(syslog_text(), " @{level is 31|rate is -6}@\n");
    CHECK_HAS(syslog_text(), " next\n");
    CHECK_LACKS(syslog_text(), "\n\n");
    CHECK_INT(CFE_ES_Global.ResetDataPtr->SystemLogEntryNum, entries + 2);
}

TEST(CFE_ES_WriteToSysLog__prints_the_line_on_the_console)
{
    capture();
    es_up();
    CHECK_INT(CFE_ES_WriteToSysLog("@{on screen|echoed}@ %d", 5), CFE_SUCCESS);
    CHECK_HAS(captured_with("@{on screen|echoed}@"), "@{on screen|echoed}@ 5");
}

TEST(CFE_ES_WriteToSysLog__refuses_no_format)
{
    es_up();
    uint32 entries = CFE_ES_Global.ResetDataPtr->SystemLogEntryNum;
    CHECK_INT(CFE_ES_WriteToSysLog(NULL), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_Global.ResetDataPtr->SystemLogEntryNum, entries);
}

TEST(CFE_ES_WriteToSysLog__reports_a_full_log)
{
    CFE_Status_t status = CFE_SUCCESS;
    es_up();
    CFE_ES_Global.ResetDataPtr->SystemLogMode = CFE_ES_LogMode_DISCARD;
    for (int i = 0; i < 1000 && status == CFE_SUCCESS; i++)
        status = CFE_ES_WriteToSysLog("filling the log, line @{%d|%05d}@", i);
    CHECK(status == CFE_ES_ERR_SYS_LOG_TRUNCATED || status == CFE_ES_ERR_SYS_LOG_FULL);
    CHECK_INT(CFE_ES_WriteToSysLog("one more"), CFE_ES_ERR_SYS_LOG_FULL);
    CHECK_LACKS(syslog_text(), "one more");
}

/* ---- shared data lock, ids, reset type, critical data ---- */

static volatile int inside;
static void *enter(void *arg)
{
    CFE_ES_LockSharedData(__func__, __LINE__);
    inside = 1;
    CFE_ES_UnlockSharedData(__func__, __LINE__);
    return arg;
}
static void check_lock(void)
{
    pthread_t t;
    es_up();
    CFE_ES_LockSharedData("me", 1);
    pthread_create(&t, NULL, enter, NULL);
    usleep(@{30000|40000}@);
    CHECK_INT(inside, 0);
    CFE_ES_UnlockSharedData("me", 2);
    pthread_join(t, NULL);
    CHECK_INT(inside, 1);
}
TEST(CFE_ES_LockSharedData__excludes_other_threads) { check_lock(); }
TEST(CFE_ES_UnlockSharedData__lets_the_next_thread_in) { check_lock(); }

TEST(CFE_ES_LockSharedData__logs_a_failure)
{
    es_up();
    CFE_ES_Global.SharedDataMutex = OS_OBJECT_ID_UNDEFINED;
    CFE_ES_LockSharedData("@{caller|other}@", @{321|77}@);
    CHECK_HAS(syslog_text(), "SharedData Mutex Take Err");
    CHECK_HAS(syslog_text(), "Func=@{caller,Line=321|other,Line=77}@");
}
TEST(CFE_ES_UnlockSharedData__logs_a_failure)
{
    es_up();
    CFE_ES_UnlockSharedData("@{caller|other}@", @{654|88}@); /* not locked */
    CHECK_HAS(syslog_text(), "SharedData Mutex Give Err");
    CHECK_HAS(syslog_text(), "Func=@{caller,Line=654|other,Line=88}@");
    unit_after = NULL; /* which would find this a mistake */
}

TEST(CFE_ES_AppID_ToIndex__wraps_at_the_table_size)
{
    uint32 index = 999;
    CHECK_INT(CFE_ES_AppID_ToIndex(CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + @{5|31}@)), &index), CFE_SUCCESS);
    CHECK_INT(index, @{5|31}@);
    CHECK_INT(CFE_ES_AppID_ToIndex(CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + @{37|64}@)), &index), CFE_SUCCESS); /* 32 slots */
    CHECK_INT(index, @{5|0}@);
    CHECK_INT(CFE_ES_AppID_ToIndex(CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_@{LIBID|TASKID}@_BASE + 5)), &index), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ES_AppID_ToIndex(CFE_ES_APPID_UNDEFINED, &index), CFE_ES_ERR_RESOURCEID_NOT_VALID);
}

TEST(CFE_ES_TaskID_ToIndex__follows_the_osal_task)
{
    uint32 index = 999;
    CHECK_INT(CFE_ES_TaskID_ToIndex(CFE_ES_TASKID_C(CFE_ResourceId_FromInteger(CFE_ES_TASKID_BASE + @{3|9}@)), &index), CFE_SUCCESS);
    CHECK_INT(index, @{3|9}@);
    CHECK_INT(CFE_ES_TaskID_ToIndex(CFE_ES_TASKID_C(CFE_ResourceId_FromInteger(CFE_ES_TASKID_BASE + OS_MAX_TASKS + @{3|9}@)), &index), CFE_SUCCESS);
    CHECK_INT(index, @{3|9}@);
    CHECK_INT(CFE_ES_TaskID_ToIndex(CFE_ES_TASKID_UNDEFINED, &index), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ES_TaskID_ToIndex(CFE_ES_TASKID_C(CFE_ResourceId_FromInteger(CFE_ES_@{APPID|LIBID}@_BASE + 3)), &index), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ES_TaskID_ToIndex(CFE_ES_TASKID_C(CFE_ResourceId_FromInteger(CFE_ES_TASKID_BASE + 3)), NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_ES_GetResetType__gives_type_and_subtype)
{
    uint32 subtype = 99;
    es_up();
    CHECK_INT(CFE_ES_GetResetType(&subtype), CFE_PSP_RST_TYPE_POWERON);
    CHECK_INT(subtype, CFE_PSP_RST_SUBTYPE_POWER_CYCLE);
    CFE_ES_Global.ResetDataPtr->ResetVars.ResetType    = CFE_PSP_RST_TYPE_PROCESSOR;
    CFE_ES_Global.ResetDataPtr->ResetVars.ResetSubtype = CFE_PSP_RST_SUBTYPE_@{EXCEPTION|HW_WATCHDOG}@;
    CHECK_INT(CFE_ES_GetResetType(NULL), CFE_PSP_RST_TYPE_PROCESSOR);
    CFE_ES_GetResetType(&subtype);
    CHECK_INT(subtype, CFE_PSP_RST_SUBTYPE_@{EXCEPTION|HW_WATCHDOG}@);
}

static void check_critical_data(void)
{
    char               got[@{12|20}@] = { 0 };
    CFE_ES_CDSHandle_t block;
    cds_up();
    CHECK_INT(CFE_ES_RegisterCDSEx(&block, sizeof got, "A.@{one|two}@", false), CFE_SUCCESS);
    CHECK_INT(CFE_ES_CopyToCDS(block, "@{first words|second words, longer}@"), CFE_SUCCESS);
    CHECK_INT(CFE_ES_RestoreFromCDS(got, block), CFE_SUCCESS);
    CHECK_STR(got, "@{first words|second words, longer}@");
    CHECK_INT(CFE_ES_CopyToCDS(block, NULL), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_RestoreFromCDS(NULL, block), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_CopyToCDS(CFE_ES_CDS_BAD_HANDLE, got), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ES_RestoreFromCDS(got, CFE_ES_CDS_BAD_HANDLE), CFE_ES_ERR_RESOURCEID_NOT_VALID);
}
TEST(CFE_ES_CopyToCDS__keeps_the_data) { check_critical_data(); }
TEST(CFE_ES_RestoreFromCDS__gives_the_data_back) { check_critical_data(); }

TEST(CFE_ES_CalculateCRC__uses_the_algorithm_asked_for)
{
    const char *text = "@{123456789|cFS flies}@";
    CHECK_INT(CFE_ES_CalculateCRC(text, 9, 0, CFE_ES_CrcType_16_ARC), @{0xBB3D|0x7CF3}@);
    uint32 part = CFE_ES_CalculateCRC(text, @{4|1}@, 0, CFE_ES_CrcType_16_ARC);
    CHECK_INT(CFE_ES_CalculateCRC(text + @{4|1}@, @{5|8}@, part, CFE_ES_CrcType_16_ARC), @{0xBB3D|0x7CF3}@); /* in two parts */
    CHECK_INT(CFE_ES_CalculateCRC(text, 9, 77, @{CFE_ES_CrcType_NONE|200}@), 0);
    CHECK_INT(CFE_ES_CalculateCRC(NULL, 9, @{77|88}@, CFE_ES_CrcType_16_ARC), @{77|88}@);
    CHECK_INT(CFE_ES_CalculateCRC(text, 0, @{77|88}@, CFE_ES_CrcType_16_ARC), @{77|88}@);
}

TEST(CFE_ES_LibID_ToIndex__wraps_at_the_table_size)
{
    uint32 at = 99;
    CHECK_INT(CFE_ES_LibID_ToIndex(CFE_ES_LIBID_C(CFE_ResourceId_FromInteger(CFE_ES_LIBID_BASE + @{4|9}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{4|9}@);
    CHECK_INT(CFE_ES_LibID_ToIndex(CFE_ES_LIBID_C(CFE_ResourceId_FromInteger(CFE_ES_LIBID_BASE + 10 + @{9|4}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{9|4}@);
    CHECK_INT(CFE_ES_LibID_ToIndex(CFE_ES_LIBID_C(CFE_RESOURCEID_UNDEFINED), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ES_LibID_ToIndex(CFE_ES_LIBID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + 1)), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* another kind */
    CHECK_INT(CFE_ES_LibID_ToIndex(CFE_ES_LIBID_C(CFE_ResourceId_FromInteger(CFE_ES_LIBID_BASE + 1)), NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_ES_CounterID_ToIndex__wraps_at_the_table_size)
{
    uint32 at = 99;
    CHECK_INT(CFE_ES_CounterID_ToIndex(CFE_ES_COUNTERID_C(CFE_ResourceId_FromInteger(CFE_ES_COUNTID_BASE + @{3|7}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{3|7}@);
    CHECK_INT(CFE_ES_CounterID_ToIndex(CFE_ES_COUNTERID_C(CFE_ResourceId_FromInteger(CFE_ES_COUNTID_BASE + 8 + @{7|3}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{7|3}@);
    CHECK_INT(CFE_ES_CounterID_ToIndex(CFE_ES_COUNTERID_C(CFE_RESOURCEID_UNDEFINED), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ES_CounterID_ToIndex(CFE_ES_COUNTERID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + 1)), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* another kind */
    CHECK_INT(CFE_ES_CounterID_ToIndex(CFE_ES_COUNTERID_C(CFE_ResourceId_FromInteger(CFE_ES_COUNTID_BASE + 1)), NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_ES_GetAppID__is_the_calling_application)
{
    CFE_ES_AppId_t id;
    es_up();
    CHECK_INT(CFE_ES_GetAppID(&id), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* this thread belongs to none */
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(id));
    as_app("@{NAV|GNC}@");
    CHECK_INT(CFE_ES_GetAppID(&id), CFE_SUCCESS);
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(id), CFE_ES_APPID_BASE + UNIT_APP);
    CHECK_INT(CFE_ES_GetAppID(NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_ES_IncrementTaskCounter__counts_for_the_calling_task)
{
    es_up();
    CFE_ES_IncrementTaskCounter(); /* no task: nothing to count */
    as_app("A");
    for (int i = 0; i < @{3|5}@; i++)
        CFE_ES_IncrementTaskCounter();
    CHECK_INT(CFE_ES_Global.TaskTable[UNIT_TASK].ExecutionCounter, @{3|5}@);
    CHECK_INT(CFE_ES_Global.TaskTable[UNIT_TASK + 1].ExecutionCounter, 0);
}

TEST(CFE_ES_RunLoop__goes_on_until_the_application_should_stop)
{
    uint32 status = CFE_ES_RunStatus_APP_RUN;
    es_up();
    CHECK(!CFE_ES_RunLoop(&status));
    CHECK_HAS(syslog_text(), "Error getting AppID");
    CFE_ES_AppRecord_t *app = as_app("A");
    app->AppState           = CFE_ES_AppState_@{EARLY_INIT|LATE_INIT}@;
    CHECK(CFE_ES_RunLoop(&status));
    CHECK_INT(app->AppState, CFE_ES_AppState_RUNNING);
    CHECK(CFE_ES_RunLoop(NULL));
    CHECK_INT(CFE_ES_Global.TaskTable[UNIT_TASK].ExecutionCounter, 2);
    app->AppState                     = CFE_ES_AppState_WAITING;
    app->ControlReq.AppControlRequest = CFE_ES_RunStatus_SYS_@{DELETE|RESTART}@;
    CHECK(!CFE_ES_RunLoop(NULL));
    CHECK(!CFE_ES_RunLoop(&status));
    CHECK_INT(status, CFE_ES_RunStatus_SYS_@{DELETE|RESTART}@);
    CHECK_INT(app->AppState, CFE_ES_AppState_WAITING);
    app->ControlReq.AppControlRequest = CFE_ES_RunStatus_APP_RUN;
    status                            = CFE_ES_RunStatus_APP_@{EXIT|ERROR}@; /* its own wish */
    CHECK(!CFE_ES_RunLoop(&status));
    CHECK_INT(status, CFE_ES_RunStatus_APP_@{EXIT|ERROR}@);
}

static void *become(void *state)
{
    usleep(@{120000|90000}@);
    CFE_ES_Global.SystemState = (intptr_t)state;
    return NULL;
}
static uint32 state_after(uint32 type, uint32 system_state)
{
    CFE_ES_AppRecord_t *app   = as_app("A");
    app->Type                 = type;
    app->AppState             = CFE_ES_AppState_EARLY_INIT;
    CFE_ES_Global.SystemState = system_state; /* already there */
    CHECK_INT(CFE_ES_WaitForSystemState(system_state, 1000), CFE_SUCCESS);
    return app->AppState;
}

TEST(CFE_ES_WaitForSystemState__shows_how_far_the_application_is)
{
    es_up();
    CHECK_INT(CFE_ES_WaitForSystemState(CFE_ES_SystemState_EARLY_INIT, 0), CFE_SUCCESS); /* outside any application */
    CHECK_INT(state_after(CFE_ES_AppType_CORE, CFE_ES_SystemState_CORE_STARTUP), CFE_ES_AppState_EARLY_INIT);
    CHECK_INT(state_after(CFE_ES_AppType_CORE, CFE_ES_SystemState_@{CORE_READY|OPERATIONAL}@), CFE_ES_AppState_RUNNING);
    CHECK_INT(state_after(CFE_ES_AppType_EXTERNAL, CFE_ES_SystemState_CORE_READY), CFE_ES_AppState_EARLY_INIT);
    CHECK_INT(state_after(CFE_ES_AppType_EXTERNAL, CFE_ES_SystemState_APPS_INIT), CFE_ES_AppState_LATE_INIT);
    CHECK_INT(state_after(CFE_ES_AppType_EXTERNAL, CFE_ES_SystemState_OPERATIONAL), CFE_ES_AppState_RUNNING);
    CHECK_INT(CFE_ES_WaitForSystemState(CFE_ES_SystemState_CORE_READY, 1000), CFE_SUCCESS);
    CHECK_INT(CFE_ES_Global.AppTable[UNIT_APP].AppState, CFE_ES_AppState_RUNNING); /* never back */
    CHECK_INT(state_after(CFE_ES_AppType_EXTERNAL, CFE_ES_SystemState_SHUTDOWN), CFE_ES_AppState_STOPPED);
}

TEST(CFE_ES_WaitForSystemState__waits_for_the_state_or_the_time)
{
    pthread_t t;
    es_up();
    double start = unit_seconds();
    CHECK_INT(CFE_ES_WaitForSystemState(CFE_ES_SystemState_CORE_READY, @{130|70}@), CFE_ES_OPERATION_TIMED_OUT);
    CHECK(unit_seconds() - start > @{0.125|0.065}@ && unit_seconds() - start < 3);
    CHECK_INT(CFE_ES_WaitForSystemState(CFE_ES_SystemState_CORE_READY, 0), CFE_ES_OPERATION_TIMED_OUT);
    pthread_create(&t, NULL, become, (void *)CFE_ES_SystemState_@{CORE_READY|APPS_INIT}@);
    start = unit_seconds();
    CHECK_INT(CFE_ES_WaitForSystemState(CFE_ES_SystemState_CORE_READY, 20000), CFE_SUCCESS);
    CHECK(unit_seconds() - start > 0.05 && unit_seconds() - start < 10);
    pthread_join(t, NULL);
}

TEST(CFE_ES_WaitForStartupSync__waits_until_all_is_operational)
{
    pthread_t t;
    es_up();
    CFE_ES_AppRecord_t *app   = as_app("A");
    app->AppState             = CFE_ES_AppState_EARLY_INIT;
    CFE_ES_Global.SystemState = CFE_ES_SystemState_APPS_INIT;
    double start              = unit_seconds();
    CFE_ES_WaitForStartupSync(@{110|60}@);
    CHECK(unit_seconds() - start > @{0.105|0.055}@);
    CHECK_INT(app->AppState, CFE_ES_AppState_RUNNING);
    pthread_create(&t, NULL, become, (void *)CFE_ES_SystemState_OPERATIONAL);
    CFE_ES_WaitForStartupSync(20000);
    CHECK_INT(CFE_ES_Global.SystemState, CFE_ES_SystemState_OPERATIONAL);
    pthread_join(t, NULL);
}

static volatile uint32 exit_status;
static volatile int    came_back;
static void            exits(void)
{
    CFE_ES_ExitApp(exit_status);
    came_back = 1;
}

TEST(CFE_ES_ExitApp__stops_an_application_until_es_removes_it)
{
    es_up();
    exit_status             = CFE_ES_RunStatus_APP_@{EXIT|ERROR}@;
    CFE_ES_AppRecord_t *app = start_app(exits, "@{NAV|GNC}@", CFE_ES_AppType_EXTERNAL);
    AWAIT(app->AppState == CFE_ES_AppState_STOPPED);
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_APP_@{EXIT|ERROR}@);
    CHECK_HAS(syslog_text(), "Application @{NAV|GNC}@ called CFE_ES_ExitApp");
    usleep(600000);
    CHECK_INT(came_back, 0);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 1);
}
TEST(CFE_ES_ExitApp__takes_a_bad_status_for_an_error)
{
    es_up();
    exit_status             = @{CFE_ES_RunStatus_UNDEFINED|CFE_ES_RunStatus_MAX}@;
    CFE_ES_AppRecord_t *app = start_app(exits, "A", CFE_ES_AppType_EXTERNAL);
    AWAIT(app->AppState == CFE_ES_AppState_STOPPED);
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_APP_ERROR);
    CHECK_HAS(syslog_text(), "invalid status (@{0|10}@)");
}
TEST(CFE_ES_ExitApp__a_request_already_made_stands)
{
    es_up();
    exit_status             = CFE_ES_RunStatus_APP_EXIT;
    CFE_ES_AppRecord_t *app = start_app(exits, "A", CFE_ES_AppType_EXTERNAL);
    app->ControlReq.AppControlRequest = CFE_ES_RunStatus_SYS_@{RESTART|DELETE}@;
    AWAIT(app->AppState == CFE_ES_AppState_STOPPED);
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_SYS_@{RESTART|DELETE}@);
}
TEST(CFE_ES_ExitApp__a_core_service_cannot_leave)
{
    es_up();
    CFE_ES_ExitApp(CFE_ES_RunStatus_APP_EXIT); /* outside any application */
    CHECK_LACKS(syslog_text(), "ExitApp");
    as_app("@{CFE_SB|CFE_TBL}@")->Type = CFE_ES_AppType_CORE;
    CFE_ES_ExitApp(CFE_ES_RunStatus_APP_@{EXIT|ERROR}@);
    CHECK_HAS(syslog_text(), "Cannot Exit CORE Application @{CFE_SB|CFE_TBL}@");
    CHECK_INT(restarted, 0);
}
TEST(CFE_ES_ExitApp__a_core_service_that_failed_ends_its_task)
{
    es_up();
    exit_status = CFE_ES_RunStatus_CORE_APP_RUNTIME_ERROR;
    start_app(exits, "@{CFE_SB|CFE_TBL}@", CFE_ES_AppType_CORE);
    AWAIT(strstr(syslog_text(), "CORE Application @{CFE_SB|CFE_TBL}@ Had a Runtime Error."));
    AWAIT(objects(OS_OBJECT_TYPE_OS_TASK) == 0);
    CHECK_INT(came_back, 0);
    CHECK_INT(restarted, 0);
}
TEST(CFE_ES_ExitApp__a_core_service_that_cannot_start_restarts_the_processor)
{
    es_up();
    as_app("@{CFE_SB|CFE_TBL}@")->Type = CFE_ES_AppType_CORE;
    CFE_ES_ExitApp(CFE_ES_RunStatus_CORE_APP_INIT_ERROR);
    CHECK_INT(restarted, CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_HAS(syslog_text(), "CORE Application @{CFE_SB|CFE_TBL}@ Had an Init Error.");
}

/* ---- child tasks and information ---- */
static CFE_ES_TaskId_t child, grandchild;
static volatile int32  child_status = 1;
static void            child_main(void)
{
    child_status = CFE_ES_CreateChildTask(&grandchild, "GRAND", child_main, CFE_ES_TASK_STACK_ALLOCATE, 16384, 100, 0);
    while (1)
        OS_TaskDelay(10);
}
static int32 make_child(CFE_ES_TaskId_t *id, const char *name, CFE_ES_ChildTaskMainFuncPtr_t function)
{
    return CFE_ES_CreateChildTask(id, name, function, CFE_ES_TASK_STACK_ALLOCATE, @{16384|32768}@, @{120|77}@, 0);
}

TEST(CFE_ES_CreateChildTask__starts_a_task_of_the_application)
{
    core_app("@{NAV|GNC}@");
    unsigned tasks = CFE_ES_Global.RegisteredTasks;
    CHECK_INT(make_child(&child, "@{NAV_CHILD|GNC_2}@", child_main), CFE_SUCCESS);
    AWAIT(child_status != 1);
    CHECK_INT(child_status, CFE_ES_ERR_CHILD_TASK_CREATE); /* a child may not have children */
    CHECK_HAS(syslog_text(), "Cannot call from a Child Task (for Task 'GRAND')");
    CFE_ES_TaskRecord_t *task = CFE_ES_LocateTaskRecordByID(child);
    CHECK(CFE_ES_TaskRecordIsMatch(task, child));
    CHECK_STR(task->TaskName, "@{NAV_CHILD|GNC_2}@");
    CHECK_INT(task->StartParams.Priority, @{120|77}@);
    CHECK_INT(task->StartParams.StackSize, @{16384|32768}@);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(task->AppId, CFE_ES_AppRecordGetID(&CFE_ES_Global.AppTable[UNIT_APP])));
    CHECK_INT(CFE_ES_Global.RegisteredTasks, tasks + 1);
}

TEST(CFE_ES_CreateChildTask__refuses_missing_arguments_and_strangers)
{
    es_up();
    CHECK_INT(make_child(NULL, NULL, child_main), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(make_child(NULL, "@{NAV_CHILD|GNC_2}@", child_main), CFE_ES_BAD_ARGUMENT);
    CHECK_HAS(syslog_text(), "NULL for Task '@{NAV_CHILD|GNC_2}@'");
    CHECK_INT(make_child(&child, NULL, child_main), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(make_child(&child, "x", NULL), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(make_child(&child, "x", child_main), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* not an application */
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 0);
}

TEST(CFE_ES_GetTaskID__is_the_calling_task)
{
    CFE_ES_TaskId_t id;
    es_up();
    CHECK_INT(CFE_ES_GetTaskID(NULL), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_GetTaskID(&id), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(id));
    CFE_ES_AppRecord_t *app = as_app("@{A|B}@");
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_INT(CFE_ES_GetTaskID(&id), CFE_SUCCESS));
    CHECK(CFE_RESOURCEID_TEST_EQUAL(id, app->MainTaskId));
}

#define APPID(n) CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + (n)))
#define LIBID(n) CFE_ES_LIBID_C(CFE_ResourceId_FromInteger(CFE_ES_LIBID_BASE + (n)))
static CFE_ES_AppRecord_t *app_at(int at, const char *name)
{
    CFE_ES_AppRecord_t *app = app_in(at, CFE_ES_AppState_RUNNING);
    app->Type               = CFE_ES_AppType_EXTERNAL;
    strcpy(app->AppName, name);
    return app;
}
static CFE_ES_LibRecord_t *lib_at(int at, const char *name)
{
    CFE_ES_LibRecord_t *lib = &CFE_ES_Global.LibTable[at];
    CFE_ES_LibRecordSetUsed(lib, CFE_ResourceId_FromInteger(CFE_ES_LIBID_BASE + at));
    strcpy(lib->LibName, name);
    return lib;
}

TEST(CFE_ES_GetAppIDByName__finds_the_application)
{
    CFE_ES_AppId_t id;
    es_up();
    app_at(@{3|7}@, "@{NAV|GNC}@"), app_at(9, "OTHER"), lib_at(2, "LIB");
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_INT(CFE_ES_GetAppIDByName(&id, "@{NAV|GNC}@"), CFE_SUCCESS));
    CHECK(CFE_RESOURCEID_TEST_EQUAL(id, APPID(@{3|7}@)));
    CHECK_INT(CFE_ES_GetAppIDByName(&id, "@{LIB|nav}@"), CFE_ES_ERR_NAME_NOT_FOUND);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(id));
    CHECK_INT(CFE_ES_GetAppIDByName(NULL, "OTHER"), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_GetAppIDByName(&id, NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_ES_GetLibIDByName__finds_the_library)
{
    CFE_ES_LibId_t id;
    es_up();
    lib_at(@{3|7}@, "@{MATH|CRC}@"), lib_at(1, "OTHER"), app_at(2, "APP");
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_INT(CFE_ES_GetLibIDByName(&id, "@{MATH|CRC}@"), CFE_SUCCESS));
    CHECK(CFE_RESOURCEID_TEST_EQUAL(id, LIBID(@{3|7}@)));
    CHECK_INT(CFE_ES_GetLibIDByName(&id, "@{APP|math}@"), CFE_ES_ERR_NAME_NOT_FOUND);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(id));
    CHECK_INT(CFE_ES_GetLibIDByName(NULL, "OTHER"), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_GetLibIDByName(&id, NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_ES_GetAppName__copies_what_fits)
{
    char name[8] = "zzzzzzz";
    es_up();
    app_at(@{3|7}@, "@{NAVIGATE|GUIDANCE}@");
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_INT(CFE_ES_GetAppName(name, APPID(@{3|7}@), 5), CFE_SUCCESS));
    CHECK_STR(name, "@{NAVI|GUID}@");
    CHECK_INT(name[5], 'z');
    CHECK_INT(CFE_ES_GetAppName(name, APPID(@{4|3}@), 5), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_STR(name, "");
    CHECK_INT(CFE_ES_GetAppName(name, APPID(@{3|7}@), 0), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_GetAppName(NULL, APPID(@{3|7}@), 5), CFE_ES_BAD_ARGUMENT);
}

static void check_app_info(const CFE_ES_AppInfo_t *info)
{
    CHECK_INT(CFE_ResourceId_ToInteger(info->ResourceId), CFE_ES_APPID_BASE + @{3|7}@);
    CHECK_INT(info->Type, CFE_ES_AppType_EXTERNAL);
    CHECK_STR(info->Name, "@{NAV|GNC}@");
    CHECK_STR(info->EntryPoint, "@{NAV_Main|GNC_Main}@");
    CHECK_STR(info->FileName, "/cf/@{nav|gnc}@.so");
    CHECK_INT(info->ExceptionAction, CFE_ES_ExceptionAction_@{PROC_RESTART|RESTART_APP}@);
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(info->MainTaskId), CFE_ES_TASKID_BASE + 5);
    CHECK_STR(info->MainTaskName, "@{NAV|GNC}@_T");
    CHECK_INT(info->ExecutionCounter, @{55|66}@);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(info->StackSize), @{4096|8192}@);
    CHECK_INT(info->Priority, @{44|33}@);
    CHECK_INT(info->NumOfChildTasks, @{2|1}@);
    CHECK_INT(info->AddressesAreValid, 0);
}
static void app_with_tasks(void)
{
    es_up();
    CFE_ES_AppRecord_t *app = app_at(@{3|7}@, "@{NAV|GNC}@");
    strcpy(app->StartParams.BasicInfo.InitSymbolName, "@{NAV_Main|GNC_Main}@");
    strcpy(app->StartParams.BasicInfo.FileName, "/cf/@{nav|gnc}@.so");
    app->StartParams.ExceptionAction = CFE_ES_ExceptionAction_@{PROC_RESTART|RESTART_APP}@;
    for (int i = 4; i < @{7|6}@; i++) /* a child before the main task */
    {
        CFE_ES_TaskRecord_t *task = &CFE_ES_Global.TaskTable[i];
        CFE_ES_TaskRecordSetUsed(task, CFE_ResourceId_FromInteger(CFE_ES_TASKID_BASE + i));
        task->AppId = APPID(@{3|7}@);
        sprintf(task->TaskName, "child%d", i);
    }
    CFE_ES_TaskRecord_t *task = &CFE_ES_Global.TaskTable[5];
    app->MainTaskId           = CFE_ES_TaskRecordGetID(task);
    strcpy(task->TaskName, "@{NAV|GNC}@_T");
    task->ExecutionCounter      = @{55|66}@;
    task->StartParams.StackSize = @{4096|8192}@;
    task->StartParams.Priority  = @{44|33}@;
    CFE_ES_TaskRecordSetUsed(&CFE_ES_Global.TaskTable[9], CFE_ResourceId_FromInteger(CFE_ES_TASKID_BASE + 9)); /* of another one */
    CFE_ES_Global.TaskTable[9].AppId = APPID(1);
}

TEST(CFE_ES_GetAppInfo__describes_the_application_and_its_tasks)
{
    CFE_ES_AppInfo_t info;
    app_with_tasks();
    memset(&info, @{0xA5|0x5C}@, sizeof info);
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_INT(CFE_ES_GetAppInfo(&info, APPID(@{3|7}@)), CFE_SUCCESS));
    check_app_info(&info);
    CHECK_INT(CFE_ES_GetAppInfo(&info, APPID(@{8|2}@)), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_HAS(syslog_text(), "App ID not active");
    CHECK_INT(CFE_ES_GetAppInfo(NULL, APPID(@{3|7}@)), CFE_ES_BAD_ARGUMENT);
}

static CFE_ES_AppInfo_t lib_info;
static void             check_lib_info(int32 (*get)(int at))
{
    es_up();
    CFE_ES_LibRecord_t *lib = lib_at(@{3|7}@, "@{MATH|CRC}@");
    strcpy(lib->LoadParams.InitSymbolName, "@{MATH|CRC}@_Init");
    strcpy(lib->LoadParams.FileName, "/cf/@{math|crc}@.so");
    lib->LoadStatus.InitSymbolAddress = @{0x4000|0x5000}@;
    memset(&lib_info, @{0xA5|0x5C}@, sizeof lib_info);
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_INT(get(@{3|7}@), CFE_SUCCESS));
    CHECK_INT(CFE_ResourceId_ToInteger(lib_info.ResourceId), CFE_ES_LIBID_BASE + @{3|7}@);
    CHECK_INT(lib_info.Type, CFE_ES_AppType_LIBRARY);
    CHECK_STR(lib_info.Name, "@{MATH|CRC}@");
    CHECK_STR(lib_info.EntryPoint, "@{MATH|CRC}@_Init");
    CHECK_STR(lib_info.FileName, "/cf/@{math|crc}@.so");
    CHECK_INT(lib_info.StartAddress, @{0x4000|0x5000}@);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(lib_info.MainTaskId));
    CHECK_INT(get(@{4|3}@), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_HAS(syslog_text(), "Lib ID not active");
}
static int32 lib_directly(int at) { return CFE_ES_GetLibInfo(&lib_info, LIBID(at)); }
static int32 lib_as_module(int at) { return CFE_ES_GetModuleInfo(&lib_info, CFE_RESOURCEID_UNWRAP(LIBID(at))); }
TEST(CFE_ES_GetLibInfo__describes_the_library)
{
    check_lib_info(lib_directly);
    CHECK_INT(CFE_ES_GetLibInfo(NULL, LIBID(1)), CFE_ES_BAD_ARGUMENT);
}
TEST(CFE_ES_GetModuleInfo__describes_a_library) { check_lib_info(lib_as_module); }
TEST(CFE_ES_GetModuleInfo__describes_an_application_and_nothing_else)
{
    CFE_ES_AppInfo_t info;
    app_with_tasks();
    CHECK_INT(CFE_ES_GetModuleInfo(&info, CFE_RESOURCEID_UNWRAP(APPID(@{3|7}@))), CFE_SUCCESS);
    check_app_info(&info);
    CHECK_INT(CFE_ES_GetModuleInfo(&info, CFE_ResourceId_FromInteger(CFE_ES_@{TASKID|COUNTID}@_BASE + 5)), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ES_GetModuleInfo(&info, CFE_RESOURCEID_UNDEFINED), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_HAS(syslog_text(), "Resource ID not valid");
}

TEST(CFE_ES_GetTaskInfo__describes_the_task)
{
#define TASKID(n) CFE_ES_TASKID_C(CFE_ResourceId_FromInteger(CFE_ES_TASKID_BASE + (n)))
    CFE_ES_TaskInfo_t info;
    app_with_tasks();
    memset(&info, @{0xA5|0x5C}@, sizeof info);
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_INT(CFE_ES_GetTaskInfo(&info, TASKID(5)), CFE_SUCCESS));
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(info.TaskId), CFE_ES_TASKID_BASE + 5);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(info.AppId, APPID(@{3|7}@)));
    CHECK_STR(info.TaskName, "@{NAV|GNC}@_T");
    CHECK_STR(info.AppName, "@{NAV|GNC}@");
    CHECK_INT(info.ExecutionCounter, @{55|66}@);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(info.StackSize), @{4096|8192}@);
    CHECK_INT(info.Priority, @{44|33}@);
    CHECK_INT(CFE_ES_GetTaskInfo(&info, TASKID(9)), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* its application is gone */
    CHECK_INT(CFE_ES_GetTaskInfo(&info, TASKID(@{20|12}@)), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_HAS(syslog_text(), "Task ID Not Active");
    CHECK_INT(CFE_ES_GetTaskInfo(NULL, TASKID(5)), CFE_ES_BAD_ARGUMENT);
}

/* ---- requests to applications ---- */
static int32 reload_it(CFE_ES_AppId_t id) { return CFE_ES_ReloadApp(id, "/cf/new.so"); }
static void  check_request(int32 (*ask)(CFE_ES_AppId_t), uint32 request, const char *what)
{
    es_up();
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
    CHECK(close(creat("cf/app.so", 0600)) == 0 && close(creat("cf/new.so", 0600)) == 0);
    CFE_ES_AppRecord_t *app = app_at(@{3|7}@, "@{NAV|GNC}@");
    app->ControlReq.AppControlRequest = CFE_ES_RunStatus_APP_RUN;
    strcpy(app->StartParams.BasicInfo.FileName, "/cf/app.so");
    app->AppState = CFE_ES_AppState_@{WAITING|LATE_INIT}@;
    CHECK_INT(ask(APPID(@{3|7}@)), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* only a running one */
    CHECK_HAS(syslog_text(), "It is not running");
    app->AppState = CFE_ES_AppState_RUNNING, app->Type = CFE_ES_AppType_CORE;
    CHECK_INT(ask(APPID(@{3|7}@)), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* no core service */
    CHECK_INT(ask(APPID(@{4|3}@)), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_APP_RUN);
    app->Type = CFE_ES_AppType_EXTERNAL;
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_INT(ask(APPID(@{3|7}@)), CFE_SUCCESS));
    CHECK_INT(app->ControlReq.AppControlRequest, request); /* ES carries it out later */
    CHECK_INT(app->AppState, CFE_ES_AppState_RUNNING);
    CHECK_HAS(syslog_text(), what);
}
TEST(CFE_ES_DeleteApp__asks_a_running_application_to_stop) { check_request(CFE_ES_DeleteApp, CFE_ES_RunStatus_SYS_DELETE, "Delete Application @{NAV|GNC}@ Initiated"); }
TEST(CFE_ES_RestartApp__asks_a_running_application_to_restart)
{
    check_request(CFE_ES_RestartApp, CFE_ES_RunStatus_SYS_RESTART, "Restart Application @{NAV|GNC}@ Initiated");
    CFE_ES_AppRecord_t *app = &CFE_ES_Global.AppTable[@{3|7}@];
    app->ControlReq.AppControlRequest = CFE_ES_RunStatus_APP_RUN;
    strcpy(app->StartParams.BasicInfo.FileName, "/cf/@{gone|lost}@.so");
    CHECK_INT(CFE_ES_RestartApp(APPID(@{3|7}@)), CFE_ES_FILE_IO_ERR);
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_APP_RUN); /* it goes on */
    CHECK_HAS(syslog_text(), "/cf/@{gone|lost}@.so does not exist");
}
TEST(CFE_ES_ReloadApp__asks_a_running_application_to_reload)
{
    check_request(reload_it, CFE_ES_RunStatus_SYS_RELOAD, "Reload Application @{NAV|GNC}@ Initiated. New filename = /cf/new.so");
    CFE_ES_AppRecord_t *app = &CFE_ES_Global.AppTable[@{3|7}@];
    CHECK_STR(app->StartParams.BasicInfo.FileName, "/cf/new.so");
    app->ControlReq.AppControlRequest = CFE_ES_RunStatus_APP_RUN;
    CHECK_INT(CFE_ES_ReloadApp(APPID(@{3|7}@), "/cf/@{gone|lost}@.so"), CFE_ES_FILE_IO_ERR);
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_APP_RUN);
    CHECK_STR(app->StartParams.BasicInfo.FileName, "/cf/new.so");
    CHECK_INT(CFE_ES_ReloadApp(APPID(@{3|7}@), NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_ES_ResetCFE__restarts_the_processor_a_few_times_then_all)
{
    es_up();
    CFE_ES_ResetData_t *data = CFE_ES_Global.ResetDataPtr;
    data->ResetVars.MaxProcessorResetCount = @{2|3}@, data->ResetVars.ProcessorResetCount = @{1|2}@;
    data->ResetVars.ES_CausedReset = false;
    CHECK_INT(CFE_ES_ResetCFE(CFE_PSP_RST_TYPE_PROCESSOR), CFE_ES_NOT_IMPLEMENTED); /* it should not come back */
    CHECK_INT(restarted, CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK(data->ResetVars.ES_CausedReset);
    CHECK_INT(data->ResetVars.ProcessorResetCount, @{2|3}@);
    CHECK_INT(data->ERLog[data->ERLogIndex - 1].BaseInfo.ResetType, CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_INT(data->ERLog[data->ERLogIndex - 1].BaseInfo.ResetSubtype, CFE_PSP_RST_SUBTYPE_RESET_COMMAND);
    CHECK_HAS(syslog_text(), "PROCESSOR RESET called from CFE_ES_ResetCFE (Commanded)");
    CHECK_INT(CFE_ES_ResetCFE(CFE_PSP_RST_TYPE_PROCESSOR), CFE_ES_NOT_IMPLEMENTED);
    CHECK_INT(restarted, CFE_PSP_RST_TYPE_POWERON);
    CHECK_INT(data->ERLog[data->ERLogIndex - 1].BaseInfo.ResetType, CFE_PSP_RST_TYPE_POWERON);
    CHECK_HAS(syslog_text(), "POWER ON RESET due to max proc resets (Commanded)");
}

TEST(CFE_ES_ResetCFE__a_power_on_reset_is_done_at_once)
{
    es_up();
    unsigned entries = CFE_ES_Global.ResetDataPtr->ERLogEntries;
    CHECK_INT(CFE_ES_ResetCFE(@{0|99}@), CFE_ES_BAD_ARGUMENT);
    CHECK_HAS(syslog_text(), "Invalid Reset Type: @{0|99}@");
    CHECK_INT(restarted, 0);
    CHECK_INT(CFE_ES_ResetCFE(CFE_PSP_RST_TYPE_POWERON), CFE_ES_NOT_IMPLEMENTED);
    CHECK_INT(restarted, CFE_PSP_RST_TYPE_POWERON);
    CHECK_INT(CFE_ES_Global.ResetDataPtr->ERLogEntries, entries + 1);
    CHECK_HAS(syslog_text(), "POWERON RESET called from CFE_ES_ResetCFE (Commanded)");
}
