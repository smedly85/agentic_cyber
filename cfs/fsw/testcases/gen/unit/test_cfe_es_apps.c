/* The start-up script. */
#include "cfe/modules/es/fsw/src/cfe_es_apps.c"
#include "core.h"
#include <dlfcn.h>

static void script(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    CHECK(f && fputs(text, f) >= 0 && fclose(f) == 0);
}

TEST(CFE_ES_StartApplications__handles_each_entry_up_to_the_end_mark)
{
    es_up();
    script("cf/s.scr", "CFE_LIB, /cf/@{one|alpha}@.so, Init, L1, 0, 0, 0x0, 0;\n"
                       "CFE_LIB, two, Init, L2,0,0,0x0,0; !;\n CFE_LIB, three, Init, L3, 0, 0, 0x0, 0;\n");
    CFE_ES_StartApplications(CFE_PSP_RST_TYPE_POWERON, "/cf/s.scr");
    CHECK_HAS(syslog_text(), "Loading shared library: /cf/@{one|alpha}@.so");
    CHECK_HAS(syslog_text(), "Loading shared library: /cf/two.so");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0); /* the script is closed */
    CHECK_LACKS(syslog_text(), "three");
}

TEST(CFE_ES_StartApplications__reports_an_unknown_entry_and_goes_on)
{
    es_up();
    script("cf/s.scr", "CFE_@{THING|OTHER}@, x, I, N, 0, 0, 0x0, 0;\nCFE_LIB, next, I, L, 0, 0, 0x0, 0;\n!\n");
    CFE_ES_StartApplications(CFE_PSP_RST_TYPE_POWERON, "/cf/s.scr");
    CHECK_HAS(syslog_text(), "CFE_@{THING|OTHER}@");
    CHECK_HAS(syslog_text(), "/cf/next.so");
}

TEST(CFE_ES_StartApplications__skips_a_malformed_line)
{
    char text[1200];
    es_up();
    strcpy(text, "CFE_LIB, ");
    memset(text + 9, '@{a|b}@', @{600|400}@);
    strcpy(text + 9 + @{600|400}@, ", I, L, 0, 0, 0x0, 0;\n1,2,3,4,5,6,7,8,9,10,11,12;\nCFE_LIB, good, I, G, 0, 0, 0x0, 0;\n!\n");
    script("cf/s.scr", text);
    CFE_ES_StartApplications(CFE_PSP_RST_TYPE_POWERON, "/cf/s.scr");
    CHECK_HAS(syslog_text(), "File Line 1 is malformed");
    CHECK_HAS(syslog_text(), "File Line 2 is malformed");
    CHECK_HAS(syslog_text(), "/cf/good.so");
}

TEST(CFE_ES_StartApplications__takes_a_line_of_up_to_127_characters)
{
    char text[400] = "CFE_LIB,", *end;
    es_up();
    for (int length = 127; length <= 128; length++) /* white space and the end mark do not count */
    {
        end = text + strlen(text);
        memset(end, '@{a|b}@', length - 22);
        strcpy(end + length - 22, ",I,L,0,0,0x0,0; \nCFE_LIB,");
    }
    strcpy(strrchr(text, 'C'), "!;");
    script("cf/s.scr", text);
    CFE_ES_StartApplications(CFE_PSP_RST_TYPE_POWERON, "/cf/s.scr");
    CHECK_LACKS(syslog_text(), "File Line 1 is malformed");
    CHECK_HAS(syslog_text(), "File Line 2 is malformed: 128 bytes, 7 tokens");
}

TEST(CFE_ES_StartApplications__reports_a_missing_script)
{
    es_up();
    CFE_ES_StartApplications(CFE_PSP_RST_TYPE_POWERON, "/cf/@{absent|gone}@.scr");
    CHECK_HAS(syslog_text(), "Can't Open ES App Startup file: /cf/@{absent|gone}@.scr");
}

TEST(CFE_ES_StartApplications__after_a_processor_reset_tries_the_ram_disk_first)
{
    osal_id_t id;
    es_up();
    script("cf/s.scr", "CFE_LIB, nonvolatile, I, L, 0, 0, 0x0, 0; !");
    CHECK_INT(OS_FileSysAddFixedMap(&id, "./ram", "/ram"), OS_SUCCESS);
    @{|CFE_ES_StartApplications(CFE_PSP_RST_TYPE_PROCESSOR, "/cf/s.scr");
    CHECK_HAS(syslog_text(), "/cf/nonvolatile.so");
    CFE_ES_Global.ResetDataPtr->SystemLogEndIdx = CFE_ES_Global.ResetDataPtr->SystemLogWriteIdx = 0;}@
    script("ram/cfe_es_startup.scr", "CFE_LIB, volatile_one, I, L, 0, 0, 0x0, 0; !");
    CFE_ES_StartApplications(CFE_PSP_RST_TYPE_PROCESSOR, "/cf/s.scr");
    CHECK_HAS(syslog_text(), "/cf/volatile_one.so");
    CHECK_LACKS(syslog_text(), "nonvolatile");
}

TEST(CFE_ES_StartApplications__falls_back_to_the_given_script)
{
    es_up();
    script("cf/s.scr", "CFE_LIB, @{from_cf|kept}@, I, L, 0, 0, 0x0, 0; !");
    CFE_ES_StartApplications(CFE_PSP_RST_TYPE_PROCESSOR, "/cf/s.scr");
    CHECK_HAS(syslog_text(), "Cannot Open Volatile Startup file");
    CHECK_HAS(syslog_text(), "/cf/@{from_cf|kept}@.so");
}

TEST(CFE_ES_StartApplications__a_script_may_end_without_the_end_mark)
{
    es_up();
    script("cf/s.scr", "CFE_LIB, @{last|final}@, I, L, 0, 0, 0x0, 0;\nCFE_LIB, unfinished, I, L, 0");
    CFE_ES_StartApplications(CFE_PSP_RST_TYPE_POWERON, "/cf/s.scr");
    CHECK_HAS(syslog_text(), "/cf/@{last|final}@.so");
    CHECK_LACKS(syslog_text(), "unfinished");
    script("cf/t.scr", "CFE_LIB, @{a, I|a}@;\n!");
    CFE_ES_StartApplications(CFE_PSP_RST_TYPE_POWERON, "/cf/t.scr");
    CHECK_HAS(syslog_text(), "Invalid ES Startup file entry: @{3|2}@");
}

