#include "apps/to_lab/fsw/src/to_lab_dispatch.c"
#define COUNTS TO_LAB_Global.HkTlm.Payload
#include "core.h"

static void ready(void)
{
    core_app("TO_LAB");
    all_events();
    CHECK_INT(CFE_SB_CreatePipe(&TO_LAB_Global.Tlm_pipe, 10, "TLM"), CFE_SUCCESS);
    CFE_MSG_Init(CFE_MSG_PTR(TO_LAB_Global.HkTlm.TelemetryHeader), CFE_SB_ValueToMsgId(TO_LAB_HK_TLM_MID), sizeof TO_LAB_Global.HkTlm);
}
TEST(TO_LAB_ProcessGroundCommand__calls_the_function_of_the_code)
{
    ready();
#define GROUND(code, type) command(TO_LAB_CMD_MID, code, sizeof(TO_LAB_##type##Cmd_t))
    CHECK_ANSWER(TO_LAB_ProcessGroundCommand(GROUND(0, Noop)), 1, 0, TO_LAB_NOOP_INF_EID, "NOOP");
    TO_LAB_AddPacketCmd_t *add = (void *)GROUND(2, AddPacket);
    add->Payload.Stream = CFE_SB_ValueToMsgId(@{0x0801|0x08A5}@), add->Payload.BufLimit = 2;
    CHECK_ANSWER(TO_LAB_ProcessGroundCommand((void *)add), 1, 0, TO_LAB_ADDPKT_INF_EID, "0x@{801|8a5}@");
    TO_LAB_RemovePacketCmd_t *rest = (void *)GROUND(4, RemovePacket);
    rest->Payload.Stream = CFE_SB_ValueToMsgId(@{0x0801|0x08A5}@);
    CHECK_ANSWER(TO_LAB_ProcessGroundCommand((void *)rest), 1, 0, TO_LAB_REMOVEPKT_INF_EID, "0x@{801|8a5}@");
    CHECK_ANSWER(TO_LAB_ProcessGroundCommand(GROUND(5, RemoveAll)), 1, 0, TO_LAB_REMOVEALLPKTS_INF_EID, "(0)");
    hear(TO_LAB_DATA_TYPES_MID);
    CHECK_ANSWER(TO_LAB_ProcessGroundCommand(GROUND(3, SendDataTypes)), 1, 0, 0, "");
    CHECK(heard(TO_LAB_DATA_TYPES_MID) != NULL);
    TO_LAB_EnableOutputCmd_t *on = (void *)GROUND(6, EnableOutput);
    strcpy(on->Payload.dest_IP, "@{127.0.0.1|10.1.2.3}@");
    CHECK_ANSWER(TO_LAB_ProcessGroundCommand((void *)on), 1, 0, TO_LAB_TLMOUTENA_INF_EID, "@{127.0.0.1|10.1.2.3}@");
    CHECK_ANSWER(TO_LAB_ProcessGroundCommand(command(TO_LAB_CMD_MID, @{7|99}@, 8)), 0, 1, TO_LAB_FNCODE_ERR_EID, "Invalid Function Code Rcvd In Ground Command 0x@{7|63}@");
    TO_LAB_ProcessGroundCommand(GROUND(1, ResetCounters));
    CHECK(COUNTS.CommandCounter == 0 && COUNTS.CommandErrorCounter == 0);
    CHECK(*event(TO_LAB_RESET_INF_EID));
}
TEST_XFAIL(TO_LAB_ProcessGroundCommand__refuses_a_command_of_the_wrong_length, "it does not look at the length")
{
    ready();
    TO_LAB_ProcessGroundCommand(command(TO_LAB_CMD_MID, @{6|2}@, 8)); /* its payload is missing */
    CHECK_INT(COUNTS.CommandErrorCounter, 1);
    CHECK_STR(event(TO_LAB_TLMOUTENA_INF_EID), "");
    CHECK_STR(event(TO_LAB_ADDPKT_EXISTS_ERR_EID), "");
}
TEST(TO_LAB_TaskPipe__tells_requests_from_commands)
{
    ready();
    hear(TO_LAB_HK_TLM_MID);
    TO_LAB_TaskPipe(command(TO_LAB_CMD_MID, 0, 8));
    CHECK_INT(COUNTS.CommandCounter, 1);
    CHECK(heard(TO_LAB_HK_TLM_MID) == NULL);
    TO_LAB_TaskPipe(command(TO_LAB_SEND_HK_MID, 0, 8));
    const TO_LAB_HkTlm_t *hk = heard(TO_LAB_HK_TLM_MID);
    CHECK(hk != NULL && hk->Payload.CommandCounter == 1);
    TO_LAB_TaskPipe(command(@{0x1ABC|0x0801}@, 0, 8));
    CHECK_HAS(event(TO_LAB_MID_ERR_EID), "TO: Invalid Msg ID Rcvd 0x@{1abc|801}@");
    CHECK_INT(COUNTS.CommandCounter, 1);
}
