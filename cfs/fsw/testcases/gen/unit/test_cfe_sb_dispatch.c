#include "cfe/modules/sb/fsw/src/cfe_sb_dispatch.c"
#define COUNTS CFE_SB_Global.HKTlmMsg.Payload
#include "core.h"

static void ready(void)
{
    core_app("CFE_SB");
    CHECK_INT(CFE_SB_AppInit(), CFE_SUCCESS);
}
TEST(CFE_SB_ProcessCmdPipePkt__answers_a_housekeeping_request)
{
    ready();
    hear(CFE_SB_HK_TLM_MID);
    COUNTS.CommandCounter = @{12|34}@;
    CFE_SB_ProcessCmdPipePkt(command(CFE_SB_SEND_HK_MID, 0, sizeof(CFE_SB_SendHkCmd_t)));
    const CFE_SB_HousekeepingTlm_t *hk = heard(CFE_SB_HK_TLM_MID);
    CHECK(hk != NULL);
    CHECK_INT(hk->Payload.CommandCounter, @{12|34}@);
}
TEST(CFE_SB_ProcessCmdPipePkt__carries_out_a_ground_command)
{
    ready();
    CFE_SB_ProcessCmdPipePkt(command(CFE_SB_CMD_MID, CFE_SB_NOOP_CC, sizeof(CFE_SB_NoopCmd_t)));
    CHECK_INT(COUNTS.CommandCounter, 1);
    CHECK_HAS(event(CFE_SB_CMD0_RCVD_EID), "No-op");
    CFE_SB_ProcessCmdPipePkt(command(CFE_SB_CMD_MID, @{99|120}@, sizeof(CFE_SB_NoopCmd_t)));
    CHECK_INT(COUNTS.CommandErrorCounter, 1);
    CHECK_INT(COUNTS.CommandCounter, 1);
}
TEST(CFE_SB_ProcessCmdPipePkt__switches_subscription_reports)
{
    ready();
    CFE_SB_ProcessCmdPipePkt(command(CFE_SB_SUB_RPT_CTRL_MID, CFE_SB_ENABLE_SUB_REPORTING_CC, sizeof(CFE_SB_EnableSubReportingCmd_t)));
    CHECK_INT(CFE_SB_Global.SubscriptionReporting, CFE_SB_ENABLE);
    CFE_SB_ProcessCmdPipePkt(command(CFE_SB_SUB_RPT_CTRL_MID, CFE_SB_DISABLE_SUB_REPORTING_CC, sizeof(CFE_SB_DisableSubReportingCmd_t)));
    CHECK_INT(CFE_SB_Global.SubscriptionReporting, CFE_SB_DISABLE);
    CHECK_INT(COUNTS.CommandErrorCounter, 0);
}
TEST(CFE_SB_ProcessCmdPipePkt__reports_a_message_it_does_not_know)
{
    ready();
    CFE_SB_ProcessCmdPipePkt(command(@{0x1ABC|0x0801}@, CFE_SB_NOOP_CC, sizeof(CFE_SB_NoopCmd_t)));
    CHECK_STR(event(CFE_SB_BAD_MSGID_EID), "Invalid Cmd, Unexpected Msg Id: 0x@{1abc|801}@");
    CHECK_INT(COUNTS.CommandErrorCounter, 1);
    CHECK_INT(COUNTS.CommandCounter, 0);
}

#define FOR(code, name) { code, sizeof(CFE_SB_##name##Cmd_t)
TEST(CFE_SB_ProcessGroundCmd__checks_each_length_and_calls_the_function)
{
    static const struct dispatched all[] = {
        FOR(0, Noop), CFE_SB_CMD0_RCVD_EID },
        FOR(2, SendSbStats), CFE_SB_SND_STATS_EID },
        FOR(3, WriteRoutingInfo), CFE_SB_SND_RTG_ERR1_EID },
        FOR(4, EnableRoute), CFE_SB_ENBL_RTE3_EID },
        FOR(5, DisableRoute), CFE_SB_DSBL_RTE3_EID },
        FOR(7, WritePipeInfo), CFE_SB_SND_RTG_ERR1_EID },
        FOR(8, WriteMapInfo), CFE_SB_SND_RTG_ERR1_EID },
        FOR(1, ResetCounters), CFE_SB_CMD1_RCVD_EID },
        { 0 } };
    static const struct { int code; const char *what; } files[] = { { 3, "SB Routing Information" }, { 7, "SB Pipe Information" }, { 8, "SB Map Information" } };
    CFE_FS_FileWriteMetaData_t *file = &CFE_SB_Global.BackgroundFile.FileWrite;
    ready();
    for (int i = 0; i < 3; i++)
    {
        file->IsPending = false;
        CFE_SB_ProcessGroundCmd(command(CFE_SB_CMD_MID, files[i].code, sizeof(CFE_SB_WriteMapInfoCmd_t)));
        CHECK_STR(file->Description, files[i].what);
    }
    CFE_SB_Global.StopRecurseFlags[UNIT_TASK] = 1 << CFE_SB_SEND_NO_SUBS_EID_BIT; /* nobody listens to the events */
    CHECK_INT(COUNTS.CommandCounter, 3); /* from now on the queue for files is full */
    check_dispatch(CFE_SB_ProcessGroundCmd, CFE_SB_CMD_MID, all, CFE_SB_LEN_ERR_EID);
    CHECK_ANSWER(CFE_SB_ProcessGroundCmd(command(CFE_SB_CMD_MID, @{6|99}@, 8)), 0, 1, CFE_SB_BAD_CMD_CODE_EID, "Unexpected Command Code @{6|99}@");
}
TEST(CFE_SB_ProcessSubReportCmd__checks_each_length_and_calls_the_function)
{
#define REPORT(code, size) CFE_SB_ProcessSubReportCmd(command(CFE_SB_SUB_RPT_CTRL_MID, code, size))
    ready();
    all_events();
    for (int code = 9; code < 12; code++)
        CHECK_ANSWER(REPORT(code, @{9|7}@), 0, 1, CFE_SB_LEN_ERR_EID, "");
    CHECK_STR(event(CFE_SB_PART_SUB_PKT_EID), "");
    CHECK_INT(CFE_SB_Global.SubscriptionReporting, CFE_SB_DISABLE);
    REPORT(9, 8);
    CHECK_INT(CFE_SB_Global.SubscriptionReporting, CFE_SB_ENABLE);
    REPORT(10, 8);
    CHECK_INT(CFE_SB_Global.SubscriptionReporting, CFE_SB_DISABLE);
    REPORT(11, 8);
    CHECK(*event(CFE_SB_PART_SUB_PKT_EID));
    CHECK_ANSWER(REPORT(@{8|12}@, 8), 0, 1, CFE_SB_BAD_CMD_CODE_EID, "Unexpected Command Code @{8|12}@");
}
TEST(CFE_SB_VerifyCmdLength__reports_a_wrong_length)
{
    ready();
    CHECK(CFE_SB_VerifyCmdLength(&command(CFE_SB_CMD_MID, 3, @{20|31}@)->Msg, @{20|31}@));
    CHECK_INT(COUNTS.CommandErrorCounter, 0);
    CHECK(!CFE_SB_VerifyCmdLength(&command(CFE_SB_CMD_MID, @{3|4}@, @{20|31}@)->Msg, 24));
    CHECK_STR(event(CFE_SB_LEN_ERR_EID), "Invalid msg length: ID = 0x1803,  CC = @{3|4}@, Len = @{20|31}@, Expected = 24");
    CHECK_INT(COUNTS.CommandErrorCounter, 1);
}
