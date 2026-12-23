#include "apps/to_lab/fsw/src/to_lab_app.c"
#include "core.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include "to_lab_msgids.h"
#include "to_lab_fcncodes.h"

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

static TO_LAB_Subs_t table;
static void entry(int i, uint32 mid, int limit) { table.Subs[i] = (TO_LAB_Sub_t) { CFE_SB_ValueToMsgId(mid), { 0, 0 }, limit }; }
static void files(void)
{
    core_up();
    entry(0, @{0x0801|0x08A5}@, 4);
    entry(@{3|49}@, @{0x0802|0x08A6}@, @{2|3}@);
    table_file("/cf/to_lab_sub.tbl", "TO_LAB.Subscriptions", &table, sizeof table);
}
static void ready(void)
{
    files();
    as_app("TO_LAB");
    CHECK_INT(TO_LAB_init(), CFE_SUCCESS);
}
static int waiting(void)
{
    CFE_SB_Buffer_t *got;
    int              n = 0;
    while (CFE_SB_ReceiveBuffer(&got, TO_LAB_Global.Tlm_pipe, CFE_SB_POLL) == CFE_SUCCESS)
        n++;
    return n;
}
static void telemetry(uint32 mid, int number, size_t size)
{
    static union { CFE_MSG_TelemetryHeader_t header; uint8 bytes[2000]; } m;
    CFE_MSG_Init(CFE_MSG_PTR(m.header), CFE_SB_ValueToMsgId(mid), size);
    m.bytes[size - 1] = number;
    CHECK_INT(CFE_SB_TransmitMsg(CFE_MSG_PTR(m.header), true), CFE_SUCCESS);
}
static int ground(void)
{
    int                s  = udp();
    struct sockaddr_in at = local(TO_LAB_MISSION_TLM_PORT + CFE_PSP_GetProcessorId() - 1);
    CHECK_INT(bind(s, (void *)&at, sizeof at), 0);
    return s;
}
static void enable(const char *address)
{
    TO_LAB_EnableOutputCmd_t c = { .Payload = { "" } };
    strcpy(c.Payload.dest_IP, address);
    CHECK_INT(TO_LAB_EnableOutputCmd(&c), CFE_SUCCESS);
}

TEST(TO_LAB_init__loads_the_table_and_opens_the_pipes)
{
    CFE_SB_Buffer_t *got;
    CFE_SB_MsgId_t   id;
    TO_LAB_Global.downlink_on = true, TO_LAB_Global.HkTlm.Payload.CommandCounter = @{3|4}@;
    ready();
    CHECK_INT(TO_LAB_Global.downlink_on, false);
    CHECK_INT(TO_LAB_Global.HkTlm.Payload.CommandCounter, 0);
    CHECK_INT(CFE_SB_MsgIdToValue(TO_LAB_Global.SubsTblPtr->Subs[@{3|49}@].Stream), @{0x0802|0x08A6}@);
    CHECK_INT(TO_LAB_Global.SubsTblPtr->Subs[@{3|49}@].BufLimit, @{2|3}@);
    CFE_MSG_GetMsgId(CFE_MSG_PTR(TO_LAB_Global.HkTlm.TelemetryHeader), &id);
    CHECK_INT(CFE_SB_MsgIdToValue(id), TO_LAB_HK_TLM_MID);
    CHECK_HAS(event(TO_LAB_INIT_INF_EID), "TO Lab Initialized.");
    CHECK_HAS(event(TO_LAB_INIT_INF_EID), "Awaiting enable command.");
    send_command(TO_LAB_CMD_MID, 0, 8);
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, TO_LAB_Global.Cmd_pipe, CFE_SB_POLL), CFE_SUCCESS);
    send_command(TO_LAB_SEND_HK_MID, 0, 8);
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, TO_LAB_Global.Cmd_pipe, CFE_SB_POLL), CFE_SUCCESS);
    CHECK_INT(waiting(), 0);
}

