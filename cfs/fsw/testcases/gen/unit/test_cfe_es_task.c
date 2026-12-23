#include "cfe/modules/es/fsw/src/cfe_es_task.c"
#define UNIT_RESTARTS
#define COUNTS CFE_ES_Global.TaskData
#include "core.h"
#include "cfe_psp_memory.h"
#include "cfe/modules/config/fsw/src/cfe_config_priv.h"

TEST(CFE_ES_TaskMain__serves_its_pipe)
{
    check_core_task(CFE_ES_TaskMain, "CFE_ES", &CFE_ES_Global.TaskData.CmdPipe, CFE_ES_CMD_MID, CFE_ES_NOOP_CC, sizeof(CFE_ES_NoopCmd_t), &CFE_ES_Global.TaskData.CommandCounter, 1);
}
TEST(CFE_ES_TaskMain__restarts_the_processor_when_it_cannot_start) { check_core_task_failure(CFE_ES_TaskMain, "CFE_ES", "ES_CMD_PIPE"); }

TEST(CFE_ES_TaskInit__readies_housekeeping_and_announces_itself)
{
    uint8           osal[4], psp[4];
    CFE_SB_MsgId_t  id;
    uint32          size;
    cpuaddr         text;
    core_app("CFE_ES");
    CFE_ES_Global.TaskData.CommandCounter = @{3|4}@, CFE_ES_Global.TaskData.CommandErrorCounter = @{5|6}@;
    CHECK_INT(CFE_ES_TaskInit(), CFE_SUCCESS);
    CFE_ES_HousekeepingTlm_Payload_t *hk = &CFE_ES_Global.TaskData.HkPacket.Payload;
    CHECK_INT(CFE_ES_Global.TaskData.CommandCounter, 0);
    CHECK_INT(CFE_ES_Global.TaskData.CommandErrorCounter, 0);
    CFE_MSG_GetMsgId(CFE_MSG_PTR(CFE_ES_Global.TaskData.HkPacket.TelemetryHeader), &id);
    CHECK_INT(CFE_SB_MsgIdToValue(id), CFE_ES_HK_TLM_MID);
    CFE_MSG_GetMsgId(CFE_MSG_PTR(CFE_ES_Global.TaskData.OneAppPacket.TelemetryHeader), &id);
    CHECK_INT(CFE_SB_MsgIdToValue(id), CFE_ES_APP_TLM_MID);
    CFE_MSG_GetMsgId(CFE_MSG_PTR(CFE_ES_Global.TaskData.MemStatsPacket.TelemetryHeader), &id);
    CHECK_INT(CFE_SB_MsgIdToValue(id), CFE_ES_MEMSTATS_TLM_MID);
    CHECK_INT(hk->CFEMajorVersion, CFE_MAJOR_VERSION);
    CHECK_INT(hk->CFEMinorVersion, CFE_MINOR_VERSION);
    CHECK_INT(hk->CFERevision, CFE_REVISION);
    CHECK_INT(hk->CFEMissionRevision, CFE_MISSION_REV);
    OS_GetVersionNumber(osal), CFE_PSP_GetVersionNumber(psp);
    CHECK_INT(memcmp(osal, (uint8[]) { hk->OSALMajorVersion, hk->OSALMinorVersion, hk->OSALRevision, hk->OSALMissionRevision }, 4), 0);
    CHECK_INT(memcmp(psp, (uint8[]) { hk->PSPMajorVersion, hk->PSPMinorVersion, hk->PSPRevision, hk->PSPMissionRevision }, 4), 0);
    if (CFE_PSP_GetCFETextSegmentInfo(&text, &size) == CFE_PSP_SUCCESS)
        CHECK_INT(hk->CFECoreChecksum, CFE_ES_CalculateCRC((void *)text, size, 0, CFE_MISSION_ES_DEFAULT_CRC));
    else
        CHECK_INT(hk->CFECoreChecksum, 0xFFFF);
    CHECK_HAS(event(CFE_ES_INIT_INF_EID), "cFE ES Initialized: ");
    CHECK_HAS(event(CFE_ES_INITSTATS_INF_EID), "cFS Versions: cfe ");
    CHECK_INT(CFE_ES_Global.ResetDataPtr->SystemLogMode, CFE_ES_LogMode_OVERWRITE);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 1); /* the background task */
}
TEST(CFE_ES_TaskInit__after_a_processor_reset_keeps_the_system_log)
{
    core_app("CFE_ES");
    CFE_ES_Global.ResetDataPtr->ResetVars.ResetType = CFE_PSP_RST_TYPE_PROCESSOR;
    CHECK_INT(CFE_ES_TaskInit(), CFE_SUCCESS);
    CHECK_INT(CFE_ES_Global.ResetDataPtr->SystemLogMode, CFE_ES_LogMode_DISCARD);
}

static void cannot(int what, int32 expected, const char *text)
{
    osal_id_t       id;
    CFE_SB_PipeId_t other;
    core_up();
    if (what != 0)
        as_app("CFE_ES");
    if (what == 1)
        CHECK_INT(CFE_SB_CreatePipe(&other, 1, "ES_CMD_PIPE"), CFE_SUCCESS);
    if (what == 2)
        use_up_routes(0);
    if (what == 3)
        use_up_routes(1);
    if (what == 4)
        CHECK_INT(OS_BinSemCreate(&id, "ES_BG_SEM", 0, 0), OS_SUCCESS);
    CHECK_INT(CFE_ES_TaskInit(), expected);
    CHECK_HAS(syslog_text(), text);
}
TEST(CFE_ES_TaskInit__reports_what_it_could_not_do)
{
    CHECK_EXITS(cannot(0, CFE_EVS_APP_ILLEGAL_APP_ID, "CFE_EVS_Register Failed"), 0);
    CHECK_EXITS(cannot(1, CFE_SB_PIPE_CR_ERR, "Cannot Create SB Pipe"), 0);
    CHECK_EXITS(cannot(2, CFE_SB_MAX_MSGS_MET, "Cannot Subscribe to HK packet"), 0);
    CHECK_EXITS(cannot(3, CFE_SB_MAX_MSGS_MET, "Cannot Subscribe to ES ground commands"), 0);
    CHECK_EXITS(cannot(4, CFE_STATUS_EXTERNAL_RESOURCE_FAIL, "Error initializing background task"), 0);
}

