#include "apps/to_lab/fsw/src/to_lab_cmds.c"
#define COUNTS TO_LAB_Global.HkTlm.Payload
#include "core.h"

#define SUBS TO_LAB_Global.ActiveSubs
static void ready(void)
{
    core_app("TO_LAB");
    all_events();
    CHECK_INT(CFE_SB_CreatePipe(&TO_LAB_Global.Tlm_pipe, 10, "TLM"), CFE_SUCCESS);
    CFE_MSG_Init(CFE_MSG_PTR(TO_LAB_Global.HkTlm.TelemetryHeader), CFE_SB_ValueToMsgId(TO_LAB_HK_TLM_MID), sizeof TO_LAB_Global.HkTlm);
}
static CFE_Status_t add(uint32 mid, int limit)
{
    TO_LAB_AddPacketCmd_t cmd = { .Payload = { CFE_SB_ValueToMsgId(mid), { @{1, 2|3, 0}@ }, limit } };
    return TO_LAB_AddPacketCmd(&cmd);
}
static CFE_Status_t take_out(uint32 mid)
{
    TO_LAB_RemovePacketCmd_t cmd = { .Payload = { CFE_SB_ValueToMsgId(mid) } };
    return TO_LAB_RemovePacketCmd(&cmd);
}
/* Send COUNT packets; how many are waiting? */
static int arrive(uint32 mid, int count)
{
    CFE_SB_Buffer_t *got;
    int              n = 0;
    while (count--)
        send_command(mid, 0, 20);
    while (CFE_SB_ReceiveBuffer(&got, TO_LAB_Global.Tlm_pipe, CFE_SB_POLL) == CFE_SUCCESS)
        n++;
    return n;
}

TEST(TO_LAB_AddPacketCmd__subscribes_to_the_packet)
{
    ready();
    CHECK_DONE(add(@{0x1801|0x18A5}@, @{3|5}@), TO_LAB_ADDPKT_INF_EID, "TO AddPkt 0x@{1801, QoS 1.2, limit 3|18a5, QoS 3.0, limit 5}@");
    CHECK_DONE(add(0x1900, 1), TO_LAB_ADDPKT_INF_EID, "TO AddPkt 0x1900");
    CHECK_INT(TO_LAB_Global.ActiveSubCount, 2);
    CHECK_INT(CFE_SB_MsgIdToValue(SUBS[0]), @{0x1801|0x18A5}@);
    CHECK_INT(CFE_SB_MsgIdToValue(SUBS[1]), 0x1900);
    CHECK_INT(arrive(@{0x1801|0x18A5}@, 8), @{3|5}@);
}
TEST(TO_LAB_AddPacketCmd__refuses_what_it_cannot_take)
{
#define REFUSED(call, status, id, text) CHECK_ANSWER(CHECK_INT(call, status), 0, 1, id, text)
    ready();
    CHECK_INT(add(@{0x1801|0x18A5}@, 1), CFE_SUCCESS);
    REFUSED(add(@{0x1801|0x18A5}@, 1), TO_LAB_ERROR_ADD_PACKET_REDUNDANT_ERR, TO_LAB_ADDPKT_EXISTS_ERR_EID, "Stream 0x@{1801|18a5}@ already exists");
    REFUSED(add(0x1900, TO_LAB_PLATFORM_TLM_PIPE_DEPTH + @{0|9}@), TO_LAB_ERROR_ADD_PACKET_BUF_LIMIT_ERR, TO_LAB_ADDPKT_BUFLIM_ERR_EID, "above max");
    TO_LAB_Global.ActiveSubCount = TO_LAB_MISSION_MAX_SUBSCRIPTIONS;
    REFUSED(add(0x1900, 1), TO_LAB_ERROR_MAX_PACKET_LIMIT_REACHED, TO_LAB_ADDPKT_ERR_EID, "Can't subscribe to 0x1900, max subscriptions");
}
TEST(TO_LAB_AddPacketCmd__reports_a_failed_subscription)
{
    ready();
    CHECK_INT(CFE_SB_DeletePipe(TO_LAB_Global.Tlm_pipe), CFE_SUCCESS);
    CHECK_INT(add(@{0x1801|0x18A5}@, 1), CFE_SB_BAD_ARGUMENT);
    CHECK_HAS(event(TO_LAB_ADDPKT_ERR_EID), "TO Can't subscribe 0x@{1801|18a5}@ status -");
    CHECK_INT(TO_LAB_Global.ActiveSubCount, 0);
}
TEST_XFAIL(TO_LAB_AddPacketCmd__keeps_the_others_after_a_removal, "it overwrites the last entry")
{
    ready();
    CHECK_INT(add(0x1801, 1), CFE_SUCCESS);
    CHECK_INT(add(@{0x1802|0x18A5}@, 1), CFE_SUCCESS);
    CHECK_INT(take_out(0x1801), CFE_SUCCESS);
    CHECK_INT(add(0x1803, 1), CFE_SUCCESS);
    CHECK_INT(take_out(@{0x1802|0x18A5}@), CFE_SUCCESS);
}