static void cannot(int what, int32 expected, int id, const char *text)
{
    CFE_SB_PipeId_t  other;
    CFE_TBL_Handle_t handle;
    files();
    if (what != 0)
        as_app("TO_LAB");
    if (what == 1)
        CHECK_INT(CFE_TBL_Register(&handle, "Subscriptions", @{8|80}@, CFE_TBL_OPT_DEFAULT, NULL), CFE_SUCCESS); /* of another size */
    if (what == 2)
        CHECK_INT(unlink("cf/to_lab_sub.tbl"), 0);
    if (what == 3)
        CHECK_INT(CFE_SB_CreatePipe(&other, 1, "TO_LAB_CMD_PIPE"), CFE_SUCCESS);
    if (what == 4)
        CHECK_INT(CFE_SB_CreatePipe(&other, 1, "TO_LAB_TLM_PIPE"), CFE_SUCCESS);
    CHECK_INT(TO_LAB_init(), expected);
    CHECK_HAS(id ? event(id) : syslog_text(), text);
    CHECK_STR(event(TO_LAB_INIT_INF_EID), "");
}
TEST(TO_LAB_init__reports_what_it_could_not_do)
{
    CHECK_EXITS(cannot(0, CFE_EVS_APP_ILLEGAL_APP_ID, 0, "TO_LAB: Error registering for Event Services"), 0);
    CHECK_EXITS(cannot(1, CFE_TBL_ERR_DUPLICATE_DIFF_SIZE, TO_LAB_TBL_ERR_EID, "TO Can't register table status -"), 0);
    CHECK_EXITS(cannot(2, CFE_TBL_ERR_ACCESS, TO_LAB_TBL_ERR_EID, "TO Can't load table status -"), 0);
    CHECK_EXITS(cannot(3, CFE_SB_PIPE_CR_ERR, TO_LAB_CR_PIPE_ERR_EID, "TO Can't create cmd pipe status -"), 0);
    CHECK_EXITS(cannot(4, CFE_SB_PIPE_CR_ERR, TO_LAB_TLMPIPE_ERR_EID, "TO Can't create Tlm pipe status -"), 0);
}

TEST(TO_LAB_UpdateSubscriptionsFromTable__subscribes_to_the_valid_entries)
{
    ready();
    CHECK_INT(TO_LAB_UpdateSubscriptionsFromTable(), 2);
    CHECK_INT(TO_LAB_Global.ActiveSubCount, 2);
    CHECK_INT(CFE_SB_MsgIdToValue(TO_LAB_Global.ActiveSubs[1]), @{0x0802|0x08A6}@);
    CHECK_HAS(event(TO_LAB_SUBSCRIBE_INF_EID), "TO Lab subscribed to 2 messages from the table");
    CHECK_HAS(syslog_text(), "Entry with stream ID 0x@{0802|08A6}@ was preceded by @{2|48}@ invalid entries");
    for (int i = 0; i < 6; i++)
        telemetry(@{0x0802|0x08A6}@, i, 20);
    CHECK_INT(waiting(), @{2|3}@); /* its limit */
    entry(1, @{0x0803|0x08A7}@, 4), entry(0, 0, 0);
    *TO_LAB_Global.SubsTblPtr = table;
    CHECK_INT(TO_LAB_UpdateSubscriptionsFromTable(), 2);
    telemetry(@{0x0801|0x08A5}@, 0, 20); /* no longer */
    CHECK_INT(waiting(), 0);
    telemetry(@{0x0803|0x08A7}@, 0, 20);
    CHECK_INT(waiting(), 1);
}
TEST(TO_LAB_UpdateSubscriptionsFromTable__reports_a_failed_subscription)
{
    ready();
    use_up_routes(3); /* two for its commands */
    CHECK_INT(TO_LAB_UpdateSubscriptionsFromTable(), 1);
    CHECK_INT(TO_LAB_Global.ActiveSubCount, 1);
    CHECK_HAS(event(TO_LAB_SUBSCRIBE_ERR_EID), "TO Can't subscribe to stream 0x@{802|8a6}@ status -");
}