TEST(CFE_ES_StartApplications__reports_an_unusable_path_or_file)
{
    char path[OS_MAX_PATH_LEN + 40] = "/cf/";
    es_up();
    memset(path + 4, '@{p|q}@', sizeof path - 5);
    CFE_ES_StartApplications(CFE_PSP_RST_TYPE_POWERON, path);
    CHECK_HAS(syslog_text(), "parsing StartFilePath");
    CHECK_LACKS(syslog_text(), "Opened ES App Startup file");
    mkdir("cf/@{d|dir}@.scr", 0700); /* it opens, but cannot be read */
    CFE_ES_StartApplications(CFE_PSP_RST_TYPE_POWERON, "/cf/@{d|dir}@.scr");
    CHECK_HAS(syslog_text(), "Error Reading Startup file");
}

/* ---- loading ---- */

static volatile int   app_ran, init_result = CFE_SUCCESS;
static CFE_ES_LibId_t init_id;
static void app_main(void) { app_ran = 1; while (1) OS_TaskDelay(20); }
static int32 lib_init(CFE_ES_LibId_t id)
{
    CFE_ES_LibRecord_t *lib = CFE_ES_LocateLibRecordByID(id);
    CHECK(CFE_ES_LibRecordIsUsed(lib) && !CFE_ES_LibRecordIsMatch(lib, id)); /* reserved, not valid yet */
    init_id = id;
    return init_result;
}

/* Modules linked into the program: these replace the table of the lab applications. */
OS_static_symbol_record_t OS_STATIC_SYMBOL_TABLE[] = {
    { "App_Main", app_main, "@{NAV|GNC}@" },
    { "Lib_Init", (void (*)(void))lib_init, "@{MATH|CRC}@" },
    { NULL },
};

static CFE_ES_AppStartParams_t start_params(const char *symbol)
{
    CFE_ES_AppStartParams_t p = { .MainTaskInfo = { .StackSize = @{20000|32768}@, .Priority = @{70|90}@ }, .ExceptionAction = CFE_ES_ExceptionAction_@{RESTART_APP|PROC_RESTART}@ };
    strcpy(p.BasicInfo.FileName, "/cf/@{nav|gnc}@.so");
    strcpy(p.BasicInfo.InitSymbolName, symbol);
    return p;
}
static bool ran(void)
{
    for (int i = 0; i < 2500 && !app_ran; i++)
        usleep(2000);
    return app_ran;
}

TEST(CFE_ES_AppCreate__loads_and_starts_the_application)
{
    CFE_ES_AppId_t          id;
    CFE_ES_AppStartParams_t p = start_params("App_Main");
    es_up();
    memset(CFE_ES_Global.AppTable, 0x5A, sizeof CFE_ES_Global.AppTable); /* what earlier applications left */
    for (int i = 0; i < CFE_PLATFORM_ES_MAX_APPLICATIONS; i++)
        CFE_ES_AppRecordSetFree(&CFE_ES_Global.AppTable[i]);
    CHECK_INT(CFE_ES_AppCreate(&id, "@{NAV|GNC}@", &p), CFE_SUCCESS);
    CHECK(ran());
    CFE_ES_AppRecord_t *app = CFE_ES_LocateAppRecordByID(id);
    CHECK(CFE_ES_AppRecordIsMatch(app, id));
    CHECK_STR(app->AppName, "@{NAV|GNC}@");
    CHECK_INT(app->Type, CFE_ES_AppType_EXTERNAL);
    CHECK_INT(app->StartParams.MainTaskInfo.Priority, @{70|90}@);
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_APP_RUN);
    CHECK_INT(app->ControlReq.AppTimerMsec, 0);
    CHECK_INT(app->AppState, CFE_ES_AppState_UNDEFINED);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(CFE_ES_Global.LastAppId, id)); /* the next one gets another id */
    CHECK(OS_ObjectIdDefined(app->LoadStatus.ModuleId));
    CHECK_INT(CFE_ES_Global.RegisteredExternalApps, 1);
    CHECK_INT(CFE_ES_AppCreate(&id, "@{NAV|GNC}@", &p), CFE_ES_ERR_DUPLICATE_NAME);
}

TEST(CFE_ES_AppCreate__a_failure_leaves_no_application)
{
    CFE_ES_AppId_t          id;
    char                    name[OS_MAX_API_NAME + 1];
    CFE_ES_AppStartParams_t p = start_params("App_@{Mane|Min}@");
    es_up();
    CHECK_INT(CFE_ES_AppCreate(&id, "@{NAV|GNC}@", &p), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(id));
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MODULE), 0);
    p = start_params("App_Main");
    CHECK_INT(CFE_ES_AppCreate(&id, "NOFILE", &p), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    p.MainTaskInfo.StackSize = 0; /* loads, but cannot start */
    CHECK_INT(CFE_ES_AppCreate(&id, "@{NAV|GNC}@", &p), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MODULE), 0);
    CHECK_LACKS(syslog_text(), "Unload failed");
    CHECK_LACKS(syslog_text(), "Failed to unload");
    CHECK_INT(CFE_ES_AppCreate(&id, NULL, &p), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_AppCreate(&id, "N", NULL), CFE_ES_BAD_ARGUMENT);
    memset(name, 'n', sizeof name);
    name[sizeof name - 1] = 0;
    CHECK_INT(CFE_ES_AppCreate(&id, name, &p), CFE_ES_BAD_ARGUMENT);
    for (int i = 0; i < CFE_PLATFORM_ES_MAX_APPLICATIONS; i++)
        CHECK(!CFE_ES_AppRecordIsUsed(&CFE_ES_Global.AppTable[i]));
    CHECK_INT(CFE_ES_Global.RegisteredExternalApps, 0);
    for (int i = 0; i < CFE_PLATFORM_ES_MAX_APPLICATIONS; i++)
        app_in(i, CFE_ES_AppState_RUNNING);
    CHECK_INT(CFE_ES_AppCreate(&id, "ONEMORE", &p), CFE_ES_NO_RESOURCE_IDS_AVAILABLE);
}

