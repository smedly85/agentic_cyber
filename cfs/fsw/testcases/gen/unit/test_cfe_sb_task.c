#include "cfe/modules/sb/fsw/src/cfe_sb_task.c"
#define UNIT_RESTARTS
#define COUNTS CFE_SB_Global.HKTlmMsg.Payload
#include "core.h"

TEST(CFE_SB_TaskMain__serves_its_pipe)
{
    check_core_task(CFE_SB_TaskMain, "CFE_SB", &CFE_SB_Global.CmdPipe, CFE_SB_CMD_MID, CFE_SB_NOOP_CC, sizeof(CFE_SB_NoopCmd_t), &CFE_SB_Global.HKTlmMsg.Payload.CommandCounter, 1);
}
TEST(CFE_SB_TaskMain__restarts_the_processor_when_it_cannot_start) { check_core_task_failure(CFE_SB_TaskMain, "CFE_SB", "SB_CMD_PIPE"); }

TEST(CFE_SB_AppInit__states_the_limits_and_filters_its_own_events)
{
    CFE_SB_MsgId_t id;
    core_up();
    as_app("CFE_SB");
    CHECK_INT(CFE_SB_AppInit(), CFE_SUCCESS);
    CFE_SB_StatsTlm_Payload_t *s = &CFE_SB_Global.StatTlmMsg.Payload;
    CHECK_INT(s->MaxMsgIdsAllowed, 256);
    CHECK_INT(s->MaxPipesAllowed, 64);
    CHECK_INT(s->MaxMemAllowed, CFE_PLATFORM_SB_BUF_MEMORY_BYTES);
    CHECK_INT(s->MaxPipeDepthAllowed, OS_QUEUE_MAX_DEPTH);
    CHECK_INT(s->MaxSubscriptionsAllowed, 256 * 16);
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(CFE_SB_Global.AppId), CFE_ES_APPID_BASE + UNIT_APP);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(CFE_SB_Global.HKTlmMsg.Payload.MemPoolHandle, CFE_SB_Global.Mem.PoolHdl));
    CFE_MSG_GetMsgId(CFE_MSG_PTR(CFE_SB_Global.HKTlmMsg.TelemetryHeader), &id);
    CHECK_INT(CFE_SB_MsgIdToValue(id), CFE_SB_HK_TLM_MID);
    CFE_MSG_GetMsgId(CFE_MSG_PTR(CFE_SB_Global.PrevSubMsg.TelemetryHeader), &id);
    CHECK_INT(CFE_SB_MsgIdToValue(id), CFE_SB_ALLSUBS_TLM_MID);
    CHECK_HAS(event(CFE_SB_INIT_EID), "cFE SB Initialized: ");
    int filters = 0;
    for (int i = 0; i < CFE_PLATFORM_EVS_MAX_EVENT_FILTERS; i++)
        if (CFE_Platform_SB_Filter_Events[i] != 0)
        {
            CHECK_INT(CFE_EVS_Global.AppData[UNIT_APP].BinFilters[filters].EventID, CFE_Platform_SB_Filter_Events[i]);
            CHECK_INT(CFE_EVS_Global.AppData[UNIT_APP].BinFilters[filters].Mask, CFE_Platform_SB_Filter_Masks[i]);
            filters++;
        }
    CHECK(filters > 0);
    char expected[40];
    snprintf(expected, sizeof expected, "Registered %d events", filters);
    CHECK_HAS(syslog_text(), expected);
    for (int i = 0; i < 3; i++)
    {
        uint32 mids[] = { CFE_SB_CMD_MID, CFE_SB_SEND_HK_MID, CFE_SB_SUB_RPT_CTRL_MID };
        CFE_SB_Buffer_t *got;
        send_command(mids[i], 0, 8);
        CHECK_INT(CFE_SB_ReceiveBuffer(&got, CFE_SB_Global.CmdPipe, CFE_SB_POLL), CFE_SUCCESS);
    }
}

