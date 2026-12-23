#include "cfe/modules/sb/fsw/src/cfe_sb_api.c"
#include "core.h"

TEST(CFE_SB_PipeId_ToIndex__wraps_at_the_table_size)
{
    uint32 at = 99;
    CHECK_INT(CFE_SB_PipeId_ToIndex(CFE_SB_PIPEID_C(CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + @{7|63}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{7|63}@);
    CHECK_INT(CFE_SB_PipeId_ToIndex(CFE_SB_PIPEID_C(CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + 64 + @{63|7}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{63|7}@);
    CHECK_INT(CFE_SB_PipeId_ToIndex(CFE_SB_PIPEID_C(CFE_RESOURCEID_UNDEFINED), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_SB_PipeId_ToIndex(CFE_SB_PIPEID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + 1)), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* another kind */
    CHECK_INT(CFE_SB_PipeId_ToIndex(CFE_SB_PIPEID_C(CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + 1)), NULL), CFE_ES_BAD_ARGUMENT);
}

enum { MID = @{0x1801|0x18A5}@ };
static CFE_SB_PipeId_t pipe_;
static void one_pipe(void)
{
    core_app("UNIT");
    CHECK_INT(CFE_SB_CreatePipe(&pipe_, @{3|5}@, "@{P|Q}@"), CFE_SUCCESS);
    CHECK_INT(CFE_SB_Subscribe(CFE_SB_ValueToMsgId(MID), pipe_), CFE_SUCCESS);
}
static CFE_SB_Buffer_t *numbered(int n)
{
    CFE_SB_Buffer_t *m = command(MID, n, @{40|11}@);
    ((uint8 *)m)[@{39|10}@] = 100 + n;
    return m;
}

TEST(CFE_SB_TransmitMsg__delivers_a_copy_in_order)
{
    CFE_SB_Buffer_t *got = NULL;
    CFE_MSG_Size_t   size;
    CFE_MSG_FcnCode_t code;
    one_pipe();
    for (int i = 1; i <= 3; i++)
        CHECK_INT(CFE_SB_TransmitMsg(&numbered(i)->Msg, true), CFE_SUCCESS);
    for (int i = 1; i <= 3; i++)
    {
        CHECK_INT(CFE_SB_ReceiveBuffer(&got, pipe_, CFE_SB_POLL), CFE_SUCCESS);
        CFE_MSG_GetSize(&got->Msg, &size);
        CFE_MSG_GetFcnCode(&got->Msg, &code);
        CHECK_INT(size, @{40|11}@);
        CHECK_INT(code, i);
        CHECK_INT(((uint8 *)got)[@{39|10}@], 100 + i);
    }
}

static int sequence(const CFE_SB_Buffer_t *m)
{
    CFE_MSG_SequenceCount_t n;
    CFE_MSG_GetSequenceCount(&m->Msg, &n);
    return n;
}
TEST(CFE_SB_TransmitMsg__numbers_the_telemetry_it_originates)
{
    CFE_SB_Buffer_t *got;
    core_app("UNIT");
    CHECK_INT(CFE_SB_CreatePipe(&pipe_, 5, "P"), CFE_SUCCESS);
    CHECK_INT(CFE_SB_Subscribe(CFE_SB_ValueToMsgId(@{0x0801|0x0855}@), pipe_), CFE_SUCCESS);
    static CFE_MSG_TelemetryHeader_t tlm;
    CFE_MSG_Init(CFE_MSG_PTR(tlm), CFE_SB_ValueToMsgId(@{0x0801|0x0855}@), sizeof tlm);
    CFE_MSG_SetSequenceCount(CFE_MSG_PTR(tlm), @{77|88}@);
    for (int i = 0; i < 3; i++)
    {
        CHECK_INT(CFE_SB_TransmitMsg(CFE_MSG_PTR(tlm), i != 1), CFE_SUCCESS);
        CHECK_INT(CFE_SB_ReceiveBuffer(&got, pipe_, CFE_SB_POLL), CFE_SUCCESS);
        CHECK_INT(sequence(got), i == 0 ? 1 : i == 1 ? @{77|88}@ : 2);
    }
}

TEST(CFE_SB_TransmitMsg__refuses_what_is_no_message)
{
    one_pipe();
    CHECK_INT(CFE_SB_TransmitMsg(NULL, true), CFE_SB_BAD_ARGUMENT);
    CFE_SB_Buffer_t *m = numbered(1);
    CFE_MSG_SetSize(&m->Msg, @{32769|60000}@);
    CHECK_INT(CFE_SB_TransmitMsg(&m->Msg, true), CFE_SB_MSG_TOO_BIG);
    CHECK_INT(CFE_SB_Global.HKTlmMsg.Payload.MsgSendErrorCounter, 2);
    CHECK_INT(CFE_SB_TransmitMsg(&command(MID + 1, 0, 8)->Msg, true), CFE_SUCCESS); /* nobody listens: no error */
    CHECK_INT(CFE_SB_Global.HKTlmMsg.Payload.NoSubscribersCounter, 1);
}
TEST(CFE_SB_TransmitMsg__reports_that_no_buffer_is_left)
{
    CFE_ES_MemPoolBuf_t b;
    one_pipe();
    for (size_t size = 32768; size >= 8; size /= 2)
        while (CFE_ES_GetPoolBuf(&b, CFE_SB_Global.Mem.PoolHdl, size) > 0)
            ;
    CHECK_INT(CFE_SB_TransmitMsg(&numbered(1)->Msg, true), CFE_SB_BUF_ALOC_ERR);
}

static void *send_later(void *arg)
{
    int32 OS_TaskRegister_Impl(osal_id_t);
    OS_TaskRegister_Impl(OS_ObjectIdFromInteger(0x10000 + UNIT_TASK)); /* the same application */
    usleep(@{60000|90000}@);
    CHECK_INT(CFE_SB_TransmitMsg(&numbered(9)->Msg, false), CFE_SUCCESS);
    return arg;
}
TEST(CFE_SB_ReceiveBuffer__waits_as_long_as_asked)
{
    CFE_SB_Buffer_t *got = numbered(1);
    pthread_t        t;
    one_pipe();
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, pipe_, CFE_SB_POLL), CFE_SB_NO_MESSAGE);
    CHECK(got == NULL);
    double start = unit_seconds();
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, pipe_, @{80|50}@), CFE_SB_TIME_OUT);
    CHECK(unit_seconds() - start > @{0.075|0.045}@ && unit_seconds() - start < 5);
    for (int forever = 0; forever < 2; forever++)
    {
        pthread_create(&t, NULL, send_later, NULL);
        start = unit_seconds();
        CHECK_INT(CFE_SB_ReceiveBuffer(&got, pipe_, forever ? CFE_SB_PEND_FOREVER : 20000), CFE_SUCCESS);
        CHECK(unit_seconds() - start > 0.03);
        CHECK_INT(((uint8 *)got)[@{39|10}@], 109);
        pthread_join(t, NULL);
    }
}
TEST(CFE_SB_ReceiveBuffer__refuses_bad_arguments)
{
    CFE_SB_Buffer_t *got;
    one_pipe();
    CHECK_INT(CFE_SB_ReceiveBuffer(NULL, pipe_, CFE_SB_POLL), CFE_SB_BAD_ARGUMENT);
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, pipe_, @{-2|-100}@), CFE_SB_BAD_ARGUMENT);
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, @{CFE_SB_INVALID_PIPE|CFE_SB_PIPEID_C(CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + 40))}@, CFE_SB_POLL), CFE_SB_BAD_ARGUMENT);
    CHECK_INT(CFE_SB_Global.HKTlmMsg.Payload.MsgReceiveErrorCounter, 3);
}