TEST(CFE_ES_LoadLibrary__runs_the_initialization)
{
    CFE_ES_LibId_t          id, again;
    CFE_ES_AppStartParams_t p = start_params("Lib_Init");
    es_up();
    CHECK_INT(CFE_ES_LoadLibrary(&id, "@{MATH|CRC}@", &p.BasicInfo), CFE_SUCCESS);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(init_id, id));
    CFE_ES_LibRecord_t *lib = CFE_ES_LocateLibRecordByID(id);
    CHECK(CFE_ES_LibRecordIsMatch(lib, id));
    CHECK_STR(lib->LibName, "@{MATH|CRC}@");
    CHECK_STR(lib->LoadParams.FileName, "/cf/@{nav|gnc}@.so");
    CHECK_INT(CFE_ES_Global.RegisteredLibs, 1);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(CFE_ES_Global.LastLibId, id));
    CHECK_INT(CFE_ES_LoadLibrary(&again, "@{MATH|CRC}@", &p.BasicInfo), CFE_ES_ERR_DUPLICATE_NAME);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(again, id)); /* the one that is there */
}

TEST(CFE_ES_LoadLibrary__a_library_may_have_no_initialization)
{
    CFE_ES_LibId_t          id;
    CFE_ES_AppStartParams_t p = start_params("@{NULL|}@");
    es_up();
    CHECK_INT(CFE_ES_LoadLibrary(&id, "@{MATH|CRC}@", &p.BasicInfo), CFE_SUCCESS);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(init_id));
}

TEST(CFE_ES_LoadLibrary__a_failure_leaves_no_library)
{
    CFE_ES_LibId_t          id;
    char                    name[OS_MAX_API_NAME + 1];
    CFE_ES_AppStartParams_t p = start_params("Lib_Init");
    es_up();
    init_result = CFE_ES_@{BAD_ARGUMENT|ERR_LOAD_LIB}@;
    CHECK_INT(CFE_ES_LoadLibrary(&id, "@{MATH|CRC}@", &p.BasicInfo), CFE_ES_@{BAD_ARGUMENT|ERR_LOAD_LIB}@);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(id));
    CHECK_HAS(syslog_text(), "Load Shared Library Init Error");
    CHECK_INT(CFE_ES_LoadLibrary(&id, "NOFILE", &p.BasicInfo), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    CHECK_INT(CFE_ES_LoadLibrary(&id, NULL, &p.BasicInfo), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_LoadLibrary(&id, "L", NULL), CFE_ES_BAD_ARGUMENT);
    memset(name, 'n', sizeof name);
    name[sizeof name - 1] = 0;
    CHECK_INT(CFE_ES_LoadLibrary(&id, name, &p.BasicInfo), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_Global.RegisteredLibs, 0);
    strcpy(app_in(@{2|4}@, CFE_ES_AppState_RUNNING)->AppName, "SAME"); /* an application's name is taken too */
    CHECK_INT(CFE_ES_LoadLibrary(&id, "SAME", &p.BasicInfo), CFE_ES_ERR_DUPLICATE_NAME);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(id));
    for (int i = 0; i < CFE_PLATFORM_ES_MAX_LIBRARIES; i++)
    {
        CHECK(!CFE_ES_LibRecordIsUsed(&CFE_ES_Global.LibTable[i]));
        CFE_ES_LibRecordSetUsed(&CFE_ES_Global.LibTable[i], CFE_ResourceId_FromInteger(CFE_ES_LIBID_BASE + i));
    }
    CHECK_INT(CFE_ES_LoadLibrary(&id, "ONEMORE", &p.BasicInfo), CFE_ES_NO_RESOURCE_IDS_AVAILABLE);
}

TEST(CFE_ES_LoadModule__finds_the_symbol_in_a_file)
{
    CFE_ES_ModuleLoadStatus_t status = { 0 };
    CFE_ES_ModuleLoadParams_t p      = { "@{cos|sin}@", "/cf/m.so" };
    CFE_ResourceId_t          parent = CFE_ResourceId_FromInteger(CFE_ES_@{APPID|LIBID}@_BASE + 1);
    OS_module_prop_t          info;
    es_up();
    CHECK_INT(system("cp /lib/*-linux-gnu/libm.so.6 cf/m.so"), 0);
    CHECK_INT(CFE_ES_LoadModule(parent, "M", &p, &status), CFE_SUCCESS);
    CHECK(((double (*)(double))status.InitSymbolAddress)(0) == @{1|0}@);
    CHECK_INT(OS_ModuleInfo(status.ModuleId, &info), OS_SUCCESS);
    CHECK_STR(info.name, "M");
    memset(&status, 0, sizeof status);
    strcpy(p.InitSymbolName, "no_such_@{thing|name}@");
    CHECK_INT(CFE_ES_LoadModule(parent, "M2", &p, &status), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    CHECK_HAS(syslog_text(), "Could not find symbol:no_such_@{thing|name}@");
    strcpy(p.FileName, "/cf/@{absent|gone}@.so");
    CHECK_INT(CFE_ES_LoadModule(parent, "M3", &p, &status), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    CHECK_HAS(syslog_text(), "Could not load file:/cf/@{absent|gone}@.so");
    CHECK_ZERO(status);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MODULE), 1); /* the first only */
}

TEST(CFE_ES_LoadModule__only_a_library_shares_its_symbols)
{
    CFE_ES_ModuleLoadStatus_t status;
    CFE_ES_ModuleLoadParams_t p = { "@{cos|sin}@", "/cf/m.so" };
    es_up();
    CHECK_INT(system("cp /lib/*-linux-gnu/libm.so.6 cf/m.so"), 0);
    CHECK(dlsym(RTLD_DEFAULT, "@{cos|sin}@") == NULL);
    CHECK_INT(CFE_ES_LoadModule(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + 1), "A", &p, &status), CFE_SUCCESS);
    CHECK(dlsym(RTLD_DEFAULT, "@{cos|sin}@") == NULL);
    CHECK_INT(OS_ModuleUnload(status.ModuleId), OS_SUCCESS);
    CHECK_INT(CFE_ES_LoadModule(CFE_ResourceId_FromInteger(CFE_ES_LIBID_BASE + 1), "L", &p, &status), CFE_SUCCESS);
    CHECK(dlsym(RTLD_DEFAULT, "@{cos|sin}@") != NULL);
}

