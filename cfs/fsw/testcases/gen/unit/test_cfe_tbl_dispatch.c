#include "cfe/modules/tbl/fsw/src/cfe_tbl_dispatch.c"
#include "core.h"

static void ready(void)
{
    core_app("CFE_TBL");
    CHECK_INT(CFE_TBL_TaskInit(), CFE_SUCCESS);
}
TEST(CFE_TBL_TaskPipe__answers_a_housekeeping_request)
{
    ready();
    hear(CFE_TBL_HK_TLM_MID);
    CFE_TBL_Global.CommandCounter = @{12|34}@;
    CFE_TBL_TaskPipe(command(CFE_TBL_SEND_HK_MID, 0, sizeof(CFE_TBL_SendHkCmd_t)));
    const CFE_TBL_HousekeepingTlm_t *hk = heard(CFE_TBL_HK_TLM_MID);
    CHECK(hk != NULL);
    CHECK_INT(hk->Payload.CommandCounter, @{12|34}@);
}
TEST(CFE_TBL_TaskPipe__carries_out_a_ground_command)
{
    ready();
    CFE_TBL_TaskPipe(command(CFE_TBL_CMD_MID, CFE_TBL_NOOP_CC, sizeof(CFE_TBL_NoopCmd_t)));
    CHECK_INT(CFE_TBL_Global.CommandCounter, 1);
    CHECK_HAS(event(CFE_TBL_NOOP_INF_EID), "No-op Cmd Rcvd: CFE_TBL");
}
TEST(CFE_TBL_TaskPipe__refuses_a_wrong_length)
{
    char expected[100];
    ready();
    CFE_TBL_TaskPipe(command(CFE_TBL_CMD_MID, CFE_TBL_NOOP_CC, sizeof(CFE_TBL_NoopCmd_t) + @{1|8}@));
    snprintf(expected, sizeof expected, "Invalid msg length -- ID = 0x%X, CC = %u, Len = %zu, Expected = %zu", CFE_TBL_CMD_MID, CFE_TBL_NOOP_CC, sizeof(CFE_TBL_NoopCmd_t) + @{1|8}@, sizeof(CFE_TBL_NoopCmd_t));
    CHECK_STR(event(CFE_TBL_LEN_ERR_EID), expected);
    CHECK_INT(CFE_TBL_Global.CommandCounter, 0);
}
TEST(CFE_TBL_TaskPipe__refuses_an_unknown_code_or_message)
{
    char expected[100];
    ready();
    CFE_TBL_TaskPipe(command(CFE_TBL_CMD_MID, @{99|120}@, sizeof(CFE_TBL_NoopCmd_t)));
    snprintf(expected, sizeof expected, "Invalid command code -- ID = 0x%X, CC = @{99|120}@", CFE_TBL_CMD_MID);
    CHECK_STR(event(CFE_TBL_CC1_ERR_EID), expected);
    CHECK_INT(CFE_TBL_Global.CommandErrorCounter, 1);
    CFE_TBL_TaskPipe(command(@{0x1ABC|0x0801}@, 0, sizeof(CFE_TBL_NoopCmd_t)));
    CHECK_STR(event(CFE_TBL_MID_ERR_EID), "Invalid message ID -- ID = 0x@{1ABC|801}@");
    CHECK_INT(CFE_TBL_Global.CommandCounter, 0);
}

TEST(CFE_TBL_SearchCmdHandlerTbl__finds_message_and_code)
{
    uint16 at = 999;
    core_up();
    CHECK_INT(CFE_TBL_SearchCmdHandlerTbl(&at, CFE_SB_ValueToMsgId(CFE_TBL_CMD_MID), CFE_TBL_@{LOAD|DUMP}@_CC), CFE_SUCCESS);
    CHECK(CFE_TBL_CmdHandlerTbl[at].CmdCode == CFE_TBL_@{LOAD|DUMP}@_CC && CFE_TBL_CmdHandlerTbl[at].ExpectedLength == sizeof(CFE_TBL_@{Load|Dump}@Cmd_t));
    CHECK_INT(CFE_TBL_SearchCmdHandlerTbl(&at, CFE_SB_ValueToMsgId(CFE_TBL_SEND_HK_MID), @{0|77}@), CFE_SUCCESS); /* it has no codes */
    CHECK_INT(CFE_TBL_CmdHandlerTbl[at].ExpectedLength, sizeof(CFE_TBL_SendHkCmd_t));
    at = 999;
    CHECK_INT(CFE_TBL_SearchCmdHandlerTbl(&at, CFE_SB_ValueToMsgId(CFE_TBL_CMD_MID), @{10|99}@), CFE_STATUS_BAD_COMMAND_CODE);
    CHECK_INT(CFE_TBL_SearchCmdHandlerTbl(&at, CFE_SB_ValueToMsgId(@{0x1ABC|0x0801}@), 0), CFE_STATUS_UNKNOWN_MSG_ID);
    CHECK_INT(at, 999);
}
