/* The exception and reset log: a ring of 20 entries. */
#include "cfe/modules/es/fsw/src/cfe_es_erlog.c"
#define UNIT_RESTARTS
#include "core.h"
#include "cfe_psp_exceptionstorage_types.h"
#include "cfe_psp_exceptionstorage_api.h"

static void check_entry(int32 (*write)(uint32 type, uint32 subtype, const char *text))
{
    es_up();
    CFE_ES_ResetData_t *data = CFE_ES_Global.ResetDataPtr;
    memset(data->ERLog, @{0xA5|0x5C}@, sizeof data->ERLog);
    data->ERLogIndex = @{4|18}@, data->ERLogEntries = @{4|118}@;
    data->ResetVars.BootSource = @{3|6}@, data->ResetVars.ProcessorResetCount = @{1|2}@, data->ResetVars.MaxProcessorResetCount = @{9|7}@;
    CFE_ES_Global.DebugVars.DebugFlag = @{11|12}@;
    CFE_TIME_SysTime_t before = CFE_TIME_GetTime();
    CHECK_INT(write(CFE_PSP_RST_TYPE_PROCESSOR, CFE_PSP_RST_SUBTYPE_@{EXCEPTION|RESET_COMMAND}@, "@{it broke|as told}@"), CFE_SUCCESS);
    CFE_ES_ERLog_MetaData_t *e = &data->ERLog[@{4|18}@];
    CHECK_INT(e->BaseInfo.ResetType, CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_INT(e->BaseInfo.ResetSubtype, CFE_PSP_RST_SUBTYPE_@{EXCEPTION|RESET_COMMAND}@);
    CHECK_STR(e->BaseInfo.Description, "@{it broke|as told}@");
    CHECK_INT(e->BaseInfo.BootSource, @{3|6}@);
    CHECK_INT(e->BaseInfo.ProcessorResetCount, @{1|2}@);
    CHECK_INT(e->BaseInfo.MaxProcessorResetCount, @{9|7}@);
    CHECK_INT(e->BaseInfo.DebugVars.DebugFlag, @{11|12}@);
    CHECK(CFE_TIME_Compare(e->BaseInfo.TimeCode, before) != CFE_TIME_A_LT_B && CFE_TIME_Compare(e->BaseInfo.TimeCode, CFE_TIME_GetTime()) != CFE_TIME_A_GT_B);
    CHECK_INT(e->BaseInfo.Description[sizeof e->BaseInfo.Description - 1], 0);
    CHECK_INT(data->ERLogIndex, @{5|19}@);
    CHECK_INT(data->ERLogEntries, @{5|119}@);
}

static int32 plain(uint32 type, uint32 subtype, const char *text) { return CFE_ES_WriteToERLog(CFE_ES_LogEntryType_CORE, type, subtype, text); }
static int32 with_context(uint32 type, uint32 subtype, const char *text)
{
    return CFE_ES_WriteToERLogWithContext(CFE_ES_LogEntryType_APPLICATION, type, subtype, text, CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + @{2|3}@)), @{55|66}@);
}

TEST(CFE_ES_WriteToERLog__records_a_reset)
{
    check_entry(plain);
    CFE_ES_ERLog_MetaData_t *e = &CFE_ES_Global.ResetDataPtr->ERLog[@{4|18}@];
    CHECK_INT(e->BaseInfo.LogEntryType, CFE_ES_LogEntryType_CORE);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(e->AppID));
    CHECK_INT(e->PspContextId, 0);
}

TEST(CFE_ES_WriteToERLogWithContext__records_the_application_too)
{
    check_entry(with_context);
    CFE_ES_ERLog_MetaData_t *e = &CFE_ES_Global.ResetDataPtr->ERLog[@{4|18}@];
    CHECK_INT(e->BaseInfo.LogEntryType, CFE_ES_LogEntryType_APPLICATION);
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(e->AppID), CFE_ES_APPID_BASE + @{2|3}@);
    CHECK_INT(e->PspContextId, @{55|66}@);
}

TEST(CFE_ES_WriteToERLogWithContext__starts_again_after_the_last_entry)
{
    char text[200];
    es_up();
    CFE_ES_ResetData_t *data = CFE_ES_Global.ResetDataPtr;
    memset(text, '@{d|e}@', sizeof text);
    text[sizeof text - 1] = 0;
    data->ERLogIndex = CFE_PLATFORM_ES_ER_LOG_ENTRIES - 1;
    CHECK_INT(with_context(1, 1, text), CFE_SUCCESS);
    CHECK_INT(strlen(data->ERLog[CFE_PLATFORM_ES_ER_LOG_ENTRIES - 1].BaseInfo.Description), 79); /* cut to fit */
    CHECK_INT(data->ERLogIndex, 0);
    data->ERLogIndex = CFE_PLATFORM_ES_ER_LOG_ENTRIES + @{0|5}@; /* damaged */
    CHECK_INT(with_context(1, 1, NULL), CFE_SUCCESS);
    CHECK_STR(data->ERLog[0].BaseInfo.Description, "No Description String Given.");
    CHECK_INT(data->ERLogIndex, 1);
}