/* ---- commands ---- */
#define CMD(type) static CFE_ES_##type##Cmd_t cmd
static void es_ready(void)
{
    core_app("CFE_ES");
    CHECK_INT(CFE_ES_TaskInit(), CFE_SUCCESS);
    all_events();
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
    CHECK(mkdir("ram", 0700) == 0 || errno == EEXIST);
    CHECK_INT(OS_FileSysAddFixedMap(&(osal_id_t) { 0 }, "./ram", "/ram"), OS_SUCCESS); /* the volatile disk */
}
static CFE_ES_AppRecord_t *running(const char *name)
{
    CFE_ES_AppRecord_t *app = app_in(5, CFE_ES_AppState_RUNNING);
    app->Type                         = CFE_ES_AppType_EXTERNAL;
    app->ControlReq.AppControlRequest = CFE_ES_RunStatus_APP_RUN;
    strcpy(app->AppName, name);
    CHECK(close(creat("cf/app.so", 0600)) == 0);
    strcpy(app->StartParams.BasicInfo.FileName, "/cf/app.so");
    return app;
}
static void library(const char *name)
{
    CFE_ES_LibRecordSetUsed(&CFE_ES_Global.LibTable[2], CFE_ResourceId_FromInteger(CFE_ES_LIBID_BASE + 2));
    strcpy(CFE_ES_Global.LibTable[2].LibName, name);
}
/* A file's contents after its header, whose subtype must be SUBTYPE; its size. */
static char   contents[40000];
static size_t file_of(const char *path, uint32 subtype)
{
    CFE_FS_Header_t header;
    int             fd = open(path, O_RDONLY);
    CHECK(fd >= 0);
    CHECK_INT(read(fd, &header, sizeof header), sizeof header);
    CHECK_INT(header.SubType, __builtin_bswap32(subtype));
    ssize_t n = read(fd, contents, sizeof contents);
    close(fd);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
    return n;
}
/* A command that writes a file must report in event CREATE that it cannot, and in WRITE, with STATUS,
   that the file cannot grow beyond its header, or beyond a part of it (event HEADER). */
#define CHECK_FILE_ERRORS(call, field, create, header, write)                \
    do { strcpy(field, "/@{nowhere|x}@/f.log");                              \
         CHECK_REFUSED(call, create, "");                                    \
         memset(field, 0, sizeof field), strcpy(field, "/@{cf|ram}@/");                                     \
         CHECK_REFUSED(call, create, "");                                    \
         strcpy(field, "/cf/f.log");                                         \
         file_limit(@{20|63}@);                                              \
         call;                                                               \
         file_limit(sizeof(CFE_FS_Header_t) + @{7|0}@);                      \
         call;                                                               \
         file_limit(0);                                                      \
         CHECK(*event(header) && *event(write));                             \
         CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0); } while (0)

TEST(CFE_ES_ClearERLogCmd__empties_the_log)
{
    CMD(ClearERLog);
    es_ready();
    CFE_ES_ResetData_t *data = CFE_ES_Global.ResetDataPtr;
    memset(data->ERLog, @{0x55|1}@, sizeof data->ERLog);
    data->ERLogIndex = 3, data->ERLogEntries = @{23|3}@;
    CHECK_DONE(CFE_ES_ClearERLogCmd(&cmd), CFE_ES_ERLOG1_INF_EID, "Cleared ES Exception and Reset Log data");
    CHECK_ZERO(data->ERLog);
    CHECK_INT(data->ERLogIndex, 0);
    CHECK_INT(data->ERLogEntries, 0);
}

TEST(CFE_ES_ClearSysLogCmd__empties_the_log)
{
    CMD(ClearSysLog);
    es_ready();
    CFE_ES_WriteToSysLog("@{a line|text}@\n");
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_DONE(CFE_ES_ClearSysLogCmd(&cmd), CFE_ES_SYSLOG1_INF_EID, "Cleared Executive Services log data"));
    CHECK_STR(syslog_text(), "");
}

TEST(CFE_ES_DeleteCDSCmd__deletes_a_block_or_says_why_not)
{
    CMD(DeleteCDS);
    CFE_ES_CDSHandle_t h;
    es_ready();
    CHECK_INT(CFE_ES_RegisterCDSEx(&h, 100, "@{NAV|GNC}@.state", false), CFE_SUCCESS);
    strcpy(cmd.Payload.CdsName, "@{NAV|GNC}@.state");
    CFE_ES_AppRecord_t *app = running("@{NAV|GNC}@");
    CHECK_REFUSED(CFE_ES_DeleteCDSCmd(&cmd), CFE_ES_CDS_OWNER_ACTIVE_EID, "CDS '@{NAV|GNC}@.state' not deleted because owning app is active");
    CFE_ES_AppRecordSetFree(app);
    CHECK_DONE(CFE_ES_DeleteCDSCmd(&cmd), CFE_ES_CDS_DELETED_INFO_EID, "Successfully removed '@{NAV|GNC}@.state' from CDS");
    CHECK_REFUSED(CFE_ES_DeleteCDSCmd(&cmd), CFE_ES_CDS_NAME_ERR_EID, "Unable to locate '@{NAV|GNC}@.state' in CDS Registry");
    CHECK_INT(CFE_ES_RegisterCDSEx(&h, 100, "@{NAV|GNC}@.state", true), CFE_SUCCESS);
    CHECK_REFUSED(CFE_ES_DeleteCDSCmd(&cmd), CFE_ES_CDS_DELETE_TBL_ERR_EID, "CDS '@{NAV|GNC}@.state' is a Critical Table CDS.");
    CFE_ES_CDS_RegRec_t *r = CFE_ES_LocateCDSBlockRecordByID(h);
    r->Table               = false;
    memset((char *)CFE_PSP_ReservedMemoryMap.CDSMemory.BlockPtr + r->BlockOffset - 24, 0x5C, 24);
    CHECK_REFUSED(CFE_ES_DeleteCDSCmd(&cmd), CFE_ES_CDS_DELETE_ERR_EID, "Error while deleting '@{NAV|GNC}@.state' from CDS");
}