TEST(CFE_ES_LoadModule__needs_neither_a_file_nor_a_symbol)
{
    CFE_ES_ModuleLoadStatus_t status;
    CFE_ES_ModuleLoadParams_t p = { "@{NULL|}@", "" };
    es_up();
    memset(&status, 0xFF, sizeof status);
    CHECK_INT(CFE_ES_LoadModule(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE), "@{M|N}@", &p, &status), CFE_SUCCESS);
    CHECK(!OS_ObjectIdDefined(status.ModuleId));
    CHECK_INT(status.InitSymbolAddress, 0);
}

TEST(CFE_ES_StartAppTask__starts_and_records_the_task)
{
    CFE_ES_TaskId_t          id;
    CFE_ES_TaskStartParams_t p      = { .StackSize = @{20000|32768}@, .Priority = @{70|90}@ };
    CFE_ES_AppId_t           parent = CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + @{3|6}@));
    es_up();
    app_in(@{3|6}@, CFE_ES_AppState_RUNNING);
    CHECK_INT(CFE_ES_StartAppTask(&id, "@{MAIN|CHILD}@", app_main, &p, parent), CFE_SUCCESS);
    CHECK(ran());
    CFE_ES_TaskRecord_t *task = CFE_ES_LocateTaskRecordByID(id);
    CHECK(CFE_ES_TaskRecordIsMatch(task, id));
    CHECK_STR(task->TaskName, "@{MAIN|CHILD}@");
    CHECK(CFE_RESOURCEID_TEST_EQUAL(task->AppId, parent));
    CHECK_INT(task->StartParams.StackSize, @{20000|32768}@);
    CHECK_INT(CFE_ES_Global.RegisteredTasks, 1);
    CHECK_INT(CFE_ES_StartAppTask(&id, "@{MAIN|CHILD}@", app_main, &p, parent), CFE_STATUS_EXTERNAL_RESOURCE_FAIL); /* name taken */
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(id));
    CHECK_HAS(syslog_text(), "TaskCreate @{MAIN|CHILD}@ Failed");
    CHECK_INT(CFE_ES_Global.RegisteredTasks, 1);
}

TEST(CFE_ES_StartAppTask__takes_over_a_slot_left_in_use)
{
    CFE_ES_TaskId_t          id;
    CFE_ES_TaskStartParams_t p = { .StackSize = 20000, .Priority = 70 };
    es_up();
    for (int i = 0; i < OS_MAX_TASKS; i++)
    {
        CFE_ES_TaskRecordSetUsed(&CFE_ES_Global.TaskTable[i], CFE_ResourceId_FromInteger(CFE_ES_TASKID_BASE + i));
        CFE_ES_Global.TaskTable[i].ExecutionCounter = @{44|55}@;
    }
    CHECK_INT(CFE_ES_StartAppTask(&id, "@{NEW|LATE}@", app_main, &p, CFE_ES_APPID_UNDEFINED), CFE_SUCCESS);
    CHECK_HAS(syslog_text(), "in use at task creation");
    CHECK_STR(CFE_ES_LocateTaskRecordByID(id)->TaskName, "@{NEW|LATE}@");
    CHECK_INT(CFE_ES_LocateTaskRecordByID(id)->ExecutionCounter, 0);
}

static CFE_ES_AppRecord_t *parse_app(const char *priority, const char *stack, const char *action)
{
    const char *tokens[] = { "CFE_APP", "@{nav|/cf/gnc.so}@", "App_Main", "@{NAV|GNC}@", priority, stack, "0x0", action };
    es_up();
    CHECK_INT(CFE_ES_ParseFileEntry(tokens, 8), CFE_SUCCESS);
    CFE_ES_AppRecord_t *app = CFE_ES_LocateAppRecordByName("@{NAV|GNC}@");
    CHECK(app != NULL);
    return app;
}

TEST(CFE_ES_ParseFileEntry__starts_an_application)
{
    CFE_ES_AppRecord_t *app = parse_app("@{50|0x40}@", "@{0x8000|40000}@", "0");
    CHECK(ran());
    CHECK_STR(app->StartParams.BasicInfo.FileName, "/cf/@{nav|gnc}@.so");
    CHECK_STR(app->StartParams.BasicInfo.InitSymbolName, "App_Main");
    CHECK_INT(app->StartParams.MainTaskInfo.Priority, @{50|64}@);
    CHECK_INT(app->StartParams.MainTaskInfo.StackSize, @{32768|40000}@);
    CHECK_INT(app->StartParams.ExceptionAction, CFE_ES_ExceptionAction_RESTART_APP);
}

TEST(CFE_ES_ParseFileEntry__limits_priority_and_exception_action)
{
    CFE_ES_AppRecord_t *app = parse_app("@{256|9999}@", "20000", "@{1|7}@");
    CHECK_INT(app->StartParams.MainTaskInfo.Priority, 255);
    CHECK_INT(app->StartParams.ExceptionAction, CFE_ES_ExceptionAction_PROC_RESTART);
}

TEST(CFE_ES_ParseFileEntry__loads_a_library_or_refuses_the_entry)
{
    char        name[100];
    const char *tokens[] = { "CFE_LIB", "@{m|crc}@", "Lib_Init", "@{MATH|CRC}@", "0", "0", "0x0", "0" };
    es_up();
    CHECK_INT(CFE_ES_ParseFileEntry(tokens, 8), CFE_SUCCESS);
    CHECK(CFE_ES_LocateLibRecordByName("@{MATH|CRC}@") != NULL);
    CHECK_INT(CFE_ES_ParseFileEntry(tokens, @{7|0}@), CFE_ES_BAD_ARGUMENT);
    tokens[0] = "CFE_@{app|LIBS}@";
    CHECK_INT(CFE_ES_ParseFileEntry(tokens, 8), CFE_ES_ERR_APP_CREATE);
    memset(name, 'f', sizeof name);
    name[sizeof name - 1] = 0;
    tokens[1] = name;
    CHECK_INT(CFE_ES_ParseFileEntry(tokens, 8), CFE_FS_FNAME_TOO_LONG);
}