static void cannot(int left, const char *text)
{
    CFE_SB_PipeId_t other;
    core_up();
    if (left != -2)
        as_app("CFE_SB");
    if (left == -1)
        CHECK_INT(CFE_SB_CreatePipe(&other, 1, "SB_CMD_PIPE"), CFE_SUCCESS);
    if (left >= 0)
        use_up_routes(left);
    CHECK_INT(CFE_SB_AppInit(), left == -2 ? CFE_EVS_APP_ILLEGAL_APP_ID : left == -1 ? CFE_SB_PIPE_CR_ERR : CFE_SB_MAX_MSGS_MET);
    CHECK_HAS(syslog_text(), text);
}
TEST(CFE_SB_AppInit__reports_what_it_could_not_do)
{
    CHECK_EXITS(cannot(-2, "CFE_EVS_Register Failed"), 0);
    CHECK_EXITS(cannot(-1, "CFE_SB_CreatePipe Failed"), 0);
    CHECK_EXITS(cannot(0, "Subscribe to Cmds Failed"), 0);
    CHECK_EXITS(cannot(1, "Subscribe to HK Request Failed"), 0);
    CHECK_EXITS(cannot(2, "Subscribe to Subscription Report Request Failed"), 0);
}

/* ---- commands ---- */
bool CFE_FS_RunBackgroundFileDump(uint32, void *);
#define ID(value) CFE_SB_ValueToMsgId(value)
#define STATS CFE_SB_Global.StatTlmMsg.Payload
#define PIPE(n) CFE_SB_PIPEID_C(CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + (n)))
#define LOCK CFE_SB_Global.SharedDataMutexId
enum { MID = @{0x1801|0x18A5}@ };
static CFE_SB_PipeId_t nav;
/* The test is the bus's task; NAV is the pipe of an application with two subscriptions. */
static void ready(void)
{
    core_up();
    as_app("CFE_SB");
    CHECK_INT(CFE_SB_AppInit(), CFE_SUCCESS);
    all_events();
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
    CHECK_INT(CFE_SB_CreatePipe(&nav, @{3|5}@, "@{NAV_PIPE|GNC_PIPE}@"), CFE_SUCCESS);
    CHECK_INT(CFE_SB_Subscribe(ID(MID), nav), CFE_SUCCESS);
    CHECK_INT(CFE_SB_SubscribeLocal(ID(0x1900), nav, 2), CFE_SUCCESS);
    strcpy(app_in(5, CFE_ES_AppState_RUNNING)->AppName, "@{NAV|GNC}@");
    CFE_SB_LocatePipeDescByID(nav)->AppId = CFE_ES_AppRecordGetID(&CFE_ES_Global.AppTable[5]);
}
static CFE_SBR_RouteId_t      route(uint32 mid) { return CFE_SBR_GetRouteId(ID(mid)); }
static CFE_SB_DestinationD_t *dest(uint32 mid) { return CFE_SB_GetDestPtr(route(mid), nav); }

