/* cFE start-up. The slow tests start the real core services. */
#include "cfe/modules/es/fsw/src/cfe_es_start.c"
#include <sys/statvfs.h>
#include "cfe_psp_memory.h"
#define UNIT_PANICS
#include "es.h"

#define VARS (CFE_ES_Global.ResetDataPtr->ResetVars)

TEST(CFE_ES_SetupResetVariables__power_on_starts_the_counts)
{
    es_up();
    VARS.ProcessorResetCount = 9, VARS.MaxProcessorResetCount = 77, VARS.ES_CausedReset = true, CFE_ES_Global.DebugVars.DebugFlag = 1;
    CFE_ES_SetupResetVariables(CFE_PSP_RST_TYPE_POWERON, @{CFE_PSP_RST_SUBTYPE_PUSH_BUTTON|CFE_PSP_RST_SUBTYPE_HW_SPECIAL_COMMAND}@, @{3|1}@);
    CHECK_INT(VARS.ResetType, CFE_PSP_RST_TYPE_POWERON);
    CHECK_INT(VARS.ResetSubtype, @{CFE_PSP_RST_SUBTYPE_PUSH_BUTTON|CFE_PSP_RST_SUBTYPE_HW_SPECIAL_COMMAND}@);
    CHECK_INT(VARS.BootSource, @{3|1}@);
    CHECK_INT(VARS.ProcessorResetCount, 0);
    CHECK_INT(VARS.MaxProcessorResetCount, CFE_PLATFORM_ES_MAX_PROCESSOR_RESETS);
    CHECK_INT(VARS.ES_CausedReset, false);
    CHECK_INT(CFE_ES_Global.DebugVars.DebugFlag, 0);
    CHECK_HAS(syslog_text(), "POWER ON RESET due to @{other cause|HW Special Cmd}@");
}

TEST(CFE_ES_SetupResetVariables__records_the_reset_in_the_er_log)
{
    es_up();
    uint32 entries = CFE_ES_Global.ResetDataPtr->ERLogEntries;
    CFE_ES_SetupResetVariables(CFE_PSP_RST_TYPE_POWERON, @{CFE_PSP_RST_SUBTYPE_POWER_CYCLE|CFE_PSP_RST_SUBTYPE_HW_SPECIAL_COMMAND}@, 1);
    CHECK_INT(CFE_ES_Global.ResetDataPtr->ERLogEntries, entries + 1);
    CFE_ES_ERLog_FileEntry_t *entry = (void *)&CFE_ES_Global.ResetDataPtr->ERLog[entries].BaseInfo;
    CHECK_INT(CFE_ES_Global.ResetDataPtr->ERLog[entries].BaseInfo.ResetType, CFE_PSP_RST_TYPE_POWERON);
    CHECK_INT(CFE_ES_Global.ResetDataPtr->ERLog[entries].BaseInfo.LogEntryType, CFE_ES_LogEntryType_CORE);
    (void)entry;
}