TEST(TO_LAB_RemovePacketCmd__ends_the_subscription)
{
    ready();
    CHECK_INT(add(@{0x1801|0x18A5}@, 1), CFE_SUCCESS);
    CHECK_INT(add(0x1900, 1), CFE_SUCCESS);
    CHECK_DONE(take_out(@{0x1801|0x18A5}@), TO_LAB_REMOVEPKT_INF_EID, "TO RemovePkt 0x@{1801|18a5}@");
    CHECK_INT(TO_LAB_Global.ActiveSubCount, 1);
    CHECK_INT(arrive(@{0x1801|0x18A5}@, 1), 0);
    CHECK_INT(arrive(0x1900, 1), 1);
    REFUSED(take_out(@{0x1801|0x18A5}@), TO_LAB_ERROR_RM_PACKET_MISSING_ERR, TO_LAB_RMPKT_MISSING_ERR_EID, "Stream 0x@{1801|18a5}@, missing from active subscriptions");
    CHECK_INT(CFE_SB_DeletePipe(TO_LAB_Global.Tlm_pipe), CFE_SUCCESS);
    take_out(0x1900);
    CHECK_HAS(event(TO_LAB_REMOVEPKT_ERR_EID), "Can't Unsubscribe to Stream 0x1900, status -");
    CHECK_INT(TO_LAB_Global.ActiveSubCount, 1);
}
TEST(TO_LAB_RemoveAllCmd__ends_every_subscription)
{
    static TO_LAB_RemoveAllCmd_t cmd;
    ready();
    for (int i = 0; i < @{3|4}@; i++)
        CHECK_INT(add(0x1801 + i, 1), CFE_SUCCESS);
    CHECK_DONE(TO_LAB_RemoveAllCmd(&cmd), TO_LAB_REMOVEALLPKTS_INF_EID, "TO Unsubscribed to all (@{3|4}@) messages");
    CHECK_INT(arrive(0x1801, 1), 0);
    CHECK_INT(TO_LAB_Global.ActiveSubCount, 0);
}

