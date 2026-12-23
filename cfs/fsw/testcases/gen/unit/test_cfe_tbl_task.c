#include "cfe/modules/tbl/fsw/src/cfe_tbl_task.c"
#define UNIT_RESTARTS
#include "core.h"

TEST(CFE_TBL_TaskMain__serves_its_pipe)
{
    check_core_task(CFE_TBL_TaskMain, "CFE_TBL", &CFE_TBL_Global.CmdPipe, CFE_TBL_CMD_MID, CFE_TBL_NOOP_CC, sizeof(CFE_TBL_NoopCmd_t), &CFE_TBL_Global.CommandCounter, sizeof CFE_TBL_Global.CommandCounter);
}
TEST(CFE_TBL_TaskMain__restarts_the_processor_when_it_cannot_start) { check_core_task_failure(CFE_TBL_TaskMain, "CFE_TBL", "TBL_CMD_PIPE"); }

TEST(CFE_TBL_TaskInit__readies_its_packets_and_pipe)
{
    CFE_SB_MsgId_t   id;
    CFE_SB_Buffer_t *got;
    core_up();
    as_app("CFE_TBL");
    CHECK_INT(CFE_TBL_TaskInit(), CFE_SUCCESS);
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(CFE_TBL_Global.TableTaskAppId), CFE_ES_APPID_BASE + UNIT_APP);
    CFE_MSG_GetMsgId(CFE_MSG_PTR(CFE_TBL_Global.HkPacket.TelemetryHeader), &id);
    CHECK_INT(CFE_SB_MsgIdToValue(id), CFE_TBL_HK_TLM_MID);
    CHECK_HAS(event(CFE_TBL_INIT_INF_EID), "cFE TBL Initialized: ");
    send_command(CFE_TBL_CMD_MID, 0, 8);
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, CFE_TBL_Global.CmdPipe, CFE_SB_POLL), CFE_SUCCESS);
    send_command(CFE_TBL_SEND_HK_MID, 0, 8);
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, CFE_TBL_Global.CmdPipe, CFE_SB_POLL), CFE_SUCCESS);
}

static void cannot(int left, const char *text)
{
    CFE_SB_PipeId_t other;
    core_up();
    if (left != -2)
        as_app("CFE_TBL");
    if (left == -1)
        CHECK_INT(CFE_SB_CreatePipe(&other, 1, "TBL_CMD_PIPE"), CFE_SUCCESS);
    if (left >= 0)
        use_up_routes(left);
    CHECK_INT(CFE_TBL_TaskInit(), left == -2 ? CFE_EVS_APP_ILLEGAL_APP_ID : left == -1 ? CFE_SB_PIPE_CR_ERR : CFE_SB_MAX_MSGS_MET);
    CHECK_HAS(syslog_text(), text);
}
TEST(CFE_TBL_TaskInit__reports_what_it_could_not_do)
{
    CHECK_EXITS(cannot(-2, "CFE_EVS_Register Failed"), 0);
    CHECK_EXITS(cannot(-1, "Error creating cmd pipe"), 0);
    CHECK_EXITS(cannot(0, "Error subscribing to HK Request"), 0);
    CHECK_EXITS(cannot(1, "Error subscribing to gnd cmds"), 0);
}

TEST(CFE_TBL_InitData__prepares_messages_and_counters)
{
    CFE_SB_MsgId_t id;
    CFE_MSG_Size_t size;
    core_up();
    as_app("CFE_TBL");
    CFE_TBL_Global.LastRegId = CFE_ResourceId_FromInteger(@{1|2}@);
    memset(&CFE_TBL_Global.HkPacket, 0xFF, sizeof CFE_TBL_Global.HkPacket);
    CFE_TBL_InitData();
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(CFE_TBL_Global.TableTaskAppId), CFE_ES_APPID_BASE + UNIT_APP);
    CHECK_INT(CFE_TBL_Global.HkPacket.Payload.CommandCounter, 0);
    CFE_MSG_GetMsgId(CFE_MSG_PTR(CFE_TBL_Global.TblRegPacket.TelemetryHeader), &id);
    CFE_MSG_GetSize(CFE_MSG_PTR(CFE_TBL_Global.TblRegPacket.TelemetryHeader), &size);
    CHECK(CFE_SB_MsgIdToValue(id) == CFE_TBL_REG_TLM_MID && size == sizeof(CFE_TBL_TableRegistryTlm_t));
    CFE_MSG_GetMsgId(CFE_MSG_PTR(CFE_TBL_Global.HkPacket.TelemetryHeader), &id);
    CFE_MSG_GetSize(CFE_MSG_PTR(CFE_TBL_Global.HkPacket.TelemetryHeader), &size);
    CHECK(CFE_SB_MsgIdToValue(id) == CFE_TBL_HK_TLM_MID && size == sizeof(CFE_TBL_HousekeepingTlm_t));
    CFE_MSG_GetSize(CFE_MSG_PTR(CFE_TBL_Global.NotifyMsg.CommandHeader), &size);
    CHECK_INT(size, sizeof(CFE_TBL_NotifyCmd_t));
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_Global.LastHandle), CFE_TBL_HANDLE_BASE);
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_Global.LastRegId), CFE_TBL_REGID_BASE);
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_Global.LastLoadBuffId), CFE_TBL_LOADBUFFID_BASE);
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_Global.LastValidationResultId), CFE_TBL_VALRESULTID_BASE);
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_Global.LastDumpCtrlBlockId), CFE_TBL_DUMPCTRLID_BASE);
}