#define RESETS CFE_ES_Global.ResetDataPtr->ResetVars
static const CFE_ES_ERLog_MetaData_t *last_entry(void)
{
    return &CFE_ES_Global.ResetDataPtr->ERLog[CFE_ES_Global.ResetDataPtr->ERLogIndex - 1];
}
static uint32 divided_by_zero(pthread_t thread)
{
    CFE_PSP_Exception_LogData_t *e = CFE_PSP_Exception_GetNextContextBuffer();
    CHECK(e != NULL);
    e->sys_task_id                  = thread;
    e->context_info.si.si_signo     = SIGFPE;
    e->context_info.si.si_code      = FPE_INTDIV;
    uint32 id                       = e->context_id;
    CFE_PSP_Exception_WriteComplete();
    return id;
}

TEST(CFE_ES_RunExceptionScan__restarts_the_processor_a_few_times)
{
    core_app("UNIT");
    CHECK(!CFE_ES_RunExceptionScan(@{0|1000}@, NULL)); /* nothing happened */
    CHECK_INT(restarted, 0);
    RESETS.MaxProcessorResetCount = @{2|5}@, RESETS.ProcessorResetCount = @{1|4}@, RESETS.ES_CausedReset = false;
    uint32 id = divided_by_zero(0);
    CHECK(CFE_ES_RunExceptionScan(0, NULL));
    CHECK_INT(restarted, CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_INT(RESETS.ProcessorResetCount, @{2|5}@);
    CHECK_INT(RESETS.ES_CausedReset, true);
    CHECK_HAS(syslog_text(), "Processor Reset count not reached (@{1/2|4/5}@)");
    CHECK_INT(last_entry()->BaseInfo.LogEntryType, CFE_ES_LogEntryType_CORE);
    CHECK_INT(last_entry()->BaseInfo.ResetType, CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_INT(last_entry()->BaseInfo.ResetSubtype, CFE_PSP_RST_SUBTYPE_EXCEPTION);
    CHECK_INT(last_entry()->PspContextId, id);
    CHECK_HAS(last_entry()->BaseInfo.Description, "ivide by zero");
    CHECK(!CFE_ES_RunExceptionScan(0, NULL)); /* each is handled once */
    divided_by_zero(0);
    CHECK(CFE_ES_RunExceptionScan(0, NULL));
    CHECK_INT(restarted, CFE_PSP_RST_TYPE_POWERON);
    CHECK_HAS(syslog_text(), "Maximum Processor Reset count reached (@{2|5}@)");
    CHECK_INT(RESETS.ProcessorResetCount, @{2|5}@);
    CHECK_INT(last_entry()->BaseInfo.ResetType, CFE_PSP_RST_TYPE_POWERON);
}

static volatile pthread_t victim;
static void spin(void)
{
    victim = pthread_self();
    while (1)
        OS_TaskDelay(10);
}
static CFE_ES_AppRecord_t *failing_app(uint32 action, const char *file)
{
    core_app("UNIT");
    CFE_ES_AppRecord_t *app = start_app(spin, "@{NAV|GNC}@", CFE_ES_AppType_EXTERNAL);
    AWAIT(victim);
    app->AppState                    = CFE_ES_AppState_RUNNING;
    app->StartParams.ExceptionAction = action;
    strcpy(app->StartParams.BasicInfo.FileName, file);
    CHECK((mkdir("cf", 0700) == 0 || errno == EEXIST) && close(creat("cf/app.so", 0600)) == 0);
    divided_by_zero(victim);
    CHECK(CFE_ES_RunExceptionScan(0, NULL));
    return app;
}

TEST(CFE_ES_RunExceptionScan__restarts_only_the_application_if_it_says_so)
{
    CFE_ES_AppRecord_t *app = failing_app(CFE_ES_ExceptionAction_RESTART_APP, "/cf/app.so");
    CHECK_INT(restarted, 0);
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_SYS_RESTART);
    CHECK_INT(last_entry()->BaseInfo.LogEntryType, CFE_ES_LogEntryType_APPLICATION);
    CHECK_INT(last_entry()->BaseInfo.ResetType, CFE_ES_APP_RESTART);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(last_entry()->AppID, CFE_ES_AppRecordGetID(app)));
    CHECK_INT(RESETS.ProcessorResetCount, 0);
}
TEST(CFE_ES_RunExceptionScan__an_application_may_ask_for_a_processor_restart)
{
    CFE_ES_AppRecord_t *app = failing_app(CFE_ES_ExceptionAction_PROC_RESTART, "/cf/app.so");
    CHECK_INT(restarted, CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_APP_RUN);
    CHECK_INT(last_entry()->BaseInfo.LogEntryType, CFE_ES_LogEntryType_CORE);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(last_entry()->AppID, CFE_ES_AppRecordGetID(app)));
}
TEST(CFE_ES_RunExceptionScan__restarts_the_processor_when_the_application_cannot_be)
{
    failing_app(CFE_ES_ExceptionAction_RESTART_APP, "/cf/@{gone|absent}@.so");
    CHECK_INT(restarted, CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_STR(last_entry()->BaseInfo.Description, "App Restart Failed");
    CHECK_INT(last_entry()[-1].BaseInfo.LogEntryType, CFE_ES_LogEntryType_APPLICATION);
}

static CFE_ES_BackgroundLogDumpGlobal_t dump;

TEST(CFE_ES_BackgroundERLogFileDataGetter__gives_one_entry_at_a_time)
{
    CFE_ES_ERLog_FileEntry_t *entry;
    size_t                    size = 5;
    es_up();
    CFE_ES_ERLog_MetaData_t *log = CFE_ES_Global.ResetDataPtr->ERLog;
    strcpy(log[@{3|18}@].BaseInfo.Description, "@{it broke|as told}@");
    log[@{3|18}@].BaseInfo.ResetType = @{2|1}@;
    log[@{3|18}@].PspContextId       = divided_by_zero(pthread_self());
    memset(&dump, 0xFF, sizeof dump);
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK(!CFE_ES_BackgroundERLogFileDataGetter(&dump, @{3|18}@, (void **)&entry, &size)));
    CHECK_INT(size, sizeof *entry);
    CHECK_STR(entry->BaseInfo.Description, "@{it broke|as told}@");
    CHECK_INT(entry->BaseInfo.ResetType, @{2|1}@);
    CHECK_INT(entry->ContextSize, 0); /* the exception stored no context */
    CFE_PSP_Exception_GetBuffer(0)->context_size = @{80|120}@;
    CHECK(!CFE_ES_BackgroundERLogFileDataGetter(&dump, @{3|18}@, (void **)&entry, &size));
    CHECK_INT(entry->ContextSize, @{80|120}@);
    CHECK_INT(memcmp(&entry->Context, &CFE_PSP_Exception_GetBuffer(0)->context_info, @{80|120}@), 0);
    CHECK(CFE_ES_BackgroundERLogFileDataGetter(&dump, 19, (void **)&entry, &size)); /* the last of 20 */
    CHECK_INT(size, sizeof *entry);
    CHECK_INT(entry->ContextSize, 0);
    CHECK(CFE_ES_BackgroundERLogFileDataGetter(&dump, @{20|500}@, (void **)&entry, &size));
    CHECK(entry == NULL && size == 0);
}