TEST(TO_LAB_ManageTables__takes_a_new_table_over)
{
    ready();
    TO_LAB_UpdateSubscriptionsFromTable();
    TO_LAB_ManageTables();
    CHECK_INT(TO_LAB_Global.ActiveSubCount, 2);
    CHECK_INT(CFE_TBL_ReleaseAddress(TO_LAB_Global.SubsTblHandle), CFE_SUCCESS);
    entry(@{7|8}@, 0x0810, 4);
    CHECK_INT(CFE_TBL_Load(TO_LAB_Global.SubsTblHandle, CFE_TBL_SRC_ADDRESS, &table), CFE_SUCCESS);
    TO_LAB_ManageTables();
    CHECK_INT(TO_LAB_Global.ActiveSubCount, 3);
    CHECK_INT(CFE_SB_MsgIdToValue(TO_LAB_Global.SubsTblPtr->Subs[@{7|8}@].Stream), 0x0810);
    TO_LAB_ManageTables();
    CHECK_STR(event(TO_LAB_TBL_MANAGE_ERR_EID), "");
    TO_LAB_Global.SubsTblHandle = CFE_TBL_BAD_TABLE_HANDLE;
    TO_LAB_ManageTables();
    CHECK_HAS(event(TO_LAB_TBL_MANAGE_ERR_EID), "Error getting new table address, RC=0xC");
}

TEST(TO_LAB_forward_telemetry__sends_to_the_ground_when_enabled)
{
    uint8 got[2000];
    ready();
    TO_LAB_UpdateSubscriptionsFromTable();
    int s = ground();
    telemetry(@{0x0801|0x08A5}@, 1, 20);
    TO_LAB_forward_telemetry(); /* not enabled: thrown away */
    enable("127.0.0.1");
    for (int i = 2; i < 4; i++)
        telemetry(@{0x0801|0x08A5}@, i, @{40|1000}@ + i);
    TO_LAB_forward_telemetry();
    for (int i = 2; i < 4; i++)
    {
        CHECK_INT(recv(s, got, sizeof got, MSG_DONTWAIT), @{40|1000}@ + i);
        CHECK_INT(got[0] << 8 | got[1], @{0x0801|0x08A5}@);
        CHECK_INT(got[@{39|999}@ + i], i);
    }
    CHECK_INT(recv(s, got, sizeof got, MSG_DONTWAIT), -1);
}
TEST(TO_LAB_forward_telemetry__stops_after_a_send_error)
{
    ready();
    TO_LAB_UpdateSubscriptionsFromTable();
    enable("127.0.0.1");
    CHECK_INT(OS_close(TO_LAB_Global.TLMsockid), OS_SUCCESS);
    telemetry(@{0x0801|0x08A5}@, 1, @{20|30}@);
    telemetry(@{0x0801|0x08A5}@, 2, 20);
    TO_LAB_forward_telemetry();
    CHECK_HAS(event(TO_LAB_TLMOUTSTOP_ERR_EID), "TO sendto error -");
    CHECK_HAS(event(TO_LAB_TLMOUTSTOP_ERR_EID), "Tlm output suppressed");
    CHECK_INT(TO_LAB_Global.suppress_sendto, true);
    CHECK_INT(waiting(), 0);
    int s = ground();
    TO_LAB_openTLM();
    telemetry(@{0x0801|0x08A5}@, 3, 20);
    TO_LAB_forward_telemetry();
    CHECK_INT(recv(s, (char[50]) { 0 }, 50, MSG_DONTWAIT), -1);
}
static volatile bool enough;
static void *send_on(void *arg)
{
    int32 OS_TaskRegister_Impl(osal_id_t);
    OS_TaskRegister_Impl(OS_ObjectIdFromInteger(0x10000 + UNIT_TASK)); /* the same application */
    for (; !enough; usleep(@{1000|2000}@))
        telemetry(@{0x0801|0x08A5}@, 1, 20);
    return arg;
}
TEST(TO_LAB_forward_telemetry__sends_a_limited_number_at_once)
{
    pthread_t t;
    int       n = 0;
    ready();
    TO_LAB_UpdateSubscriptionsFromTable();
    enable("127.0.0.1");
    int s = ground();
    pthread_create(&t, NULL, send_on, NULL);
    TO_LAB_forward_telemetry(); /* though there is always more to send */
    enough = true;
    pthread_join(t, NULL);
    while (recv(s, (char[50]) { 0 }, 50, MSG_DONTWAIT) == 20)
        n++;
    CHECK_INT(n, OS_QUEUE_MAX_DEPTH);
    waiting();
    double start = unit_seconds();
    TO_LAB_forward_telemetry(); /* waits a little for the first */
    CHECK(unit_seconds() - start > 0.045 && unit_seconds() - start < 3);
}