/* ---- cleaning up ---- */

static void on_timer(osal_id_t id) { (void)id; }
TEST(CFE_ES_CleanupObjectCallback__deletes_objects_and_counts_them)
{
    CFE_ES_CleanupState_t state = { .FoundObjects = @{0|10}@, .DeletedObjects = @{0|20}@ };
    osal_id_t             id[8], base;
    uint32                accuracy;
    es_up();
    CHECK_INT(OS_TaskCreate(&id[0], "T", app_main, OSAL_TASK_STACK_ALLOCATE, 16384, 50, 0), OS_SUCCESS);
    CHECK_INT(OS_QueueCreate(&id[1], "Q", 2, 8, 0), OS_SUCCESS);
    CHECK_INT(OS_BinSemCreate(&id[2], "B", 0, 0), OS_SUCCESS);
    CHECK_INT(OS_CountSemCreate(&id[3], "C", 0, 0), OS_SUCCESS);
    CHECK_INT(OS_MutSemCreate(&id[4], "M", 0), OS_SUCCESS);
    CHECK_INT(OS_TimerCreate(&id[5], "TM", &accuracy, on_timer), OS_SUCCESS);
    CHECK_INT(OS_OpenCreate(&id[6], "/cf/f", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_SUCCESS);
    CHECK_INT(OS_ModuleLoad(&id[7], "@{NAV|GNC}@", NULL, OS_MODULE_FLAG_LOCAL_SYMBOLS), OS_SUCCESS);
    for (int i = 0; i < 8; i++)
    {
        osal_objtype_t type = OS_IdentifyObject(id[i]);
        int            n    = objects(type);
        CFE_ES_CleanupObjectCallback(id[i], &state);
        CHECK_INT(objects(type), n - 1);
        CHECK_INT(state.FoundObjects, @{0|10}@ + i + 1);
        CHECK_INT(state.DeletedObjects, @{0|20}@ + i + 1);
    }
    CHECK_INT(state.OverallStatus, CFE_SUCCESS);
    CHECK_INT(OS_TimeBaseCreate(&base, "TB", NULL), OS_SUCCESS); /* left to its owner */
    CFE_ES_CleanupObjectCallback(base, &state);
    CHECK_INT(state.FoundObjects, @{0|10}@ + 8);
    CHECK_INT(state.OverallStatus, CFE_SUCCESS);
}

TEST(CFE_ES_CleanupObjectCallback__keeps_the_first_error)
{
    static const struct { osal_objtype_t type; int32 error; } kinds[] = {
        { OS_OBJECT_TYPE_OS_TASK, CFE_ES_ERR_CHILD_TASK_DELETE }, { OS_OBJECT_TYPE_OS_QUEUE, CFE_ES_QUEUE_DELETE_ERR }, { OS_OBJECT_TYPE_OS_BINSEM, CFE_ES_BIN_SEM_DELETE_ERR },
        { OS_OBJECT_TYPE_OS_COUNTSEM, CFE_ES_COUNT_SEM_DELETE_ERR }, { OS_OBJECT_TYPE_OS_MUTEX, CFE_ES_MUT_SEM_DELETE_ERR }, { OS_OBJECT_TYPE_OS_TIMECB, CFE_ES_TIMER_DELETE_ERR },
        { OS_OBJECT_TYPE_OS_STREAM, CFE_ES_APP_CLEANUP_ERR }, { OS_OBJECT_TYPE_OS_MODULE, CFE_ES_APP_CLEANUP_ERR } };
    es_up();
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++)
    {
        CFE_ES_CleanupState_t state = { 0 };
        CFE_ES_CleanupObjectCallback(OS_ObjectIdFromInteger((kinds[i].type << 16) + @{0x77|0x99}@), &state); /* no such object */
        CHECK_INT(state.OverallStatus, kinds[i].error);
        CHECK_INT(state.FoundObjects, 1);
        CHECK_INT(state.DeletedObjects, 0);
        CFE_ES_CleanupObjectCallback(OS_ObjectIdFromInteger((kinds[(i + 1) % 6].type << 16) + 0x55), &state);
        CHECK_INT(state.OverallStatus, kinds[i].error);
    }
}

static volatile int entered;
static void enter_app(void) { entered = 1; }
static void *set_entry(void *arg)
{
    usleep(@{130000|180000}@);
    CFE_ES_LockSharedData("t", 1);
    CFE_ES_Global.TaskTable[UNIT_TASK].EntryFunc = enter_app;
    CFE_ES_UnlockSharedData("t", 1);
    return arg;
}

TEST(CFE_ES_GetTaskFunction__waits_until_es_has_recorded_the_task)
{
    pthread_t                 t;
    CFE_ES_TaskEntryFuncPtr_t function = NULL;
    es_up();
    as_app("A");
    pthread_create(&t, NULL, set_entry, NULL);
    CHECK_INT(CFE_ES_GetTaskFunction(&function), CFE_SUCCESS);
    CHECK(function == enter_app);
    CHECK_INT(CFE_ES_GetTaskFunction(NULL), CFE_SUCCESS);
    pthread_join(t, NULL);
}

TEST(CFE_ES_GetTaskFunction__gives_up_after_a_second)
{
    CFE_ES_TaskEntryFuncPtr_t function = enter_app;
    es_up();
    @{|as_app("A");}@
    double start = unit_seconds();
    CHECK_INT(CFE_ES_GetTaskFunction(&function), CFE_ES_ERR_APP_REGISTER);
    CHECK(unit_seconds() - start > 0.95 && unit_seconds() - start < 8);
    CHECK(function == NULL);
}

TEST(CFE_ES_TaskEntryPoint__runs_the_recorded_function)
{
    es_up();
    as_app("A");
    CFE_ES_Global.TaskTable[UNIT_TASK].EntryFunc = enter_app;
    CFE_ES_TaskEntryPoint();
    CHECK_INT(entered, 1);
}
TEST(CFE_ES_TaskEntryPoint__runs_nothing_for_an_unknown_task)
{
    es_up();
    CFE_ES_Global.TaskTable[@{0|UNIT_TASK}@].EntryFunc = enter_app;
    CFE_ES_TaskEntryPoint();
    CHECK_INT(entered, 0);
}

