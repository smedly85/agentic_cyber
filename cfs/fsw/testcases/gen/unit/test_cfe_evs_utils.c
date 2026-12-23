#include "cfe/modules/evs/fsw/src/cfe_evs_utils.c"
#include "core.h"

#define COUNTERS CFE_EVS_Global.EVS_TlmPkt.Payload
/* The test is EVS; application 5 is registered with the same settings. */
static EVS_AppData_t *ready(void)
{
    core_app("CFE_EVS");
    CHECK_INT(CFE_EVS_TaskInit(), CFE_SUCCESS);
    EVS_AppData_t *app = &CFE_EVS_Global.AppData[5];
    strcpy(app_in(5, CFE_ES_AppState_RUNNING)->AppName, "@{NAV|GNC}@");
    *app            = CFE_EVS_Global.AppData[UNIT_APP];
    app->EventCount = 0;
    EVS_AppDataSetUsed(app, CFE_ES_AppRecordGetID(&CFE_ES_Global.AppTable[5]));
    EVS_ClearLog();
    return app;
}
static OS_time_t seconds_from_now(int seconds)
{
    OS_time_t now;
    CFE_PSP_GetTime(&now);
    return OS_TimeAdd(now, OS_TimeAssembleFromMilliseconds(seconds, 0));
}

TEST(EVS_CheckAndIncrementSquelchTokens__each_event_costs_a_token)
{
    EVS_AppData_t *app              = ready();
    app->SquelchTokens             = @{2000|1500}@;
    app->LastSquelchCreditableTime = seconds_from_now(1000); /* so that no time passes */
    CHECK_WAITS(CFE_EVS_Global.EVS_SharedDataMutexID, CHECK(EVS_CheckAndIncrementSquelchTokens(app)));
    CHECK_INT(app->SquelchTokens, @{1000|500}@);
    CHECK(EVS_CheckAndIncrementSquelchTokens(app));
    CHECK_INT(app->SquelchTokens, @{0|-500}@);
    CHECK_INT(app->SquelchedCount, 0);
    CHECK_STR(event(CFE_EVS_SQUELCHED_ERR_EID), "");
    CHECK(!EVS_CheckAndIncrementSquelchTokens(app));
    CHECK_INT(app->SquelchedCount, 1);
    CHECK_STR(event(CFE_EVS_SQUELCHED_ERR_EID), "Events squelched, AppName = @{NAV|GNC}@");
    EVS_ClearLog();
    CHECK(!EVS_CheckAndIncrementSquelchTokens(app));
    CHECK_INT(app->SquelchedCount, 2);
    CHECK_STR(event(CFE_EVS_SQUELCHED_ERR_EID), ""); /* said only once */
    app->SquelchTokens = @{-31500|-32000}@, app->SquelchedCount = 255;
    CHECK(!EVS_CheckAndIncrementSquelchTokens(app));
    CHECK_INT(app->SquelchTokens, -32000);
    CHECK_INT(app->SquelchedCount, 255);
}

TEST(EVS_CheckAndIncrementSquelchTokens__time_gives_new_ones)
{
    EVS_AppData_t *app              = ready();
    app->SquelchTokens             = @{0|-1000}@;
    app->LastSquelchCreditableTime = seconds_from_now(-1);
    CHECK(EVS_CheckAndIncrementSquelchTokens(app)); /* 15 a second */
    CHECK(app->SquelchTokens >= @{14000|13000}@ && app->SquelchTokens < @{20000|19000}@);
    CHECK(OS_TimeGetTotalSeconds(OS_TimeSubtract(seconds_from_now(0), app->LastSquelchCreditableTime)) == 0);
    app->LastSquelchCreditableTime = seconds_from_now(-100);
    CHECK(EVS_CheckAndIncrementSquelchTokens(app));
    CHECK_INT(app->SquelchTokens, 31000); /* never more than 32 */
}

TEST(EVS_CheckAndIncrementSquelchTokens__can_be_turned_off)
{
    EVS_AppData_t *app               = ready();
    CFE_EVS_Global.EVS_EventBurstMax = 0;
    app->SquelchTokens               = @{0|-5000}@;
    CHECK(EVS_CheckAndIncrementSquelchTokens(app));
    CHECK_INT(app->SquelchTokens, @{0|-5000}@);
}