/* ---- pipes and subscriptions ---- */
#define ID(value) CFE_SB_ValueToMsgId(value)
#define HK CFE_SB_Global.HKTlmMsg.Payload
#define STATS CFE_SB_Global.StatTlmMsg.Payload
#define PIPE(n) CFE_SB_PIPEID_C(CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + (n)))
#define APPID(n) CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + (n)))
/* The test is application 20, UNIT, in its task TASK, and gets the bus's events. */
static void ready(void)
{
    CFE_SB_Global.AppId = APPID(UNIT_APP);
    core_app("UNIT");
    CFE_SB_Global.AppId = APPID(UNIT_APP);
    strcpy(CFE_ES_Global.TaskTable[UNIT_TASK].TaskName, "TASK");
    all_events();
    CHECK_INT(CFE_SB_CreatePipe(&pipe_, @{3|5}@, "@{P|Q}@"), CFE_SUCCESS);
}
/* CALL must fail with STATUS, count one error in COUNTER and send event ID with TEXT. */
#define FAILS(call, status, counter, id, text)                               \
    do { unsigned before_ = HK.counter; EVS_ClearLog();                      \
         CHECK_INT(call, status); CHECK_INT(HK.counter, before_ + 1);        \
         CHECK_HAS(event(id), text); } while (0)
static CFE_SB_DestinationD_t *subscription(uint32 mid, CFE_SB_PipeId_t p) { return CFE_SB_GetDestPtr(CFE_SBR_GetRouteId(ID(mid)), p); }