TEST(CFE_ES_DumpCDSRegistryCmd__writes_the_blocks_in_use)
{
    CMD(DumpCDSRegistry);
    CFE_ES_CDSHandle_t      a, b;
    CFE_ES_CDSRegDumpRec_t *r = (void *)contents;
    es_ready();
    CHECK_INT(CFE_ES_RegisterCDSEx(&a, @{100|300}@, "@{NAV|GNC}@.state", false), CFE_SUCCESS);
    CHECK_INT(CFE_ES_RegisterCDSEx(&b, 40, "TBL.x", true), CFE_SUCCESS);
    strcpy(cmd.Payload.DumpFilename, "/cf/@{cds|c2}@.log");
    CHECK_DONE(CFE_ES_DumpCDSRegistryCmd(&cmd), CFE_ES_CDS_REG_DUMP_INF_EID, "Successfully dumped CDS Registry to '/cf/@{cds|c2}@.log':Size=");
    CHECK_HAS(event(CFE_ES_CDS_REG_DUMP_INF_EID), "Entries=3");
    CHECK_INT(file_of("cf/@{cds|c2}@.log", CFE_FS_SubType_ES_CDS_REG), 3 * sizeof *r);
    r++; /* the first one is that of Table Services */
    CHECK_STR(r[0].Name, "@{NAV|GNC}@.state");
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(r[0].Size), @{100|300}@);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(r[0].Handle, a) && !r[0].Table);
    CHECK_STR(r[1].Name, "TBL.x");
    CHECK(CFE_RESOURCEID_TEST_EQUAL(r[1].Handle, b) && r[1].Table);
    CHECK_FILE_ERRORS(CFE_ES_DumpCDSRegistryCmd(&cmd), cmd.Payload.DumpFilename, CFE_ES_CREATING_CDS_DUMP_ERR_EID, CFE_ES_WRITE_CFE_HDR_ERR_EID, CFE_ES_CDS_DUMP_ERR_EID);
    cmd.Payload.DumpFilename[0] = 0; /* the configured name */
    CHECK_DONE(CFE_ES_DumpCDSRegistryCmd(&cmd), CFE_ES_CDS_REG_DUMP_INF_EID, "'/ram/cfe_cds_reg.log'");
}

TEST(CFE_ES_QueryAllCmd__writes_the_applications_and_the_libraries)
{
    CMD(QueryAll);
    CFE_ES_AppInfo_t *r = (void *)contents;
    es_ready();
    running("@{NAV|GNC}@"), library("@{MATH|CRC}@");
    strcpy(cmd.Payload.FileName, "@{apps.log|/cf/apps.log}@"); /* in /ram, if it has no path */
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_DONE(CFE_ES_QueryAllCmd(&cmd), CFE_ES_ALL_APPS_EID, "App Info file written to /@{ram|cf}@/apps.log, Entries=3, FileSize="));
    CHECK_INT(file_of("@{ram|cf}@/apps.log", CFE_FS_SubType_ES_QUERYALL), 3 * sizeof *r);
    CHECK_STR(r[0].Name, "@{NAV|GNC}@");
    CHECK_INT(r[0].Type, CFE_ES_AppType_EXTERNAL);
    CHECK_STR(r[1].Name, "CFE_ES"); /* the test itself */
    CHECK_STR(r[2].Name, "@{MATH|CRC}@");
    CHECK_INT(r[2].Type, CFE_ES_AppType_LIBRARY);
    CHECK_FILE_ERRORS(CFE_ES_QueryAllCmd(&cmd), cmd.Payload.FileName, CFE_ES_OSCREATE_ERR_EID, CFE_ES_WRHDR_ERR_EID, CFE_ES_TASKWR_ERR_EID);
    cmd.Payload.FileName[0] = 0;
    CHECK_DONE(CFE_ES_QueryAllCmd(&cmd), CFE_ES_ALL_APPS_EID, " /ram/cfe_es_app_info.log,");
}

TEST(CFE_ES_QueryAllTasksCmd__writes_the_tasks)
{
    CMD(QueryAllTasks);
    CFE_ES_TaskInfo_t *r = (void *)contents;
    es_ready();
    CFE_ES_TaskRecord_t *task = &CFE_ES_Global.TaskTable[UNIT_TASK];
    strcpy(task->TaskName, "@{MAIN|FIRST}@");
    task->ExecutionCounter = @{321|77}@;
    strcpy(cmd.Payload.FileName, "@{tasks.log|/cf/tasks.log}@");
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_DONE(CFE_ES_QueryAllTasksCmd(&cmd), CFE_ES_TASKINFO_EID, "Task Info file written to /@{ram|cf}@/tasks.log, Entries=2, FileSize="));
    CHECK_INT(file_of("@{ram|cf}@/tasks.log", CFE_FS_SubType_ES_QUERYALLTASKS), 2 * sizeof *r);
    int at = strcmp(r[0].TaskName, "@{MAIN|FIRST}@") != 0;
    CHECK_STR(r[at].TaskName, "@{MAIN|FIRST}@");
    CHECK_STR(r[at].AppName, "CFE_ES");
    CHECK_INT(r[at].ExecutionCounter, @{321|77}@);
    CHECK_STR(r[1 - at].TaskName, "ES_BG_TASK");
    CHECK_FILE_ERRORS(CFE_ES_QueryAllTasksCmd(&cmd), cmd.Payload.FileName, CFE_ES_TASKINFO_OSCREATE_ERR_EID, CFE_ES_TASKINFO_WRHDR_ERR_EID, CFE_ES_TASKINFO_WR_ERR_EID);
    cmd.Payload.FileName[0] = 0;
    CHECK_DONE(CFE_ES_QueryAllTasksCmd(&cmd), CFE_ES_TASKINFO_EID, " /ram/cfe_es_taskinfo.log,");
}

