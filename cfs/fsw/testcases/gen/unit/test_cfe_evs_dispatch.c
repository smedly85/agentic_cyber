#include "cfe/modules/evs/fsw/src/cfe_evs_dispatch.c"
#define COUNTS CFE_EVS_Global.EVS_TlmPkt.Payload
#include "core.h"

static void ready(void)
{
    core_app("CFE_EVS");
    CHECK_INT(CFE_EVS_TaskInit(), CFE_SUCCESS);
}
TEST(CFE_EVS_ProcessCommandPacket__answers_a_housekeeping_request)
{
    ready();
    hear(CFE_EVS_HK_TLM_MID);
    COUNTS.CommandCounter = @{12|34}@;
    CFE_EVS_ProcessCommandPacket(command(CFE_EVS_SEND_HK_MID, 0, sizeof(CFE_EVS_SendHkCmd_t)));
    const CFE_EVS_HousekeepingTlm_t *hk = heard(CFE_EVS_HK_TLM_MID);
    CHECK(hk != NULL);
    CHECK_INT(hk->Payload.CommandCounter, @{12|34}@);
}
TEST(CFE_EVS_ProcessCommandPacket__carries_out_a_ground_command)
{
    ready();
    CFE_EVS_ProcessCommandPacket(command(CFE_EVS_CMD_MID, CFE_EVS_NOOP_CC, sizeof(CFE_EVS_NoopCmd_t)));
    CHECK_INT(COUNTS.CommandCounter, 1);
    CHECK_HAS(event(CFE_EVS_NOOP_EID), "No-op Cmd Rcvd: CFE_EVS");
    CFE_EVS_ProcessCommandPacket(command(CFE_EVS_CMD_MID, @{99|120}@, sizeof(CFE_EVS_NoopCmd_t)));
    CHECK_INT(COUNTS.CommandErrorCounter, 1);
    CHECK_INT(COUNTS.CommandCounter, 1);
}
TEST(CFE_EVS_ProcessCommandPacket__reports_a_message_it_does_not_know)
{
    ready();
    CFE_EVS_ProcessCommandPacket(command(@{0x1ABC|0x0801}@, CFE_EVS_NOOP_CC, sizeof(CFE_EVS_NoopCmd_t)));
    CHECK_STR(event(CFE_EVS_ERR_MSGID_EID), "Invalid command packet, Message ID = 0x0000@{1ABC|0801}@");
    CHECK_INT(COUNTS.CommandErrorCounter, 1);
    CHECK_INT(COUNTS.CommandCounter, 0);
}

static void process(const CFE_SB_Buffer_t *m) { CFE_EVS_ProcessGroundCommand(m, CFE_SB_ValueToMsgId(CFE_EVS_CMD_MID)); }
TEST(CFE_EVS_ProcessGroundCommand__checks_each_length_and_calls_the_function)
{
#define FOR(code, name) { code, sizeof(CFE_EVS_##name##Cmd_t)
    static const struct dispatched all[] = {
        FOR(0, Noop), CFE_EVS_NOOP_EID },
        FOR(2, EnableEventType), CFE_EVS_ERR_INVALID_BITMASK_EID, "CC = 2" },
        FOR(3, DisableEventType), CFE_EVS_ERR_INVALID_BITMASK_EID, "CC = 3" },
        FOR(4, SetEventFormatMode), CFE_EVS_SETEVTFMTMOD_EID },
        FOR(5, EnableAppEventType), CFE_EVS_ERR_NOAPPIDFOUND_EID, "CC = 5" },
        FOR(6, DisableAppEventType), CFE_EVS_ERR_NOAPPIDFOUND_EID, "CC = 6" },
        FOR(7, EnableAppEvents), CFE_EVS_ERR_NOAPPIDFOUND_EID, "CC = 7" },
        FOR(8, DisableAppEvents), CFE_EVS_ERR_NOAPPIDFOUND_EID, "CC = 8" },
        FOR(9, ResetAppCounter), CFE_EVS_ERR_NOAPPIDFOUND_EID, "CC = 9" },
        FOR(10, SetFilter), CFE_EVS_ERR_NOAPPIDFOUND_EID, "CC = 10" },
        FOR(11, EnablePorts), CFE_EVS_ERR_INVALID_BITMASK_EID, "CC = 11" },
        FOR(12, DisablePorts), CFE_EVS_ERR_INVALID_BITMASK_EID, "CC = 12" },
        FOR(13, ResetFilter), CFE_EVS_ERR_NOAPPIDFOUND_EID, "CC = 13" },
        FOR(14, ResetAllFilters), CFE_EVS_ERR_NOAPPIDFOUND_EID, "CC = 14" },
        FOR(15, AddEventFilter), CFE_EVS_ERR_NOAPPIDFOUND_EID, "CC = 15" },
        FOR(16, DeleteEventFilter), CFE_EVS_ERR_NOAPPIDFOUND_EID, "CC = 16" },
        FOR(17, WriteAppDataFile), CFE_EVS_ERR_CRDATFILE_EID },
        FOR(18, WriteLogDataFile), CFE_EVS_ERR_CRLOGFILE_EID },
        FOR(19, SetLogMode), CFE_EVS_LOGMODE_EID },
        FOR(20, ClearLog), 0 },
        FOR(1, ResetCounters), CFE_EVS_RSTCNT_EID },
        { 0 } };
    ready();
    check_dispatch(process, CFE_EVS_CMD_MID, all, CFE_EVS_LEN_ERR_EID);
    CHECK_INT(COUNTS.CommandCounter, 0); /* the last one cleared them, and is not counted itself */
    CHECK_INT(COUNTS.CommandErrorCounter, 0);
    CHECK_ANSWER(process(command(CFE_EVS_CMD_MID, @{99|21}@, 8)), 0, 1, CFE_EVS_ERR_CC_EID, "Invalid command code -- ID = 0x00001801, CC = @{99|21}@");
}

TEST(CFE_EVS_VerifyCmdLength__reports_a_wrong_length)
{
    ready();
    CHECK(CFE_EVS_VerifyCmdLength(&command(CFE_EVS_CMD_MID, 3, @{20|31}@)->Msg, @{20|31}@));
    CHECK_STR(event(CFE_EVS_LEN_ERR_EID), "");
    CHECK(!CFE_EVS_VerifyCmdLength(&command(CFE_EVS_CMD_MID, @{3|4}@, @{20|31}@)->Msg, 24));
    CHECK_STR(event(CFE_EVS_LEN_ERR_EID), "Invalid msg length: ID = 0x1801,  CC = @{3|4}@, Len = @{20|31}@, Expected = 24");
}