TEST(CFE_ES_SetupResetVariables__an_unexpected_processor_reset_is_counted)
{
    es_up();
    VARS.ProcessorResetCount = @{0|1}@, VARS.MaxProcessorResetCount = 5;
    CFE_ES_SetupResetVariables(CFE_PSP_RST_TYPE_PROCESSOR, @{CFE_PSP_RST_SUBTYPE_POWER_CYCLE|CFE_PSP_RST_SUBTYPE_HW_SPECIAL_COMMAND}@, 1);
    CHECK_INT(VARS.ResetType, CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_INT(VARS.ResetSubtype, @{CFE_PSP_RST_SUBTYPE_HW_WATCHDOG|CFE_PSP_RST_SUBTYPE_HW_SPECIAL_COMMAND}@);
    CHECK_INT(VARS.ProcessorResetCount, @{1|2}@);
    CHECK_INT(VARS.MaxProcessorResetCount, 5);
}

TEST(CFE_ES_SetupResetVariables__a_commanded_processor_reset_is_not_counted_again)
{
    es_up();
    VARS.ProcessorResetCount = @{2|1}@, VARS.ES_CausedReset = true;
    CFE_ES_SetupResetVariables(CFE_PSP_RST_TYPE_PROCESSOR, CFE_PSP_RST_SUBTYPE_RESET_COMMAND, 1);
    CHECK_INT(VARS.ProcessorResetCount, @{2|1}@);
    CHECK_INT(VARS.ResetSubtype, CFE_PSP_RST_SUBTYPE_RESET_COMMAND);
    CHECK_INT(VARS.ES_CausedReset, false);
}

static uint32 restarted;
void CFE_PSP_Restart(uint32 type) { restarted = type; }

TEST(CFE_ES_SetupResetVariables__too_many_processor_resets_force_a_power_on_reset)
{
    es_up();
    VARS.MaxProcessorResetCount = @{2|4}@;
    VARS.ProcessorResetCount    = @{1|3}@;
    CFE_ES_SetupResetVariables(CFE_PSP_RST_TYPE_PROCESSOR, CFE_PSP_RST_SUBTYPE_POWER_CYCLE, 1);
    CHECK_INT(restarted, 0);
    CFE_ES_SetupResetVariables(CFE_PSP_RST_TYPE_PROCESSOR, CFE_PSP_RST_SUBTYPE_POWER_CYCLE, 1);
    CHECK_INT(restarted, CFE_PSP_RST_TYPE_POWERON);
}

static bool ram_file(const char *name, int32 flags)
{
    osal_id_t id;
    int32     status = OS_OpenCreate(&id, name, flags, OS_READ_WRITE);
    if (status == OS_SUCCESS)
        OS_close(id);
    return status == OS_SUCCESS;
}

TEST(CFE_ES_InitializeFileSystems__power_on_gives_a_usable_ram_disk)
{
    es_up();
    CHECK(!ram_file("/ram/@{new|fresh}@.txt", OS_FILE_FLAG_CREATE));
    CFE_ES_InitializeFileSystems(CFE_PSP_RST_TYPE_POWERON);
    CHECK(ram_file("/ram/@{new|fresh}@.txt", OS_FILE_FLAG_CREATE));
    CHECK(ram_file("/ram/@{new|fresh}@.txt", OS_FILE_FLAG_NONE));
}

TEST(CFE_ES_InitializeFileSystems__processor_reset_keeps_the_ram_disk)
{
    es_up();
    mkdir("/dev/shm/osal:RAM", 0700);
    close(open("/dev/shm/osal:RAM/@{keep|hold}@.txt", O_CREAT | O_WRONLY, 0600));
    CFE_ES_InitializeFileSystems(CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK(ram_file("/ram/@{keep|hold}@.txt", OS_FILE_FLAG_NONE));
}

TEST(CFE_ES_MainTaskSyncDelay__returns_at_once_when_all_are_ready)
{
    es_up();
    app_in(0, CFE_ES_AppState_RUNNING);
    app_in(@{1|5}@, CFE_ES_AppState_@{RUNNING|WAITING}@);
    double start = unit_seconds();
    CHECK_INT(CFE_ES_MainTaskSyncDelay(CFE_ES_AppState_RUNNING, 5000), CFE_SUCCESS);
    CHECK(unit_seconds() - start < 1);
}

TEST(CFE_ES_MainTaskSyncDelay__times_out_on_an_application_that_is_not_ready)
{
    es_up();
    app_in(0, CFE_ES_AppState_RUNNING);
    app_in(@{2|7}@, CFE_ES_AppState_@{EARLY_INIT|LATE_INIT}@);
    double start = unit_seconds();
    CHECK_INT(CFE_ES_MainTaskSyncDelay(CFE_ES_AppState_RUNNING, @{200|130}@), CFE_ES_OPERATION_TIMED_OUT);
    CHECK(unit_seconds() - start >= @{0.200|0.130}@);
}

static CFE_ES_AppRecord_t *late;
static void *get_ready(void *arg)
{
    usleep(@{150000|90000}@);
    late->AppState = CFE_ES_AppState_RUNNING;
    return arg;
}

TEST(CFE_ES_MainTaskSyncDelay__waits_for_an_application_to_become_ready)
{
    pthread_t t;
    es_up();
    late = app_in(@{3|1}@, CFE_ES_AppState_EARLY_INIT);
    double start = unit_seconds();
    pthread_create(&t, NULL, get_ready, NULL);
    CHECK_INT(CFE_ES_MainTaskSyncDelay(CFE_ES_AppState_RUNNING, 10000), CFE_SUCCESS);
    CHECK(unit_seconds() - start >= @{0.150|0.090}@);
    pthread_join(t, NULL);
}

static void check_core_services(void)
{
    static const char *const names[] = { "CFE_ES", "CFE_EVS", "CFE_SB", "CFE_TBL", "CFE_TIME" };
    CHECK_INT(CFE_ES_Global.RegisteredCoreApps, 5);
    for (int i = 0; i < 5; i++)
    {
        CFE_ES_AppId_t   id;
        CFE_ES_AppInfo_t info;
        CHECK_INT(CFE_ES_GetAppIDByName(&id, names[@{i|4 - i}@]), CFE_SUCCESS);
        CHECK_INT(CFE_ES_GetAppInfo(&info, id), CFE_SUCCESS);
        CHECK_INT(info.Type, CFE_ES_AppType_CORE);
        CHECK_INT(info.ExceptionAction, CFE_ES_ExceptionAction_PROC_RESTART);
    }
}

TEST(CFE_ES_CreateObjects__starts_the_five_core_services)
{
    capture();
    es_up();
    CFE_PSP_ModuleInit();
    CFE_ES_SetupPerfVariables(CFE_PSP_RST_TYPE_POWERON);
    CHECK_INT(OS_MutSemCreate(&CFE_ES_Global.PerfDataMutex, "ES_PERF_MUTEX", 0), OS_SUCCESS);
    CFE_ES_InitializeFileSystems(CFE_PSP_RST_TYPE_POWERON);
    CFE_ES_Global.SystemState = CFE_ES_SystemState_CORE_STARTUP;
    CFE_ES_CreateObjects();
    check_core_services();
    for (int i = 0; i < CFE_PLATFORM_ES_MAX_APPLICATIONS; i++)
        if (CFE_ES_AppRecordIsUsed(&CFE_ES_Global.AppTable[i]))
            CHECK_INT(CFE_ES_Global.AppTable[i].AppState, CFE_ES_AppState_RUNNING);
}

TEST(CFE_ES_Main__reaches_the_operational_state)
{
    capture();
    psp_up();
    CFE_PSP_ModuleInit();
    CFE_ES_Global.RegisteredCoreApps = 40; /* CFE_ES_Main clears its state first */
    CFE_ES_Main(CFE_PSP_RST_TYPE_POWERON, @{1|2}@, @{1|4}@, "/cf/@{none|empty}@.scr");
    CHECK_INT(CFE_ES_Global.SystemState, CFE_ES_SystemState_OPERATIONAL);
    CHECK_INT(VARS.ResetSubtype, @{1|2}@);
    CHECK_INT(VARS.BootSource, @{1|4}@);
    check_core_services();
    CHECK(ram_file("/ram/x", OS_FILE_FLAG_CREATE));
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(CFE_ES_Global.LastLibId), CFE_ES_LIBID_BASE); /* where numbering starts */
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(CFE_ES_Global.LastCounterId), CFE_ES_COUNTID_BASE);
    struct sigaction on_exception;
    CHECK_INT(sigaction(@{SIGINT|SIGTERM}@, NULL, &on_exception), 0);
    CHECK(on_exception.sa_handler != SIG_DFL);
    CHECK_HAS(syslog_text(), "/cf/@{none|empty}@.scr");
}