TEST(CFE_ES_QueryOneCmd__sends_the_data_of_an_application_or_a_library)
{
    CMD(QueryOne);
    es_ready();
    hear(CFE_ES_APP_TLM_MID);
    running("@{NAV|GNC}@"), library("@{MATH|CRC}@");
    for (int i = 0; i < 2; i++)
    {
        const char *name = i ? "@{MATH|CRC}@" : "@{NAV|GNC}@";
        strcpy(cmd.Payload.Application, name);
        CHECK_DONE(CFE_ES_QueryOneCmd(&cmd), CFE_ES_ONE_APP_EID, i ? "Sent @{MATH|CRC}@ application data" : "Sent @{NAV|GNC}@ application data");
        const CFE_ES_OneAppTlm_t *tlm = heard(CFE_ES_APP_TLM_MID);
        CHECK(tlm != NULL);
        CHECK_STR(tlm->Payload.AppInfo.Name, name);
        CHECK_INT(tlm->Payload.AppInfo.Type, i ? CFE_ES_AppType_LIBRARY : CFE_ES_AppType_EXTERNAL);
    }
    strcpy(cmd.Payload.Application, "@{NOBODY|nav}@");
    CHECK_REFUSED(CFE_ES_QueryOneCmd(&cmd), CFE_ES_ONE_APPID_ERR_EID, "Failed to send @{NOBODY|nav}@ application data: GetAppIDByName Failed");
    CHECK(heard(CFE_ES_APP_TLM_MID) == NULL);
    strcpy(cmd.Payload.Application, "@{NAV|GNC}@");
    CFE_MSG_SetSize(CFE_MSG_PTR(CFE_ES_Global.TaskData.OneAppPacket.TelemetryHeader), 65000); /* more than the bus takes */
    CHECK_REFUSED(CFE_ES_QueryOneCmd(&cmd), CFE_ES_ONE_ERR_EID, "Failed to send @{NAV|GNC}@ application data, RC = 0x");
}

TEST(CFE_ES_FileWriteByteCntErr__reports_the_file)
{
    core_app("CFE_ES");
    CFE_ES_FileWriteByteCntErr("/cf/@{a|b}@.log", @{100|64}@, @{-1|12}@);
    CHECK_STR(event(CFE_ES_FILEWRITE_ERR_EID), "File write,byte cnt err,file /cf/@{a|b}@.log,request=@{100|64}@,status=0x@{ffffffff|0000000c}@");
}

static const char *event_at(int i) { return CFE_EVS_Global.EVS_LogPtr->LogEntry[i].Payload.Message; }
TEST(CFE_ES_GenerateBuildInfoEvents__tells_who_built_it_and_when)
{
    static char text[200];
    core_app("CFE_ES");
    CFE_Config_SetString(CFE_CONFIGID_CORE_BUILDINFO_DATE, "@{today|202612}@");
    CFE_Config_SetString(CFE_CONFIGID_CORE_BUILDINFO_USER, "@{me|you}@");
    CFE_Config_SetString(CFE_CONFIGID_CORE_BUILDINFO_HOST, "@{here|there}@");
    CFE_ES_GenerateBuildInfoEvents();
    sprintf(text, "Build @{today by me@here|202612 by you@there}@, config %s", GLOBAL_CONFIGDATA.Config);
    CHECK_STR(event(CFE_ES_BUILD_INF_EID), text);
    CFE_ES_AppRecordSetFree(&CFE_ES_Global.AppTable[UNIT_APP]);
    CFE_ES_GenerateBuildInfoEvents(); /* now nobody may send events */
    CHECK_HAS(syslog_text(), "Error sending build info event");
}

TEST(CFE_ES_GenerateSingleVersionEvent__gives_the_version_of_a_module)
{
    core_app("CFE_ES");
    CFE_Config_SetString(CFE_CONFIGID_MOD_SRCVER_@{CI|TO}@_LAB, "v@{1.2|3}@");
    CHECK_INT(CFE_ES_GenerateSingleVersionEvent("@{Module|Thing}@", "@{CI_LAB|x}@", CFE_CONFIGID_MOD_SRCVER_@{CI|TO}@_LAB), CFE_SUCCESS);
    CHECK_STR(event(CFE_ES_VERSION_INF_EID), "Version Info: @{Module CI_LAB|Thing x}@, version v@{1.2|3}@");
    CFE_ES_AppRecordSetFree(&CFE_ES_Global.AppTable[UNIT_APP]);
    CHECK(CFE_ES_GenerateSingleVersionEvent("a", "b", CFE_CONFIGID_MISSION_SRCVER) != CFE_SUCCESS);
}

TEST(CFE_ES_GenerateVersionEvents__lists_the_mission_and_its_modules)
{
    static char text[200];
    core_app("CFE_ES");
    all_events();
    CFE_Config_SetString(CFE_CONFIGID_MISSION_SRCVER, "@{m1|m2}@");
    memset(&CFE_Config_Global.Table[CFE_ConfigIdOffset_MOD_SRCVER_CORE_API], 0, 21 * sizeof CFE_Config_Global.Table[0]);
    CFE_Config_SetString(CFE_CONFIGID_MOD_SRCVER_@{ES|SB}@, "v5");
    CFE_Config_SetString(CFE_CONFIGID_MOD_SRCVER_PSP, "@{v6|v7}@");
    CFE_ES_GenerateVersionEvents();
    sprintf(text, "Version Info: Mission %s, version @{m1|m2}@", GLOBAL_CONFIGDATA.MissionName);
    CHECK_STR(event_at(0), text);
    CHECK_STR(event_at(1), "Version Info: Module @{ES|SB}@, version v5");
    CHECK_STR(event_at(2), "Version Info: Module PSP, version @{v6|v7}@");
    CHECK_INT(CFE_EVS_Global.EVS_LogPtr->Next, 3);
    CFE_ES_AppRecordSetFree(&CFE_ES_Global.AppTable[UNIT_APP]);
    CFE_ES_GenerateVersionEvents();
    CHECK_HAS(syslog_text(), "Error sending mission version event");
}

