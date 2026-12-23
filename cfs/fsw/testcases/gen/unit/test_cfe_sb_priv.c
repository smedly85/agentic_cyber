#include "cfe/modules/sb/fsw/src/cfe_sb_priv.c"
#include "core.h"

TEST(CFE_SB_CheckPipeDescSlotUsed__is_true_for_used_or_invalid)
{
    CFE_ResourceId_t id = CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + @{3|63}@);
    CHECK(!CFE_SB_CheckPipeDescSlotUsed(id));
    CFE_SB_PipeDescSetUsed(&CFE_SB_Global.PipeTbl[@{3|63}@], id);
    CHECK(CFE_SB_CheckPipeDescSlotUsed(id));
    CHECK(CFE_SB_CheckPipeDescSlotUsed(CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + 64 + @{3|63}@))); /* the same slot */
    CHECK(!CFE_SB_CheckPipeDescSlotUsed(CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + @{4|62}@)));
    CHECK(CFE_SB_CheckPipeDescSlotUsed(CFE_RESOURCEID_UNDEFINED));
}

TEST(CFE_SB_LocatePipeDescByID__finds_the_slot)
{
    CHECK(CFE_SB_LocatePipeDescByID(CFE_SB_PIPEID_C(CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + @{5|63}@))) == &CFE_SB_Global.PipeTbl[@{5|63}@]);
    CHECK(CFE_SB_LocatePipeDescByID(CFE_SB_PIPEID_C(CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + 64 + 1))) == &CFE_SB_Global.PipeTbl[1]);
    CHECK(CFE_SB_LocatePipeDescByID(CFE_SB_PIPEID_C(CFE_RESOURCEID_UNDEFINED)) == NULL);
    CHECK(CFE_SB_LocatePipeDescByID(CFE_SB_PIPEID_C(CFE_ResourceId_FromInteger(CFE_ES_@{APPID|LIBID}@_BASE + 1))) == NULL);
}

#define ID(value) CFE_SB_ValueToMsgId(value)
#define HK CFE_SB_Global.HKTlmMsg.Payload
#define STATS CFE_SB_Global.StatTlmMsg.Payload
#define PIPE(n) CFE_SB_PIPEID_C(CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + (n)))
#define APPID(n) CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + (n)))
#define ME CFE_ES_TaskId_FromOSAL(OS_ObjectIdFromInteger(0x10000 + UNIT_TASK))
#define LOCK CFE_SB_Global.SharedDataMutexId
enum { MID = @{0x1801|0x18A5}@ };
static CFE_SB_PipeId_t pipe_;
/* The test is application 20, UNIT, in its task TASK, and gets the bus's events. */
static void ready(void)
{
    core_app("UNIT");
    CFE_SB_Global.AppId = APPID(UNIT_APP);
    strcpy(CFE_ES_Global.TaskTable[UNIT_TASK].TaskName, "TASK");
    all_events();
    CHECK_INT(CFE_SB_CreatePipe(&pipe_, 3, "@{P|Q}@"), CFE_SUCCESS);
    CHECK_INT(CFE_SB_Subscribe(ID(MID), pipe_), CFE_SUCCESS);
}
static CFE_SB_PipeD_t        *desc(CFE_SB_PipeId_t p) { return CFE_SB_LocatePipeDescByID(p); }
static CFE_SB_DestinationD_t *dest(CFE_SB_PipeId_t p) { return CFE_SB_GetDestPtr(CFE_SBR_GetRouteId(ID(MID)), p); }

TEST(CFE_SB_LockSharedData__waits_for_the_others)
{
    core_up();
    CHECK_WAITS(LOCK, CFE_SB_LockSharedData("f", 1), CFE_SB_UnlockSharedData("f", 1));
    CHECK_LACKS(syslog_text(), "Mutex");
    LOCK = OS_OBJECT_ID_UNDEFINED;
    CFE_SB_LockSharedData("@{fetch|store}@", @{12|345}@);
    CFE_SB_UnlockSharedData("x", 1);
    CHECK_HAS(syslog_text(), "SharedData Mutex Take Err Stat=-");
    CHECK_HAS(syslog_text(), "Func=@{fetch,Line=12|store,Line=345}@");
}
TEST(CFE_SB_UnlockSharedData__lets_the_others_in)
{
    core_up();
    CFE_SB_LockSharedData("f", 1);
    CFE_SB_UnlockSharedData("f", 1); /* a mutex still taken fails the test */
    CHECK_LACKS(syslog_text(), "Mutex");
    LOCK = OS_OBJECT_ID_UNDEFINED;
    CFE_SB_LockSharedData("x", 1);
    CFE_SB_UnlockSharedData("@{fetch|store}@", @{12|345}@);
    CHECK_HAS(syslog_text(), "SharedData Mutex Give Err Stat=-");
    CHECK_HAS(syslog_text(), "Func=@{fetch,Line=12|store,Line=345}@");
}

