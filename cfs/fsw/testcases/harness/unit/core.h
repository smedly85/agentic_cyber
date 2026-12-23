/* es.h plus the rest of the cFE core: every service is initialized, but none of its tasks runs, so a
   test calls the tasks' functions itself or starts the one it is about. */
#ifndef FSW_UNIT_CORE_H
#define FSW_UNIT_CORE_H

#include "es.h"
#include "cfe.h"
#include "cfe_msgids.h"
#include "target_config.h"
#include "cfe/modules/evs/fsw/src/cfe_evs_module_all.h"

void CFE_PSP_ModuleInit(void);
void CFE_TBL_InitData(void);

#define AWAIT(cond)                                                          \
    do { for (int i_ = 0; i_ < 5000 && !(cond); i_++) usleep(1000);          \
         if (!(cond)) UNIT_FAIL("did not happen: %s", #cond); } while (0)

/* ES, the configuration and every service, as at the end of start-up. */
static void core_up(void)
{
    capture();
    es_up();
    CFE_PSP_ModuleInit();
    CFE_ES_SetupPerfVariables(CFE_PSP_RST_TYPE_POWERON);
    CHECK_INT(OS_MutSemCreate(&CFE_ES_Global.PerfDataMutex, "ES_PERF_MUTEX", 0), OS_SUCCESS);
    for (int i = 0; GLOBAL_CONFIGDATA.CoreObjectTable[i]; i++)
        if (GLOBAL_CONFIGDATA.CoreObjectTable[i]->EarlyInit)
            CHECK_INT(GLOBAL_CONFIGDATA.CoreObjectTable[i]->EarlyInit(), CFE_SUCCESS);
    CFE_TBL_InitData();
    CFE_ES_Global.SystemState = CFE_ES_SystemState_OPERATIONAL;
}

/* Make the test's own thread the main task of an application, NAME, that may send events. */
enum { UNIT_APP = 20, UNIT_TASK = 60 };
static CFE_ES_AppRecord_t *as_app(const char *name)
{
    int32 OS_TaskRegister_Impl(osal_id_t);
    osal_id_t            os   = OS_ObjectIdFromInteger(0x10000 + UNIT_TASK);
    CFE_ES_AppRecord_t  *app  = app_in(UNIT_APP, CFE_ES_AppState_RUNNING);
    CFE_ES_TaskRecord_t *task = &CFE_ES_Global.TaskTable[UNIT_TASK];
    CHECK_INT(OS_TaskRegister_Impl(os), OS_SUCCESS);
    strcpy(app->AppName, name);
    app->Type                         = CFE_ES_AppType_EXTERNAL;
    app->ControlReq.AppControlRequest = CFE_ES_RunStatus_APP_RUN;
    app->MainTaskId                   = CFE_ES_TaskId_FromOSAL(os);
    task->AppId                       = CFE_ES_AppRecordGetID(app);
    CFE_ES_TaskRecordSetUsed(task, CFE_RESOURCEID_UNWRAP(app->MainTaskId));
    return app;
}
static CFE_ES_AppRecord_t *core_app(const char *name)
{
    core_up();
    CFE_ES_AppRecord_t *app = as_app(name);
    CHECK_INT(CFE_EVS_Register(NULL, 0, CFE_EVS_EventFilter_BINARY), CFE_SUCCESS);
    return app;
}

/* The text of the latest event ID in the event log, or "" if there is none. */
static const char *event(int id)
{
    CFE_EVS_Log_t *log = CFE_EVS_Global.EVS_LogPtr;
    for (int i = log->Next - 1; i >= 0; i--)
        if (log->LogEntry[i].Payload.PacketID.EventID == id)
            return log->LogEntry[i].Payload.Message;
    return "";
}

/* A command: message id, function code and total size. */
static CFE_SB_Buffer_t *command(uint32 mid, int code, size_t size)
{
    static union { CFE_SB_Buffer_t buffer; char bytes[2048]; } m;
    memset(&m, 0, sizeof m);
    CHECK_INT(CFE_MSG_Init(&m.buffer.Msg, CFE_SB_ValueToMsgId(mid), size), CFE_SUCCESS);
    CFE_MSG_SetFcnCode(&m.buffer.Msg, code);
    return &m.buffer;
}
static void send_command(uint32 mid, int code, size_t size)
{
    CHECK_INT(CFE_SB_TransmitMsg(&command(mid, code, size)->Msg, true), CFE_SUCCESS);
}

/* Let all of the test's events through; at first debug events are off, and many in a short time are cut. */
static void all_events(void)
{
    CFE_EVS_Global.EVS_EventBurstMax = 0;
    memset(CFE_EVS_Global.AppData[UNIT_APP].EventTypesActive, 1, sizeof CFE_EVS_Global.AppData[UNIT_APP].EventTypesActive);
}

/* A file may not grow beyond SIZE bytes; 0 lifts the limit, which a test must do before it ends. */
static void file_limit(rlim_t size)
{
    struct rlimit limit = { size ? size : RLIM_INFINITY, RLIM_INFINITY };
    signal(SIGXFSZ, SIG_IGN);
    CHECK_INT(setrlimit(RLIMIT_FSIZE, &limit), 0);
}

/* A test file that is about a service's commands defines COUNTS, the structure with its two command
   counters. CALL must count one command as done or refused and say so in event ID, with TEXT in it. */
#ifdef COUNTS
#define CHECK_ANSWER(call, good, bad, id, text)                              \
    do { EVS_ClearLog();                                                     \
         unsigned done_ = COUNTS.CommandCounter + (good), not_ = COUNTS.CommandErrorCounter + (bad); \
         call;                                                               \
         CHECK_INT(COUNTS.CommandCounter, done_);                            \
         CHECK_INT(COUNTS.CommandErrorCounter, not_);                        \
         if (id) { CHECK(*event(id)); CHECK_HAS(event(id), text); } } while (0)
#define CHECK_DONE(call, id, text) CHECK_ANSWER(CHECK_INT(call, CFE_SUCCESS), 1, 0, id, text)
#define CHECK_REFUSED(call, id, text) CHECK_ANSWER(CHECK_INT(call, CFE_SUCCESS), 0, 1, id, text)

/* PROCESS, a service's ground command function, must check each command's length, with event LENGTH if
   it is wrong, and call the function of its code, which with an empty payload sends the event given,
   with TEXT if there is one (0: counts the command as done). */
struct dispatched { int code; size_t size; int event; const char *text; };
static void check_dispatch(void (*process)(const CFE_SB_Buffer_t *), uint32 mid, const struct dispatched *d, int length)
{
    all_events();
    for (; d->size; d++)
    {
        CHECK_ANSWER(process(command(mid, d->code, d->size + 1)), 0, 1, length, "");
        CHECK_INT(CFE_EVS_Global.EVS_LogPtr->Next, 1); /* and nothing else */
        CHECK_ANSWER(process(command(mid, d->code, d->size - 1)), 0, 1, length, "");
        EVS_ClearLog();
        unsigned done = COUNTS.CommandCounter;
        process(command(mid, d->code, d->size));
        CHECK_STR(event(length), "");
        if (d->event ? !*event(d->event) : COUNTS.CommandCounter != done + 1)
            UNIT_FAIL("command %d did not do its work", d->code);
        if (d->text)
            CHECK_HAS(event(d->event), d->text);
    }
}
#endif

/* Subscribe the test to a message; the next one that arrived, or NULL. */
static CFE_SB_PipeId_t unit_pipe;
static void hear(uint32 mid)
{
    if (!CFE_RESOURCEID_TEST_DEFINED(unit_pipe))
        CHECK_INT(CFE_SB_CreatePipe(&unit_pipe, 10, "UNIT"), CFE_SUCCESS);
    CHECK_INT(CFE_SB_Subscribe(CFE_SB_ValueToMsgId(mid), unit_pipe), CFE_SUCCESS);
}
static const void *heard(uint32 mid)
{
    CFE_SB_Buffer_t *got = NULL;
    CFE_SB_MsgId_t   id;
    if (CFE_SB_ReceiveBuffer(&got, unit_pipe, CFE_SB_POLL) != CFE_SUCCESS)
        return NULL;
    CFE_MSG_GetMsgId(&got->Msg, &id);
    CHECK_INT(CFE_SB_MsgIdToValue(id), mid);
    return got;
}

/* A table file as elf2cfetbl makes them: the two headers have their integers in big-endian order. */
static void table_file(const char *path, const char *table, const void *data, uint32 size)
{
    CFE_FS_Header_t    file;
    CFE_TBL_File_Hdr_t header = { .NumBytes = __builtin_bswap32(size) };
    osal_id_t          fd;
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
    strcpy(header.TableName, table);
    CFE_FS_InitHeader(&file, "unit test", CFE_FS_SubType_TBL_IMG);
    CHECK_INT(OS_OpenCreate(&fd, path, OS_FILE_FLAG_CREATE | OS_FILE_FLAG_TRUNCATE, OS_WRITE_ONLY), OS_SUCCESS);
    CHECK_INT(CFE_FS_WriteHeader(fd, &file), sizeof file);
    CHECK_INT(OS_write(fd, &header, sizeof header), sizeof header);
    CHECK_INT(OS_write(fd, data, size), size);
    CHECK_INT(OS_close(fd), OS_SUCCESS);
}

/* Replace the PSP's clock, which drives every timer, by SYNC; see OS_TimeBaseCreate. */
static osal_id_t master_clock(OS_TimerSync_t sync)
{
    osal_id_t id;
    CHECK_INT(OS_TimeBaseGetIdByName(&id, "cFS-Master"), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseDelete(id), OS_SUCCESS);
    if (sync)
        CHECK_INT(OS_TimeBaseCreate(&id, "cFS-Master", sync), OS_SUCCESS);
    return id;
}

/* Use up the software bus's routes, but for LEFT, so that a later subscription fails. A route once
   made stays, so do this before the program makes any, or count those in LEFT. */
static void use_up_routes(int left)
{
    for (int i = 0; i < CFE_PLATFORM_SB_MAX_MSG_IDS - left; i++)
        hear(0x1E00 + i);
}

/* Start MAIN as the task of an application of TYPE. */
static CFE_ES_AppRecord_t *start_app(void (*main_)(void), const char *name, uint32 type)
{
    CFE_ES_AppRecord_t *app = app_in(10, CFE_ES_AppState_EARLY_INIT);
    strcpy(app->AppName, name);
    app->Type                                 = type;
    app->ControlReq.AppControlRequest         = CFE_ES_RunStatus_APP_RUN;
    app->StartParams.MainTaskInfo.StackSize   = 65536;
    app->StartParams.MainTaskInfo.Priority    = 100;
    CHECK_INT(CFE_ES_StartAppTask(&app->MainTaskId, name, main_, &app->StartParams.MainTaskInfo, CFE_ES_AppRecordGetID(app)), CFE_SUCCESS);
    return app;
}

/* The main function of a core service: it initializes, waits until the core is ready, handles the
   commands on its pipe, and ends its task when the pipe cannot be read. NOOP is the service's
   no-operation command, which counts in COUNTER. */
static void check_core_task(void (*main_)(void), const char *name, CFE_SB_PipeId_t *pipe, uint32 mid, int noop, size_t size, const volatile void *counter, size_t width)
{
#define COUNT (width == 1 ? *(const volatile uint8 *)counter : width == 2 ? *(const volatile uint16 *)counter : *(const volatile uint32 *)counter)
    core_app("UNIT");
    CFE_ES_Global.SystemState = CFE_ES_SystemState_CORE_STARTUP;
    CFE_ES_AppRecord_t *app = start_app(main_, name, CFE_ES_AppType_CORE);
    AWAIT(app->AppState == CFE_ES_AppState_RUNNING);
    send_command(mid, noop, size);
    usleep(120000);
    CHECK_INT(COUNT, 0);
    CFE_ES_Global.SystemState = CFE_ES_SystemState_CORE_READY;
    AWAIT(COUNT == 1);
    usleep(20000); /* now it waits for the next one */
    *pipe = CFE_SB_INVALID_PIPE;
    send_command(mid, noop, size);
    AWAIT(strstr(syslog_text(), "Had a Runtime Error"));
    CHECK_INT(COUNT, 2);
    CHECK_HAS(syslog_text(), "Error reading cmd pipe");
    CHECK(CFE_ES_LocateTaskRecordByID(app->MainTaskId)->ExecutionCounter >= 2);
    int tasks = 1;
    for (int i = 0; i < 5000 && tasks; i++, usleep(1000))
        OS_GetResourceName(CFE_ES_TaskId_ToOSAL(app->MainTaskId), (char[OS_MAX_API_NAME]) { 0 }, OS_MAX_API_NAME) == OS_SUCCESS ? tasks : (tasks = 0);
    CHECK_INT(tasks, 0);
#undef COUNT
}

/* A test file that defines UNIT_RESTARTS replaces CFE_PSP_Restart, which ends the program. */
#ifdef UNIT_RESTARTS
static volatile uint32 restarted;
void CFE_PSP_Restart(uint32 type) { restarted = type; }

/* A core service that cannot initialize restarts the processor. TAKEN is its pipe's name. */
static void check_core_task_failure(void (*main_)(void), const char *name, const char *taken)
{
    CFE_SB_PipeId_t other;
    core_app("UNIT");
    CHECK_INT(CFE_SB_CreatePipe(&other, 2, taken), CFE_SUCCESS);
    start_app(main_, name, CFE_ES_AppType_CORE);
    AWAIT(restarted == CFE_PSP_RST_TYPE_PROCESSOR);
    AWAIT(strstr(syslog_text(), "CORE Application Init Error Processor Reset"));
    CHECK_HAS(syslog_text(), "Application Init Failed");
    CHECK_HAS(syslog_text(), "Had an Init Error");
}
#endif

__attribute__((constructor)) static void unit_use_core(void)
{
    (void)core_app; (void)event; (void)command; (void)send_command; (void)hear; (void)heard; (void)use_up_routes; (void)table_file; (void)master_clock; (void)start_app; (void)check_core_task;
    (void)all_events; (void)file_limit;
#ifdef COUNTS
    (void)check_dispatch;
#endif
}

#endif