TEST(CFE_ES_ModSrcVerCallback__takes_only_the_versions_of_modules)
{
    core_app("CFE_ES");
    CFE_Config_SetString(CFE_CONFIGID_MOD_SRCVER_EVS, "v@{8|9}@");
    CFE_ES_ModSrcVerCallback(NULL, CFE_CONFIGID_MISSION_SRCVER, "@{MISSION_SRCVER|MOD_SRC}@");
    CHECK_INT(CFE_EVS_Global.EVS_LogPtr->Next, 0);
    CFE_ES_ModSrcVerCallback(NULL, CFE_CONFIGID_MOD_SRCVER_EVS, "MOD_SRCVER_@{EVS|ANY}@");
    CHECK_STR(event(CFE_ES_VERSION_INF_EID), "Version Info: Module @{EVS|ANY}@, version v@{8|9}@");
}

TEST(CFE_ES_NoopCmd__tells_the_versions)
{
    CMD(Noop);
    static char text[200];
    es_ready();
    CHECK_DONE(CFE_ES_NoopCmd(&cmd), CFE_ES_NOOP_INF_EID, "No-op command:\n cFS Versions: cfe " CFE_SRC_VERSION);
    snprintf(text, sizeof text, ", osal %s, psp %s", OS_GetVersionString(), CFE_PSP_GetVersionString());
    CHECK_HAS(event(CFE_ES_NOOP_INF_EID), text);
    CHECK_HAS(event(CFE_ES_BUILD_INF_EID), "Build ");
}

TEST(CFE_ES_OverWriteSysLogCmd__sets_the_mode)
{
    CMD(OverWriteSysLog);
    es_ready();
    for (int i = 0; i < 2; i++)
    {
        cmd.Payload.Mode = i ? CFE_ES_LogMode_@{OVERWRITE|DISCARD}@ : CFE_ES_LogMode_@{DISCARD|OVERWRITE}@;
        CHECK_DONE(CFE_ES_OverWriteSysLogCmd(&cmd), CFE_ES_SYSLOGMODE_EID, i ? "Mode setting = @{0|1}@" : "Mode setting = @{1|0}@");
        CHECK_INT(CFE_ES_Global.ResetDataPtr->SystemLogMode, cmd.Payload.Mode);
    }
    cmd.Payload.Mode = @{2|99}@;
    CHECK_REFUSED(CFE_ES_OverWriteSysLogCmd(&cmd), CFE_ES_ERR_SYSLOGMODE_EID, "Invalid Mode setting = @{2|99}@");
    CHECK_INT(CFE_ES_Global.ResetDataPtr->SystemLogMode, CFE_ES_LogMode_@{OVERWRITE|DISCARD}@);
}

TEST(CFE_ES_StopAppCmd__asks_the_application_to_stop)
{
    CMD(StopApp);
    es_ready();
    CFE_ES_AppRecord_t *app = running("@{NAV|GNC}@");
    strcpy(cmd.Payload.Application, "@{NAV|GNC}@");
    CHECK_DONE(CFE_ES_StopAppCmd(&cmd), CFE_ES_STOP_DBG_EID, "Stop Application @{NAV|GNC}@ Initiated.");
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_SYS_DELETE);
    app->AppState = CFE_ES_AppState_WAITING;
    CHECK_REFUSED(CFE_ES_StopAppCmd(&cmd), CFE_ES_STOP_ERR1_EID, "Stop Application @{NAV|GNC}@ Failed, RC = 0x");
    strcpy(cmd.Payload.Application, "@{NOBODY|nav}@");
    CHECK_REFUSED(CFE_ES_StopAppCmd(&cmd), CFE_ES_STOP_ERR2_EID, "Stop Application @{NOBODY|nav}@, GetAppIDByName failed. RC = 0x");
}

TEST(CFE_ES_RestartAppCmd__asks_the_application_to_restart)
{
    CMD(RestartApp);
    es_ready();
    CFE_ES_AppRecord_t *app = running("@{NAV|GNC}@");
    strcpy(cmd.Payload.Application, "@{NAV|GNC}@");
    CHECK_DONE(CFE_ES_RestartAppCmd(&cmd), CFE_ES_RESTART_APP_DBG_EID, "Restart Application @{NAV|GNC}@ Initiated.");
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_SYS_RESTART);
    strcpy(app->StartParams.BasicInfo.FileName, "/cf/gone.so");
    CHECK_REFUSED(CFE_ES_RestartAppCmd(&cmd), CFE_ES_RESTART_APP_ERR1_EID, "Restart Application @{NAV|GNC}@ Failed, RC = 0x");
    strcpy(cmd.Payload.Application, "@{NOBODY|nav}@");
    CHECK_REFUSED(CFE_ES_RestartAppCmd(&cmd), CFE_ES_RESTART_APP_ERR2_EID, "Restart Application @{NOBODY|nav}@, GetAppIDByName failed. RC = 0x");
}