TEST(TO_LAB_EnableOutputCmd__opens_one_socket)
{
    TO_LAB_EnableOutputCmd_t cmd = { .Payload = { "@{127.0.0.1|10.1.2.3}@" } };
    ready();
    TO_LAB_Global.suppress_sendto = true;
    int before = objects(OS_OBJECT_TYPE_OS_STREAM);
    CHECK_DONE(TO_LAB_EnableOutputCmd(&cmd), TO_LAB_TLMOUTENA_INF_EID, "enabled for IP @{127.0.0.1|10.1.2.3}@");
    CHECK_STR(TO_LAB_Global.tlm_dest_IP, "@{127.0.0.1|10.1.2.3}@");
    CHECK(!TO_LAB_Global.suppress_sendto && TO_LAB_Global.downlink_on);
    memcpy(cmd.Payload.dest_IP, "255.255.255.255@{8|9}@", 16); /* no room for an end */
    CHECK_DONE(TO_LAB_EnableOutputCmd(&cmd), TO_LAB_TLMOUTENA_INF_EID, "enabled for IP 255.255.255.255@{8|9}@");
    CHECK_INT(strlen(TO_LAB_Global.tlm_dest_IP), 16);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), before + 1);
}
TEST(TO_LAB_NoopCmd__tells_the_version)
{
    static TO_LAB_NoopCmd_t cmd;
    ready();
    CHECK_DONE(TO_LAB_NoopCmd(&cmd), TO_LAB_NOOP_INF_EID, "TO: NOOP command. TO Lab ");
    CHECK_HAS(event(TO_LAB_NOOP_INF_EID), TO_LAB_VERSION);
}
TEST(TO_LAB_ResetCountersCmd__clears_the_counters)
{
    static TO_LAB_ResetCountersCmd_t cmd;
    ready();
    COUNTS.CommandCounter = @{3|4}@, COUNTS.CommandErrorCounter = @{5|6}@;
    CHECK_INT(TO_LAB_ResetCountersCmd(&cmd), CFE_SUCCESS);
    CHECK(COUNTS.CommandCounter == 0 && COUNTS.CommandErrorCounter == 0);
    CHECK_STR(event(TO_LAB_RESET_INF_EID), "Reset counters command");
}
TEST(TO_LAB_SendDataTypesCmd__sends_the_sample_values)
{
    static TO_LAB_SendDataTypesCmd_t cmd;
    CFE_MSG_Size_t                   size;
    ready();
    hear(TO_LAB_DATA_TYPES_MID);
    CHECK_DONE(TO_LAB_SendDataTypesCmd(&cmd), 0, "");
    const TO_LAB_DataTypesTlm_t *got = heard(TO_LAB_DATA_TYPES_MID);
    CHECK(got != NULL);
    CFE_MSG_GetSize(CFE_MSG_PTR(got->TelemetryHeader), &size);
    CHECK_INT(size, sizeof *got);
    CHECK_INT(got->Payload.synch, 0x6969);
    CHECK(got->Payload.bl1 == 0 && got->Payload.bl2 == 1);
    CHECK(got->Payload.@{b1 == 16|b2 == 127}@ && got->Payload.@{b3 == 127|b4 == 0x45}@);
    CHECK(got->Payload.w1 == 0x2468 && got->Payload.w2 == 0x7FFF);
    CHECK(got->Payload.dw1 == 0x12345678 && (uint32)got->Payload.dw2 == 0x87654321);
    CHECK(got->Payload.f1 > 90.0099f && got->Payload.f1 < 90.0101f && got->Payload.f2 > 4.49e-6f && got->Payload.f2 < 4.51e-6f);
    CHECK(got->Payload.df1 == 99.9 && got->Payload.df2 == .4444);
    CHECK_INT(memcmp(got->Payload.str, "ABCDEFGHIJ", 10), 0);
}
TEST(TO_LAB_SendHkCmd__sends_the_counters)
{
    static TO_LAB_SendHkCmd_t cmd;
    CFE_TIME_SysTime_t        time;
    ready();
    hear(TO_LAB_HK_TLM_MID);
    COUNTS.CommandCounter = @{3|4}@, COUNTS.CommandErrorCounter = @{5|6}@;
    CHECK_INT(TO_LAB_SendHkCmd(&cmd), CFE_SUCCESS);
    const TO_LAB_HkTlm_t *hk = heard(TO_LAB_HK_TLM_MID);
    CHECK(hk != NULL);
    CHECK_INT(hk->Payload.CommandCounter, @{3|4}@);
    CHECK_INT(hk->Payload.CommandErrorCounter, @{5|6}@);
    CFE_MSG_GetMsgTime(CFE_MSG_PTR(hk->TelemetryHeader), &time);
    CHECK(CFE_TIME_GetTime().Seconds - time.Seconds <= 5);
}
