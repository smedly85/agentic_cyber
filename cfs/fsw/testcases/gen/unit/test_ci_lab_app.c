#include "apps/ci_lab/fsw/src/ci_lab_app.c"
#define COUNTS CI_LAB_Global.HkTlm.Payload
#include "core.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include "ci_lab_msgids.h"
#include "cfe/modules/sb/fsw/src/cfe_sb_module_all.h"
#include "ci_lab_fcncodes.h"

static int udp(void)
{
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(s >= 0);
    return s;
}
static struct sockaddr_in local(int port)
{
    return (struct sockaddr_in) { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr = { htonl(INADDR_LOOPBACK) } };
}

static void send_packet(const void *data, size_t size)
{
    int                s  = udp();
    struct sockaddr_in to = local(CI_LAB_MISSION_BASE_UDP_PORT + CFE_PSP_GetProcessorId() - 1);
    CHECK_INT(sendto(s, data, size, 0, (void *)&to, sizeof to), size);
    close(s);
}
static void ready(void)
{
    core_up();
    as_app("CI_LAB");
    CI_LAB_TaskInit();
    CHECK_INT(CI_LAB_Global.SocketConnected, true);
}

TEST(CI_LAB_TaskInit__opens_the_uplink)
{
    CFE_SB_Buffer_t *got;
    CFE_SB_MsgId_t   id;
    uint32           mids[] = { CI_LAB_CMD_MID, CI_LAB_SEND_HK_MID, CI_LAB_READ_UPLINK_MID };
    char             expected[60];
    CI_LAB_Global.Scheduled = true, COUNTS.CommandCounter = @{3|4}@;
    ready();
    CHECK_INT(CI_LAB_Global.Scheduled, false);
    CHECK_INT(COUNTS.CommandCounter, 0);
    CFE_MSG_GetMsgId(CFE_MSG_PTR(CI_LAB_Global.HkTlm.TelemetryHeader), &id);
    CHECK_INT(CFE_SB_MsgIdToValue(id), CI_LAB_HK_TLM_MID);
    CHECK_HAS(event(CI_LAB_INIT_INF_EID), "CI Lab Initialized.");
    snprintf(expected, sizeof expected, "CI_LAB listening on UDP port: %u", (unsigned)(CI_LAB_MISSION_BASE_UDP_PORT + CFE_PSP_GetProcessorId() - 1));
    CHECK_HAS(syslog_text(), expected);
    for (int i = 0; i < 3; i++)
    {
        send_command(mids[i], 0, 8);
        CHECK_INT(CFE_SB_ReceiveBuffer(&got, CI_LAB_Global.CommandPipe, CFE_SB_POLL), CFE_SUCCESS);
    }
}
TEST(CI_LAB_TaskInit__reports_what_it_could_not_do)
{
    CFE_SB_PipeId_t other;
    core_up();
    as_app("CI_LAB");
    CHECK_INT(CFE_SB_CreatePipe(&other, 1, "CI_LAB_CMD_PIPE"), CFE_SUCCESS);
    CI_LAB_TaskInit();
    CHECK_HAS(event(CI_LAB_CR_PIPE_ERR_EID), "Error creating SB Command Pipe, RC = 0xCA");
    CHECK_INT(CI_LAB_Global.SocketConnected, true); /* goes on */
}
TEST(CI_LAB_TaskInit__reports_that_it_may_not_send_events)
{
    core_up();
    CI_LAB_TaskInit(); /* outside any application */
    CHECK_HAS(syslog_text(), "CI_LAB: Error registering for Event Services, RC = 0xC2");
}
static void no_route(int left, int id, const char *text)
{
    core_up();
    as_app("CI_LAB");
    use_up_routes(left);
    CI_LAB_TaskInit();
    CHECK_HAS(event(id), text);
}
TEST(CI_LAB_TaskInit__reports_each_failed_subscription)
{
    CHECK_EXITS(no_route(0, CI_LAB_SB_SUBSCRIBE_CMD_ERR_EID, "Error subscribing to SB Commands"), 0);
    CHECK_EXITS(no_route(1, CI_LAB_SB_SUBSCRIBE_HK_ERR_EID, "Error subscribing to SB HK Request"), 0);
    CHECK_EXITS(no_route(2, CI_LAB_SB_SUBSCRIBE_UL_ERR_EID, "Error subscribing to SB Read Uplink Request"), 0);
}
TEST(CI_LAB_TaskInit__reports_a_socket_it_cannot_open_or_bind)
{
    core_up();
    as_app("CI_LAB");
    int                s  = udp();
    struct sockaddr_in at = local(CI_LAB_MISSION_BASE_UDP_PORT + CFE_PSP_GetProcessorId() - 1);
    CHECK_INT(bind(s, (void *)&at, sizeof at), 0); /* somebody else has the port */
    CI_LAB_TaskInit();
    CHECK_HAS(event(CI_LAB_SOCKETBIND_ERR_EID), "CI: bind socket failed = -");
    CHECK_INT(CI_LAB_Global.SocketConnected, false);
    struct rlimit limit, none;
    getrlimit(RLIMIT_NOFILE, &limit);
    none = limit, none.rlim_cur = 0;
    CHECK_INT(setrlimit(RLIMIT_NOFILE, &none), 0);
    CHECK_INT(CFE_SB_DeletePipe(CI_LAB_Global.CommandPipe), CFE_SUCCESS);
    CI_LAB_TaskInit();
    CHECK_INT(setrlimit(RLIMIT_NOFILE, &limit), 0);
    CHECK_HAS(event(CI_LAB_SOCKETCREATE_ERR_EID), "CI: create socket failed = -");
    CHECK_INT(CI_LAB_Global.SocketConnected, false);
}