static CFE_SBR_RouteId_t route;
static void list(CFE_SB_DestinationD_t *n, int count)
{
    CFE_SBR_Init();
    route = CFE_SBR_AddRoute(ID(MID), NULL);
    for (int i = count - 1; i >= 0; i--)
    {
        n[i].PipeId = PIPE(i + 1);
        n[i].Next = n[i].Prev = &n[i];
        CHECK_INT(CFE_SB_AddDestNode(route, &n[i]), CFE_SUCCESS);
    }
}
TEST(CFE_SB_AddDestNode__adds_at_the_front)
{
    CFE_SB_DestinationD_t n[2];
    list(n + 1, 1);
    CHECK(CFE_SBR_GetDestListHeadPtr(route) == &n[1] && n[1].Next == NULL && n[1].Prev == NULL);
    CHECK_INT(CFE_SB_AddDestNode(route, &n[0]), CFE_SUCCESS);
    CHECK(CFE_SBR_GetDestListHeadPtr(route) == &n[0]);
    CHECK(n[0].Next == &n[1] && n[0].Prev == NULL && n[1].Prev == &n[0] && n[1].Next == NULL);
}
TEST(CFE_SB_GetDestPtr__finds_the_pipe_in_the_list)
{
    CFE_SB_DestinationD_t n[3];
    list(n, 3);
    CHECK(CFE_SB_GetDestPtr(route, PIPE(@{1|3}@)) == &n[@{0|2}@]);
    CHECK(CFE_SB_GetDestPtr(route, PIPE(2)) == &n[1]);
    CHECK(CFE_SB_GetDestPtr(route, PIPE(@{4|66}@)) == NULL);
    CHECK(CFE_SB_GetDestPtr(CFE_SBR_INVALID_ROUTE_ID, PIPE(1)) == NULL);
}
TEST(CFE_SB_RemoveDestNode__closes_the_gap)
{
    CFE_SB_DestinationD_t n[4];
    list(n, 4);
    CFE_SB_RemoveDestNode(route, &n[@{1|2}@]); /* from the middle */
    CHECK(n[@{0|1}@].Next == &n[@{2|3}@] && n[@{2|3}@].Prev == &n[@{0|1}@]);
    CHECK(n[@{1|2}@].Next == NULL && n[@{1|2}@].Prev == NULL);
    CFE_SB_RemoveDestNode(route, &n[3]); /* the last */
    CHECK(n[@{2|1}@].Next == NULL);
    CFE_SB_RemoveDestNode(route, &n[0]); /* the first */
    CHECK(CFE_SBR_GetDestListHeadPtr(route) == &n[@{2|1}@] && n[@{2|1}@].Prev == NULL);
    CFE_SB_RemoveDestNode(route, &n[@{2|1}@]); /* the only one */
    CHECK(CFE_SBR_GetDestListHeadPtr(route) == NULL);
}
TEST(CFE_SB_RemoveDest__gives_the_memory_back)
{
    ready();
    unsigned memory = STATS.MemInUse;
    CHECK_INT(STATS.SubscriptionsInUse, 1);
    CFE_SB_RemoveDest(CFE_SBR_GetRouteId(ID(MID)), dest(pipe_));
    CHECK(dest(pipe_) == NULL);
    CHECK_INT(STATS.SubscriptionsInUse, 0);
    CHECK(STATS.MemInUse <= memory - sizeof(CFE_SB_DestinationD_t));
}

TEST(CFE_SB_CleanUpApp__deletes_its_pipes_and_buffers)
{
    CFE_SB_PipeId_t two, others;
    ready();
    CHECK_INT(CFE_SB_CreatePipe(&two, 1, "TWO"), CFE_SUCCESS);
    CHECK_INT(CFE_SB_CreatePipe(&others, 1, "OTHERS"), CFE_SUCCESS);
    desc(others)->AppId = APPID(@{5|UNIT_APP + 32}@);
    unsigned in_use = STATS.SBBuffersInUse;
    CHECK(CFE_SB_AllocateMessageBuffer(8) != NULL && CFE_SB_AllocateMessageBuffer(@{8|800}@) != NULL);
    CHECK_INT(CFE_SB_CleanUpApp(CFE_ES_APPID_BASE + UNIT_APP), CFE_SUCCESS);
    CHECK(!CFE_SB_PipeDescIsUsed(desc(pipe_)) && !CFE_SB_PipeDescIsUsed(desc(two)));
    CHECK(CFE_SB_PipeDescIsMatch(desc(others), others));
    CHECK_INT(STATS.SBBuffersInUse, in_use);
}
TEST(CFE_SB_ZeroCopyReleaseAppId__frees_the_buffers_of_one_application)
{
    CFE_SB_BufferD_t *kept;
    ready();
    unsigned in_use = STATS.SBBuffersInUse;
    for (int i = 0; i < 3; i++)
        CHECK(CFE_SB_AllocateMessageBuffer(@{8|800}@) != NULL);
    kept        = (void *)CFE_SB_Global.ZeroCopyList.Next->Next;
    kept->AppId = APPID(5);
    CHECK_INT(CFE_SB_ZeroCopyReleaseAppId(CFE_ES_APPID_UNDEFINED), CFE_SUCCESS);
    CHECK_INT(STATS.SBBuffersInUse, in_use + 3);
    CHECK_WAITS(LOCK, CHECK_INT(CFE_SB_ZeroCopyReleaseAppId(APPID(UNIT_APP)), CFE_SUCCESS));
    CHECK_INT(STATS.SBBuffersInUse, in_use + 1);
    CHECK(CFE_SB_Global.ZeroCopyList.Next == &kept->Link && CFE_SB_Global.ZeroCopyList.Prev == &kept->Link);
}
TEST(CFE_SB_ZeroCopyBufferValidate__knows_a_buffer_by_its_owner)
{
    CFE_SB_BufferD_t d = { .AppId = APPID(@{5|UNIT_APP}@) }, *got = NULL;
    CHECK_INT(CFE_SB_ZeroCopyBufferValidate(&d.Content, &got), CFE_SUCCESS);
    CHECK(got == &d);
    d.AppId = CFE_ES_APPID_UNDEFINED;
    CHECK_INT(CFE_SB_ZeroCopyBufferValidate(&d.Content, &got), CFE_SB_BUFFER_INVALID);
}