TEST(CFE_ES_SetupResetVariables__panics_when_the_reset_area_is_too_small)
{
    CHECK_PANICS((psp_up(), CFE_PSP_ReservedMemoryMap.ResetMemory.BlockSize = @{sizeof(CFE_ES_ResetData_t) - 1|64}@,
                  CFE_ES_SetupResetVariables(CFE_PSP_RST_TYPE_POWERON, 1, 1)), CFE_PSP_PANIC_MEMORY_ALLOC);
}

TEST(CFE_ES_SetupResetVariables__tells_a_special_command_from_other_causes)
{
    static const struct { uint32 type, given, stored, resets; const char *text; } reset[] = {
        { CFE_PSP_RST_TYPE_POWERON, CFE_PSP_RST_SUBTYPE_HW_SPECIAL_COMMAND, CFE_PSP_RST_SUBTYPE_HW_SPECIAL_COMMAND, 0, "POWER ON RESET due to HW Special Cmd" },
        { CFE_PSP_RST_TYPE_POWERON, CFE_PSP_RST_SUBTYPE_@{POWER_CYCLE|PUSH_BUTTON}@, CFE_PSP_RST_SUBTYPE_@{POWER_CYCLE|PUSH_BUTTON}@, 0, "POWER ON RESET due to @{Power Cycle|other cause}@" },
        { CFE_PSP_RST_TYPE_PROCESSOR, CFE_PSP_RST_SUBTYPE_HW_SPECIAL_COMMAND, CFE_PSP_RST_SUBTYPE_HW_SPECIAL_COMMAND, 0, "PROCESSOR RESET due to Hardware Special Command" },
        { CFE_PSP_RST_TYPE_PROCESSOR, CFE_PSP_RST_SUBTYPE_@{PUSH_BUTTON|POWER_CYCLE}@, CFE_PSP_RST_SUBTYPE_HW_WATCHDOG, 0, "PROCESSOR RESET due to Watchdog" },
        { CFE_PSP_RST_TYPE_PROCESSOR, CFE_PSP_RST_SUBTYPE_HW_SPECIAL_COMMAND, CFE_PSP_RST_SUBTYPE_HW_SPECIAL_COMMAND, 9, "POWER ON RESET due to max proc resets (HW Spec Cmd)" },
        { CFE_PSP_RST_TYPE_PROCESSOR, CFE_PSP_RST_SUBTYPE_@{PUSH_BUTTON|POWER_CYCLE}@, CFE_PSP_RST_SUBTYPE_HW_WATCHDOG, 9, "POWER ON RESET due to max proc resets" },
    };
    es_up();
    for (size_t i = 0; i < sizeof reset / sizeof *reset; i++)
    {
        CFE_ES_Global.ResetDataPtr->SystemLogEndIdx = CFE_ES_Global.ResetDataPtr->SystemLogWriteIdx = 0;
        VARS.MaxProcessorResetCount = @{2|3}@, VARS.ProcessorResetCount = reset[i].resets, VARS.ES_CausedReset = false;
        restarted = 0;
        CFE_ES_SetupResetVariables(reset[i].type, reset[i].given, 1);
        CHECK_HAS(syslog_text(), reset[i].text);
        CHECK_INT(VARS.ResetSubtype, reset[i].stored);
        CHECK_INT(restarted, reset[i].resets ? CFE_PSP_RST_TYPE_POWERON : 0);
    }
}