TEST(EVS_EventArrayToBitMask__has_a_bit_for_each_type)
{
    static EVS_AppData_t app;
    CHECK_INT(EVS_EventArrayToBitMask(&app), 0);
    app.EventTypesActive[@{0|1}@] = app.EventTypesActive[3] = true;
    CHECK_INT(EVS_EventArrayToBitMask(&app), @{9|10}@);
    CHECK_INT(EVS_EventArrayToBitMask(NULL), 0);
}

TEST(EVS_SetTypes__changes_only_the_types_in_the_mask)
{
    static EVS_AppData_t app;
    EVS_SetTypes(&app, @{5|12}@, true);
    CHECK_INT(EVS_EventArrayToBitMask(&app), @{5|12}@);
    EVS_SetTypes(&app, @{2|1}@, true);
    CHECK_INT(EVS_EventArrayToBitMask(&app), @{7|13}@);
    EVS_SetTypes(&app, @{6|9}@, false);
    CHECK_INT(EVS_EventArrayToBitMask(&app), @{1|4}@);
    EVS_SetTypes(&app, 0xFF, true); /* there are only four types */
    CHECK_INT(EVS_EventArrayToBitMask(&app), 15);
    CHECK_INT(app.EventCount, 0);
    EVS_SetTypes(NULL, 1, true);
}

TEST(EVS_FindEventID__finds_the_filter)
{
    EVS_BinFilter_t filters[9];
    for (int i = 0; i < 9; i++)
        filters[i] = (EVS_BinFilter_t) { .EventID = @{100|200}@ + i };
    CHECK(EVS_FindEventID(@{100|200}@, filters) == &filters[0]);
    CHECK(EVS_FindEventID(@{107|207}@, filters) == &filters[7]);
    CHECK(EVS_FindEventID(@{108|208}@, filters) == NULL); /* beyond the eight */
    CHECK(EVS_FindEventID(@{5|0}@, filters) == NULL);
}

static void generate(EVS_AppData_t *app, uint16 id, CFE_EVS_EventType_Enum_t type, const CFE_TIME_SysTime_t *time, const char *spec, ...)
{
    va_list args;
    va_start(args, spec);
    EVS_GenerateEventTelemetry(app, id, type, time, spec, args);
    va_end(args);
}
static const CFE_TIME_SysTime_t noon = { .Seconds = @{1000|86400}@, .Subseconds = 0x@{40|80}@000000 };

TEST(EVS_GenerateEventTelemetry__sends_the_long_format)
{
    EVS_AppData_t     *app = ready();
    CFE_TIME_SysTime_t time;
    hear(CFE_EVS_LONG_EVENT_MSG_MID), hear(CFE_EVS_SHORT_EVENT_MSG_MID);
    unsigned sent = COUNTERS.MessageSendCounter;
    CHECK_WAITS(CFE_EVS_Global.EVS_SharedDataMutexID, generate(app, @{12|345}@, CFE_EVS_EventType_@{ERROR|DEBUG}@, &noon, "@{at|by}@ %s %d", "@{x|yz}@", @{4|-5}@));
    const CFE_EVS_LongEventTlm_t *tlm = heard(CFE_EVS_LONG_EVENT_MSG_MID);
    CHECK(tlm != NULL);
    CHECK_STR(tlm->Payload.Message, "@{at x 4|by yz -5}@");
    CHECK_STR(tlm->Payload.PacketID.AppName, "@{NAV|GNC}@");
    CHECK_INT(tlm->Payload.PacketID.EventID, @{12|345}@);
    CHECK_INT(tlm->Payload.PacketID.EventType, CFE_EVS_EventType_@{ERROR|DEBUG}@);
    CHECK_INT(tlm->Payload.PacketID.SpacecraftID, CFE_PSP_GetSpacecraftId());
    CHECK_INT(tlm->Payload.PacketID.ProcessorID, CFE_PSP_GetProcessorId());
    CFE_MSG_GetMsgTime(CFE_MSG_PTR(CFE_EVS_Global.EVS_LogPtr->LogEntry[0].TelemetryHeader), &time);
    CHECK_INT(time.Seconds, noon.Seconds);
    CHECK_INT(time.Subseconds, noon.Subseconds);
    CHECK_STR(event(@{12|345}@), "@{at x 4|by yz -5}@");
    CHECK_INT(COUNTERS.MessageSendCounter, sent + 1);
    CHECK_INT(app->EventCount, 1);
    CHECK_INT(COUNTERS.MessageTruncCounter, 0);
    CHECK(heard(CFE_EVS_SHORT_EVENT_MSG_MID) == NULL);
}