TEST(CFE_ES_ReloadAppCmd__asks_the_application_to_reload)
{
    CMD(ReloadApp);
    es_ready();
    CFE_ES_AppRecord_t *app = running("@{NAV|GNC}@");
    CHECK(close(creat("cf/@{new|v2}@.so", 0600)) == 0);
    strcpy(cmd.Payload.Application, "@{NAV|GNC}@");
    strcpy(cmd.Payload.AppFileName, "@{new|/cf/v2}@"); /* the path and the extension are added */
    CHECK_DONE(CFE_ES_ReloadAppCmd(&cmd), CFE_ES_RELOAD_APP_DBG_EID, "Reload Application @{NAV|GNC}@ Initiated.");
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_SYS_RELOAD);
    CHECK_STR(app->StartParams.BasicInfo.FileName, "/cf/@{new|v2}@.so");
    strcpy(cmd.Payload.AppFileName, "gone");
    CHECK_REFUSED(CFE_ES_ReloadAppCmd(&cmd), CFE_ES_RELOAD_APP_ERR1_EID, "Reload Application @{NAV|GNC}@ Failed, RC = 0x");
    cmd.Payload.AppFileName[0] = 0; /* there is no default */
    CHECK_REFUSED(CFE_ES_ReloadAppCmd(&cmd), CFE_ES_RELOAD_APP_ERR1_EID, "Reload Application @{NAV|GNC}@ Failed, RC = 0x");
    strcpy(cmd.Payload.Application, "@{NOBODY|nav}@");
    CHECK_REFUSED(CFE_ES_ReloadAppCmd(&cmd), CFE_ES_RELOAD_APP_ERR2_EID, "Reload Application @{NOBODY|nav}@, GetAppIDByName failed. RC = 0x");
}

static volatile int app_ran;
static void         app_main(void)
{
    app_ran = 1;
    while (1)
        OS_TaskDelay(10);
}
OS_static_symbol_record_t OS_STATIC_SYMBOL_TABLE[] = { { "App_Main", app_main, "@{NAV|GNC}@" }, { NULL } };

TEST(CFE_ES_StartAppCmd__starts_an_application)
{
    CMD(StartApp);
    CFE_ES_AppId_t id;
    es_ready();
    strcpy(cmd.Payload.Application, "@{NAV|GNC}@");
    strcpy(cmd.Payload.AppEntryPoint, "App_Main");
    strcpy(cmd.Payload.AppFileName, "@{nav|gnc}@");
    cmd.Payload.StackSize       = CFE_ES_MEMOFFSET_C(@{0|40000}@);
    cmd.Payload.ExceptionAction = CFE_ES_ExceptionAction_@{PROC_RESTART|RESTART_APP}@;
    cmd.Payload.Priority        = @{255|100}@;
    CHECK_DONE(CFE_ES_StartAppCmd(&cmd), CFE_ES_START_INF_EID, "Started @{NAV from /cf/nav|GNC from /cf/gnc}@.so, AppID = ");
    AWAIT(app_ran);
    CHECK_INT(CFE_ES_GetAppIDByName(&id, "@{NAV|GNC}@"), CFE_SUCCESS);
    CFE_ES_AppRecord_t *app = CFE_ES_LocateAppRecordByID(id);
    CHECK_INT(app->StartParams.MainTaskInfo.StackSize, @{8192|40000}@); /* 0 is the configured size */
    CHECK_INT(app->StartParams.MainTaskInfo.Priority, @{255|100}@);
    CHECK_INT(app->StartParams.ExceptionAction, CFE_ES_ExceptionAction_@{PROC_RESTART|RESTART_APP}@);
    CHECK_REFUSED(CFE_ES_StartAppCmd(&cmd), CFE_ES_START_ERR_EID, "Failed to start @{NAV from /cf/nav|GNC from /cf/gnc}@.so, RC = 0x"); /* it runs already */
}

TEST(CFE_ES_StartAppCmd__refuses_what_is_incomplete)
{
    CMD(StartApp);
    es_ready();
    CFE_ES_StartAppCmd_Payload_t *p = &cmd.Payload;
    p->ExceptionAction = @{2|77}@;
    CHECK_REFUSED(CFE_ES_StartAppCmd(&cmd), CFE_ES_START_INVALID_FILENAME_ERR_EID, "invalid filename");
    strcpy(p->AppFileName, "@{nav|gnc}@");
    CHECK_REFUSED(CFE_ES_StartAppCmd(&cmd), CFE_ES_START_INVALID_ENTRY_POINT_ERR_EID, "App Entry Point is empty");
    strcpy(p->AppEntryPoint, "App_Main");
    CHECK_REFUSED(CFE_ES_StartAppCmd(&cmd), CFE_ES_START_NULL_APP_NAME_ERR_EID, "App Name is empty");
    strcpy(p->Application, "@{NAV|GNC}@");
    if (sizeof p->Priority > 1)
    {
        p->Priority = 256;
        CHECK_REFUSED(CFE_ES_StartAppCmd(&cmd), CFE_ES_START_PRIORITY_ERR_EID, "Priority is too large: 256");
        p->Priority = 100;
    }
    CHECK_REFUSED(CFE_ES_StartAppCmd(&cmd), CFE_ES_START_EXC_ACTION_ERR_EID, "Invalid Exception Action: @{2|77}@");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MODULE), 0);
}

