#include "apps/ci_lab/fsw/src/ci_lab_cmds.c"
#define COUNTS CI_LAB_Global.HkTlm.Payload
#include "core.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include "ci_lab_msgids.h"

extern uint32 CFE_PSP_CpuId;
static void ready(void)
{
    core_up();
    CFE_PSP_CpuId = 40; /* it decides the port: not the one of test_ci_lab_app, which may be running */
    as_app("CI_LAB");
    CI_LAB_TaskInit();
}
TEST(CI_LAB_NoopCmd__tells_the_version)
{
    static CI_LAB_NoopCmd_t cmd;
    char                    version[80];
    ready();
    snprintf(version, sizeof version, "CI: NOOP command. Version %d.%d.%d.%d", CI_LAB_MAJOR_VERSION, CI_LAB_MINOR_VERSION, CI_LAB_REVISION, CI_LAB_MISSION_REV);
    CHECK_DONE(CI_LAB_NoopCmd(&cmd), CI_LAB_NOOP_INF_EID, version);
}
TEST(CI_LAB_ResetCountersCmd__clears_the_counters)
{
    static CI_LAB_ResetCountersCmd_t cmd;
    ready();
    COUNTS.CommandCounter = @{3|4}@, COUNTS.CommandErrorCounter = 5, COUNTS.IngestPackets = @{6|7}@, COUNTS.IngestErrors = 8;
    CHECK_INT(CI_LAB_ResetCountersCmd(&cmd), CFE_SUCCESS);
    CHECK(COUNTS.CommandCounter == 0 && COUNTS.CommandErrorCounter == 0 && COUNTS.IngestPackets == 0 && COUNTS.IngestErrors == 0);
    CHECK_STR(event(CI_LAB_RESET_INF_EID), "CI: RESET command");
}
TEST(CI_LAB_SendHkCmd__sends_the_counters)
{
    static CI_LAB_SendHkCmd_t cmd;
    CFE_TIME_SysTime_t        time;
    ready();
    hear(CI_LAB_HK_TLM_MID);
    COUNTS.IngestPackets = @{12|3400}@, COUNTS.CommandErrorCounter = @{3|4}@;
    CI_LAB_Global.SocketConnected = @{false|true}@;
    CHECK_INT(CI_LAB_SendHkCmd(&cmd), CFE_SUCCESS);
    const CI_LAB_HkTlm_t *hk = heard(CI_LAB_HK_TLM_MID);
    CHECK(hk != NULL);
    CHECK_INT(hk->Payload.IngestPackets, @{12|3400}@);
    CHECK_INT(hk->Payload.CommandErrorCounter, @{3|4}@);
    CHECK_INT(hk->Payload.SocketConnected, @{0|1}@);
    CFE_MSG_GetMsgTime(CFE_MSG_PTR(hk->TelemetryHeader), &time);
    CHECK(CFE_TIME_GetTime().Seconds - time.Seconds <= 5);
}
TEST(CI_LAB_ReadUplinkCmd__reads_what_has_arrived)
{
    static CI_LAB_ReadUplinkCmd_t cmd;
    ready();
    int                s  = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(CI_LAB_MISSION_BASE_UDP_PORT + CFE_PSP_GetProcessorId() - 1), .sin_addr = { htonl(INADDR_LOOPBACK) } };
    for (int i = 0; i < @{2|3}@; i++)
        CHECK_INT(sendto(s, command(0x1801, 0, 8), 8, 0, (void *)&to, sizeof to), 8);
    CHECK_INT(CI_LAB_ReadUplinkCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(COUNTS.IngestPackets, @{2|3}@);
    CHECK_INT(CI_LAB_Global.Scheduled, true); /* from now on only when asked */
    CHECK_INT(COUNTS.CommandCounter, 0);
}