TEST(CFE_SB_AllocateMessageBuffer__gives_a_cleared_buffer)
{
    ready();
    unsigned         in_use = STATS.SBBuffersInUse;
    CFE_SB_Buffer_t *a, *b;
    CHECK_WAITS(CFE_SB_Global.SharedDataMutexId, a = CFE_SB_AllocateMessageBuffer(@{40|3000}@));
    CHECK(a != NULL);
    memset(a, 0xFF, @{40|3000}@);
    CHECK_INT(CFE_SB_ReleaseMessageBuffer(a), CFE_SUCCESS);
    b = CFE_SB_AllocateMessageBuffer(@{40|3000}@);
    CHECK(b == a); /* the same memory again */
    for (int i = 0; i < @{40|3000}@; i++)
        CHECK_INT(((uint8 *)b)[i], 0);
    CHECK_INT(STATS.SBBuffersInUse, in_use + 1);
    CFE_SB_BufferD_t *d = (void *)CFE_SB_Global.ZeroCopyList.Next;
    CHECK(&d->Content == b);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(d->AppId, APPID(UNIT_APP)));
}
TEST(CFE_SB_AllocateMessageBuffer__refuses_what_it_cannot_give)
{
    CFE_ES_MemPoolBuf_t b;
    ready();
    CHECK(CFE_SB_AllocateMessageBuffer(32768) != NULL);
    CHECK(CFE_SB_AllocateMessageBuffer(@{32769|100000}@) == NULL);
    CHECK_HAS(syslog_text(), "UNIT CFE_SB_AllocateMessageBuffer: Failed, requested size @{32769|100000}@ larger than allowed 32768");
    for (size_t size = 32768; size >= 8; size /= 2)
        while (CFE_ES_GetPoolBuf(&b, CFE_SB_Global.Mem.PoolHdl, size) > 0)
            ;
    CHECK(CFE_SB_AllocateMessageBuffer(@{8|40}@) == NULL);
    CFE_ES_TaskRecordSetFree(&CFE_ES_Global.TaskTable[UNIT_TASK]);
    CHECK(CFE_SB_AllocateMessageBuffer(8) == NULL); /* no application */
}

TEST(CFE_SB_CreatePipe__makes_a_queue_and_counts_it)
{
    char            expected[80];
    CFE_SB_PipeId_t one, two;
    OS_queue_prop_t q;
    ready();
    unsigned in_use = STATS.PipesInUse;
    CHECK_WAITS(CFE_SB_Global.SharedDataMutexId, CHECK_INT(CFE_SB_CreatePipe(&one, @{1|OS_QUEUE_MAX_DEPTH}@, "@{ONE|FIRST}@"), CFE_SUCCESS));
    snprintf(expected, sizeof expected, "Pipe Created:name @{ONE|FIRST}@,id %lu,app UNIT.TASK", CFE_RESOURCEID_TO_ULONG(one));
    CHECK_STR(event(CFE_SB_PIPE_ADDED_EID), expected);
    CFE_SB_PipeD_t *d = CFE_SB_LocatePipeDescByID(one);
    CHECK(CFE_SB_PipeDescIsMatch(d, one));
    CHECK_INT(d->MaxQueueDepth, @{1|OS_QUEUE_MAX_DEPTH}@);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(d->AppId, APPID(UNIT_APP)));
    CHECK_INT(OS_QueueGetInfo(d->SysQueueId, &q), OS_SUCCESS);
    CHECK_STR(q.name, "@{ONE|FIRST}@");
    CHECK_INT(CFE_SB_CreatePipe(&two, 1, "TWO"), CFE_SUCCESS);
    CHECK(!CFE_RESOURCEID_TEST_EQUAL(one, two));
    CHECK_INT(STATS.PipesInUse, in_use + 2);
    CHECK_INT(CFE_SB_DeletePipe(two), CFE_SUCCESS);
    CHECK_INT(STATS.PipesInUse, in_use + 1);
    CHECK_INT(STATS.PeakPipesInUse, in_use + 2);
}
TEST(CFE_SB_CreatePipe__refuses_what_it_cannot_make)
{
    CFE_SB_PipeId_t got;
    osal_id_t       q;
    ready();
    unsigned in_use = STATS.PipesInUse;
    FAILS(CFE_SB_CreatePipe(NULL, 1, "A"), CFE_SB_BAD_ARGUMENT, CreatePipeErrorCounter, CFE_SB_CR_PIPE_BAD_ARG_EID, "app=UNIT.TASK,ptr=0x0,depth=1,maxdepth=");
    FAILS(CFE_SB_CreatePipe(&got, OS_QUEUE_MAX_DEPTH + @{1|100}@, "A"), CFE_SB_BAD_ARGUMENT, CreatePipeErrorCounter, CFE_SB_CR_PIPE_BAD_ARG_EID, "Bad Input Arg");
    FAILS(CFE_SB_CreatePipe(&got, 0, "A"), CFE_SB_BAD_ARGUMENT, CreatePipeErrorCounter, CFE_SB_CR_PIPE_BAD_ARG_EID, "depth=0");
    FAILS(CFE_SB_CreatePipe(&got, 1, ""), CFE_SB_BAD_ARGUMENT, CreatePipeErrorCounter, CFE_SB_CR_PIPE_BAD_ARG_EID, "Bad Input Arg");
    FAILS(CFE_SB_CreatePipe(&got, 1, "@{P|Q}@"), CFE_SB_PIPE_CR_ERR, CreatePipeErrorCounter, CFE_SB_CR_PIPE_NAME_TAKEN_EID, "name taken (app=UNIT.TASK, name=@{P|Q}@)");
    FAILS(CFE_SB_CreatePipe(&got, 1, @{NULL|"A name that is much too long for it"}@), CFE_SB_PIPE_CR_ERR, CreatePipeErrorCounter, CFE_SB_CR_PIPE_ERR_EID, "OS_QueueCreate returned -");
    while (OS_QueueCreate(&q, (char[]) { 'a' + objects(OS_OBJECT_TYPE_OS_QUEUE), 0 }, 1, 4, 0) == OS_SUCCESS)
        ;
    FAILS(CFE_SB_CreatePipe(&got, 1, "A"), CFE_SB_PIPE_CR_ERR, CreatePipeErrorCounter, CFE_SB_CR_PIPE_NO_FREE_EID, "no free id's (app=UNIT.TASK)");
    CHECK_INT(STATS.PipesInUse, in_use);
    for (int i = 0; i < CFE_PLATFORM_SB_MAX_PIPES; i++)
        if (!CFE_SB_PipeDescIsUsed(&CFE_SB_Global.PipeTbl[i]))
            CFE_SB_PipeDescSetUsed(&CFE_SB_Global.PipeTbl[i], CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + i));
    FAILS(CFE_SB_CreatePipe(&got, 1, "A"), CFE_SB_MAX_PIPES_MET, CreatePipeErrorCounter, CFE_SB_MAX_PIPES_MET_EID, "Max Pipes(64)In Use.app UNIT.TASK");
}

