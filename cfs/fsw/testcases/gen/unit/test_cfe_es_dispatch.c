#include "cfe/modules/es/fsw/src/cfe_es_dispatch.c"
#define COUNTS CFE_ES_Global.TaskData
#include "core.h"

static void ready(void)
{
    core_app("CFE_ES");
    CHECK_INT(CFE_ES_TaskInit(), CFE_SUCCESS);
}

TEST(CFE_ES_TaskPipe__answers_a_housekeeping_request)
{
    ready();
    hear(CFE_ES_HK_TLM_MID);
    COUNTS.CommandCounter = @{12|34}@;
    CFE_ES_TaskPipe(command(CFE_ES_SEND_HK_MID, 0, sizeof(CFE_ES_SendHkCmd_t)));
    const CFE_ES_HousekeepingTlm_t *hk = heard(CFE_ES_HK_TLM_MID);
    CHECK(hk != NULL);
    CHECK_INT(hk->Payload.CommandCounter, @{12|34}@);
    CHECK_INT(COUNTS.CommandCounter, @{12|34}@);
}
TEST(CFE_ES_TaskPipe__carries_out_a_ground_command)
{
    ready();
    CFE_ES_TaskPipe(command(CFE_ES_CMD_MID, CFE_ES_NOOP_CC, sizeof(CFE_ES_NoopCmd_t)));
    CHECK_INT(COUNTS.CommandCounter, 1);
    CHECK_HAS(event(CFE_ES_NOOP_INF_EID), "No-op command");
    CFE_ES_TaskPipe(command(CFE_ES_CMD_MID, @{99|120}@, sizeof(CFE_ES_NoopCmd_t)));
    CHECK_INT(COUNTS.CommandErrorCounter, 1);
    CHECK_INT(COUNTS.CommandCounter, 1);
}
TEST(CFE_ES_TaskPipe__reports_a_message_it_does_not_know)
{
    ready();
    CFE_ES_TaskPipe(command(@{0x1ABC|0x0801}@, CFE_ES_NOOP_CC, sizeof(CFE_ES_NoopCmd_t)));
    CHECK_STR(event(CFE_ES_MID_ERR_EID), "Invalid command pipe message ID: 0x@{1ABC|801}@");
    CHECK_INT(COUNTS.CommandErrorCounter, 1);
    CHECK_INT(COUNTS.CommandCounter, 0);
}