TEST(CFE_SB_NoopCmd__tells_the_version)
{
    static CFE_SB_NoopCmd_t cmd;
    ready();
    CHECK_DONE(CFE_SB_NoopCmd(&cmd), CFE_SB_CMD0_RCVD_EID, "No-op Cmd Rcvd: CFE_SB");
    CHECK_HAS(event(CFE_SB_CMD0_RCVD_EID), CFE_SRC_VERSION);
}
static void count_all(void)
{
    memset(&COUNTS, @{1|7}@, offsetof(CFE_SB_HousekeepingTlm_Payload_t, MemPoolHandle));
}
static void check_reset(void)
{
    CHECK(COUNTS.CommandCounter == 0 && COUNTS.CommandErrorCounter == 0 && COUNTS.NoSubscribersCounter == 0 && COUNTS.DuplicateSubscriptionsCounter == 0);
    CHECK(COUNTS.MsgSendErrorCounter == 0 && COUNTS.MsgReceiveErrorCounter == 0 && COUNTS.InternalErrorCounter == 0 && COUNTS.CreatePipeErrorCounter == 0);
    CHECK(COUNTS.SubscribeErrorCounter == 0 && COUNTS.PipeOverflowErrorCounter == 0 && COUNTS.MsgLimitErrorCounter == 0);
}
TEST(CFE_SB_ResetCounters__clears_the_counters)
{
    ready();
    count_all();
    unsigned memory = STATS.MemInUse;
    CFE_SB_ResetCounters();
    check_reset();
    CHECK_INT(STATS.MemInUse, memory);
}
TEST(CFE_SB_ResetCountersCmd__clears_the_counters)
{
    static CFE_SB_ResetCountersCmd_t cmd;
    ready();
    count_all();
    CHECK_INT(CFE_SB_ResetCountersCmd(&cmd), CFE_SUCCESS);
    check_reset();
    CHECK_STR(event(CFE_SB_CMD1_RCVD_EID), "Reset Counters Cmd Rcvd");
}
TEST(CFE_SB_IncrCmdCtr__counts_by_status)
{
    CFE_SB_IncrCmdCtr(CFE_SUCCESS);
    CFE_SB_IncrCmdCtr(CFE_SUCCESS);
    CFE_SB_IncrCmdCtr(@{CFE_SB_BAD_ARGUMENT|CFE_STATUS_REQUEST_ALREADY_PENDING}@);
    CHECK(COUNTS.CommandCounter == 2 && COUNTS.CommandErrorCounter == 1);
}
TEST(CFE_SB_SetSubscriptionReporting__switches_it)
{
    CFE_SB_SetSubscriptionReporting(CFE_SB_ENABLE);
    CHECK_INT(CFE_SB_Global.SubscriptionReporting, CFE_SB_ENABLE);
    CFE_SB_SetSubscriptionReporting(CFE_SB_DISABLE);
    CHECK_INT(CFE_SB_Global.SubscriptionReporting, CFE_SB_DISABLE);
}
TEST(CFE_SB_EnableSubReportingCmd__switches_it_on)
{
    static CFE_SB_EnableSubReportingCmd_t cmd;
    CFE_SB_Global.SubscriptionReporting = CFE_SB_DISABLE;
    CHECK_INT(CFE_SB_EnableSubReportingCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(CFE_SB_Global.SubscriptionReporting, CFE_SB_ENABLE);
}
TEST(CFE_SB_DisableSubReportingCmd__switches_it_off)
{
    static CFE_SB_DisableSubReportingCmd_t cmd;
    CFE_SB_Global.SubscriptionReporting = CFE_SB_ENABLE;
    CHECK_INT(CFE_SB_DisableSubReportingCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(CFE_SB_Global.SubscriptionReporting, CFE_SB_DISABLE);
}

TEST(CFE_SB_DisableRouteCmd__stops_the_messages_to_one_pipe)
{
    CFE_SB_DisableRouteCmd_t cmd = { .Payload.MsgId = ID(MID) };
    char                     expected[60];
    ready();
    cmd.Payload.Pipe = nav;
    snprintf(expected, sizeof expected, "Route Disabled,Msg 0x@{1801|18a5}@,Pipe %lu", CFE_RESOURCEID_TO_ULONG(nav));
    CHECK_WAITS(LOCK, CHECK_DONE(CFE_SB_DisableRouteCmd(&cmd), CFE_SB_DSBL_RTE2_EID, expected));
    CHECK_INT(dest(MID)->Active, CFE_SB_INACTIVE);
    CHECK_INT(dest(0x1900)->Active, CFE_SB_ACTIVE);
    send_command(MID, 0, 8);
    CHECK_INT(dest(MID)->BuffCount, 0);
    cmd.Payload.MsgId = ID(@{0x1901|CFE_SB_CMD_MID}@);
    CHECK_REFUSED(CFE_SB_DisableRouteCmd(&cmd), CFE_SB_DSBL_RTE1_EID, "Disable Route Cmd:Route does not exist,Msg 0x@{1901|1803}@,Pipe ");
    cmd.Payload.MsgId = ID(@{0|0x2000}@);
    CHECK_REFUSED(CFE_SB_DisableRouteCmd(&cmd), CFE_SB_DSBL_RTE3_EID, "Disable Route Cmd:Invalid Param.Msg 0x@{0|2000}@,Pipe ");
    cmd.Payload.MsgId = ID(MID), cmd.Payload.Pipe = PIPE(@{40|41}@);
    CHECK_REFUSED(CFE_SB_DisableRouteCmd(&cmd), CFE_SB_DSBL_RTE3_EID, "Disable Route Cmd:Invalid Param.Msg 0x@{1801|18a5}@,Pipe ");
}
TEST(CFE_SB_EnableRouteCmd__lets_the_messages_through_again)
{
    CFE_SB_EnableRouteCmd_t cmd = { .Payload.MsgId = ID(MID) };
    char                    expected[60];
    ready();
    cmd.Payload.Pipe  = nav;
    dest(MID)->Active = dest(0x1900)->Active = CFE_SB_INACTIVE;
    snprintf(expected, sizeof expected, "Enabling Route,Msg 0x@{1801|18a5}@,Pipe %lu", CFE_RESOURCEID_TO_ULONG(nav));
    CHECK_WAITS(LOCK, CHECK_DONE(CFE_SB_EnableRouteCmd(&cmd), CFE_SB_ENBL_RTE2_EID, expected));
    CHECK_INT(dest(MID)->Active, CFE_SB_ACTIVE);
    CHECK_INT(dest(0x1900)->Active, CFE_SB_INACTIVE);
    cmd.Payload.MsgId = ID(@{0x1901|CFE_SB_CMD_MID}@);
    CHECK_REFUSED(CFE_SB_EnableRouteCmd(&cmd), CFE_SB_ENBL_RTE1_EID, "Enbl Route Cmd:Route does not exist.Msg 0x@{1901|1803}@,Pipe ");
    cmd.Payload.MsgId = ID(@{0|0x2000}@);
    CHECK_REFUSED(CFE_SB_EnableRouteCmd(&cmd), CFE_SB_ENBL_RTE3_EID, "Enbl Route Cmd:Invalid Param.Msg 0x@{0|2000}@,Pipe ");
    cmd.Payload.MsgId = ID(MID), cmd.Payload.Pipe = PIPE(@{40|41}@);
    CHECK_REFUSED(CFE_SB_EnableRouteCmd(&cmd), CFE_SB_ENBL_RTE3_EID, "Enbl Route Cmd:Invalid Param.Msg 0x@{1801|18a5}@,Pipe ");
}

TEST(CFE_SB_SendHKTlmCmd__sends_counters_and_memory)
{
    static CFE_SB_SendHkCmd_t cmd;
    ready();
    hear(CFE_SB_HK_TLM_MID);
    COUNTS.MsgLimitErrorCounter = @{321|654}@;
    STATS.MemInUse = @{5000|6000}@, STATS.PeakMemInUse = @{100000|200000}@;
    CHECK_WAITS(LOCK, CHECK_INT(CFE_SB_SendHKTlmCmd(&cmd), CFE_SUCCESS));
    const CFE_SB_HousekeepingTlm_t *hk = heard(CFE_SB_HK_TLM_MID);
    CHECK(hk != NULL);
    CHECK_INT(hk->Payload.MsgLimitErrorCounter, @{321|654}@);
    CHECK_INT(hk->Payload.MemInUse, @{5000|6000}@);
    CHECK_INT(hk->Payload.UnmarkedMem, 524288 - @{100000|200000}@);
}
TEST(CFE_SB_SendStatsCmd__describes_every_pipe)
{
    static CFE_SB_SendSbStatsCmd_t cmd;
    int                            found = 0;
    ready();
    hear(CFE_SB_STATS_TLM_MID);
    memset(STATS.PipeDepthStats, 0xFF, sizeof STATS.PipeDepthStats); /* earlier pipes */
    for (int i = 0; i < @{2|3}@; i++)
        send_command(MID, 0, 8);
    CFE_SB_LocatePipeDescByID(nav)->CurrentQueueDepth = 1;
    CHECK_DONE(CFE_SB_SendStatsCmd(&cmd), CFE_SB_SND_STATS_EID, "Software Bus Statistics packet sent");
    const CFE_SB_StatsTlm_t *s = heard(CFE_SB_STATS_TLM_MID);
    CHECK(s != NULL);
    CHECK_INT(s->Payload.PipesInUse, 3);
    for (int i = 0; i < CFE_MISSION_SB_MAX_PIPES; i++)
    {
        const CFE_SB_PipeDepthStats_t *p = &s->Payload.PipeDepthStats[i];
        CHECK_INT(CFE_RESOURCEID_TEST_DEFINED(p->PipeId), i < 3);
        if (i >= 3)
            CHECK_ZERO(*p);
        if (CFE_RESOURCEID_TEST_EQUAL(p->PipeId, nav))
        {
            found++;
            CHECK(p->MaxQueueDepth == @{3|5}@ && p->CurrentQueueDepth == 1 && p->PeakQueueDepth == @{2|3}@);
        }
    }
    CHECK_INT(found, 1);
    for (int i = 0; i < CFE_PLATFORM_SB_MAX_PIPES; i++) /* more than the packet holds */
        if (!CFE_SB_PipeDescIsUsed(&CFE_SB_Global.PipeTbl[i]))
            CFE_SB_PipeDescSetUsed(&CFE_SB_Global.PipeTbl[i], CFE_ResourceId_FromInteger(CFE_SB_PIPEID_BASE + i));
    CHECK_INT(CFE_SB_SendStatsCmd(&cmd), CFE_SUCCESS);
    CHECK((s = heard(CFE_SB_STATS_TLM_MID)) != NULL && CFE_RESOURCEID_TEST_DEFINED(s->Payload.PipeDepthStats[31].PipeId));
}

TEST(CFE_SB_SendSubscriptionReport__is_sent_when_switched_on)
{
    CFE_SB_Qos_t quality = { @{1, 2|3, 0}@ };
    ready();
    hear(CFE_SB_ONESUB_TLM_MID);
    CHECK_INT(CFE_SB_SendSubscriptionReport(ID(MID), nav, quality), CFE_SUCCESS);
    CHECK(heard(CFE_SB_ONESUB_TLM_MID) == NULL);
    CFE_SB_Global.SubscriptionReporting = CFE_SB_ENABLE;
    CHECK_INT(CFE_SB_SendSubscriptionReport(ID(MID), nav, quality), CFE_SUCCESS);
    const CFE_SB_SingleSubscriptionTlm_t *r = heard(CFE_SB_ONESUB_TLM_MID);
    CHECK(r != NULL);
    CHECK_INT(CFE_SB_MsgIdToValue(r->Payload.MsgId), MID);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(r->Payload.Pipe, nav) && r->Payload.SubType == CFE_SB_SUBSCRIPTION);
    CHECK(r->Payload.Qos.Priority == quality.Priority && r->Payload.Qos.Reliability == quality.Reliability);
    CHECK_HAS(event(CFE_SB_SUBSCRIPTION_RPT_EID), "Sending Subscription Report Msg=0x@{1801|18a5}@,Pipe=");
}

/* The global subscriptions in the packet, one for each message id. */
static int listed(const CFE_SB_AllSubscriptionsTlm_t *m, uint32 mid)
{
    int n = 0;
    CHECK(m != NULL);
    for (int i = 0; i < m->Payload.Entries; i++)
        n += CFE_SB_MsgIdToValue(m->Payload.Entry[i].MsgId) == mid;
    return n;
}
static CFE_SB_SendPrevSubsCmd_t send_subs;
TEST(CFE_SB_SendPrevSubsCmd__lists_the_global_subscriptions)
{
    ready();
    hear(CFE_SB_ALLSUBS_TLM_MID);
    CHECK_WAITS(LOCK, CHECK_INT(CFE_SB_SendPrevSubsCmd(&send_subs), CFE_SUCCESS));
    const CFE_SB_AllSubscriptionsTlm_t *m = heard(CFE_SB_ALLSUBS_TLM_MID);
    CHECK_INT(listed(m, MID), 1);
    CHECK_INT(listed(m, CFE_SB_CMD_MID), 1);
    CHECK_INT(listed(m, 0x1900), 0); /* a local one */
    CHECK_INT(m->Payload.PktSegment, 1);
    CHECK_HAS(event(CFE_SB_PART_SUB_PKT_EID), "Partial Sub Pkt 1 Sent,Entries=");
    for (int i = 0; i < @{20|25}@; i++)
        CHECK_INT(CFE_SB_Subscribe(ID(0x1A00 + i), unit_pipe), CFE_SUCCESS);
    CHECK_INT(CFE_SB_SendPrevSubsCmd(&send_subs), CFE_SUCCESS);
    m = heard(CFE_SB_ALLSUBS_TLM_MID);
    CHECK(m != NULL && m->Payload.PktSegment == 1 && m->Payload.Entries == 20);
    int first = listed(m, 0x1A00 + @{19|24}@);
    m         = heard(CFE_SB_ALLSUBS_TLM_MID);
    CHECK_INT(m->Payload.PktSegment, 2);
    CHECK_INT(first + listed(m, 0x1A00 + @{19|24}@), 1);
}
TEST_XFAIL(CFE_SB_SendPrevSubsCmd__names_the_pipe_of_each, "the pipe is left empty")
{
    ready();
    hear(CFE_SB_ALLSUBS_TLM_MID);
    CHECK_INT(CFE_SB_SendPrevSubsCmd(&send_subs), CFE_SUCCESS);
    const CFE_SB_AllSubscriptionsTlm_t *m = heard(CFE_SB_ALLSUBS_TLM_MID);
    CHECK(m != NULL);
    for (int i = 0; i < m->Payload.Entries; i++)
        CHECK(CFE_RESOURCEID_TEST_DEFINED(m->Payload.Entry[i].Pipe));
}
TEST_XFAIL(CFE_SB_SendPrevSubsCmd__tells_how_many_packets_there_are, "the number is left at zero")
{
    ready();
    hear(CFE_SB_ALLSUBS_TLM_MID);
    CHECK_INT(CFE_SB_SendPrevSubsCmd(&send_subs), CFE_SUCCESS);
    const CFE_SB_AllSubscriptionsTlm_t *m = heard(CFE_SB_ALLSUBS_TLM_MID);
    CHECK(m != NULL && m->Payload.TotalSegments == 1);
}
TEST(CFE_SB_SendRouteSub__sends_a_packet_when_it_is_full)
{
    CFE_SB_AllSubscriptionsTlm_Payload_t *p = &CFE_SB_Global.PrevSubMsg.Payload;
    ready();
    hear(CFE_SB_ALLSUBS_TLM_MID);
    p->Entries = @{4|0}@, p->PktSegment = @{1|3}@;
    CFE_SB_LockSharedData("test", 0); /* as its caller does */
    CFE_SB_SendRouteSub(route(MID), NULL);
    CHECK_INT(p->Entries, @{5|1}@);
    CHECK_INT(CFE_SB_MsgIdToValue(p->Entry[@{4|0}@].MsgId), MID);
    CFE_SB_SendRouteSub(route(0x1900), NULL); /* a local one */
    CHECK_INT(p->Entries, @{5|1}@);
    p->Entries = 19;
    CFE_SB_SendRouteSub(route(MID), NULL);
    CFE_SB_UnlockSharedData("test", 0);
    CHECK_INT(p->Entries, 0);
    CHECK_INT(p->PktSegment, @{2|4}@);
    const CFE_SB_AllSubscriptionsTlm_t *m = heard(CFE_SB_ALLSUBS_TLM_MID);
    CHECK(m != NULL && m->Payload.Entries == 20 && m->Payload.PktSegment == @{1|3}@);
    CHECK_HAS(event(CFE_SB_FULL_SUB_PKT_EID), "Full Sub Pkt @{1|3}@ Sent,Entries=20,Stat=0x0");
}

/* ---- files ---- */
TEST(CFE_SB_BackgroundFileEventHandler__reports_how_it_went)
{
    static CFE_SB_BackgroundFileStateInfo_t file = { .FileWrite.FileName = "/cf/@{a|b}@" };
    ready();
    CFE_SB_BackgroundFileEventHandler(&file, CFE_FS_FileWriteEvent_COMPLETE, 0, @{3|4}@, 0, @{500|600}@);
    CHECK_STR(event(CFE_SB_SND_RTG_EID), "/cf/@{a|b}@ written:Size=@{500,Entries=3|600,Entries=4}@");
    CFE_SB_BackgroundFileEventHandler(&file, CFE_FS_FileWriteEvent_@{HEADER|RECORD}@_WRITE_ERROR, @{-1|7}@, 3, @{50|60}@, 9);
    CHECK_STR(event(CFE_SB_FILEWRITE_ERR_EID), "File write,byte cnt err,file /cf/@{a,request=50,actual=-1|b,request=60,actual=7}@");
    CFE_SB_BackgroundFileEventHandler(&file, CFE_FS_FileWriteEvent_CREATE_ERROR, @{0x1234|0xabc}@, 0, 0, 0);
    CHECK_STR(event(CFE_SB_SND_RTG_ERR1_EID), "Error creating file /cf/@{a, stat=0x1234|b, stat=0xabc}@");
    EVS_ClearLog();
    CFE_SB_BackgroundFileEventHandler(&file, CFE_FS_FileWriteEvent_UNDEFINED, 0, 0, 0, 0);
    CHECK_INT(CFE_EVS_Global.EVS_LogPtr->Next, 0);
}
TEST(CFE_SB_CollectMsgMapInfo__pairs_the_id_with_its_route)
{
    CFE_SB_MsgMapFileEntry_t got;
    ready();
    CHECK_WAITS(LOCK, CFE_SB_CollectMsgMapInfo(route(@{MID|0x1900}@), &got));
    CHECK_INT(CFE_SB_MsgIdToValue(got.MsgId), @{MID|0x1900}@);
    CHECK_INT(got.Index, CFE_SBR_RouteIdToValue(route(@{MID|0x1900}@)));
}
TEST(CFE_SB_CollectRouteInfo__describes_every_destination)
{
    static CFE_SB_BackgroundRouteInfoBuffer_t got;
    ready();
    hear(MID);
    dest(MID)->Active = CFE_SB_INACTIVE;
    CHECK_WAITS(LOCK, CFE_SB_CollectRouteInfo(route(MID), &got));
    CHECK_INT(got.NumDestinations, 2);
    CHECK_STR(got.DestEntries[0].AppName, "CFE_SB");
    CHECK_STR(got.DestEntries[0].PipeName, "UNIT");
    CHECK_INT(got.DestEntries[0].State, CFE_SB_ACTIVE);
    CHECK_STR(got.DestEntries[1].AppName, "@{NAV|GNC}@");
    CHECK_STR(got.DestEntries[1].PipeName, "@{NAV_PIPE|GNC_PIPE}@");
    CHECK_INT(got.DestEntries[1].State, CFE_SB_INACTIVE);
    CHECK_INT(CFE_SB_MsgIdToValue(got.DestEntries[1].MsgId), MID);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(got.DestEntries[1].PipeId, nav));
    CFE_SB_CollectRouteInfo(CFE_SBR_INVALID_ROUTE_ID, &got);
    CHECK_INT(got.NumDestinations, 0);
}
TEST_XFAIL(CFE_SB_CollectRouteInfo__counts_the_messages_sent, "they are never counted")
{
    static CFE_SB_BackgroundRouteInfoBuffer_t got;
    ready();
    for (int i = 0; i < @{2|3}@; i++)
        send_command(MID, 0, 8);
    CFE_SB_CollectRouteInfo(route(MID), &got);
    CHECK_INT(got.DestEntries[0].MsgCnt, @{2|3}@);
}