TEST(TO_LAB_process_commands__handles_all_that_wait)
{
    ready();
    TO_LAB_process_commands();
    CHECK_INT(TO_LAB_Global.HkTlm.Payload.CommandCounter, 0);
    for (int i = 0; i < @{3|2}@; i++)
        send_command(TO_LAB_CMD_MID, TO_LAB_NOOP_CC, sizeof(TO_LAB_NoopCmd_t));
    TO_LAB_process_commands();
    CHECK_INT(TO_LAB_Global.HkTlm.Payload.CommandCounter, @{3|2}@);
    CHECK_HAS(event(TO_LAB_NOOP_INF_EID), "TO: NOOP command.");
}

TEST(TO_LAB_delete_callback__closes_the_socket_if_there_is_one)
{
    ready();
    int before = objects(OS_OBJECT_TYPE_OS_STREAM);
    TO_LAB_delete_callback();
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), before);
    enable("@{127.0.0.1|127.0.0.2}@");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), before + 1);
    TO_LAB_delete_callback();
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), before);
    AWAIT(strstr(captured(), "TO delete callback -- Closing TO Network socket."));
}

TEST(TO_LAB_AppMain__forwards_telemetry_and_obeys_commands)
{
    uint8 got[100];
    files();
    as_app("UNIT");
    int                 s   = ground();
    CFE_ES_AppRecord_t *app = start_app(TO_LAB_AppMain, "TO_LAB", CFE_ES_AppType_EXTERNAL);
    AWAIT(TO_LAB_Global.ActiveSubCount == 2);
    TO_LAB_EnableOutputCmd_t c = { .Payload = { "127.0.0.1" } };
    CFE_MSG_Init(CFE_MSG_PTR(c.CommandHeader), CFE_SB_ValueToMsgId(TO_LAB_CMD_MID), sizeof c);
    CFE_MSG_SetFcnCode(CFE_MSG_PTR(c.CommandHeader), TO_LAB_OUTPUT_ENABLE_CC);
    CHECK_INT(CFE_SB_TransmitMsg(CFE_MSG_PTR(c.CommandHeader), true), CFE_SUCCESS);
    AWAIT(TO_LAB_Global.downlink_on);
    telemetry(@{0x0802|0x08A6}@, 7, @{30|60}@);
    struct timeval limit = { 10, 0 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    CHECK_INT(recv(s, got, sizeof got, 0), @{30|60}@);
    CHECK_INT(got[@{29|59}@], 7);
    app->ControlReq.AppControlRequest = CFE_ES_RunStatus_SYS_@{DELETE|RESTART}@;
    AWAIT(app->AppState == CFE_ES_AppState_STOPPED);
    CHECK_INT(OS_TaskDelete(CFE_ES_TaskId_ToOSAL(app->MainTaskId)), OS_SUCCESS);
    AWAIT(strstr(captured(), "TO delete callback"));
}
TEST(TO_LAB_AppMain__stops_when_it_cannot_start)
{
    CFE_SB_PipeId_t other;
    files();
    as_app("UNIT");
    CHECK_INT(CFE_SB_CreatePipe(&other, 1, "TO_LAB_@{CMD|TLM}@_PIPE"), CFE_SUCCESS);
    CFE_ES_AppRecord_t *app = start_app(TO_LAB_AppMain, "TO_LAB", CFE_ES_AppType_EXTERNAL);
    AWAIT(app->AppState == CFE_ES_AppState_STOPPED);
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_APP_ERROR);
    CHECK_INT(TO_LAB_Global.ActiveSubCount, 0);
}