TEST(CFE_SB_GetAppTskName__joins_the_two_names)
{
    char name[2 * OS_MAX_API_NAME];
    core_app("@{NAV|GNC}@");
    strcpy(CFE_ES_Global.TaskTable[UNIT_TASK].TaskName, "@{CHILD|IDLE}@");
    CHECK(CFE_SB_GetAppTskName(ME, name) == name);
    CHECK_STR(name, "@{NAV.CHILD|GNC.IDLE}@");
    strcpy(CFE_ES_Global.TaskTable[UNIT_TASK].TaskName, "@{NAV|GNC}@");
    CHECK_STR(CFE_SB_GetAppTskName(ME, name), "@{NAV|GNC}@"); /* its main task */
    CHECK_STR(CFE_SB_GetAppTskName(CFE_ES_TASKID_UNDEFINED, name), "Unknown");
}
TEST(CFE_SB_GetPipeNamePriv__is_the_name_of_the_queue)
{
    char name[20];
    ready();
    CHECK_WAITS(LOCK, CHECK_INT(CFE_SB_GetPipeNamePriv(pipe_, name, sizeof name), CFE_SUCCESS));
    CHECK_STR(name, "@{P|Q}@");
    CHECK_INT(CFE_SB_GetPipeNamePriv(PIPE(@{40|41}@), name, sizeof name), CFE_SB_BAD_ARGUMENT);
    CHECK_ZERO(name);
    desc(pipe_)->SysQueueId = OS_OBJECT_ID_UNDEFINED;
    CHECK_INT(CFE_SB_GetPipeNamePriv(pipe_, name, sizeof name), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
}

/* ---- events about messages ---- */
TEST(CFE_SB_RequestToSendEvent__denies_a_second_one_of_the_task)
{
    core_app("UNIT");
    CHECK_INT(CFE_SB_RequestToSendEvent(ME, @{3|0}@), CFE_SB_GRANTED);
    CHECK_INT(CFE_SB_RequestToSendEvent(ME, @{3|0}@), CFE_SB_DENIED);
    CHECK_INT(CFE_SB_RequestToSendEvent(ME, @{4|7}@), CFE_SB_GRANTED);
    CHECK_INT(CFE_SB_Global.StopRecurseFlags[UNIT_TASK], @{0x18|0x81}@);
    for (int i = 0; i < 2; i++)
        CHECK_INT(CFE_SB_RequestToSendEvent(ME, -1), CFE_SB_GRANTED); /* those need no guard */
    CHECK_INT(CFE_SB_RequestToSendEvent(CFE_ES_TASKID_UNDEFINED, 1), CFE_SB_DENIED);
}
TEST(CFE_SB_FinishSendEvent__allows_the_next_one)
{
    core_app("UNIT");
    CFE_SB_Global.StopRecurseFlags[UNIT_TASK] = 0xFF;
    CFE_SB_FinishSendEvent(ME, @{3|0}@);
    CHECK_INT(CFE_SB_Global.StopRecurseFlags[UNIT_TASK], @{0xF7|0xFE}@);
    CFE_SB_FinishSendEvent(ME, -1);
    CFE_SB_FinishSendEvent(CFE_ES_TASKID_UNDEFINED, 1);
    CHECK_INT(CFE_SB_Global.StopRecurseFlags[UNIT_TASK], @{0xF7|0xFE}@);
}

/* A message transaction with the given event for its pipe. */
static CFE_SB_PipeSetEntry_t     on;
static CFE_SB_MessageTxn_State_t txn;
static void transaction(int pipe_event)
{
    ready();
    on  = (CFE_SB_PipeSetEntry_t) { .PipeId = pipe_, .PendingEventId = pipe_event, .OsStatus = @{-3|-17}@ };
    txn = (CFE_SB_MessageTxn_State_t) { .PipeSet = &on, .MaxPipes = 1, .NumPipes = 1, .RoutingMsgId = ID(MID), .ContentSize = @{77|99}@, .RefMemPtr = (void *)0x@{1234|abcd}@, .UserTimeoutParam = @{5|-9}@ };
}
TEST(CFE_SB_MessageTxn_GetEventDetails__describes_each_event)
{
#define WHO "UNIT.TASK"
#define SENT "0x@{1801|18a5}@"
    static const struct { int id, bit, type; const char *text; } all[] = {
        { CFE_SB_SEND_BAD_ARG_EID, 5, CFE_EVS_EventType_ERROR, "Send Err:Bad input argument,Arg 0x@{1234|abcd}@,App " WHO },
        { CFE_SB_SEND_INV_MSGID_EID, 6, CFE_EVS_EventType_ERROR, "Send Err:Invalid MsgId(" SENT ")in msg,App " WHO },
        { CFE_SB_MSG_TOO_BIG_EID, 7, CFE_EVS_EventType_ERROR, "Send Err:Msg Too Big MsgId=" SENT ",app=" WHO ",size=@{77|99}@,MaxSz=32768" },
        { CFE_SB_SEND_NO_SUBS_EID, 0, CFE_EVS_EventType_INFORMATION, "No subscribers for MsgId " SENT ",sender " WHO },
        { CFE_SB_GET_BUF_ERR_EID, 1, CFE_EVS_EventType_ERROR, "Send Err:Request for Buffer Failed. MsgId " SENT ",app " WHO ",size @{77|99}@" },
        { CFE_SB_MSGID_LIM_ERR_EID, 2, CFE_EVS_EventType_ERROR, "Msg Limit Err,MsgId " SENT ",pipe @{P|Q}@,sender " WHO },
        { CFE_SB_Q_FULL_ERR_EID, 3, CFE_EVS_EventType_ERROR, "Pipe Overflow,MsgId " SENT ",pipe @{P|Q}@,sender " WHO },
        { CFE_SB_Q_WR_ERR_EID, 4, CFE_EVS_EventType_ERROR, "Pipe Write Err,MsgId " SENT ",pipe @{P|Q}@,sender " WHO ",stat @{-3|-17}@" },
        { CFE_SB_Q_RD_ERR_EID, -1, CFE_EVS_EventType_ERROR, "Pipe Read Err,pipe @{P|Q}@,app " WHO ",stat @{-3|-17}@" },
        { CFE_SB_RCV_BAD_ARG_EID, -1, CFE_EVS_EventType_ERROR, "Rcv Err:Bad Input Arg:BufPtr 0x@{1234|abcd}@,pipe @{P|Q}@,t/o @{5|-9}@,app " WHO },
        { 0, 0, 0, "" } };
    char                     text[122];
    CFE_EVS_EventType_Enum_t type;
    int32                    bit;
    transaction(0);
    for (int i = 0; i < sizeof all / sizeof *all; i++)
    {
        CFE_SB_MessageTxn_GetEventDetails(&txn, &on, all[i].id, ME, text, sizeof text, &type, &bit);
        CHECK_STR(text, all[i].text);
        CHECK_INT(type, all[i].type);
        CHECK_INT(bit, all[i].bit);
    }
    CFE_SB_MessageTxn_GetEventDetails(&txn, NULL, CFE_SB_Q_RD_ERR_EID, ME, text, sizeof text, &type, &bit);
    CHECK_HAS(text, "Pipe Read Err,pipe [n/a],app ");
    on.PendingEventId = CFE_SB_BAD_PIPEID_EID, on.PipeId = CFE_SB_PIPEID_C(CFE_ResourceId_FromInteger(@{1234|99}@));
    CFE_SB_MessageTxn_GetEventDetails(&txn, &on, CFE_SB_BAD_PIPEID_EID, ME, text, sizeof text, &type, &bit);
    CHECK_STR(text, "Rcv Err:PipeId @{1234|99}@ does not exist,app " WHO);
    CHECK(bit == -1 && type == CFE_EVS_EventType_ERROR);
}
TEST(CFE_SB_MessageTxn_ReportSingleEvent__sends_it_unless_it_is_being_sent)
{
    transaction(0);
    CHECK_INT(CFE_SB_MessageTxn_ReportSingleEvent(&txn, &on, CFE_SB_Q_FULL_ERR_EID), true); /* an error */
    CHECK_HAS(event(CFE_SB_Q_FULL_ERR_EID), "Pipe Overflow,MsgId " SENT ",pipe @{P|Q}@");
    CHECK_INT(CFE_SB_Global.StopRecurseFlags[UNIT_TASK], 0);
    CHECK_INT(CFE_SB_MessageTxn_ReportSingleEvent(&txn, NULL, CFE_SB_SEND_NO_SUBS_EID), false); /* no error */
    CHECK_HAS(event(CFE_SB_SEND_NO_SUBS_EID), "No subscribers");
    EVS_ClearLog();
    CFE_SB_Global.StopRecurseFlags[UNIT_TASK] = 1 << CFE_SB_Q_FULL_ERR_EID_BIT;
    CHECK_INT(CFE_SB_MessageTxn_ReportSingleEvent(&txn, &on, CFE_SB_Q_FULL_ERR_EID), true);
    CHECK_STR(event(CFE_SB_Q_FULL_ERR_EID), "");
}
TEST(CFE_SB_MessageTxn_ReportEvents__counts_one_error_of_its_kind)
{
#define ERRORS(send, receive, internal) CHECK(HK.MsgSendErrorCounter == send && HK.MsgReceiveErrorCounter == receive && HK.InternalErrorCounter == internal)
    transaction(CFE_SB_Q_WR_ERR_EID);
    txn.IsTransmit = true, txn.TransactionEventId = CFE_SB_SEND_NO_SUBS_EID;
    CHECK_WAITS(LOCK, CFE_SB_MessageTxn_ReportEvents(&txn));
    CHECK(*event(CFE_SB_SEND_NO_SUBS_EID) && *event(CFE_SB_Q_WR_ERR_EID));
    ERRORS(1, 0, 0);
    txn.TransactionEventId = CFE_SB_MSG_TOO_BIG_EID; /* two errors, but one message */
    CFE_SB_MessageTxn_ReportEvents(&txn);
    ERRORS(2, 0, 0);
    on.PendingEventId = 0, txn.TransactionEventId = CFE_SB_SEND_NO_SUBS_EID; /* no error */
    CFE_SB_MessageTxn_ReportEvents(&txn);
    ERRORS(2, 0, 0);
    txn.IsTransmit = false, txn.TransactionEventId = CFE_SB_RCV_BAD_ARG_EID, txn.Status = CFE_SB_BAD_ARGUMENT;
    CFE_SB_MessageTxn_ReportEvents(&txn);
    ERRORS(2, 1, 0);
    txn.TransactionEventId = 0, on.PendingEventId = CFE_SB_Q_RD_ERR_EID, txn.Status = CFE_SB_PIPE_RD_ERR;
    CFE_SB_MessageTxn_ReportEvents(&txn);
    ERRORS(2, 1, 1);
}

/* ---- transactions ---- */
TEST(CFE_SB_MessageTxn_Init__clears_the_state)
{
    CFE_SB_TransmitTxn_State_t t;
    memset(&t, @{0xFF|0x5A}@, sizeof t);
    CFE_SB_MessageTxn_Init(&t.MessageTxn_State, t.DestSet, @{16|1}@, &t);
    CHECK(t.MessageTxn_State.PipeSet == t.DestSet && t.MessageTxn_State.MaxPipes == @{16|1}@ && t.MessageTxn_State.RefMemPtr == &t);
    CHECK(t.MessageTxn_State.NumPipes == 0 && t.MessageTxn_State.NumPipeErrs == 0 && !t.MessageTxn_State.IsEndpoint);
    CHECK(t.MessageTxn_State.TimeoutMode == CFE_SB_MessageTxn_TimeoutMode_POLL);
    CHECK(CFE_SB_MessageTxn_IsOK(&t.MessageTxn_State));
}
TEST(CFE_SB_TransmitTxn_Init__needs_a_message)
{
    CFE_SB_TransmitTxn_State_t t;
    memset(&t, @{0xFF|0x5A}@, sizeof t);
    CFE_SB_MessageTxn_State_t *m = CFE_SB_TransmitTxn_Init(&t, &t);
    CHECK(m == &t.MessageTxn_State && m->PipeSet == t.DestSet && m->MaxPipes == 16 && m->IsTransmit);
    CHECK(CFE_SB_MessageTxn_IsOK(m));
    m = CFE_SB_TransmitTxn_Init(&t, NULL);
    CHECK(m->Status == CFE_SB_BAD_ARGUMENT && m->TransactionEventId == CFE_SB_SEND_BAD_ARG_EID);
}
TEST(CFE_SB_ReceiveTxn_Init__needs_a_place_for_the_message)
{
    CFE_SB_ReceiveTxn_State_t r;
    memset(&r, @{0xFF|0x5A}@, sizeof r);
    CFE_SB_MessageTxn_State_t *m = CFE_SB_ReceiveTxn_Init(&r, &r);
    CHECK(m == &r.MessageTxn_State && m->PipeSet == &r.Source && m->MaxPipes == 1 && !m->IsTransmit);
    CHECK(CFE_SB_MessageTxn_IsOK(m));
    m = CFE_SB_ReceiveTxn_Init(&r, NULL);
    CHECK(m->Status == CFE_SB_BAD_ARGUMENT && m->TransactionEventId == CFE_SB_RCV_BAD_ARG_EID);
}
TEST(CFE_SB_MessageTxn_SetEventAndStatus__keeps_the_first)
{
    CFE_SB_MessageTxn_State_t t = { 0 };
    CFE_SB_MessageTxn_SetEventAndStatus(&t, 0, CFE_SB_@{TIME_OUT|NO_MESSAGE}@);
    CHECK(t.TransactionEventId == 0 && t.Status == CFE_SB_@{TIME_OUT|NO_MESSAGE}@);
    CFE_SB_MessageTxn_SetEventAndStatus(&t, @{15|16}@, CFE_SB_BAD_ARGUMENT);
    CFE_SB_MessageTxn_SetEventAndStatus(&t, 17, CFE_SB_BAD_ARGUMENT);
    CHECK(t.TransactionEventId == @{15|16}@ && t.Status == CFE_SB_@{TIME_OUT|NO_MESSAGE}@);
}
TEST(CFE_SB_MessageTxn_SetContentSize__has_a_limit)
{
    CFE_SB_MessageTxn_State_t t = { 0 };
    CFE_SB_MessageTxn_SetContentSize(&t, @{8|32768}@);
    CHECK(CFE_SB_MessageTxn_IsOK(&t) && t.ContentSize == @{8|32768}@);
    CFE_SB_MessageTxn_SetContentSize(&t, @{32769|60000}@);
    CHECK(t.Status == CFE_SB_MSG_TOO_BIG && t.TransactionEventId == CFE_SB_MSG_TOO_BIG_EID && t.ContentSize == @{8|32768}@);
}
TEST(CFE_SB_MessageTxn_SetEndpoint__is_kept)
{
    CFE_SB_MessageTxn_State_t t = { .IsEndpoint = @{false|true}@ };
    CFE_SB_MessageTxn_SetEndpoint(&t, @{true|false}@);
    CHECK_INT(t.IsEndpoint, @{true|false}@);
    CFE_SB_MessageTxn_SetEndpoint(&t, @{false|true}@);
    CHECK_INT(t.IsEndpoint, @{false|true}@);
}
TEST(CFE_SB_MessageTxn_SetRoutingMsgId__must_be_valid)
{
    CFE_SB_MessageTxn_State_t t = { 0 };
    CFE_SB_MessageTxn_SetRoutingMsgId(&t, ID(MID));
    CHECK(CFE_SB_MessageTxn_IsOK(&t) && CFE_SB_MsgIdToValue(t.RoutingMsgId) == MID);
    CFE_SB_MessageTxn_SetRoutingMsgId(&t, ID(@{0|0x2000}@));
    CHECK(t.Status == CFE_SB_BAD_ARGUMENT && t.TransactionEventId == CFE_SB_SEND_INV_MSGID_EID);
}
TEST(CFE_SB_MessageTxn_SetTimeout__knows_three_ways_to_wait)
{
    CFE_SB_MessageTxn_State_t t = { 0 };
    OS_time_t                 now;
    psp_up();
    CFE_SB_MessageTxn_SetTimeout(&t, @{7000|90000}@);
    CFE_PSP_GetTime(&now);
    int64 left = OS_TimeGetTotalMilliseconds(OS_TimeSubtract(t.AbsTimeout, now));
    CHECK(t.TimeoutMode == CFE_SB_MessageTxn_TimeoutMode_TIMED && left > @{2000|85000}@ && left <= @{7000|90000}@);
    CHECK_INT(t.UserTimeoutParam, @{7000|90000}@);
    CFE_SB_MessageTxn_SetTimeout(&t, CFE_SB_POLL);
    CHECK_INT(t.TimeoutMode, CFE_SB_MessageTxn_TimeoutMode_POLL);
    CFE_SB_MessageTxn_SetTimeout(&t, CFE_SB_PEND_FOREVER);
    CHECK_INT(t.TimeoutMode, CFE_SB_MessageTxn_TimeoutMode_PEND);
    CHECK(CFE_SB_MessageTxn_IsOK(&t));
    CFE_SB_MessageTxn_SetTimeout(&t, @{-2|-100}@);
    CHECK(t.Status == CFE_SB_BAD_ARGUMENT && t.TransactionEventId == CFE_SB_RCV_BAD_ARG_EID && t.UserTimeoutParam == @{-2|-100}@);
}
TEST(CFE_SB_MessageTxn_GetOsTimeout__is_what_is_left)
{
    CFE_SB_MessageTxn_State_t t = { .TimeoutMode = CFE_SB_MessageTxn_TimeoutMode_PEND };
    psp_up();
    CHECK_INT(CFE_SB_MessageTxn_GetOsTimeout(&t), OS_PEND);
    t.TimeoutMode = CFE_SB_MessageTxn_TimeoutMode_POLL;
    CHECK_INT(CFE_SB_MessageTxn_GetOsTimeout(&t), OS_CHECK);
    t.TimeoutMode = CFE_SB_MessageTxn_TimeoutMode_TIMED;
    CFE_PSP_GetTime(&t.AbsTimeout);
    t.AbsTimeout = OS_TimeAdd(t.AbsTimeout, OS_TimeFromTotalMilliseconds(@{7000|90000}@));
    int32 left   = CFE_SB_MessageTxn_GetOsTimeout(&t);
    CHECK(left > @{2000|85000}@ && left <= @{7000|90000}@);
    t.AbsTimeout = OS_TimeSubtract(t.AbsTimeout, OS_TimeFromTotalMilliseconds(@{8000|91000}@)); /* over */
    CHECK_INT(CFE_SB_MessageTxn_GetOsTimeout(&t), OS_CHECK);
}
static int  handled, last_one;
static bool handle(CFE_SB_MessageTxn_State_t *t, CFE_SB_PipeSetEntry_t *entry, void *arg)
{
    CHECK(t == &txn && arg == &handled);
    handled = handled * 10 + (entry - t->PipeSet);
    return entry - t->PipeSet != last_one;
}
TEST(CFE_SB_MessageTxn_ProcessPipes__skips_those_that_failed)
{
    CFE_SB_PipeSetEntry_t set[6] = { [@{2|3}@] = { .PendingEventId = 17 } };
    txn = (CFE_SB_MessageTxn_State_t) { .PipeSet = set + 1, .NumPipes = 4 };
    last_one = 9;
    CFE_SB_MessageTxn_ProcessPipes(handle, &txn, &handled);
    CHECK_INT(handled, @{23|13}@); /* and pipe 0 before them */
    handled = 0, last_one = 2;
    txn.PipeSet = set, txn.NumPipes = 5;
    CFE_SB_MessageTxn_ProcessPipes(handle, &txn, &handled);
    CHECK_INT(handled, @{134|12}@); /* until the handler has enough */
}

/* ---- receiving ---- */
static CFE_SB_ReceiveTxn_State_t receive;
static CFE_SB_MessageTxn_State_t *from(CFE_SB_PipeId_t p)
{
    CFE_SB_MessageTxn_State_t *t = CFE_SB_ReceiveTxn_Init(&receive, &receive);
    CFE_SB_ReceiveTxn_SetPipeId(t, p);
    return t;
}
TEST(CFE_SB_ReceiveTxn_SetPipeId__ends_the_use_of_the_last_message)
{
    CFE_SB_Buffer_t *got;
    ready();
    send_command(MID, 0, @{8|80}@);
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, pipe_, CFE_SB_POLL), CFE_SUCCESS);
    unsigned                   in_use = STATS.SBBuffersInUse;
    CFE_SB_MessageTxn_State_t *t;
    CHECK_WAITS(LOCK, t = from(pipe_));
    CHECK(CFE_SB_MessageTxn_IsOK(t) && t->NumPipes == 1 && receive.Source.PendingEventId == 0);
    CHECK(OS_ObjectIdEqual(receive.Source.SysQueueId, desc(pipe_)->SysQueueId) && CFE_RESOURCEID_TEST_EQUAL(receive.Source.PipeId, pipe_));
    CHECK(desc(pipe_)->LastBuffer == NULL);
    CHECK_INT(STATS.SBBuffersInUse, in_use - 1);
    t = from(PIPE(@{40|41}@));
    CHECK(t->Status == CFE_SB_BAD_ARGUMENT && receive.Source.PendingEventId == CFE_SB_BAD_PIPEID_EID && t->NumPipeErrs == 1);
}
TEST(CFE_SB_ReceiveTxn_ExportReference__passes_the_message_on)
{
    CFE_SB_BufferD_t *d, *got = NULL;
    size_t            size;
    ready();
    CFE_SB_MessageTxn_State_t *t = from(pipe_);
    send_command(MID, 0, 8), send_command(MID, 0, 8);
    CHECK_INT(OS_QueueGet(desc(pipe_)->SysQueueId, &d, sizeof d, &size, OS_CHECK), OS_SUCCESS);
    CHECK_WAITS(LOCK, CFE_SB_ReceiveTxn_ExportReference(t, &receive.Source, d, &got));
    CHECK(got == d && desc(pipe_)->LastBuffer == d);
    CHECK_INT(d->UseCount, 1);
    CHECK_INT(desc(pipe_)->CurrentQueueDepth, 1);
    CHECK_INT(dest(pipe_)->BuffCount, 1);
    CHECK_INT(OS_QueueGet(desc(pipe_)->SysQueueId, &d, sizeof d, &size, OS_CHECK), OS_SUCCESS);
    unsigned in_use = STATS.SBBuffersInUse;
    CFE_SB_PipeDescSetFree(desc(pipe_)); /* gone meanwhile */
    got = NULL;
    CFE_SB_ReceiveTxn_ExportReference(t, &receive.Source, d, &got);
    CHECK(got == NULL && t->Status == CFE_SB_PIPE_RD_ERR && receive.Source.PendingEventId == CFE_SB_BAD_PIPEID_EID);
    CHECK_INT(STATS.SBBuffersInUse, in_use - 1);
}
TEST(CFE_SB_ReceiveTxn_PipeHandler__takes_one_from_the_queue)
{
    CFE_SB_BufferD_t *got = NULL;
    ready();
    CFE_SB_MessageTxn_State_t *t = from(pipe_);
    send_command(MID, 0, @{8|80}@);
    CHECK_INT(CFE_SB_ReceiveTxn_PipeHandler(t, &receive.Source, &got), false);
    CHECK(got != NULL && got->ContentSize == @{8|80}@ && CFE_SB_MessageTxn_IsOK(t));
    CHECK_INT(CFE_SB_ReceiveTxn_PipeHandler(t, &receive.Source, &got), false);
    CHECK(got == NULL && t->Status == CFE_SB_NO_MESSAGE && t->TransactionEventId == 0);
    t = from(pipe_);
    CFE_SB_MessageTxn_SetTimeout(t, @{20|40}@);
    CFE_SB_ReceiveTxn_PipeHandler(t, &receive.Source, &got);
    CHECK(got == NULL && t->Status == CFE_SB_TIME_OUT && receive.Source.PendingEventId == 0);
    t = from(pipe_);
    receive.Source.SysQueueId = OS_OBJECT_ID_UNDEFINED;
    CFE_SB_ReceiveTxn_PipeHandler(t, &receive.Source, &got);
    CHECK(got == NULL && t->Status == CFE_SB_PIPE_RD_ERR && receive.Source.PendingEventId == CFE_SB_Q_RD_ERR_EID);
}
TEST(CFE_SB_ReceiveTxn_Execute__gives_the_message_and_its_id)
{
    ready();
    for (int endpoint = 0; endpoint < 2; endpoint++)
    {
        CFE_SB_MessageTxn_State_t *t = from(pipe_);
        CFE_SB_MessageTxn_SetEndpoint(t, endpoint);
        send_command(MID, @{5|6}@, @{8|80}@);
        const CFE_SB_Buffer_t *got = CFE_SB_ReceiveTxn_Execute(t);
        CFE_MSG_FcnCode_t      code;
        CHECK(got != NULL);
        CFE_MSG_GetFcnCode(&got->Msg, &code);
        CHECK_INT(code, @{5|6}@);
        CHECK_INT(CFE_SB_MsgIdToValue(t->RoutingMsgId), MID);
        CHECK_INT(t->ContentSize, @{8|80}@);
        CHECK(CFE_SB_ReceiveTxn_Execute(t) == NULL); /* no more */
        CHECK(t->Status == CFE_SB_NO_MESSAGE && t->ContentSize == 0);
    }
    send_command(MID, 0, 8);
    CFE_SB_MessageTxn_State_t *t = from(pipe_);
    CFE_SB_MessageTxn_SetTimeout(t, -5);
    CHECK(CFE_SB_ReceiveTxn_Execute(t) == NULL); /* already failed */
    CHECK_INT(desc(pipe_)->CurrentQueueDepth, 1);
}