TEST(CFE_ES_InitializeFileSystems__panics_when_there_can_be_no_ram_disk)
{
    /* its device is in use, so it can be neither made nor taken over */
    CHECK_PANICS((es_up(), OS_mkfs(NULL, "/ramdev0", "@{RAM|OTHER}@", 512, 64), CFE_ES_InitializeFileSystems(CFE_PSP_RST_TYPE_POWERON)), CFE_PSP_PANIC_VOLATILE_DISK);
    CHECK_PANICS((es_up(), OS_mkfs(NULL, "/ramdev0", "@{RAM|OTHER}@", 512, 64), CFE_ES_InitializeFileSystems(CFE_PSP_RST_TYPE_PROCESSOR)), CFE_PSP_PANIC_VOLATILE_DISK);
}

static void ram_is_a_file(uint32 type)
{
    es_up();
    CHECK_INT(system("rm -rf /dev/shm/osal:RAM; echo > /dev/shm/osal:RAM"), 0);
    CFE_ES_InitializeFileSystems(type);
}

TEST(CFE_ES_InitializeFileSystems__panics_when_the_ram_disk_cannot_be_mounted)
{
    CHECK_PANICS(ram_is_a_file(CFE_PSP_RST_TYPE_@{POWERON|PROCESSOR}@), CFE_PSP_PANIC_VOLATILE_DISK);
    CHECK_INT(unlink("/dev/shm/osal:RAM"), 0);
}