TEST(CFE_ES_ResetCountersCmd__clears_both_counters)
{
    CMD(ResetCounters);
    es_ready();
    COUNTS.CommandCounter = @{3|200}@, COUNTS.CommandErrorCounter = @{4|100}@;
    CHECK_INT(CFE_ES_ResetCountersCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(COUNTS.CommandCounter, 0);
    CHECK_INT(COUNTS.CommandErrorCounter, 0);
    CHECK_HAS(event(CFE_ES_RESET_INF_EID), "Reset Counters command");
}

TEST(CFE_ES_ResetPRCountCmd__clears_the_count)
{
    CMD(ResetPRCount);
    es_ready();
    CFE_ES_Global.ResetDataPtr->ResetVars.ProcessorResetCount = @{2|5}@;
    CHECK_DONE(CFE_ES_ResetPRCountCmd(&cmd), CFE_ES_RESET_PR_COUNT_EID, "Set Processor Reset Count to Zero");
    CHECK_INT(CFE_ES_Global.ResetDataPtr->ResetVars.ProcessorResetCount, 0);
}

TEST(CFE_ES_SetMaxPRCountCmd__sets_the_limit)
{
    CMD(SetMaxPRCount);
    es_ready();
    cmd.Payload.MaxPRCount = @{7|300}@;
    CHECK_DONE(CFE_ES_SetMaxPRCountCmd(&cmd), CFE_ES_SET_MAX_PR_COUNT_EID, "Maximum Processor Reset Count set to: @{7|300}@");
    CHECK_INT(CFE_ES_Global.ResetDataPtr->ResetVars.MaxProcessorResetCount, @{7|300}@);
}

TEST(CFE_ES_RestartCmd__restarts_the_processor)
{
    CMD(Restart);
    es_ready();
    cmd.Payload.RestartType = @{0|3}@;
    CHECK_REFUSED(CFE_ES_RestartCmd(&cmd), CFE_ES_BOOT_ERR_EID, "Invalid cFE restart type: @{0|3}@");
    CHECK_INT(restarted, 0);
    cmd.Payload.RestartType = CFE_PSP_RST_TYPE_PROCESSOR;
    CFE_ES_RestartCmd(&cmd);
    CHECK_INT(restarted, CFE_PSP_RST_TYPE_PROCESSOR);
    cmd.Payload.RestartType = CFE_PSP_RST_TYPE_POWERON;
    CFE_ES_RestartCmd(&cmd);
    CHECK_INT(restarted, CFE_PSP_RST_TYPE_POWERON);
}

TEST(CFE_ES_SendHkCmd__sends_the_state_of_the_system)
{
    CMD(SendHk);
    es_ready();
    hear(CFE_ES_HK_TLM_MID);
    CFE_ES_ResetData_t *data = CFE_ES_Global.ResetDataPtr;
    COUNTS.CommandCounter = @{11|21}@, COUNTS.CommandErrorCounter = @{12|22}@;
    data->SystemLogEndIdx = @{1300|2300}@, data->SystemLogEntryNum = @{14|24}@, data->SystemLogMode = CFE_ES_LogMode_@{OVERWRITE|DISCARD}@;
    data->ERLogIndex = @{15|5}@, data->ERLogEntries = @{16|26}@;
    CFE_ES_Global.RegisteredCoreApps = @{5|6}@, CFE_ES_Global.RegisteredExternalApps = @{17|27}@, CFE_ES_Global.RegisteredTasks = @{18|28}@, CFE_ES_Global.RegisteredLibs = @{19|29}@;
    data->ResetVars.ResetType = @{1|2}@, data->ResetVars.ResetSubtype = @{3|4}@, data->ResetVars.ProcessorResetCount = @{31|41}@, data->ResetVars.MaxProcessorResetCount = @{32|42}@, data->ResetVars.BootSource = @{33|43}@;
    CFE_ES_PerfMetaData_t *perf = &data->Perf.MetaData;
    perf->State = @{1|2}@, perf->Mode = @{2|1}@, perf->TriggerCount = @{34|44}@, perf->DataStart = @{35|45}@, perf->DataEnd = @{36|46}@, perf->DataCount = @{37|47}@;
    CFE_ES_Global.BackgroundPerfDumpState.CurrentState = CFE_ES_PerfDumpState_INIT;
    memset(&CFE_ES_Global.TaskData.HkPacket.Payload, 0xFF, sizeof CFE_ES_Global.TaskData.HkPacket.Payload);
    CHECK_INT(CFE_ES_SendHkCmd(&cmd), CFE_SUCCESS);
    const CFE_ES_HousekeepingTlm_t *tlm = heard(CFE_ES_HK_TLM_MID);
    CHECK(tlm != NULL);
    const CFE_ES_HousekeepingTlm_Payload_t *hk = &tlm->Payload;
    CHECK_INT(hk->CommandCounter, @{11|21}@);
    CHECK_INT(hk->CommandErrorCounter, @{12|22}@);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(hk->SysLogBytesUsed), @{1300|2300}@);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(hk->SysLogSize), 3072);
    CHECK_INT(hk->SysLogEntries, @{14|24}@);
    CHECK_INT(hk->SysLogMode, CFE_ES_LogMode_@{OVERWRITE|DISCARD}@);
    CHECK_INT(hk->ERLogIndex, @{15|5}@);
    CHECK_INT(hk->ERLogEntries, @{16|26}@);
    CHECK_INT(hk->RegisteredCoreApps, @{5|6}@);
    CHECK_INT(hk->RegisteredExternalApps, @{17|27}@);
    CHECK_INT(hk->RegisteredTasks, @{18|28}@);
    CHECK_INT(hk->RegisteredLibs, @{19|29}@);
    CHECK_INT(hk->ResetType, @{1|2}@);
    CHECK_INT(hk->ResetSubtype, @{3|4}@);
    CHECK_INT(hk->ProcessorResets, @{31|41}@);
    CHECK_INT(hk->MaxProcessorResets, @{32|42}@);
    CHECK_INT(hk->BootSource, @{33|43}@);
    CHECK_INT(hk->PerfState, @{1|2}@);
    CHECK_INT(hk->PerfMode, @{2|1}@);
    CHECK_INT(hk->PerfTriggerCount, @{34|44}@);
    CHECK_INT(hk->PerfDataStart, @{35|45}@);
    CHECK_INT(hk->PerfDataEnd, @{36|46}@);
    CHECK_INT(hk->PerfDataCount, @{37|47}@);
    CHECK_INT(hk->PerfDataToWrite, @{37|47}@);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(hk->HeapBytesFree), 0); /* Linux does not tell */
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(hk->HeapBlocksFree), 0);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(hk->HeapMaxBlockSize), 0);
}

TEST_XFAIL(CFE_ES_SendHkCmd__sends_the_whole_performance_masks, "only the first four markers are copied")
{
    CMD(SendHk);
    es_ready();
    hear(CFE_ES_HK_TLM_MID);
    CFE_ES_PerfMetaData_t *perf = &CFE_ES_Global.ResetDataPtr->Perf.MetaData;
    for (int i = 0; i < 4; i++)
        perf->TriggerMask[i] = 0x@{1234|8765}@0001u + i, perf->FilterMask[i] = 0x@{8765|1234}@1000u + i;
    CHECK_INT(CFE_ES_SendHkCmd(&cmd), CFE_SUCCESS);
    const CFE_ES_HousekeepingTlm_t *tlm = heard(CFE_ES_HK_TLM_MID);
    CHECK(tlm != NULL);
    CHECK_INT(memcmp(tlm->Payload.PerfTriggerMask, perf->TriggerMask, sizeof perf->TriggerMask), 0);
    CHECK_INT(memcmp(tlm->Payload.PerfFilterMask, perf->FilterMask, sizeof perf->FilterMask), 0);
}