TEST(CFE_SB_DeletePipeFull__frees_all_that_belongs_to_the_pipe)
{
    CFE_SB_Buffer_t *got;
    char             expected[80];
    ready();
    unsigned buffers = STATS.SBBuffersInUse, pipes = STATS.PipesInUse, queues = objects(OS_OBJECT_TYPE_OS_QUEUE);
    CHECK_INT(CFE_SB_Subscribe(ID(MID), pipe_), CFE_SUCCESS);
    CHECK_INT(CFE_SB_Subscribe(ID(0x1900), pipe_), CFE_SUCCESS);
    for (int i = 0; i < 3; i++)
        send_command(MID, 0, 8);
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, pipe_, CFE_SB_POLL), CFE_SUCCESS);
    CHECK_INT(STATS.SBBuffersInUse, buffers + 3); /* one of them in use, two waiting */
    CHECK_WAITS(CFE_SB_Global.SharedDataMutexId, CHECK_INT(CFE_SB_DeletePipeFull(pipe_, APPID(UNIT_APP)), CFE_SUCCESS));
    CHECK_INT(STATS.SBBuffersInUse, buffers);
    CHECK_INT(STATS.SubscriptionsInUse, 0);
    CHECK_INT(STATS.PipesInUse, pipes - 1);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_QUEUE), queues - 1);
    CHECK(subscription(MID, pipe_) == NULL && subscription(0x1900, pipe_) == NULL);
    CHECK(!CFE_SB_PipeDescIsUsed(CFE_SB_LocatePipeDescByID(pipe_)));
    snprintf(expected, sizeof expected, "Pipe Deleted:id %lu,owner UNIT", CFE_RESOURCEID_TO_ULONG(pipe_));
    CHECK_STR(event(CFE_SB_PIPE_DELETED_EID), expected);
}
TEST(CFE_SB_DeletePipeFull__refuses_a_pipe_that_is_not_there_or_not_yours)
{
    ready();
    FAILS(CFE_SB_DeletePipeFull(@{CFE_SB_INVALID_PIPE|PIPE(40)}@, APPID(UNIT_APP)), CFE_SB_BAD_ARGUMENT, CreatePipeErrorCounter, CFE_SB_DEL_PIPE_ERR1_EID, "Pipe Delete Error:Bad Argument");
    CHECK_HAS(event(CFE_SB_DEL_PIPE_ERR1_EID), "Requestor UNIT.TASK");
    FAILS(CFE_SB_DeletePipeFull(pipe_, APPID(@{5|UNIT_APP + 32}@)), CFE_SB_BAD_ARGUMENT, CreatePipeErrorCounter, CFE_SB_DEL_PIPE_ERR2_EID, "Caller(UNIT.TASK) is not the owner of pipe");
    CHECK(CFE_SB_PipeDescIsMatch(CFE_SB_LocatePipeDescByID(pipe_), pipe_));
}
TEST(CFE_SB_DeletePipeWithAppId__deletes_for_the_owner)
{
    ready();
    CHECK_INT(CFE_SB_DeletePipeWithAppId(pipe_, APPID(@{5|6}@)), CFE_SB_BAD_ARGUMENT);
    CHECK_INT(CFE_SB_DeletePipeWithAppId(pipe_, APPID(UNIT_APP)), CFE_SUCCESS);
    CHECK_INT(CFE_SB_DeletePipeWithAppId(pipe_, APPID(UNIT_APP)), CFE_SB_BAD_ARGUMENT);
}