TEST(TO_LAB_UnsubscribeFromTlmPipe__ends_every_subscription)
{
    ready();
    CHECK_INT(TO_LAB_UnsubscribeFromTlmPipe(), 0);
    TO_LAB_UpdateSubscriptionsFromTable();
    CHECK_INT(TO_LAB_UnsubscribeFromTlmPipe(), 2);
    CHECK_INT(TO_LAB_Global.ActiveSubCount, 0);
    CHECK(!CFE_SB_IsValidMsgId(TO_LAB_Global.ActiveSubs[0]) && !CFE_SB_IsValidMsgId(TO_LAB_Global.ActiveSubs[1]));
    telemetry(@{0x0801|0x08A5}@, 0, 20);
    CHECK_INT(waiting(), 0);
}
TEST(TO_LAB_UnsubscribeFromTlmPipe__reports_a_failure)
{
    ready();
    TO_LAB_UpdateSubscriptionsFromTable();
    CHECK_INT(CFE_SB_DeletePipe(TO_LAB_Global.Tlm_pipe), CFE_SUCCESS);
    CHECK_INT(TO_LAB_UnsubscribeFromTlmPipe(), 0);
    CHECK_HAS(event(TO_LAB_UNSUBSCRIBE_ERR_EID), "TO Lab can't unsubscribe from stream 0x@{802|8a6}@ status -");
}
TEST(TO_LAB_ValidateSubTable__checks_the_limits)
{
    core_app("TO_LAB");
    CHECK_INT(TO_LAB_ValidateSubTable(&table), CFE_SUCCESS); /* empty */
    entry(0, 0x0801, TO_LAB_PLATFORM_TLM_PIPE_DEPTH), entry(1, 0x0802, 0);
    CHECK_INT(TO_LAB_ValidateSubTable(&table), CFE_SUCCESS);
    CHECK_STR(event(TO_LAB_TBL_BUF_LIMIT_ERR_EID), "");
    char expected[60];
    entry(@{1|0}@, 0x0802, TO_LAB_PLATFORM_TLM_PIPE_DEPTH + @{1|200}@);
    CHECK_INT(TO_LAB_ValidateSubTable(&table), CFE_STATUS_VALIDATION_FAILURE);
    sprintf(expected, "entry @{1|0}@ buf limit %d above max %d", TO_LAB_PLATFORM_TLM_PIPE_DEPTH + @{1|200}@, TO_LAB_PLATFORM_TLM_PIPE_DEPTH);
    CHECK_HAS(event(TO_LAB_TBL_BUF_LIMIT_ERR_EID), expected);
    CHECK_INT(TO_LAB_ValidateSubTable(NULL), CFE_STATUS_VALIDATION_FAILURE);
    CHECK_HAS(event(TO_LAB_TBL_PTR_NULL_ERR_EID), "null table pointer");
}
TEST(TO_LAB_openTLM__opens_a_socket)
{
    struct rlimit limit, none;
    core_app("TO_LAB");
    int before = objects(OS_OBJECT_TYPE_OS_STREAM);
    TO_LAB_openTLM();
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), before + 1);
    int s = ground();
    struct sockaddr_in to = local(TO_LAB_MISSION_TLM_PORT + CFE_PSP_GetProcessorId() - 1);
    OS_SockAddr_t      at;
    CHECK_INT(OS_SocketAddrInit(&at, OS_SocketDomain_INET), OS_SUCCESS);
    CHECK_INT(OS_SocketAddrFromString(&at, "127.0.0.1"), OS_SUCCESS);
    CHECK_INT(OS_SocketAddrSetPort(&at, ntohs(to.sin_port)), OS_SUCCESS);
    CHECK_INT(OS_SocketSendTo(TO_LAB_Global.TLMsockid, "@{abc|vwxyz}@", @{3|5}@, &at), @{3|5}@);
    CHECK_INT(recv(s, (char[50]) { 0 }, 50, MSG_DONTWAIT), @{3|5}@);
    getrlimit(RLIMIT_NOFILE, &limit);
    none = limit, none.rlim_cur = 0;
    CHECK_INT(setrlimit(RLIMIT_NOFILE, &none), 0);
    TO_LAB_openTLM();
    CHECK_INT(setrlimit(RLIMIT_NOFILE, &limit), 0);
    CHECK_HAS(event(TO_LAB_TLMOUTSOCKET_ERR_EID), "TO TLM socket error: -");
}