static CFE_ES_AppTableScanState_t scan;
static void                       spin(void) { while (1) OS_TaskDelay(10); }
static CFE_ES_AppRecord_t        *waiting(uint32 state, uint32 request, uint32 timer)
{
    core_app("UNIT");
    CFE_ES_AppRecord_t *app = start_app(spin, "@{NAV|GNC}@", CFE_ES_AppType_EXTERNAL);
    app->AppState                     = state;
    app->ControlReq.AppControlRequest = request;
    app->ControlReq.AppTimerMsec      = timer;
    return app;
}

TEST(CFE_ES_RunAppTableScan__looks_only_when_it_is_time_or_after_a_command)
{
    CFE_ES_AppRecord_t *app = waiting(CFE_ES_AppState_RUNNING, CFE_ES_RunStatus_SYS_DELETE, 0);
    scan.BackgroundScanTimer = @{500|900}@;
    CHECK(!CFE_ES_RunAppTableScan(@{100|300}@, &scan));
    CHECK_INT(scan.BackgroundScanTimer, @{400|600}@);
    CHECK_INT(app->AppState, CFE_ES_AppState_RUNNING);
    CFE_ES_Global.TaskData.CommandCounter = @{1|7}@;
    CHECK(!CFE_ES_RunAppTableScan(@{100|300}@, &scan));
    CHECK_INT(app->AppState, CFE_ES_AppState_WAITING);
    CHECK_INT(app->ControlReq.AppTimerMsec, 5000);
    CHECK_INT(scan.BackgroundScanTimer, 1000);
    CHECK_INT(scan.LastScanCommandCount, @{1|7}@);
    app->AppState = CFE_ES_AppState_RUNNING;
    CHECK(!CFE_ES_RunAppTableScan(999, &scan));
    CHECK_INT(app->AppState, CFE_ES_AppState_RUNNING);
    CHECK(!CFE_ES_RunAppTableScan(1, &scan));
    CHECK_INT(app->AppState, CFE_ES_AppState_WAITING);
}

TEST(CFE_ES_RunAppTableScan__carries_the_request_out_when_the_time_is_up)
{
    CFE_ES_AppRecord_t *app = waiting(CFE_ES_AppState_@{WAITING|STOPPED}@, CFE_ES_RunStatus_@{SYS_DELETE|APP_EXIT}@, @{300|500}@);
    CHECK(CFE_ES_RunAppTableScan(@{100|200}@, &scan));
    CHECK_INT(app->ControlReq.AppTimerMsec, @{200|300}@);
    CHECK_INT(scan.PendingAppStateChanges, 1);
    CHECK(CFE_ES_AppRecordIsUsed(app));
    CHECK(CFE_ES_RunAppTableScan(@{200|300}@, &scan)); /* the timer of the scan does not matter now */
    CHECK(!CFE_ES_AppRecordIsUsed(app));
    CHECK_STR(event(CFE_ES_@{STOP|EXIT_APP}@_INF_EID), "@{Stop|Exit}@ Application @{NAV|GNC}@ Completed.");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 0);
    CHECK(!CFE_ES_RunAppTableScan(1, &scan));
}

TEST(CFE_ES_RunAppTableScan__leaves_core_services_and_quiet_applications_alone)
{
    CFE_ES_AppRecord_t *app = waiting(CFE_ES_AppState_WAITING, CFE_ES_RunStatus_SYS_DELETE, 0);
    app->Type               = CFE_ES_AppType_CORE;
    app_in(@{0|31}@, CFE_ES_AppState_RUNNING)->ControlReq.AppControlRequest = CFE_ES_RunStatus_APP_RUN;
    CFE_ES_Global.AppTable[@{0|31}@].Type = CFE_ES_AppType_EXTERNAL;
    CHECK(!CFE_ES_RunAppTableScan(1000, &scan));
    CHECK_INT(app->AppState, CFE_ES_AppState_WAITING);
    CHECK_INT(CFE_ES_Global.AppTable[@{0|31}@].AppState, CFE_ES_AppState_RUNNING);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 1);
}

/* ---- removing an application ---- */
static volatile int       busy;
static CFE_ES_MemHandle_t busy_pool;
static _Alignas(16) char  busy_memory[4096];
static void               idle(void) { while (1) OS_TaskDelay(10); }
static void               busy_main(void) /* has a bit of everything */
{
    static const size_t size = 64;
    CFE_ES_TaskId_t     task;
    CFE_SB_PipeId_t     pipe;
    osal_id_t           id;
    CHECK_INT(OS_MutSemCreate(&id, "BUSY_M", 0), OS_SUCCESS);
    CHECK_INT(OS_BinSemCreate(&id, "BUSY_B", 0, 0), OS_SUCCESS);
    CHECK_INT(CFE_ES_CreateChildTask(&task, "BUSY_1", idle, CFE_ES_TASK_STACK_ALLOCATE, 16384, 100, 0), CFE_SUCCESS);
    CHECK_INT(CFE_ES_CreateChildTask(&task, "BUSY_2", idle, CFE_ES_TASK_STACK_ALLOCATE, 16384, 100, 0), CFE_SUCCESS);
    CHECK_INT(CFE_ES_PoolCreateEx(&busy_pool, busy_memory, sizeof busy_memory, 1, &size, CFE_ES_USE_MUTEX), CFE_SUCCESS);
    CHECK_INT(CFE_SB_CreatePipe(&pipe, 2, "BUSY_P"), CFE_SUCCESS);
    busy = 1;
    idle();
}
static CFE_ES_AppRecord_t *busy_app(void)
{
    core_app("UNIT");
    CFE_ES_AppRecord_t *app = start_app(busy_main, "@{NAV|GNC}@", CFE_ES_AppType_EXTERNAL);
    CFE_ES_Global.RegisteredExternalApps = 3;
    AWAIT(busy);
    return app;
}
static int counted(void)
{
    return objects(OS_OBJECT_TYPE_OS_TASK) + objects(OS_OBJECT_TYPE_OS_MUTEX) + objects(OS_OBJECT_TYPE_OS_BINSEM) + objects(OS_OBJECT_TYPE_OS_QUEUE);
}