TEST(CFE_ES_SendMemPoolStatsCmd__sends_the_state_of_a_pool)
{
    CMD(SendMemPoolStats);
    static _Alignas(16) char memory[@{8192|4096}@];
    static const size_t      size = 64;
    CFE_ES_MemHandle_t       h;
    CFE_ES_MemPoolBuf_t      a;
    es_ready();
    hear(CFE_ES_MEMSTATS_TLM_MID);
    CHECK_INT(CFE_ES_PoolCreateEx(&h, memory, sizeof memory, 1, &size, CFE_ES_NO_MUTEX), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GetPoolBuf(&a, h, 50), 50);
    cmd.Payload.PoolHandle = h;
    CHECK_DONE(CFE_ES_SendMemPoolStatsCmd(&cmd), CFE_ES_TLM_POOL_STATS_INFO_EID, "Successfully telemetered memory pool stats for 0x");
    const CFE_ES_MemStatsTlm_t *tlm = heard(CFE_ES_MEMSTATS_TLM_MID);
    CHECK(tlm != NULL);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(tlm->Payload.PoolHandle, h));
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(tlm->Payload.PoolStats.PoolSize), @{8192|4096}@);
    CHECK_INT(tlm->Payload.PoolStats.NumBlocksRequested, 1);
    cmd.Payload.PoolHandle = CFE_ES_MEMHANDLE_C(CFE_ResourceId_FromInteger(@{0x99|0}@));
    CHECK_REFUSED(CFE_ES_SendMemPoolStatsCmd(&cmd), CFE_ES_INVALID_POOL_HANDLE_ERR_EID, "Illegal Handle (0x000000@{99|00}@)");
    CHECK(heard(CFE_ES_MEMSTATS_TLM_MID) == NULL);
}

TEST(CFE_ES_WriteERLogCmd__asks_for_the_log_to_be_written)
{
    CMD(WriteERLog);
    core_app("CFE_ES"); /* without its background task */
    CFE_FS_FileWriteMetaData_t *file = &CFE_ES_Global.BackgroundERLogDumpState.FileWrite;
    strcpy(cmd.Payload.FileName, "/cf/@{er|log}@.dat");
    CHECK_DONE(CFE_ES_WriteERLogCmd(&cmd), 0, "");
    CHECK(CFE_FS_BackgroundFileDumpIsPending(file));
    CHECK_STR(file->FileName, "/cf/@{er|log}@.dat");
    CHECK_STR(file->Description, "ES ERlog data file");
    CHECK_INT(file->FileSubType, CFE_FS_SubType_ES_ERLOG);
    CHECK(file->GetData == CFE_ES_BackgroundERLogFileDataGetter && file->OnEvent == CFE_ES_BackgroundERLogFileEventHandler);
    CHECK_REFUSED(CFE_ES_WriteERLogCmd(&cmd), CFE_ES_ERLOG_PENDING_ERR_EID, "Error log write already in progress");
    file->IsPending = false;
    strcpy(cmd.Payload.FileName, "/cf/");
    CHECK_REFUSED(CFE_ES_WriteERLogCmd(&cmd), CFE_ES_ERLOG2_ERR_EID, "Error creating file, RC = ");
    CHECK(!CFE_FS_BackgroundFileDumpIsPending(file));
    cmd.Payload.FileName[0] = 0;
    CHECK_DONE(CFE_ES_WriteERLogCmd(&cmd), 0, "");
    CHECK_STR(file->FileName, "/ram/cfe_erlog.log");
}

TEST(CFE_ES_WriteERLogCmd__the_background_task_writes_it)
{
    CMD(WriteERLog);
    es_ready();
    strcpy(cmd.Payload.FileName, "@{er|log}@.dat");
    CHECK_DONE(CFE_ES_WriteERLogCmd(&cmd), 0, "");
    AWAIT(!CFE_FS_BackgroundFileDumpIsPending(&CFE_ES_Global.BackgroundERLogDumpState.FileWrite));
    file_of("ram/@{er|log}@.dat", CFE_FS_SubType_ES_ERLOG);
    struct stat st;
    CHECK_INT(stat("ram/@{er|log}@.dat", &st), 0);
    CHECK_INT(st.st_size, sizeof(CFE_FS_Header_t) + 20 * sizeof(CFE_ES_ERLog_FileEntry_t));
}

TEST(CFE_ES_WriteSysLogCmd__writes_the_log)
{
    CMD(WriteSysLog);
    es_ready();
    CFE_ES_WriteToSysLog("@{a line|text}@\n");
    strcpy(cmd.Payload.FileName, "/cf/@{sys|s2}@.log");
    CHECK_DONE(CFE_ES_WriteSysLogCmd(&cmd), CFE_ES_SYSLOG2_EID, "/cf/@{sys|s2}@.log written");
    contents[file_of("cf/@{sys|s2}@.log", CFE_FS_SubType_ES_SYSLOG)] = 0;
    CHECK_HAS(contents, "@{a line|text}@\n");
    cmd.Payload.FileName[0] = 0;
    CHECK_DONE(CFE_ES_WriteSysLogCmd(&cmd), CFE_ES_SYSLOG2_EID, "/ram/cfe_es_syslog.log written");
    strcpy(cmd.Payload.FileName, "/cf/");
    CHECK_REFUSED(CFE_ES_WriteSysLogCmd(&cmd), CFE_ES_SYSLOG2_ERR_EID, "Error parsing file name RC = 0x");
    strcpy(cmd.Payload.FileName, "/@{nowhere|x}@/sys.log");
    CHECK_REFUSED(CFE_ES_WriteSysLogCmd(&cmd), CFE_ES_SYSLOG2_ERR_EID, "Error creating file /@{nowhere|x}@/sys.log");
}