TEST(EVS_GenerateEventTelemetry__sends_the_short_format)
{
    EVS_AppData_t *app = ready();
    hear(CFE_EVS_LONG_EVENT_MSG_MID), hear(CFE_EVS_SHORT_EVENT_MSG_MID);
    COUNTERS.MessageFormatMode = CFE_EVS_MsgFormat_SHORT;
    generate(app, @{12|345}@, CFE_EVS_EventType_@{ERROR|DEBUG}@, &noon, "text");
    const CFE_EVS_ShortEventTlm_t *tlm = heard(CFE_EVS_SHORT_EVENT_MSG_MID); /* and nothing before it */
    CHECK(tlm != NULL);
    CHECK_STR(tlm->Payload.PacketID.AppName, "@{NAV|GNC}@");
    CHECK_INT(tlm->Payload.PacketID.EventID, @{12|345}@);
    CHECK_STR(event(@{12|345}@), "text"); /* the log has it all */
    COUNTERS.MessageFormatMode = @{2|9}@; /* no such format */
    generate(app, 1, CFE_EVS_EventType_ERROR, &noon, "text");
    CHECK(heard(0) == NULL);
}

TEST_XFAIL(EVS_GenerateEventTelemetry__sends_the_time_given, "the software bus puts in the time of sending")
{
    EVS_AppData_t     *app = ready();
    CFE_TIME_SysTime_t time;
    hear(CFE_EVS_LONG_EVENT_MSG_MID);
    generate(app, 1, CFE_EVS_EventType_ERROR, &noon, "text");
    const CFE_EVS_LongEventTlm_t *tlm = heard(CFE_EVS_LONG_EVENT_MSG_MID);
    CHECK(tlm != NULL);
    CFE_MSG_GetMsgTime(CFE_MSG_PTR(tlm->TelemetryHeader), &time);
    CHECK_INT(time.Seconds, noon.Seconds);
}

TEST(EVS_GenerateEventTelemetry__marks_a_text_that_was_cut)
{
    char           text[200];
    EVS_AppData_t *app  = ready();
    size_t         size = CFE_MISSION_EVS_MAX_MESSAGE_LENGTH;
    memset(text, '@{a|b}@', sizeof text);
    text[size - 1] = 0; /* just fits */
    generate(app, 1, CFE_EVS_EventType_ERROR, &noon, "%s", text);
    CHECK_STR(event(1), text);
    CHECK_INT(COUNTERS.MessageTruncCounter, 0);
    text[size - 1] = '@{a|b}@', text[size + @{0|50}@] = 0;
    generate(app, 2, CFE_EVS_EventType_ERROR, &noon, "%s", text);
    CHECK_INT(strlen(event(2)), size - 1);
    CHECK_INT(event(2)[size - 3], '@{a|b}@');
    CHECK_INT(event(2)[size - 2], '$');
    CHECK_INT(COUNTERS.MessageTruncCounter, 1);
}

TEST(EVS_GenerateEventTelemetry__its_counters_stop_at_the_top)
{
    EVS_AppData_t *app          = ready();
    COUNTERS.MessageSendCounter = app->EventCount = 65534;
    for (int i = 0; i < @{2|3}@; i++)
        generate(app, 1, CFE_EVS_EventType_ERROR, &noon, "text");
    CHECK_INT(COUNTERS.MessageSendCounter, 65535);
    CHECK_INT(app->EventCount, 65535);
}

TEST(EVS_GetAppDataByID__is_the_applications_place)
{
#define APPID(n) CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + (n)))
    CHECK(EVS_GetAppDataByID(APPID(@{3|31}@)) == &CFE_EVS_Global.AppData[@{3|31}@]);
    CHECK(EVS_GetAppDataByID(APPID(@{35|64}@)) == &CFE_EVS_Global.AppData[@{3|0}@]); /* a later application */
    CHECK(EVS_GetAppDataByID(CFE_ES_APPID_UNDEFINED) == NULL);
    CHECK(EVS_GetAppDataByID(CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_@{TASKID|LIBID}@_BASE + 3))) == NULL);
}