/* ---- sending ---- */
static CFE_SB_TransmitTxn_State_t transmit;
static CFE_SB_BufferD_t          *buffer;
static CFE_SB_MessageTxn_State_t *to(uint32 mid)
{
    CFE_SB_Buffer_t *m = CFE_SB_AllocateMessageBuffer(@{8|80}@);
    buffer             = (void *)((char *)m - offsetof(CFE_SB_BufferD_t, Content));
    CFE_MSG_Init(&m->Msg, ID(mid), @{8|80}@);
    CFE_SB_MessageTxn_State_t *t = CFE_SB_TransmitTxn_Init(&transmit, m);
    CFE_SB_TransmitTxn_SetupFromMsg(t, &m->Msg);
    CFE_SB_MessageTxn_SetEndpoint(t, true);
    return t;
}
static CFE_SB_PipeId_t another(const char *name, int limit)
{
    CFE_SB_PipeId_t p;
    CHECK_INT(CFE_SB_CreatePipe(&p, 1, name), CFE_SUCCESS);
    CHECK_INT(CFE_SB_SubscribeEx(ID(MID), p, CFE_SB_DEFAULT_QOS, limit), CFE_SUCCESS);
    return p;
}
TEST(CFE_SB_TransmitTxn_SetupFromMsg__takes_id_and_size_from_the_header)
{
    CFE_SB_MessageTxn_State_t t = { 0 };
    CFE_SB_TransmitTxn_SetupFromMsg(&t, &command(MID, 0, @{8|80}@)->Msg);
    CHECK(CFE_SB_MessageTxn_IsOK(&t) && t.ContentSize == @{8|80}@ && CFE_SB_MsgIdToValue(t.RoutingMsgId) == MID);
    CFE_SB_TransmitTxn_SetupFromMsg(&t, NULL);
    CHECK(t.Status == CFE_MSG_BAD_ARGUMENT && t.TransactionEventId == CFE_SB_SEND_BAD_ARG_EID);
    t                  = (CFE_SB_MessageTxn_State_t) { 0 };
    CFE_SB_Buffer_t *m = command(MID, 0, 8);
    CFE_MSG_SetSize(&m->Msg, @{40000|65000}@);
    CFE_SB_TransmitTxn_SetupFromMsg(&t, &m->Msg);
    CHECK_INT(t.Status, CFE_SB_MSG_TOO_BIG);
}
TEST(CFE_SB_TransmitTxn_FindDestinations__takes_the_pipes_that_want_it)
{
    ready();
    CFE_SB_PipeId_t off = another("OFF", 4), full = another("FULL", @{2|3}@), own = another("OWN", 4), others = another("OTHERS", 4);
    dest(off)->Active    = CFE_SB_INACTIVE;
    dest(full)->BuffCount = @{2|3}@;
    desc(own)->Opts      = desc(others)->Opts = CFE_SB_PIPEOPTS_IGNOREMINE;
    desc(others)->AppId  = APPID(5);
    desc(pipe_)->CurrentQueueDepth = desc(pipe_)->PeakQueueDepth = 1;
    CFE_SB_MessageTxn_State_t *t = to(MID);
    CHECK_WAITS(LOCK, CFE_SB_TransmitTxn_FindDestinations(t, buffer));
    CHECK(CFE_SB_MessageTxn_IsOK(t));
    CHECK(t->NumPipes == 3 && t->NumPipeErrs == 1); /* the last subscription first */
    CHECK(CFE_RESOURCEID_TEST_EQUAL(transmit.DestSet[0].PipeId, others) && transmit.DestSet[0].PendingEventId == 0);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(transmit.DestSet[1].PipeId, full) && transmit.DestSet[1].PendingEventId == CFE_SB_MSGID_LIM_ERR_EID);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(transmit.DestSet[2].PipeId, pipe_) && OS_ObjectIdEqual(transmit.DestSet[2].SysQueueId, desc(pipe_)->SysQueueId));
    CHECK(HK.MsgLimitErrorCounter == 1 && desc(full)->SendErrors == 1 && dest(full)->BuffCount == @{2|3}@);
    CHECK(dest(pipe_)->BuffCount == 1 && dest(off)->BuffCount == 0 && dest(own)->BuffCount == 0);
    CHECK(desc(pipe_)->CurrentQueueDepth == 2 && desc(pipe_)->PeakQueueDepth == 2);
    CHECK_INT(buffer->UseCount, 3);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(buffer->AppId) && CFE_SB_Global.InTransitList.Prev == &buffer->Link);
    CHECK(CFE_SB_Global.ZeroCopyList.Next == &CFE_SB_Global.ZeroCopyList);
}
TEST(CFE_SB_TransmitTxn_FindDestinations__numbers_and_stamps_what_starts_here)
{
    CFE_MSG_SequenceCount_t n;
    CFE_TIME_SysTime_t      time;
    ready();
    CHECK_INT(CFE_SB_Subscribe(ID(0x@{0801|08A5}@), pipe_), CFE_SUCCESS);
    for (int i = 1; i < 4; i++)
    {
        CFE_SB_MessageTxn_State_t *t = to(0x@{0801|08A5}@);
        CFE_SB_MessageTxn_SetEndpoint(t, i != 2);
        CFE_SB_TransmitTxn_FindDestinations(t, buffer);
        CFE_MSG_GetSequenceCount(&buffer->Content.Msg, &n);
        CFE_MSG_GetMsgTime(&buffer->Content.Msg, &time);
        CHECK_INT(n, i == 1 ? 1 : i == 2 ? 0 : 2);
        CHECK_INT(time.Seconds != 0, i != 2);
    }
}
TEST(CFE_SB_TransmitTxn_FindDestinations__reports_that_nobody_listens)
{
    ready();
    CFE_SB_MessageTxn_State_t *t = to(@{0x1900|0x1901}@);
    HK.NoSubscribersCounter = 0; /* events count too */
    CFE_SB_TransmitTxn_FindDestinations(t, buffer);
    CHECK(t->NumPipes == 0 && t->Status == CFE_SUCCESS && t->TransactionEventId == CFE_SB_SEND_NO_SUBS_EID);
    CHECK_INT(HK.NoSubscribersCounter, 1);
    CHECK_INT(buffer->UseCount, 1);
}
TEST(CFE_SB_TransmitTxn_PipeHandler__counts_back_what_does_not_fit)
{
    CFE_SB_BufferD_t *got;
    size_t            size;
    ready();
    CFE_SB_PipeId_t small = another("SMALL", 9);
    for (int i = 0; i < 2; i++)
    {
        CFE_SB_MessageTxn_State_t *t = to(MID);
        CFE_SB_TransmitTxn_FindDestinations(t, buffer);
        CHECK_INT(CFE_SB_TransmitTxn_PipeHandler(t, &transmit.DestSet[0], buffer), true);
        CHECK_INT(transmit.DestSet[0].PendingEventId, i ? CFE_SB_Q_FULL_ERR_EID : 0);
        CHECK_INT(t->NumPipeErrs, i);
        CHECK_INT(buffer->UseCount, i ? 2 : 3);
    }
    CHECK(HK.PipeOverflowErrorCounter == 1 && HK.InternalErrorCounter == 0);
    CHECK(desc(small)->CurrentQueueDepth == 1 && dest(small)->BuffCount == 1);
    CFE_SB_MessageTxn_State_t *t = to(MID);
    CFE_SB_TransmitTxn_FindDestinations(t, buffer);
    transmit.DestSet[0].SysQueueId = OS_OBJECT_ID_UNDEFINED;
    CHECK_WAITS(LOCK, CHECK_INT(CFE_SB_TransmitTxn_PipeHandler(t, &transmit.DestSet[0], buffer), true));
    CHECK_INT(transmit.DestSet[0].PendingEventId, CFE_SB_Q_WR_ERR_EID);
    CHECK(HK.PipeOverflowErrorCounter == 1 && HK.InternalErrorCounter == 1);
    CHECK_INT(OS_QueueGet(desc(small)->SysQueueId, &got, sizeof got, &size, OS_CHECK), OS_SUCCESS);
}
TEST(CFE_SB_TransmitTxn_Execute__delivers_to_every_pipe)
{
    static CFE_SB_BufferD_t mine;
    CFE_SB_Buffer_t        *a, *b;
    ready();
    CFE_SB_PipeId_t            second = another("SECOND", 4);
    unsigned                   in_use = STATS.SBBuffersInUse;
    CFE_SB_MessageTxn_State_t *t      = to(MID);
    CFE_SB_TransmitTxn_Execute(t, &buffer->Content);
    CHECK_INT(buffer->UseCount, 2);
    CHECK(buffer->ContentSize == @{8|80}@ && CFE_SB_MsgIdToValue(buffer->MsgId) == MID);
    CHECK_INT(CFE_SB_ReceiveBuffer(&a, pipe_, CFE_SB_POLL), CFE_SUCCESS);
    CHECK_INT(CFE_SB_ReceiveBuffer(&b, second, CFE_SB_POLL), CFE_SUCCESS);
    CHECK(a == &buffer->Content && b == a); /* the same one */
    CFE_SB_ReceiveBuffer(&a, pipe_, CFE_SB_POLL), CFE_SB_ReceiveBuffer(&b, second, CFE_SB_POLL);
    CHECK_INT(STATS.SBBuffersInUse, in_use);
    t = to(0x1900);
    CFE_SB_TransmitTxn_Execute(t, &buffer->Content); /* to nobody */
    CHECK_INT(STATS.SBBuffersInUse, in_use);
    t = CFE_SB_TransmitTxn_Init(&transmit, &mine);
    CFE_SB_TransmitTxn_Execute(t, &mine.Content);
    CHECK(t->Status == CFE_SB_BUFFER_INVALID && t->TransactionEventId == 0);
}