TEST(CFE_SB_GetPipeName__is_the_name_it_was_made_with)
{
    char name[20];
    ready();
    CHECK_INT(CFE_SB_GetPipeName(name, sizeof name, pipe_), CFE_SUCCESS);
    CHECK_STR(name, "@{P|Q}@");
    EVS_ClearLog();
    CHECK_INT(CFE_SB_GetPipeName(name, sizeof name, PIPE(@{40|41}@)), CFE_SB_BAD_ARGUMENT);
    CHECK_STR(name, "");
    CHECK_HAS(event(CFE_SB_GETPIPENAME_ID_ERR_EID), "Pipe Id Error:Bad Argument,Id=");
    CHECK_HAS(event(CFE_SB_GETPIPENAME_ID_ERR_EID), "Requestor UNIT.TASK");
    CHECK_INT(CFE_SB_GetPipeName(@{NULL, 20|name, 0}@, pipe_), CFE_SB_BAD_ARGUMENT);
    CHECK_STR(event(CFE_SB_GETPIPENAME_NULL_PTR_EID), "Pipe Name Error:NullPtr,Requestor UNIT.TASK");
}

TEST(CFE_SB_RemovePipeFromRoute__leaves_the_other_pipes)
{
    CFE_SB_PipeId_t other;
    ready();
    CHECK_INT(CFE_SB_CreatePipe(&other, 1, "OTHER"), CFE_SUCCESS);
    CHECK_INT(CFE_SB_Subscribe(ID(MID), pipe_), CFE_SUCCESS);
    CHECK_INT(CFE_SB_Subscribe(ID(MID), other), CFE_SUCCESS);
    CFE_SB_RemovePipeCallback_t args = { .PipeId = @{pipe_|other}@ };
    CFE_SB_RemovePipeFromRoute(CFE_SBR_GetRouteId(ID(MID)), &args);
    CHECK(subscription(MID, @{pipe_|other}@) == NULL && subscription(MID, @{other|pipe_}@) != NULL);
    CHECK_INT(STATS.SubscriptionsInUse, 1);
    CFE_SB_RemovePipeFromRoute(CFE_SBR_GetRouteId(ID(MID)), &args); /* not there: nothing happens */
    CHECK_INT(STATS.SubscriptionsInUse, 1);
}