TEST(CFE_ES_CleanUpApp__takes_everything_of_the_application_away)
{
    CFE_ES_AppRecord_t *app = busy_app();
    CFE_ES_AppId_t      id  = CFE_ES_AppRecordGetID(app);
    unsigned            tasks = CFE_ES_Global.RegisteredTasks;
    int                 had   = counted();
    CHECK_INT(CFE_ES_CleanUpApp(id), CFE_SUCCESS);
    CHECK(!CFE_ES_AppRecordIsUsed(app));
    CHECK_INT(CFE_ES_Global.RegisteredExternalApps, 2);
    CHECK_INT(CFE_ES_Global.RegisteredTasks, tasks - 3);
    CHECK_INT(counted(), had - 3 - 2 - 1 - 1); /* tasks; the mutex and the pool's; the semaphore; the pipe */
    CHECK(!CFE_ES_MemPoolRecordIsUsed(CFE_ES_LocateMemPoolRecordByID(busy_pool)));
    for (int i = 0; i < OS_MAX_TASKS; i++)
        CHECK(!CFE_ES_TaskRecordIsUsed(&CFE_ES_Global.TaskTable[i]) || i == UNIT_TASK);
    CHECK(CFE_ES_AppRecordIsUsed(&CFE_ES_Global.AppTable[UNIT_APP])); /* the others stay */
    CHECK_INT(CFE_ES_CleanUpApp(id), CFE_ES_APP_CLEANUP_ERR);
    CHECK_HAS(syslog_text(), "is not valid for deletion");
    CHECK_INT(CFE_ES_Global.RegisteredExternalApps, 2);
}

TEST(CFE_ES_CleanUpApp__unloads_the_module)
{
    CFE_ES_AppId_t          id;
    CFE_ES_AppStartParams_t p = start_params("App_Main");
    core_app("UNIT");
    CHECK_INT(CFE_ES_AppCreate(&id, "@{NAV|GNC}@", &p), CFE_SUCCESS);
    CHECK(ran());
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MODULE), 1);
    CHECK_INT(CFE_ES_CleanUpApp(id), CFE_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MODULE), 0);
}

TEST(CFE_ES_CleanUpApp__goes_on_after_an_error)
{
    CFE_ES_AppRecord_t *app = busy_app();
    app->LoadStatus.ModuleId = OS_ObjectIdFromInteger(@{0xA0033|0xA0044}@);
    CHECK_INT(CFE_ES_CleanUpApp(CFE_ES_AppRecordGetID(app)), CFE_ES_APP_CLEANUP_ERR);
    CHECK_HAS(syslog_text(), "Unload failed");
    CHECK(!CFE_ES_AppRecordIsUsed(app));
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 0);
}

TEST(CFE_ES_CleanupTaskResources__deletes_the_task_and_what_it_made)
{
    CFE_ES_AppRecord_t *app = busy_app();
    CFE_ES_TaskId_t     id  = app->MainTaskId;
    int                 had = counted();
    CHECK_INT(CFE_ES_CleanupTaskResources(id), CFE_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 0);
    CHECK_INT(counted(), had - 3 - 2 - 1 - 1);
    CHECK_INT(CFE_ES_CleanupTaskResources(id), CFE_SUCCESS); /* gone already: fine */
}

TEST(CFE_ES_LockUserAppRecord__keeps_the_lock_only_for_a_running_application)
{
    es_up();
    CFE_ES_AppRecord_t *app = app_in(@{4|8}@, CFE_ES_AppState_RUNNING);
    CFE_ES_AppId_t      id  = CFE_ES_AppRecordGetID(app);
    strcpy(app->AppName, "@{NAV|GNC}@");
    app->Type = CFE_ES_AppType_EXTERNAL;
    CHECK(CFE_ES_LockUserAppRecord(id, "Test") == app);
    CHECK_INT(OS_MutSemGive(CFE_ES_Global.SharedDataMutex), OS_SUCCESS);
    app->AppState = CFE_ES_AppState_@{STOPPED|EARLY_INIT}@;
    CHECK(CFE_ES_LockUserAppRecord(id, "@{Test|Probe}@") == NULL);
    CHECK_HAS(syslog_text(), "Cannot @{Test Application NAV|Probe Application GNC}@, It is not running");
    app->Type = CFE_ES_AppType_CORE;
    CHECK(CFE_ES_LockUserAppRecord(id, "@{Test|Probe}@") == NULL);
    CHECK_HAS(syslog_text(), "Cannot @{Test|Probe}@ a CORE Application: @{NAV|GNC}@");
    CHECK(CFE_ES_LockUserAppRecord(CFE_ES_APPID_UNDEFINED, "@{Test|Probe}@") == NULL);
    CHECK_HAS(syslog_text(), "Invalid Application ID received for @{Test|Probe}@");
}

TEST(CFE_ES_CopyModuleBasicInfo__copies_the_symbol_and_the_file)
{
    CFE_ES_ModuleLoadParams_t from = { .InitSymbolName = "@{NAV_Main|GNC_Main}@", .FileName = "/cf/@{nav|gnc}@.so" };
    CFE_ES_AppInfo_t          to;
    memset(&to, 0xFF, sizeof to);
    CFE_ES_CopyModuleBasicInfo(&from, &to);
    CHECK_STR(to.EntryPoint, "@{NAV_Main|GNC_Main}@");
    CHECK_STR(to.FileName, "/cf/@{nav|gnc}@.so");
    memset(from.FileName, 'f', sizeof from.FileName);
    CFE_ES_CopyModuleBasicInfo(&from, &to);
    CHECK_INT(to.FileName[sizeof to.FileName - 1], 0);
}

TEST(CFE_ES_CopyModuleStatusInfo__copies_the_start_address)
{
    CFE_ES_ModuleLoadStatus_t from = { .InitSymbolAddress = @{0x12345678|0x7000}@ };
    CFE_ES_AppInfo_t          to   = { 0 };
    CFE_ES_CopyModuleStatusInfo(&from, &to);
    CHECK_INT(to.StartAddress, @{0x12345678|0x7000}@);
}