TEST(CFE_ES_InitializeFileSystems__reformats_a_nearly_full_ram_disk_after_a_processor_reset)
{
    struct statvfs disk;
    es_up();
    mkdir("/dev/shm/osal:RAM", 0700);
    CHECK_INT(statvfs("/dev/shm", &disk), 0);
    int full = open("/dev/shm/osal:RAM/full", O_CREAT | O_RDWR, 0600);
    off_t leave = (off_t)(disk.f_blocks * disk.f_frsize / 100) * @{15|10}@, there = (off_t)disk.f_bavail * disk.f_frsize;
    CHECK_INT(posix_fallocate(full, 0, there - leave), 0);
    CFE_ES_InitializeFileSystems(CFE_PSP_RST_TYPE_PROCESSOR);
    close(full);
    CHECK_INT(unlink("/dev/shm/osal:RAM/full"), 0);
    CHECK_HAS(syslog_text(), "Insufficient Free Space on Volatile Disk");
    CHECK(ram_file("/ram/@{after|again}@.txt", OS_FILE_FLAG_CREATE));
}

/* A core object table of our own: cFE takes it from the target configuration. */
static int   inits;
static int32 init_ok(void) { inits++; return CFE_SUCCESS; }
static int32 init_bad(void) { return @{CFE_ES_BAD_ARGUMENT|CFE_STATUS_EXTERNAL_RESOURCE_FAIL}@; }
static void  own_task(void)
{
    CFE_ES_AppId_t id;
    CHECK_INT(inits, 2); /* every early initialization comes before the first task */
    CHECK_INT(CFE_ES_GetAppID(&id), CFE_SUCCESS);
    CFE_ES_AppRecord_t *app = CFE_ES_LocateAppRecordByID(id);
    app->AppState = CFE_ES_AppState_RUNNING;
    while (1)
        OS_TaskDelay(20);
}
static void create(const Target_ObjectTable_t **table)
{
    es_up();
    *(const Target_ObjectTable_t *const **)writable(&GLOBAL_CONFIGDATA.CoreObjectTable) = table;
    CFE_ES_CreateObjects();
}
static const Target_ObjectTable_t early = { .Name = "EARLY", .EarlyInit = init_ok };
static const Target_ObjectTable_t broken = { .Name = "BROKEN", .EarlyInit = init_bad };
static const Target_ObjectTable_t task = { .Name = "@{OWN|MINE}@", .EarlyInit = init_ok, .TaskMain = own_task, .Priority = @{70|60}@, .StackSize = 65536 };

TEST(CFE_ES_CreateObjects__runs_the_configured_table)
{
    const Target_ObjectTable_t *table[] = { &task, &early, NULL };
    CFE_ES_AppInfo_t      info;
    CFE_ES_AppId_t        id;
    capture();
    create(table);
    CHECK_INT(inits, 2);
    CHECK_INT(CFE_ES_Global.RegisteredCoreApps, 1); /* an entry without a task is no application */
    CHECK_INT(CFE_ES_GetAppIDByName(&id, "@{OWN|MINE}@"), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GetAppInfo(&info, id), CFE_SUCCESS);
    CHECK_INT(info.Priority, @{70|60}@);
    CHECK_INT(info.StackSize, 65536);
    CFE_ES_AppRecord_t *app = CFE_ES_LocateAppRecordByID(id);
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_APP_RUN);
    CHECK_INT(app->ControlReq.AppTimerMsec, 0);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(CFE_ES_Global.LastAppId, id));
}

TEST(CFE_ES_CreateObjects__cuts_a_name_that_is_too_long)
{
    static const Target_ObjectTable_t wordy   = { .Name = "@{A_CORE_SERVICE_WITH_A_LONG_NAME|ONE_WHOSE_NAME_HAS_NO_END}@", .EarlyInit = init_ok, .TaskMain = own_task, .Priority = 70, .StackSize = 65536 };
    const Target_ObjectTable_t       *table[] = { &wordy, &early, NULL };
    CFE_ES_AppId_t                    id;
    capture();
    create(table);
    CHECK_INT(CFE_ES_GetAppIDByName(&id, "@{A_CORE_SERVICE_WITH|ONE_WHOSE_NAME_HAS_}@"), CFE_SUCCESS); /* 19 characters */
}