static CFE_SB_BackgroundFileStateInfo_t info;
TEST(CFE_SB_WriteMsgMapInfoDataGetter__gives_one_route_at_a_time)
{
    void  *at;
    size_t size;
    int    n = 0;
    ready();
    while (!CFE_SB_WriteMsgMapInfoDataGetter(&info, n, &at, &size))
    {
        CHECK(at == &info.Buffer.MsgMapInfo && size == sizeof(CFE_SB_MsgMapFileEntry_t));
        CHECK_INT(((CFE_SB_MsgMapFileEntry_t *)at)->Index, n++);
    }
    CHECK_INT(n, 4); /* three of the bus itself and two of ours */
    CHECK_INT(CFE_SB_MsgIdToValue(((CFE_SB_MsgMapFileEntry_t *)at)->MsgId), 0x1900);
    CHECK(CFE_SB_WriteMsgMapInfoDataGetter(&info, @{5|99}@, &at, &size));
    CHECK(at == NULL && size == 0);
}
TEST(CFE_SB_WriteRouteInfoDataGetter__gives_one_route_at_a_time)
{
    CFE_SB_RoutingFileEntry_t *at;
    size_t                     size;
    ready();
    CHECK(!CFE_SB_WriteRouteInfoDataGetter(&info, 3, (void **)&at, &size));
    CHECK(size == sizeof *at && CFE_SB_MsgIdToValue(at->MsgId) == MID && CFE_RESOURCEID_TEST_EQUAL(at->PipeId, nav));
    hear(MID);
    CHECK(!CFE_SB_WriteRouteInfoDataGetter(&info, 3, (void **)&at, &size));
    CHECK_INT(size, 2 * sizeof *at);
    CHECK(CFE_SB_WriteRouteInfoDataGetter(&info, 4, (void **)&at, &size)); /* the last */
    CHECK(size == sizeof *at && CFE_SB_MsgIdToValue(at->MsgId) == 0x1900);
    CHECK(CFE_SB_WriteRouteInfoDataGetter(&info, @{5|99}@, (void **)&at, &size));
    CHECK_INT(size, 0);
}
TEST(CFE_SB_WritePipeInfoDataGetter__gives_one_pipe_at_a_time)
{
    CFE_SB_PipeInfoEntry_t *at;
    size_t                  size;
    int                     used = 0;
    ready();
    CFE_SB_PipeD_t *d = CFE_SB_LocatePipeDescByID(nav);
    d->Opts = 1, d->SendErrors = @{7|8}@, d->CurrentQueueDepth = 2, d->PeakQueueDepth = 3;
    CHECK_WAITS(LOCK, CHECK(!CFE_SB_WritePipeInfoDataGetter(&info, d - CFE_SB_Global.PipeTbl, (void **)&at, &size)));
    CHECK_INT(size, sizeof *at);
    CHECK_STR(at->PipeName, "@{NAV_PIPE|GNC_PIPE}@");
    CHECK_STR(at->AppName, "@{NAV|GNC}@");
    CHECK(CFE_RESOURCEID_TEST_EQUAL(at->PipeId, nav) && CFE_RESOURCEID_TEST_EQUAL(at->AppId, d->AppId));
    CHECK(at->Opts == 1 && at->SendErrors == @{7|8}@ && at->CurrentQueueDepth == 2 && at->PeakQueueDepth == 3 && at->MaxQueueDepth == @{3|5}@);
    for (int i = 0; i < 64; i++)
    {
        CHECK_INT(CFE_SB_WritePipeInfoDataGetter(&info, i, (void **)&at, &size), i == 63);
        CHECK(size == (at ? sizeof *at : 0));
        used += at != NULL;
    }
    CHECK_INT(used, 2);
    CHECK(CFE_SB_WritePipeInfoDataGetter(&info, 64, (void **)&at, &size) && at == NULL);
}