TEST(EVS_GetApplicationInfo__finds_a_registered_application)
{
    EVS_AppData_t *got, *app = ready();
    CHECK_INT(EVS_GetApplicationInfo(&got, "@{NAV|GNC}@"), CFE_SUCCESS);
    CHECK(got == app);
    EVS_AppDataSetUsed(app, APPID(@{37|69}@)); /* another one's */
    CHECK_INT(EVS_GetApplicationInfo(&got, "@{NAV|GNC}@"), CFE_EVS_APP_NOT_REGISTERED);
    CHECK(got == NULL);
    got = app;
    CHECK_INT(EVS_GetApplicationInfo(&got, "@{nav|gnc}@"), CFE_ES_ERR_NAME_NOT_FOUND);
    CHECK(got == NULL);
}

TEST(EVS_GetCurrentContext__is_the_calling_application)
{
    EVS_AppData_t *got;
    CFE_ES_AppId_t id;
    core_up();
    got = CFE_EVS_Global.AppData;
    CHECK_INT(EVS_GetCurrentContext(&got, &id), CFE_EVS_APP_ILLEGAL_APP_ID);
    CHECK(got == NULL);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(id));
    as_app("@{NAV|GNC}@");
    CHECK_INT(EVS_GetCurrentContext(&got, &id), CFE_SUCCESS); /* registered or not */
    CHECK(got == &CFE_EVS_Global.AppData[UNIT_APP]);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(id, APPID(UNIT_APP)));
    CHECK_INT(EVS_GetCurrentContext(NULL, NULL), CFE_SUCCESS);
}

TEST(EVS_IsFiltered__obeys_the_flags_and_the_mask)
{
    ready();
    EVS_AppData_t *app = &CFE_EVS_Global.AppData[UNIT_APP];
    CHECK(EVS_IsFiltered(app, 1, CFE_EVS_EventType_DEBUG)); /* off by default */
    CHECK(!EVS_IsFiltered(app, 1, CFE_EVS_EventType_@{INFORMATION|CRITICAL}@));
    app->BinFilters[@{0|7}@] = (EVS_BinFilter_t) { .EventID = @{5|50}@, .Mask = CFE_EVS_@{FIRST_TWO_STOP|EVERY_FOURTH_ONE}@ };
    for (int i = 0; i < 9; i++)
        CHECK_INT(EVS_IsFiltered(app, @{5|50}@, CFE_EVS_EventType_ERROR), @{i >= 2|i % 4 != 0}@);
    CHECK_INT(app->BinFilters[@{0|7}@].Count, 9);
    CHECK(!EVS_IsFiltered(app, @{6|51}@, CFE_EVS_EventType_ERROR));
    CHECK(EVS_IsFiltered(app, @{5|50}@, CFE_EVS_EventType_DEBUG));
    CHECK_INT(app->BinFilters[@{0|7}@].Count, 9); /* that one was not counted */
    app->ActiveFlag = false;
    CHECK(EVS_IsFiltered(app, @{6|51}@, CFE_EVS_EventType_ERROR));
}

TEST(EVS_IsFiltered__stops_counting_at_the_top)
{
    ready();
    EVS_AppData_t *app = &CFE_EVS_Global.AppData[UNIT_APP];
    app->BinFilters[0] = (EVS_BinFilter_t) { .EventID = @{5|50}@, .Mask = CFE_EVS_EVERY_OTHER_ONE, .Count = 65533 };
    CHECK(EVS_IsFiltered(app, @{5|50}@, CFE_EVS_EventType_ERROR));
    CHECK_STR(event(CFE_EVS_FILTER_MAX_EID), "");
    CHECK(!EVS_IsFiltered(app, @{5|50}@, CFE_EVS_EventType_ERROR));
    CHECK_STR(event(CFE_EVS_FILTER_MAX_EID), "Max filter count reached, AppName = CFE_EVS, EventID = 0x@{00000005|00000032}@: Filter locked until reset");
    EVS_ClearLog();
    for (int i = 0; i < 3; i++)
        CHECK(EVS_IsFiltered(app, @{5|50}@, CFE_EVS_EventType_ERROR));
    CHECK_INT(app->BinFilters[0].Count, 65535);
    CHECK_STR(event(CFE_EVS_FILTER_MAX_EID), "");
}

TEST_XFAIL(EVS_IsFiltered__obeys_the_types_of_the_application_given, "it looks at the types of the caller")
{
    EVS_AppData_t *app = ready();
    app->EventTypesActive[@{2|1}@] = false;
    CHECK(EVS_IsFiltered(app, 1, CFE_EVS_EventType_@{ERROR|INFORMATION}@));
}