TEST(CI_LAB_ReadUpLink__forwards_packets_to_the_bus)
{
    ready();
    hear(@{0x1801|0x18A5}@);
    CI_LAB_ReadUpLink(); /* nothing there */
    CHECK_INT(COUNTS.IngestPackets, 0);
    for (int i = 0; i < @{3|4}@; i++)
        send_packet(command(@{0x1801|0x18A5}@, 5 + i, @{8|50}@), @{8|50}@);
    CI_LAB_ReadUpLink();
    CHECK_INT(COUNTS.IngestPackets, @{3|4}@);
    CHECK_INT(COUNTS.IngestErrors, 0);
    for (int i = 0; i < @{3|4}@; i++)
    {
        CFE_MSG_FcnCode_t code;
        CFE_MSG_Size_t    size;
        const CFE_SB_Buffer_t *got = heard(@{0x1801|0x18A5}@);
        CHECK(got != NULL);
        CFE_MSG_GetFcnCode(&got->Msg, &code);
        CFE_MSG_GetSize(&got->Msg, &size);
        CHECK_INT(code, 5 + i);
        CHECK_INT(size, @{8|50}@);
    }
}
TEST(CI_LAB_ReadUpLink__drops_a_damaged_packet_and_goes_on)
{
    char expected[60];
    ready();
    send_packet("@{abc|abcdefg}@", @{3|7}@); /* shorter than a header */
    send_packet(command(0x1801, 0, @{20|9}@), 8);  /* less than the header says */
    send_packet(command(0x1801, 0, 8), 8);
    CI_LAB_ReadUpLink();
    CHECK_INT(COUNTS.IngestErrors, 2);
    CHECK_INT(COUNTS.IngestPackets, 1);
    CHECK_HAS(event(CI_LAB_INGEST_LEN_ERR_EID), "length mismatch, @{20|9}@ (hdr) / 8 (packet)");
    snprintf(expected, sizeof expected, "CI_LAB: Ingest failed, status=%d", (int)CFE_STATUS_WRONG_MSG_LENGTH);
    CHECK_HAS(event(CI_LAB_INGEST_SEND_ERR_EID), expected);
}
TEST(CI_LAB_ReadUpLink__takes_a_limited_number_at_once)
{
    ready();
    for (int i = 0; i < @{15|20}@; i++)
        send_packet(command(0x1801, 0, 8), 8);
    CI_LAB_ReadUpLink();
    CHECK_INT(COUNTS.IngestPackets, 11);
    CI_LAB_ReadUpLink();
    CHECK_INT(COUNTS.IngestPackets, @{15|20}@);
}
TEST(CI_LAB_ReadUpLink__leaves_packets_waiting_without_a_buffer)
{
    CFE_ES_MemPoolBuf_t b;
    ready();
    send_packet(command(0x1801, 0, @{8|30}@), @{8|30}@);
    for (size_t size = 32768; size >= 8; size /= 2)
        while (CFE_ES_GetPoolBuf(&b, CFE_SB_Global.Mem.PoolHdl, size) > 0)
            ;
    CI_LAB_ReadUpLink();
    CHECK_INT(COUNTS.IngestPackets, 0);
    CHECK_INT(COUNTS.IngestErrors, 0);
    CHECK_HAS(event(CI_LAB_INGEST_ALLOC_ERR_EID), "buffer allocation failed");
    char waiting[50];
    int  fd = 3;
    for (; fd < 100 && recv(fd, waiting, sizeof waiting, MSG_DONTWAIT) != @{8|30}@; fd++)
        ;
    CHECK(fd < 100);
}

