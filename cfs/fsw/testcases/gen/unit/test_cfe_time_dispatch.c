#include "cfe/modules/time/fsw/src/cfe_time_dispatch.c"
#define COUNTS CFE_TIME_Global
#include "core.h"

static void ready(void)
{
    core_app("CFE_TIME");
    CHECK_INT(OS_BinSemCreate(&CFE_TIME_Global.ToneSemaphore, "TONE", 0, 0), OS_SUCCESS);
}
TEST(CFE_TIME_TaskPipe__answers_a_housekeeping_request)
{
    ready();
    hear(CFE_TIME_HK_TLM_MID);
    CFE_TIME_Global.CommandCounter = @{12|34}@;
    CFE_TIME_TaskPipe(command(CFE_TIME_SEND_HK_MID, 0, sizeof(CFE_TIME_SendHkCmd_t)));
    const CFE_TIME_HousekeepingTlm_t *hk = heard(CFE_TIME_HK_TLM_MID);
    CHECK(hk != NULL);
    CHECK_INT(hk->Payload.CommandCounter, @{12|34}@);
}
TEST(CFE_TIME_TaskPipe__carries_out_a_ground_command)
{
    ready();
    CFE_TIME_TaskPipe(command(CFE_TIME_CMD_MID, CFE_TIME_NOOP_CC, sizeof(CFE_TIME_NoopCmd_t)));
    CHECK_INT(CFE_TIME_Global.CommandCounter, 1);
    CHECK_HAS(event(CFE_TIME_NOOP_EID), "No-op Cmd Rcvd: CFE_TIME");
    CFE_TIME_TaskPipe(command(CFE_TIME_CMD_MID, @{99|120}@, sizeof(CFE_TIME_NoopCmd_t)));
    CHECK_INT(CFE_TIME_Global.CommandErrorCounter, 1);
}
TEST(CFE_TIME_TaskPipe__counts_tones_and_their_data)
{
    ready();
    CFE_TIME_TaskPipe(command(CFE_TIME_TONE_CMD_MID, 0, sizeof(CFE_TIME_ToneSignalCmd_t)));
    CHECK_INT(CFE_TIME_Global.ToneSignalCounter, 1);
    CHECK_INT(CFE_TIME_Global.ToneDataCounter, 0);
    for (int i = 0; i < @{1|2}@; i++)
        CFE_TIME_TaskPipe(command(CFE_TIME_DATA_CMD_MID, 0, sizeof(CFE_TIME_ToneDataCmd_t)));
    CHECK_INT(CFE_TIME_Global.ToneDataCounter, @{1|2}@);
    CHECK_INT(CFE_TIME_Global.ToneSignalCounter, 1);
}
TEST(CFE_TIME_TaskPipe__sends_the_time_at_the_tone_when_asked)
{
    ready();
    hear(CFE_TIME_DATA_CMD_MID);
    CFE_TIME_TaskPipe(command(CFE_TIME_SEND_CMD_MID, 0, sizeof(CFE_TIME_FakeToneCmd_t)));
    CHECK(heard(CFE_TIME_DATA_CMD_MID) != NULL);
    CHECK_INT(CFE_TIME_Global.CommandErrorCounter, 0);
}
TEST(CFE_TIME_TaskPipe__runs_the_local_second)
{
    ready();
    CFE_TIME_SysTime_t before              = CFE_TIME_GetSTCF();
    CFE_TIME_Global.OneHzAdjust.Seconds    = @{5|70}@;
    CFE_TIME_Global.OneHzDirection         = CFE_TIME_AdjustDirection_ADD;
    CFE_TIME_TaskPipe(command(CFE_TIME_ONEHZ_CMD_MID, 0, sizeof(CFE_TIME_OneHzCmd_t)));
    CHECK_INT(CFE_TIME_GetSTCF().Seconds, before.Seconds + @{5|70}@);
    CHECK_INT(CFE_TIME_Global.CommandErrorCounter, 0);
}
TEST(CFE_TIME_TaskPipe__reports_a_message_it_does_not_know)
{
    ready();
    CFE_TIME_TaskPipe(command(@{0x1ABC|0x0801}@, 0, sizeof(CFE_TIME_NoopCmd_t)));
    CHECK_STR(event(CFE_TIME_ID_ERR_EID), "Invalid message ID -- ID = 0x@{1ABC|801}@");
    CHECK_INT(CFE_TIME_Global.CommandCounter, 0);
}

#define FOR(code, name) { code, sizeof(CFE_TIME_##name##Cmd_t)
TEST(CFE_TIME_ProcessGroundCmd__checks_each_length_and_calls_the_function)
{
    static const struct dispatched all[] = {
        FOR(0, Noop), CFE_TIME_NOOP_EID },
        FOR(2, SendDiagnostic), CFE_TIME_DIAG_EID },
        FOR(3, SetSource), CFE_TIME_SOURCE_ERR_EID },
        FOR(4, SetState), CFE_TIME_STATE_EID, "Set Clock State = VALID" },
        FOR(5, AddDelay), CFE_TIME_DELAY_CFG_EID },
        FOR(6, SubDelay), CFE_TIME_DELAY_CFG_EID },
        FOR(7, SetTime), CFE_TIME_TIME_EID },
        FOR(8, SetMET), CFE_TIME_MET_EID },
        FOR(9, SetSTCF), CFE_TIME_STCF_EID },
        FOR(10, SetLeapSeconds), CFE_TIME_LEAPS_EID },
        FOR(11, AddAdjust), CFE_TIME_DELTA_EID, "dir[1=Pos, 2=Neg] = 1" },
        FOR(12, SubAdjust), CFE_TIME_DELTA_EID, "dir[1=Pos, 2=Neg] = 2" },
        FOR(13, AddOneHzAdjustment), CFE_TIME_ONEHZ_EID, "dir[1=Pos, 2=Neg] = 1" },
        FOR(14, SubOneHzAdjustment), CFE_TIME_ONEHZ_EID, "dir[1=Pos, 2=Neg] = 2" },
        FOR(15, SetSignal), CFE_TIME_SIGNAL_ERR_EID },
        FOR(1, ResetCounters), CFE_TIME_RESET_EID },
        { 0 } };
    ready();
    check_dispatch(CFE_TIME_ProcessGroundCmd, CFE_TIME_CMD_MID, all, CFE_TIME_LEN_ERR_EID);
    CHECK_ANSWER(CFE_TIME_ProcessGroundCmd(command(CFE_TIME_CMD_MID, @{16|99}@, 8)), 0, 1, CFE_TIME_CC_ERR_EID, "Invalid command code -- ID = 0x1805, CC = @{16|99}@");
}
TEST(CFE_TIME_VerifyCmdLength__reports_a_wrong_length)
{
    ready();
    CHECK(CFE_TIME_VerifyCmdLength(&command(CFE_TIME_CMD_MID, 7, @{20|31}@)->Msg, @{20|31}@));
    CHECK_INT(COUNTS.CommandErrorCounter, 0);
    CHECK(!CFE_TIME_VerifyCmdLength(&command(CFE_TIME_CMD_MID, @{7|8}@, @{20|31}@)->Msg, 24));
    CHECK_STR(event(CFE_TIME_LEN_ERR_EID), "Invalid msg length: ID = 0x1805,  CC = @{7|8}@, Len = @{20|31}@, Expected = 24");
    CHECK_INT(COUNTS.CommandErrorCounter, 1);
}