/* The command writes a file of SIZE-byte records, tells of it, and has a usual name. */
static char got[4000];
#define CHECK_WRITES(type, subtype, records, size, usual)                    \
    do {                                                                     \
        CFE_SB_##type##Cmd_t cmd = { .Payload.Filename = "/cf/@{x|info}@.dat" }; \
        CFE_FS_Header_t      header;                                         \
        ready();                                                             \
        CHECK_DONE(CFE_SB_##type##Cmd(&cmd), 0, "");                         \
        CHECK_REFUSED(CFE_SB_##type##Cmd(&cmd), CFE_SB_SND_RTG_ERR1_EID, "Error creating file /cf/@{x|info}@.dat"); /* still busy */ \
        while (CFE_FS_RunBackgroundFileDump(1000, NULL))                     \
            ;                                                                \
        CHECK_HAS(event(CFE_SB_SND_RTG_EID), "/cf/@{x|info}@.dat written:Size="); \
        int fd = open("cf/@{x|info}@.dat", O_RDONLY);                        \
        CHECK_INT(read(fd, &header, sizeof header), sizeof header);          \
        CHECK_INT(__builtin_bswap32(header.SubType), subtype);               \
        CHECK_INT(read(fd, got, sizeof got), (records) * (size));            \
        close(fd);                                                           \
        memset(cmd.Payload.Filename, 0, sizeof cmd.Payload.Filename);        \
        CHECK_DONE(CFE_SB_##type##Cmd(&cmd), 0, "");                         \
        CHECK_STR(CFE_SB_Global.BackgroundFile.FileWrite.FileName, usual);   \
        CFE_SB_Global.BackgroundFile.FileWrite.IsPending = false;            \
        strcpy(cmd.Payload.Filename, "/cf/");                                \
        CHECK_REFUSED(CFE_SB_##type##Cmd(&cmd), CFE_SB_SND_RTG_ERR1_EID, "Error creating file "); \
    } while (0)
TEST(CFE_SB_WriteMapInfoCmd__writes_the_message_map)
{
    CHECK_WRITES(WriteMapInfo, CFE_FS_SubType_SB_MAPDATA, 5, sizeof(CFE_SB_MsgMapFileEntry_t), "/ram/cfe_sb_msgmap.dat");
    CHECK_INT(CFE_SB_MsgIdToValue(((CFE_SB_MsgMapFileEntry_t *)got)[3].MsgId), MID);
}
TEST(CFE_SB_WritePipeInfoCmd__writes_the_pipes)
{
    CHECK_WRITES(WritePipeInfo, CFE_FS_SubType_SB_PIPEDATA, 2, sizeof(CFE_SB_PipeInfoEntry_t), "/ram/cfe_sb_pipe.dat");
    CHECK_STR(((CFE_SB_PipeInfoEntry_t *)got)[1].PipeName, "@{NAV_PIPE|GNC_PIPE}@");
}
TEST(CFE_SB_WriteRoutingInfoCmd__writes_the_routes)
{
    CHECK_WRITES(WriteRoutingInfo, CFE_FS_SubType_SB_ROUTEDATA, 5, sizeof(CFE_SB_RoutingFileEntry_t), "/ram/cfe_sb_route.dat");
    CHECK_STR(((CFE_SB_RoutingFileEntry_t *)got)[3].AppName, "@{NAV|GNC}@");
}