TEST(CFE_ES_ProcessGroundCmd__checks_each_length_and_calls_the_function)
{
    static const struct dispatched all[] = {
        { CFE_ES_NOOP_CC, sizeof(CFE_ES_NoopCmd_t), CFE_ES_NOOP_INF_EID },
        { CFE_ES_RESTART_CC, sizeof(CFE_ES_RestartCmd_t), CFE_ES_BOOT_ERR_EID },
        { CFE_ES_START_APP_CC, sizeof(CFE_ES_StartAppCmd_t), CFE_ES_START_INVALID_FILENAME_ERR_EID },
        { CFE_ES_STOP_APP_CC, sizeof(CFE_ES_StopAppCmd_t), CFE_ES_STOP_ERR2_EID },
        { CFE_ES_RESTART_APP_CC, sizeof(CFE_ES_RestartAppCmd_t), CFE_ES_RESTART_APP_ERR2_EID },
        { CFE_ES_RELOAD_APP_CC, sizeof(CFE_ES_ReloadAppCmd_t), CFE_ES_RELOAD_APP_ERR2_EID },
        { CFE_ES_QUERY_ONE_CC, sizeof(CFE_ES_QueryOneCmd_t), CFE_ES_ONE_APPID_ERR_EID },
        { CFE_ES_QUERY_ALL_CC, sizeof(CFE_ES_QueryAllCmd_t), CFE_ES_OSCREATE_ERR_EID },
        { CFE_ES_QUERY_ALL_TASKS_CC, sizeof(CFE_ES_QueryAllTasksCmd_t), CFE_ES_TASKINFO_OSCREATE_ERR_EID },
        { CFE_ES_CLEAR_SYS_LOG_CC, sizeof(CFE_ES_ClearSysLogCmd_t), CFE_ES_SYSLOG1_INF_EID },
        { CFE_ES_WRITE_SYS_LOG_CC, sizeof(CFE_ES_WriteSysLogCmd_t), CFE_ES_SYSLOG2_ERR_EID },
        { CFE_ES_OVER_WRITE_SYS_LOG_CC, sizeof(CFE_ES_OverWriteSysLogCmd_t), CFE_ES_SYSLOGMODE_EID },
        { CFE_ES_CLEAR_ER_LOG_CC, sizeof(CFE_ES_ClearERLogCmd_t), CFE_ES_ERLOG1_INF_EID },
        { CFE_ES_WRITE_ER_LOG_CC, sizeof(CFE_ES_WriteERLogCmd_t), 0 },
        { CFE_ES_START_PERF_DATA_CC, sizeof(CFE_ES_StartPerfDataCmd_t), CFE_ES_PERF_STARTCMD_EID },
        { CFE_ES_STOP_PERF_DATA_CC, sizeof(CFE_ES_StopPerfDataCmd_t), CFE_ES_PERF_STOPCMD_EID },
        { CFE_ES_SET_PERF_FILTER_MASK_CC, sizeof(CFE_ES_SetPerfFilterMaskCmd_t), CFE_ES_PERF_FILTMSKCMD_EID },
        { CFE_ES_SET_PERF_TRIGGER_MASK_CC, sizeof(CFE_ES_SetPerfTriggerMaskCmd_t), CFE_ES_PERF_TRIGMSKCMD_EID },
        { CFE_ES_RESET_PR_COUNT_CC, sizeof(CFE_ES_ResetPRCountCmd_t), CFE_ES_RESET_PR_COUNT_EID },
        { CFE_ES_SET_MAX_PR_COUNT_CC, sizeof(CFE_ES_SetMaxPRCountCmd_t), CFE_ES_SET_MAX_PR_COUNT_EID },
        { CFE_ES_DELETE_CDS_CC, sizeof(CFE_ES_DeleteCDSCmd_t), CFE_ES_CDS_NAME_ERR_EID },
        { CFE_ES_SEND_MEM_POOL_STATS_CC, sizeof(CFE_ES_SendMemPoolStatsCmd_t), CFE_ES_INVALID_POOL_HANDLE_ERR_EID },
        { CFE_ES_DUMP_CDS_REGISTRY_CC, sizeof(CFE_ES_DumpCDSRegistryCmd_t), CFE_ES_CREATING_CDS_DUMP_ERR_EID },
        { CFE_ES_RESET_COUNTERS_CC, sizeof(CFE_ES_ResetCountersCmd_t), CFE_ES_RESET_INF_EID },
        { 0 } };
    core_app("CFE_ES"); /* without its background task, which would do some of the work */
    all_events();
    check_dispatch(CFE_ES_ProcessGroundCmd, CFE_ES_CMD_MID, all, CFE_ES_LEN_ERR_EID);
    CHECK_ANSWER(CFE_ES_ProcessGroundCmd(command(CFE_ES_CMD_MID, @{99|127}@, 8)), 0, 1, CFE_ES_CC1_ERR_EID, "Invalid ground command code: ID = 0x1806, CC = @{99|127}@");
}

TEST(CFE_ES_VerifyCmdLength__reports_a_wrong_length)
{
    core_app("CFE_ES");
    CHECK_ANSWER(CHECK(CFE_ES_VerifyCmdLength(&command(CFE_ES_CMD_MID, 3, @{20|31}@)->Msg, @{20|31}@)), 0, 0, 0, "");
    CHECK_ANSWER(CHECK(!CFE_ES_VerifyCmdLength(&command(CFE_ES_CMD_MID, @{3|4}@, @{20|31}@)->Msg, 24)), 0, 1, CFE_ES_LEN_ERR_EID,
                 "Invalid msg length: ID = 0x1806,  CC = @{3|4}@, Len = @{20|31}@, Expected = 24");
}