TEST(EVS_IsInvalidBitMask__knows_four_bits)
{
    ready();
    CHECK(!EVS_IsInvalidBitMask(1, 3));
    CHECK(!EVS_IsInvalidBitMask(15, 3));
    CHECK_STR(event(CFE_EVS_ERR_INVALID_BITMASK_EID), "");
    CHECK(EVS_IsInvalidBitMask(@{16|0x80000001}@, @{3|12}@));
    CHECK_STR(event(CFE_EVS_ERR_INVALID_BITMASK_EID), "Bit Mask = 0x@{00000010|80000001}@ out of range: CC = @{3|12}@");
    CHECK(EVS_IsInvalidBitMask(0, 3));
}

TEST(EVS_NotRegistered__reports_each_application_once)
{
    EVS_AppData_t *app = ready();
    EVS_AppDataSetFree(app);
    for (int i = 0; i < @{2|3}@; i++)
        CHECK_INT(EVS_NotRegistered(app, APPID(5)), CFE_EVS_APP_NOT_REGISTERED);
    CHECK_INT(COUNTERS.UnregisteredAppCounter, 1);
    CHECK_STR(event(CFE_EVS_ERR_UNREGISTERED_EVS_APP), "App @{NAV|GNC}@ not registered with Event Services. Unable to send event.");
    CHECK_INT(occurrences(syslog_text(), "App @{NAV|GNC}@ not registered with Event Services"), 1);
    CHECK_INT(EVS_NotRegistered(app, APPID(37)), CFE_EVS_APP_NOT_REGISTERED); /* the next one there */
    CHECK_INT(COUNTERS.UnregisteredAppCounter, 2);
}

TEST(EVS_OutputPort__prints_the_message)
{
    osal_up();
    capture();
    EVS_OutputPort(@{3|4}@, "@{a text|words}@");
    CHECK_HAS(captured_with("\n"), "EVS Port@{3 a text|4 words}@\n");
}

TEST(EVS_SendEvent__sends_as_event_services)
{
    ready();
    CHECK_INT(EVS_SendEvent(@{77|88}@, CFE_EVS_EventType_ERROR, "@{a|b}@ %d", @{5|6}@), CFE_SUCCESS);
    CHECK_STR(event(@{77|88}@), "@{a 5|b 6}@");
    CHECK_INT(EVS_SendEvent(1, CFE_EVS_EventType_DEBUG, "x"), CFE_SUCCESS); /* filtered */
    CHECK_STR(event(1), "");
    EVS_AppDataSetFree(&CFE_EVS_Global.AppData[UNIT_APP]);
    CHECK_INT(EVS_SendEvent(2, CFE_EVS_EventType_ERROR, "x"), CFE_SUCCESS);
    CHECK_STR(event(2), "");
}

TEST(EVS_SendViaPorts__prints_on_each_port_that_is_on)
{
    static CFE_EVS_LongEventTlm_t e;
    ready();
    CFE_MSG_Init(CFE_MSG_PTR(e.TelemetryHeader), CFE_SB_ValueToMsgId(CFE_EVS_LONG_EVENT_MSG_MID), sizeof e);
    e.Payload.PacketID.SpacecraftID = @{66|42}@, e.Payload.PacketID.ProcessorID = @{3|5}@, e.Payload.PacketID.EventID = @{12|21}@;
    strcpy(e.Payload.PacketID.AppName, "@{NAV|GNC}@");
    for (int i = 0; i < 4; i++)
    {
        char port[20];
        sprintf(e.Payload.Message, "message %d", i);
        sprintf(port, "EVS Port%d ", i + 1);
        COUNTERS.OutputPort = 1 << i;
        EVS_SendViaPorts(&e);
        const char *line = strstr(captured_with(e.Payload.Message), port);
        CHECK(line != NULL);
        CHECK_HAS(line, "@{ 66/3/NAV 12: message | 42/5/GNC 21: message }@");
        CHECK_INT(occurrences(captured(), e.Payload.Message), 1);
    }
    COUNTERS.OutputPort = 0;
    strcpy(e.Payload.Message, "silent");
    EVS_SendViaPorts(&e);
    OS_printf("done\n");
    CHECK_LACKS(captured_with("done"), "silent");
}