TEST(CFE_ES_CopyModuleAddressInfo__the_host_does_not_know_the_addresses)
{
    osal_id_t        id;
    CFE_ES_AppInfo_t to;
    es_up();
    CHECK_INT(OS_ModuleLoad(&id, "@{NAV|GNC}@", NULL, 0), OS_SUCCESS);
    for (int i = 0; i < 2; i++)
    {
        memset(&to, 0xFF, sizeof to);
        CFE_ES_CopyModuleAddressInfo(i ? OS_OBJECT_ID_UNDEFINED : id, &to);
        CHECK_INT(to.AddressesAreValid, 0);
        CHECK(to.CodeAddress == 0 && to.CodeSize == 0 && to.DataAddress == 0 && to.DataSize == 0 && to.BSSAddress == 0 && to.BSSSize == 0);
    }
}

/* Carry REQUEST out for an application whose code is linked in; BROKEN: its module cannot be unloaded. */
static CFE_ES_AppRecord_t *asked(uint32 request, const char *symbol, bool broken)
{
    static CFE_ES_AppId_t   id;
    CFE_ES_AppStartParams_t p = start_params("App_Main");
    if (!CFE_ES_Global.ResetDataPtr)
        core_app("UNIT"), all_events();
    CHECK_INT(CFE_ES_AppCreate(&id, "@{NAV|GNC}@", &p), CFE_SUCCESS);
    CHECK(ran());
    CFE_ES_AppRecord_t *app = CFE_ES_LocateAppRecordByID(id);
    app->ControlReq.AppControlRequest = request;
    strcpy(app->StartParams.BasicInfo.InitSymbolName, symbol);
    if (broken)
    {
        CHECK_INT(OS_ModuleUnload(app->LoadStatus.ModuleId), OS_SUCCESS);
        app->LoadStatus.ModuleId = OS_ObjectIdFromInteger(0xA0033);
    }
    app_ran = 0;
    CFE_ES_ProcessControlRequest(id);
    CHECK(!CFE_ES_AppRecordIsMatch(app, id)); /* gone in any case */
    return CFE_ES_LocateAppRecordByName("@{NAV|GNC}@");
}

TEST(CFE_ES_ProcessControlRequest__ends_the_application)
{
    static const struct { uint32 request; int event, error; const char *what; } ends[] = {
        { CFE_ES_RunStatus_APP_EXIT, CFE_ES_EXIT_APP_INF_EID, CFE_ES_EXIT_APP_ERR_EID, "Exit" },
        { CFE_ES_RunStatus_APP_ERROR, CFE_ES_ERREXIT_APP_INF_EID, CFE_ES_ERREXIT_APP_ERR_EID, "Exit" },
        { CFE_ES_RunStatus_SYS_DELETE, CFE_ES_STOP_INF_EID, CFE_ES_STOP_ERR3_EID, "Stop" } };
    char text[100];
    for (int i = 0; i < 3; i++)
    {
        CHECK(asked(ends[i].request, "App_Main", false) == NULL);
        sprintf(text, "%s Application @{NAV|GNC}@ Completed.", ends[i].what);
        CHECK_STR(event(ends[i].event), text);
        CHECK(asked(ends[i].request, "App_Main", true) == NULL);
        sprintf(text, "%s Application @{NAV|GNC}@ Failed: CleanUpApp Error 0x%08X.", ends[i].what, (unsigned)CFE_ES_APP_CLEANUP_ERR);
        CHECK_STR(event(ends[i].error), text);
    }
}

TEST(CFE_ES_ProcessControlRequest__starts_the_application_again)
{
    static const struct { uint32 request; int event, start, clean; const char *what; } again[] = {
        { CFE_ES_RunStatus_SYS_RESTART, CFE_ES_RESTART_APP_INF_EID, CFE_ES_RESTART_APP_ERR3_EID, CFE_ES_RESTART_APP_ERR4_EID, "Restart" },
        { CFE_ES_RunStatus_SYS_RELOAD, CFE_ES_RELOAD_APP_INF_EID, CFE_ES_RELOAD_APP_ERR3_EID, CFE_ES_RELOAD_APP_ERR4_EID, "Reload" } };
    char text[100];
    for (int i = 0; i < 2; i++)
    {
        CFE_ES_AppRecord_t *app = asked(again[i].request, "App_Main", false);
        CHECK(app != NULL && ran());
        CHECK_INT(app->StartParams.MainTaskInfo.Priority, @{70|90}@);
        sprintf(text, "%s Application @{NAV|GNC}@ Completed, AppID=%lu", again[i].what, CFE_RESOURCEID_TO_ULONG(CFE_ES_AppRecordGetID(app)));
        CHECK_STR(event(again[i].event), text);
        CHECK_INT(CFE_ES_CleanUpApp(CFE_ES_AppRecordGetID(app)), CFE_SUCCESS);

        CHECK(asked(again[i].request, "No_Such", false) == NULL);
        sprintf(text, "%s Application @{NAV|GNC}@ Failed: AppCreate Error 0x", again[i].what);
        CHECK_HAS(event(again[i].start), text);

        app = asked(again[i].request, "App_Main", true); /* it starts even if not all was cleaned up */
        CHECK(app != NULL && ran());
        CHECK_HAS(event(again[i].clean), "Failed: CleanUpApp Error 0x");
        CHECK_INT(CFE_ES_CleanUpApp(CFE_ES_AppRecordGetID(app)), CFE_SUCCESS);
        EVS_ClearLog();
    }
}

TEST(CFE_ES_ProcessControlRequest__removes_an_application_in_a_strange_state)
{
    CHECK(asked(CFE_ES_RunStatus_SYS_EXCEPTION, "App_Main", false) == NULL);
    CHECK_STR(event(CFE_ES_PCR_ERR1_EID), "ES_ProcControlReq: Invalid State Application @{NAV|GNC}@ EXCEPTION");
    CHECK(asked(@{77|1234}@, "App_Main", false) == NULL);
    CHECK_STR(event(CFE_ES_PCR_ERR2_EID), "ES_ProcControlReq: Unknown State Application @{NAV|GNC}@ ( @{77|1234}@ )");
}