static void check_subscription(int limit, int scope)
{
    CFE_SB_DestinationD_t *d = subscription(MID, pipe_);
    CHECK(d != NULL);
    CHECK_INT(d->MsgId2PipeLim, limit);
    CHECK_INT(d->Scope, scope);
    CHECK_INT(d->Active, CFE_SB_ACTIVE);
    CHECK_INT(d->BuffCount, 0);
}
/* The report of a new subscription, which goes to other processors; NULL if there was none. */
static const CFE_SB_SingleSubscriptionTlm_t *report(void)
{
    const CFE_SB_SingleSubscriptionTlm_t *r = heard(CFE_SB_ONESUB_TLM_MID);
    if (r)
    {
        CHECK_INT(CFE_SB_MsgIdToValue(r->Payload.MsgId), MID);
        CHECK(CFE_RESOURCEID_TEST_EQUAL(r->Payload.Pipe, pipe_));
        CHECK_INT(r->Payload.SubType, CFE_SB_SUBSCRIPTION);
    }
    return r;
}
static void reports(void)
{
    ready();
    hear(CFE_SB_ONESUB_TLM_MID);
    CFE_SB_Global.SubscriptionReporting = CFE_SB_ENABLE;
}
TEST(CFE_SB_Subscribe__is_global_with_the_usual_limit)
{
    reports();
    CHECK_INT(CFE_SB_Subscribe(ID(MID), pipe_), CFE_SUCCESS);
    check_subscription(4, CFE_SB_MSG_GLOBAL);
    CHECK(report() != NULL);
}
TEST(CFE_SB_SubscribeEx__sets_the_limit_and_the_quality)
{
    CFE_SB_Qos_t quality = { @{1, 2|3, 0}@ };
    reports();
    CHECK_INT(CFE_SB_SubscribeEx(ID(MID), pipe_, quality, @{7|300}@), CFE_SUCCESS);
    check_subscription(@{7|300}@, CFE_SB_MSG_GLOBAL);
    const CFE_SB_SingleSubscriptionTlm_t *r = report();
    CHECK(r != NULL);
    CHECK(r->Payload.Qos.Priority == quality.Priority && r->Payload.Qos.Reliability == quality.Reliability);
}
TEST(CFE_SB_SubscribeLocal__is_not_reported)
{
    reports();
    CHECK_INT(CFE_SB_SubscribeLocal(ID(MID), pipe_, @{7|300}@), CFE_SUCCESS);
    check_subscription(@{7|300}@, CFE_SB_MSG_LOCAL);
    CHECK(report() == NULL);
}

static int32 subscribe(uint32 mid, CFE_SB_PipeId_t p, int scope) { return CFE_SB_SubscribeFull(ID(mid), p, CFE_SB_DEFAULT_QOS, 4, scope); }
TEST(CFE_SB_SubscribeFull__counts_ids_and_subscriptions)
{
    CFE_SB_PipeId_t other;
    char            expected[80];
    ready();
    CHECK_INT(CFE_SB_CreatePipe(&other, 1, "OTHER"), CFE_SUCCESS);
    CHECK_WAITS(CFE_SB_Global.SharedDataMutexId, CHECK_INT(subscribe(MID, pipe_, 0), CFE_SUCCESS));
    snprintf(expected, sizeof expected, "Subscription Rcvd:MsgId 0x@{1801|18a5}@ on PipeId %lu,app UNIT.TASK", CFE_RESOURCEID_TO_ULONG(pipe_));
    CHECK_STR(event(CFE_SB_SUBSCRIPTION_RCVD_EID), expected);
    CHECK_INT(subscribe(MID, other, 0), CFE_SUCCESS);
    CHECK_INT(subscribe(0x1900, other, 1), CFE_SUCCESS);
    CHECK(STATS.MsgIdsInUse == 2 && STATS.PeakMsgIdsInUse == 2);
    CHECK(STATS.SubscriptionsInUse == 3 && STATS.PeakSubscriptionsInUse == 3);
    EVS_ClearLog();
    CHECK_INT(subscribe(MID, @{pipe_|other}@, 0), CFE_SUCCESS); /* once more */
    CHECK_STR(event(CFE_SB_DUP_SUBSCRIP_EID), "Duplicate Subscription,MsgId 0x@{1801 on P|18a5 on OTHER}@ pipe,app UNIT.TASK");
    CHECK_STR(event(CFE_SB_SUBSCRIPTION_RCVD_EID), "");
    CHECK_INT(HK.DuplicateSubscriptionsCounter, 1);
    CHECK_INT(STATS.SubscriptionsInUse, 3);
    CHECK_INT(HK.SubscribeErrorCounter, 0);
}
TEST(CFE_SB_SubscribeFull__refuses_bad_arguments)
{
    ready();
#define NO(call, id, text) FAILS(call, CFE_SB_BAD_ARGUMENT, SubscribeErrorCounter, id, text)
    NO(subscribe(MID, PIPE(@{40|41}@), 0), CFE_SB_SUB_INV_PIPE_EID, "Subscribe Err:Invalid Pipe Id,Msg=0x@{1801|18a5}@,PipeId=");
    NO(subscribe(@{0|0x2000}@, pipe_, 0), CFE_SB_SUB_ARG_ERR_EID, "Subscribe Err:Bad Arg,MsgId 0x@{0|2000}@,PipeId ");
    NO(subscribe(MID, pipe_, @{2|255}@), CFE_SB_SUB_ARG_ERR_EID, "app UNIT.TASK,scope @{2|255}@");
    CFE_SB_LocatePipeDescByID(pipe_)->AppId = APPID(5);
    NO(subscribe(MID, pipe_, 0), CFE_SB_SUB_INV_CALLER_EID, "Caller(UNIT.TASK) is not the owner of pipe ");
    CHECK_INT(STATS.MsgIdsInUse, 0);
}
TEST(CFE_SB_SubscribeFull__refuses_when_something_is_used_up)
{
    CFE_SB_PipeId_t     p[17];
    CFE_ES_MemPoolBuf_t b;
    ready();
    for (int i = 0; i < 17; i++)
        CHECK_INT(CFE_SB_CreatePipe(&p[i], 1, (char[]) { 'a' + i, 0 }), CFE_SUCCESS);
    for (int i = 0; i < 16; i++)
        CHECK_INT(subscribe(MID, p[i], 0), CFE_SUCCESS);
    FAILS(subscribe(MID, p[16], 0), CFE_SB_MAX_DESTS_MET, SubscribeErrorCounter, CFE_SB_MAX_DESTS_MET_EID, "Subscribe Err:Max Dests(16)In Use For Msg 0x@{1801|18a5}@,pipe q,app UNIT.TASK");
    CHECK_INT(subscribe(MID, p[0], 0), CFE_SUCCESS); /* there already */
    use_up_routes(1);
    FAILS(subscribe(0x1900, p[0], 0), CFE_SB_MAX_MSGS_MET, SubscribeErrorCounter, CFE_SB_MAX_MSGS_MET_EID, "Max Msgs(256)In Use,MsgId 0x1900,pipe a,app UNIT.TASK");
    CHECK_INT(STATS.MsgIdsInUse, 256);
    CHECK_INT(CFE_SB_Unsubscribe(ID(MID), p[1]), CFE_SUCCESS);
    for (size_t size = 32768; size >= 8; size /= 2)
        while (CFE_ES_GetPoolBuf(&b, CFE_SB_Global.Mem.PoolHdl, size) > 0)
            ;
    FAILS(subscribe(MID, p[1], 0), CFE_SB_BUF_ALOC_ERR, SubscribeErrorCounter, CFE_SB_DEST_BLK_ERR_EID, "Request for Destination Blk failed for Msg 0x@{1801|18a5}@");
}
TEST(CFE_SB_SubscribeFull__tells_of_a_hash_collision)
{
    CFE_SB_MsgId_Atom_t CFE_SBR_MsgIdHash(CFE_SB_MsgId_t);
    int                 twin = 1;
    char                expected[80];
    ready();
    while (twin == MID || CFE_SBR_MsgIdHash(ID(twin)) != CFE_SBR_MsgIdHash(ID(MID)))
        twin++;
    CHECK(twin < 0x2000);
    CHECK_INT(subscribe(MID, pipe_, 0), CFE_SUCCESS);
    CHECK_STR(event(CFE_SB_HASHCOLLISION_EID), "");
    CHECK_INT(subscribe(twin, pipe_, 0), CFE_SUCCESS);
    snprintf(expected, sizeof expected, "Msg hash collision: MsgId = 0x%x, collisions = 1", twin);
    CHECK_STR(event(CFE_SB_HASHCOLLISION_EID), expected);
}

