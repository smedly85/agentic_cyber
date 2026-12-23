#include "apps/ci_lab/fsw/src/ci_lab_dispatch.c"
#define COUNTS CI_LAB_Global.HkTlm.Payload
#include "core.h"
#include "ci_lab_app.h"
#include "ci_lab_msgids.h"
#include "ci_lab_fcncodes.h"

static void ready(void)
{
    core_app("CI_LAB");
    CFE_MSG_Init(CFE_MSG_PTR(CI_LAB_Global.HkTlm.TelemetryHeader), CFE_SB_ValueToMsgId(CI_LAB_HK_TLM_MID), sizeof CI_LAB_Global.HkTlm);
}
TEST(CI_LAB_TaskPipe__answers_a_housekeeping_request)
{
    ready();
    hear(CI_LAB_HK_TLM_MID);
    COUNTS.IngestPackets          = @{12|3400}@;
    CI_LAB_Global.SocketConnected = @{true|false}@;
    CI_LAB_TaskPipe(command(CI_LAB_SEND_HK_MID, 0, sizeof(CI_LAB_SendHkCmd_t)));
    const CI_LAB_HkTlm_t *hk = heard(CI_LAB_HK_TLM_MID);
    CHECK(hk != NULL);
    CHECK_INT(hk->Payload.IngestPackets, @{12|3400}@);
    CHECK_INT(hk->Payload.SocketConnected, @{1|0}@);
}
TEST(CI_LAB_TaskPipe__carries_out_a_ground_command)
{
    ready();
    CI_LAB_TaskPipe(command(CI_LAB_CMD_MID, CI_LAB_NOOP_CC, sizeof(CI_LAB_NoopCmd_t)));
    CHECK_INT(COUNTS.CommandCounter, 1);
    CHECK_HAS(event(CI_LAB_NOOP_INF_EID), "CI: NOOP command.");
    CI_LAB_TaskPipe(command(CI_LAB_CMD_MID, CI_LAB_NOOP_CC, sizeof(CI_LAB_NoopCmd_t) + @{1|20}@));
    CHECK_INT(COUNTS.CommandCounter, 1);
    CHECK(*event(CI_LAB_CMD_LEN_ERR_EID));
}
TEST(CI_LAB_TaskPipe__reads_the_uplink_when_scheduled)
{
    ready();
    COUNTS.IngestPackets = @{4|5}@;
    CI_LAB_TaskPipe(command(CI_LAB_READ_UPLINK_MID, 0, sizeof(CI_LAB_ReadUplinkCmd_t)));
    CHECK_INT(CI_LAB_Global.Scheduled, true);
    CHECK_INT(COUNTS.IngestPackets, @{4|5}@); /* there is no socket here */
}
TEST(CI_LAB_TaskPipe__reports_a_message_it_does_not_know)
{
    ready();
    CI_LAB_TaskPipe(command(@{0x1ABC|0x0801}@, CI_LAB_NOOP_CC, sizeof(CI_LAB_NoopCmd_t)));
    CHECK_STR(event(CI_LAB_MID_ERR_EID), "CI: invalid command packet,MID = 0x@{1abc|801}@");
    CHECK_INT(COUNTS.CommandErrorCounter, 1);
    CHECK_INT(COUNTS.CommandCounter, 0);
}

TEST(CI_LAB_ProcessGroundCommand__checks_each_length_and_calls_the_function)
{
    static const struct dispatched all[] = { { 0, sizeof(CI_LAB_NoopCmd_t), CI_LAB_NOOP_INF_EID }, { 1, sizeof(CI_LAB_ResetCountersCmd_t), CI_LAB_RESET_INF_EID }, { 0 } };
    ready();
    check_dispatch(CI_LAB_ProcessGroundCommand, CI_LAB_CMD_MID, all, CI_LAB_CMD_LEN_ERR_EID);
    CI_LAB_ProcessGroundCommand(command(CI_LAB_CMD_MID, @{2|99}@, 8)); /* no such command */
    CHECK_INT(COUNTS.CommandCounter, 0);
}
TEST(CI_LAB_VerifyCmdLength__reports_a_wrong_length)
{
    ready();
    CHECK(CI_LAB_VerifyCmdLength(&command(CI_LAB_CMD_MID, 3, @{20|31}@)->Msg, @{20|31}@));
    CHECK_INT(COUNTS.CommandErrorCounter, 0);
    CHECK(!CI_LAB_VerifyCmdLength(&command(0x1884, @{3|4}@, @{20|31}@)->Msg, 24));
    CHECK_STR(event(CI_LAB_CMD_LEN_ERR_EID), "Invalid msg length: ID = 0x1884,  CC = @{3|4}@, Len = @{20|31}@, Expected = 24");
    CHECK_INT(COUNTS.CommandErrorCounter, 1);
}