TEST(CFE_ES_CreateObjects__panics_when_an_early_initialization_fails)
{
    const Target_ObjectTable_t *table[] = { &early, &broken, NULL };
    CHECK_PANICS(create(table), CFE_PSP_PANIC_CORE_APP);
}

static void create_when_full(const Target_ObjectTable_t **table)
{
    es_up();
    for (int i = 0; i < CFE_PLATFORM_ES_MAX_APPLICATIONS; i++)
        app_in(i, CFE_ES_AppState_RUNNING);
    *(const Target_ObjectTable_t *const **)writable(&GLOBAL_CONFIGDATA.CoreObjectTable) = table;
    CFE_ES_CreateObjects();
}
static void idle(void)
{
    while (1)
        OS_TaskDelay(20);
}
static void create_when_name_is_taken(const Target_ObjectTable_t **table)
{
    osal_id_t id;
    es_up();
    CHECK_INT(OS_TaskCreate(&id, "@{OWN|MINE}@", idle, OSAL_TASK_STACK_ALLOCATE, 65536, 80, 0), OS_SUCCESS);
    *(const Target_ObjectTable_t *const **)writable(&GLOBAL_CONFIGDATA.CoreObjectTable) = table;
    CFE_ES_CreateObjects();
}

TEST(CFE_ES_CreateObjects__panics_when_a_core_application_cannot_start)
{
    const Target_ObjectTable_t *table[] = { &task, &early, NULL };
    CHECK_PANICS(create_when_full(table), CFE_PSP_PANIC_CORE_APP);
    CHECK_PANICS(create_when_name_is_taken(table), CFE_PSP_PANIC_CORE_APP);
}

static void main_with_name_taken(const char *name)
{
    osal_id_t id;
    psp_up();
    CHECK_INT(OS_MutSemCreate(&id, name, 0), OS_SUCCESS);
    CFE_ES_Main(CFE_PSP_RST_TYPE_@{POWERON|PROCESSOR}@, 1, 1, "/cf/none.scr");
}

TEST(CFE_ES_Main__panics_without_its_locks)
{
    capture();
    CHECK_PANICS(main_with_name_taken("ES_DATA_MUTEX"), CFE_PSP_PANIC_STARTUP_SEM);
    CHECK_PANICS(main_with_name_taken("ES_PERF_MUTEX"), CFE_PSP_PANIC_STARTUP_SEM);
}

/* A core task that is ready at first, and no longer when the start-up script is read. */
static volatile uint32 state_at_script;
static void unsteady_task(void)
{
    CFE_ES_AppId_t id;
    CHECK_INT(CFE_ES_GetAppID(&id), CFE_SUCCESS);
    CFE_ES_AppRecord_t *app = CFE_ES_LocateAppRecordByID(id);
    app->AppState = CFE_ES_AppState_RUNNING;
    OS_TaskDelay(@{100|140}@);
    app->AppState = CFE_ES_AppState_EARLY_INIT;
    state_at_script = CFE_ES_Global.SystemState;
    close(open("cf/slow.scr", O_WRONLY)); /* the script is a pipe: reading it waited for this */
    idle();
}

TEST(CFE_ES_Main__starts_even_if_an_application_does_not_become_ready)
{
    static const Target_ObjectTable_t unsteady = { .Name = "@{SLOW|LATE}@", .TaskMain = unsteady_task, .Priority = 70, .StackSize = 65536 };
    const Target_ObjectTable_t       *table[] = { &unsteady, NULL };
    capture();
    psp_up();
    CHECK_INT(mkfifo("cf/slow.scr", 0600), 0);
    *(const Target_ObjectTable_t *const **)writable(&GLOBAL_CONFIGDATA.CoreObjectTable) = table;
    CFE_ES_Main(CFE_PSP_RST_TYPE_POWERON, 1, 1, "/cf/slow.scr");
    CHECK_INT(state_at_script, CFE_ES_SystemState_CORE_READY);
    CHECK_HAS(syslog_text(), "Applications may not have all initialized");
    CHECK_HAS(syslog_text(), "Applications may not have all started");
    CHECK_INT(CFE_ES_Global.SystemState, CFE_ES_SystemState_OPERATIONAL);
}