TEST(CFE_SB_Unsubscribe__ends_a_subscription)
{
    ready();
    CHECK_INT(subscribe(MID, pipe_, 0), CFE_SUCCESS);
    CHECK_INT(CFE_SB_Unsubscribe(ID(0x1900), pipe_), CFE_SUCCESS); /* never subscribed */
    CHECK_INT(STATS.SubscriptionsInUse, 1);
    CHECK_INT(CFE_SB_Unsubscribe(ID(MID), pipe_), CFE_SUCCESS);
    CHECK_INT(STATS.SubscriptionsInUse, 0);
    CHECK_INT(CFE_SB_Unsubscribe(ID(MID), PIPE(@{40|41}@)), CFE_SB_BAD_ARGUMENT);
}
TEST(CFE_SB_UnsubscribeFull__leaves_the_other_pipes)
{
    CFE_SB_PipeId_t other;
    char            expected[80];
    ready();
    CHECK_INT(CFE_SB_CreatePipe(&other, 1, "OTHER"), CFE_SUCCESS);
    CHECK_INT(subscribe(MID, pipe_, 0), CFE_SUCCESS);
    CHECK_INT(subscribe(MID, other, 0), CFE_SUCCESS);
    CHECK_WAITS(CFE_SB_Global.SharedDataMutexId, CHECK_INT(CFE_SB_UnsubscribeFull(ID(MID), pipe_, 0, APPID(UNIT_APP)), CFE_SUCCESS));
    snprintf(expected, sizeof expected, "Subscription Removed:Msg 0x@{1801|18a5}@ on pipe %lu,app UNIT.TASK", CFE_RESOURCEID_TO_ULONG(pipe_));
    CHECK_STR(event(CFE_SB_SUBSCRIPTION_REMOVED_EID), expected);
    CHECK(subscription(MID, pipe_) == NULL && subscription(MID, other) != NULL);
    EVS_ClearLog();
    for (int i = 0; i < 2; i++)
    {
        CHECK_INT(CFE_SB_UnsubscribeFull(ID(i ? 0x1900 : MID), pipe_, 0, APPID(UNIT_APP)), CFE_SUCCESS);
        CHECK_STR(event(CFE_SB_UNSUB_NO_SUBS_EID), i ? "Unsubscribe Err:No subs for Msg 0x1900 on @{P|Q}@,app UNIT.TASK" : "Unsubscribe Err:No subs for Msg 0x@{1801 on P|18a5 on Q}@,app UNIT.TASK");
    }
    CHECK_STR(event(CFE_SB_SUBSCRIPTION_REMOVED_EID), "");
}
TEST(CFE_SB_UnsubscribeFull__refuses_bad_arguments)
{
    ready();
    CHECK_INT(subscribe(MID, pipe_, 0), CFE_SUCCESS);
#define NOT(mid, p, scope, app, id, text)                                    \
    do { CHECK_INT(CFE_SB_UnsubscribeFull(ID(mid), p, scope, app), CFE_SB_BAD_ARGUMENT); CHECK_HAS(event(id), text); } while (0)
    NOT(MID, PIPE(@{40|41}@), 0, APPID(UNIT_APP), CFE_SB_UNSUB_INV_PIPE_EID, "Invalid Pipe Id Msg=0x@{1801|18a5}@,Pipe=");
    NOT(MID, pipe_, 0, APPID(5), CFE_SB_UNSUB_INV_CALLER_EID, "Caller(UNIT.TASK) is not the owner of pipe ");
    NOT(@{0|0x2000}@, pipe_, 0, APPID(UNIT_APP), CFE_SB_UNSUB_ARG_ERR_EID, "Bad Arg,MsgId 0x@{0|2000}@");
    NOT(MID, pipe_, @{2|255}@, APPID(UNIT_APP), CFE_SB_UNSUB_ARG_ERR_EID, "app UNIT.TASK,scope @{2|255}@");
    CHECK(subscription(MID, pipe_) != NULL);
}