TEST(CI_LAB_delete_callback__closes_the_socket)
{
    ready();
    int before = objects(OS_OBJECT_TYPE_OS_STREAM);
    CI_LAB_delete_callback();
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), before - 1);
    AWAIT(strstr(captured(), "CI delete callback -- Closing CI Network socket."));
}

TEST(CI_LAB_AppMain__serves_the_bus_and_the_uplink)
{
    core_app("UNIT");
    CFE_ES_AppRecord_t *app = start_app(CI_LAB_AppMain, "CI_LAB", CFE_ES_AppType_EXTERNAL);
    AWAIT(*event(CI_LAB_INIT_INF_EID));
    send_command(CI_LAB_CMD_MID, CI_LAB_NOOP_CC, sizeof(CI_LAB_NoopCmd_t));
    AWAIT(COUNTS.CommandCounter == 1);
    for (int i = 0; i < @{2|3}@; i++)
        send_packet(command(CI_LAB_CMD_MID, CI_LAB_NOOP_CC, sizeof(CI_LAB_NoopCmd_t)), sizeof(CI_LAB_NoopCmd_t));
    AWAIT(COUNTS.CommandCounter == @{3|4}@); /* by way of the network */
    CHECK_INT(COUNTS.IngestPackets, @{2|3}@);
    send_command(CI_LAB_READ_UPLINK_MID, 0, sizeof(CI_LAB_ReadUplinkCmd_t)); /* from now on only when asked */
    AWAIT(CI_LAB_Global.Scheduled);
    send_packet(command(CI_LAB_CMD_MID, CI_LAB_NOOP_CC, sizeof(CI_LAB_NoopCmd_t)), sizeof(CI_LAB_NoopCmd_t));
    usleep(700000);
    CHECK_INT(COUNTS.IngestPackets, @{2|3}@);
    app->ControlReq.AppControlRequest = CFE_ES_RunStatus_SYS_@{DELETE|RESTART}@;
    AWAIT(app->AppState == CFE_ES_AppState_STOPPED);
    CHECK_INT(OS_TaskDelete(CFE_ES_TaskId_ToOSAL(app->MainTaskId)), OS_SUCCESS);
    AWAIT(strstr(captured(), "CI delete callback"));
}

TEST(CI_LAB_ResetCounters_Internal__clears_the_four_counters)
{
    memset(&COUNTS, @{1|0xFF}@, sizeof COUNTS);
    CI_LAB_ResetCounters_Internal();
    CHECK(COUNTS.CommandCounter == 0 && COUNTS.CommandErrorCounter == 0 && COUNTS.IngestPackets == 0 && COUNTS.IngestErrors == 0);
    CHECK(COUNTS.EnableChecksums != 0 && COUNTS.SocketConnected != 0);
}