TEST(CFE_ES_BackgroundERLogFileEventHandler__reports_how_it_went)
{
    core_app("UNIT");
    all_events();
    strcpy(dump.FileWrite.FileName, "/cf/@{er|log}@.dat");
    CFE_ES_BackgroundERLogFileEventHandler(&dump, CFE_FS_FileWriteEvent_COMPLETE, CFE_SUCCESS, 20, 0, @{5000|6000}@);
    CHECK_STR(event(CFE_ES_ERLOG2_EID), "/cf/@{er|log}@.dat written:Size=@{5000|6000}@");
    CFE_ES_BackgroundERLogFileEventHandler(&dump, CFE_FS_FileWriteEvent_RECORD_WRITE_ERROR, @{-3|7}@, 4, 100, 164);
    CHECK_STR(event(CFE_ES_FILEWRITE_ERR_EID), "File write,byte cnt err,file /cf/@{er|log}@.dat,request=100,actual=@{4294967293|7}@");
    CFE_ES_BackgroundERLogFileEventHandler(&dump, CFE_FS_FileWriteEvent_HEADER_WRITE_ERROR, 9, 0, 64, 0);
    CHECK_STR(event(CFE_ES_FILEWRITE_ERR_EID), "File write,byte cnt err,file /cf/@{er|log}@.dat,request=64,actual=9");
    CFE_ES_BackgroundERLogFileEventHandler(&dump, CFE_FS_FileWriteEvent_CREATE_ERROR, @{-1|-105}@, 0, 0, 0);
    CHECK_STR(event(CFE_ES_ERLOG2_ERR_EID), "Error creating file /cf/@{er|log}@.dat, RC = @{-1|-105}@");
    int sent = CFE_EVS_Global.EVS_LogPtr->Next;
    CFE_ES_BackgroundERLogFileEventHandler(&dump, CFE_FS_FileWriteEvent_UNDEFINED, 0, 0, 0, 0);
    CHECK_INT(CFE_EVS_Global.EVS_LogPtr->Next, sent);
}