TEST(CFE_SB_TransmitBuffer__delivers_the_buffer_itself)
{
    CFE_SB_Buffer_t        *got;
    CFE_MSG_SequenceCount_t n;
    ready();
    CHECK_INT(subscribe(MID, pipe_, 0), CFE_SUCCESS);
    unsigned in_use = STATS.SBBuffersInUse;
    for (int i = 0; i < 2; i++)
    {
        CFE_SB_Buffer_t *m = CFE_SB_AllocateMessageBuffer(@{20|300}@);
        CFE_MSG_Init(&m->Msg, ID(MID), @{20|300}@);
        CFE_MSG_SetSequenceCount(&m->Msg, 99);
        CHECK_INT(CFE_SB_TransmitBuffer(m, i == 0), CFE_SUCCESS);
        CHECK_INT(CFE_SB_ReceiveBuffer(&got, pipe_, CFE_SB_POLL), CFE_SUCCESS);
        CHECK(got == m);
        CFE_MSG_GetSequenceCount(&got->Msg, &n);
        CHECK_INT(n, i ? 99 : 1);
    }
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, pipe_, CFE_SB_POLL), CFE_SB_NO_MESSAGE);
    CHECK_INT(STATS.SBBuffersInUse, in_use);
}
TEST(CFE_SB_TransmitBuffer__refuses_what_is_no_buffer_or_message)
{
    static CFE_SB_BufferD_t mine;
    ready();
    FAILS(CFE_SB_TransmitBuffer(NULL, true), CFE_SB_BAD_ARGUMENT, MsgSendErrorCounter, CFE_SB_SEND_BAD_ARG_EID, "Send Err:Bad input argument,Arg 0x0,App UNIT.TASK");
    CFE_SB_Buffer_t *m = CFE_SB_AllocateMessageBuffer(8);
    FAILS(CFE_SB_TransmitBuffer(m, true), CFE_SB_BAD_ARGUMENT, MsgSendErrorCounter, CFE_SB_SEND_INV_MSGID_EID, "Send Err:Invalid MsgId(0x0)in msg,App UNIT.TASK");
    CHECK_INT(CFE_SB_ReleaseMessageBuffer(m), CFE_SUCCESS); /* it is still the caller's */
    CFE_MSG_Init(&mine.Content.Msg, ID(MID), 8);
    CHECK_INT(CFE_SB_TransmitBuffer(&mine.Content, true), CFE_SB_BUFFER_INVALID); /* not from the bus */
}
