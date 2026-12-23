#include "cfe/modules/evs/fsw/src/cfe_evs.c"
#define COUNTS CFE_EVS_Global.EVS_TlmPkt.Payload
#include "core.h"

static int32 send(int id) { return CFE_EVS_SendEvent(id, CFE_EVS_EventType_@{INFORMATION|ERROR}@, "@{speed|mode}@ %d of %s", @{5|-7}@, "@{x|yz}@"); }

TEST(CFE_EVS_SendEvent__logs_and_sends_the_formatted_text)
{
    CFE_ES_AppRecord_t *app = core_app("@{NAV|GNC}@");
    hear(CFE_EVS_LONG_EVENT_MSG_MID);
    CHECK_INT(send(@{12|4000}@), CFE_SUCCESS);
    CHECK_STR(event(@{12|4000}@), "@{speed 5 of x|mode -7 of yz}@");
    const CFE_EVS_LongEventTlm_t *tlm = heard(CFE_EVS_LONG_EVENT_MSG_MID);
    CHECK(tlm != NULL);
    CHECK_STR(tlm->Payload.Message, "@{speed 5 of x|mode -7 of yz}@");
    CHECK_STR(tlm->Payload.PacketID.AppName, "@{NAV|GNC}@");
    CHECK_INT(tlm->Payload.PacketID.EventID, @{12|4000}@);
    CHECK_INT(tlm->Payload.PacketID.EventType, CFE_EVS_EventType_@{INFORMATION|ERROR}@);
    CHECK_INT(tlm->Payload.PacketID.SpacecraftID, CFE_PSP_GetSpacecraftId());
    CHECK_INT(tlm->Payload.PacketID.ProcessorID, CFE_PSP_GetProcessorId());
    CHECK_INT(COUNTS.MessageSendCounter, 1);
    CHECK_INT(CFE_EVS_Global.AppData[UNIT_APP].EventCount, 1);
    CHECK_HAS(captured_with("@{NAV|GNC}@ @{12|4000}@: "), "@{speed 5 of x|mode -7 of yz}@"); /* and on the console */
    (void)app;
}

TEST(CFE_EVS_SendEvent__knows_who_may_send)
{
    core_up();
    CHECK_INT(send(1), CFE_EVS_APP_ILLEGAL_APP_ID); /* no application */
    as_app("A");
    CHECK_INT(send(1), CFE_EVS_APP_NOT_REGISTERED);
    CHECK_INT(COUNTS.UnregisteredAppCounter, 1);
    CHECK_STR(event(1), "");
    CHECK_INT(CFE_EVS_Register(NULL, 0, CFE_EVS_EventFilter_BINARY), CFE_SUCCESS);
    CHECK_INT(CFE_EVS_SendEvent(1, CFE_EVS_EventType_ERROR, NULL), CFE_EVS_INVALID_PARAMETER);
    CHECK_INT(send(1), CFE_SUCCESS);
}

TEST(CFE_EVS_SendEvent__obeys_the_filters)
{
    CFE_EVS_BinFilter_t filter = { .EventID = @{5|60}@, .Mask = CFE_EVS_@{FIRST_ONE_STOP|EVERY_OTHER_ONE}@ };
    core_up();
    as_app("A");
    CHECK_INT(CFE_EVS_Register(&filter, 1, CFE_EVS_EventFilter_BINARY), CFE_SUCCESS);
    for (int i = 0; i < 4; i++)
        CHECK_INT(send(@{5|60}@), CFE_SUCCESS); /* filtered is no error */
    CHECK_INT(COUNTS.MessageSendCounter, @{1|2}@);
    CHECK_INT(CFE_EVS_SendEvent(@{6|61}@, CFE_EVS_EventType_DEBUG, "d"), CFE_SUCCESS); /* off by default */
    CHECK_STR(event(@{6|61}@), "");
    CHECK_INT(COUNTS.MessageSendCounter, @{1|2}@);
}

TEST(CFE_EVS_SendEvent__stops_a_flood)
{
    int sent = 0;
    core_app("A");
    for (int i = 0; i < @{100|80}@; i++)
    {
        int32 status = send(1);
        CHECK(status == CFE_SUCCESS || status == CFE_EVS_APP_SQUELCHED);
        sent += status == CFE_SUCCESS;
    }
    CHECK(sent >= CFE_PLATFORM_EVS_MAX_APP_EVENT_BURST && sent < CFE_PLATFORM_EVS_MAX_APP_EVENT_BURST + 20);
    CHECK_INT(CFE_EVS_Global.AppData[UNIT_APP].SquelchedCount, @{100|80}@ - sent);
}

TEST(CFE_EVS_Register__starts_with_the_filters_given)
{
    CFE_EVS_BinFilter_t filters[] = { { @{7|70}@, CFE_EVS_FIRST_ONE_STOP }, { @{8|80}@, CFE_EVS_FIRST_4_STOP } };
    core_up();
    as_app("A");
    EVS_AppData_t *app = &CFE_EVS_Global.AppData[UNIT_APP];
    memset(app, 0xFF, sizeof *app); /* what an earlier application left */
    CHECK_INT(CFE_EVS_Register(filters, 2, CFE_EVS_EventFilter_BINARY), CFE_SUCCESS);
    CHECK(EVS_AppDataIsMatch(app, CFE_ES_AppRecordGetID(&CFE_ES_Global.AppTable[UNIT_APP])));
    CHECK_INT(app->ActiveFlag, true);
    CHECK_INT(app->EventCount, 0);
    CHECK_INT(app->SquelchedCount, 0);
    CHECK_INT(app->SquelchTokens, 32000);
    CHECK_INT(app->EventTypesActive[0], false); /* debug events */
    CHECK(app->EventTypesActive[1] && app->EventTypesActive[2] && app->EventTypesActive[3]);
    CHECK_INT(app->BinFilters[1].EventID, @{8|80}@);
    CHECK_INT(app->BinFilters[1].Mask, CFE_EVS_FIRST_4_STOP);
    CHECK_INT(app->BinFilters[1].Count, 0);
    for (int i = 2; i < 8; i++)
        CHECK(app->BinFilters[i].EventID == 0xFFFF && app->BinFilters[i].Mask == 0 && app->BinFilters[i].Count == 0);
    CHECK_INT(CFE_EVS_Register(NULL, 0, CFE_EVS_EventFilter_BINARY), CFE_SUCCESS); /* again: starts anew */
    CHECK_INT(app->BinFilters[0].EventID, 0xFFFF);
}

TEST(CFE_EVS_Register__refuses_what_it_cannot_use)
{
    static CFE_EVS_BinFilter_t filters[12];
    core_up();
    CHECK_INT(CFE_EVS_Register(NULL, 0, CFE_EVS_EventFilter_BINARY), CFE_EVS_APP_ILLEGAL_APP_ID);
    as_app("A");
    EVS_AppData_t *app = &CFE_EVS_Global.AppData[UNIT_APP];
    CHECK_INT(CFE_EVS_Register(NULL, 0, CFE_EVS_EventFilter_BINARY + @{1|9}@), CFE_EVS_UNKNOWN_FILTER);
    CHECK_INT(CFE_EVS_Register(NULL, @{1|5}@, CFE_EVS_EventFilter_BINARY), CFE_ES_BAD_ARGUMENT);
    CHECK(!EVS_AppDataIsUsed(app));
    for (int i = 0; i < 12; i++)
        filters[i].EventID = @{100|200}@ + i;
    CHECK_INT(CFE_EVS_Register(filters, @{12|10}@, CFE_EVS_EventFilter_BINARY), CFE_SUCCESS); /* takes the first 8 */
    CHECK_HAS(syslog_text(), "Filter limit truncated to 8");
    CHECK_INT(app->BinFilters[7].EventID, @{107|207}@);
}

TEST(CFE_EVS_SendEventWithAppID__sends_for_another_application)
{
    CFE_ES_AppRecord_t *mine = core_app("MINE"), *other = app_in(5, CFE_ES_AppState_RUNNING);
    CFE_ES_AppId_t      id   = CFE_ES_AppRecordGetID(other);
    strcpy(other->AppName, "@{NAV|GNC}@");
    CHECK_INT(CFE_EVS_SendEventWithAppID(3, CFE_EVS_EventType_ERROR, id, "x"), CFE_EVS_APP_NOT_REGISTERED);
    EVS_AppData_t *data = &CFE_EVS_Global.AppData[5];
    *data               = CFE_EVS_Global.AppData[UNIT_APP];
    EVS_AppDataSetUsed(data, id);
    hear(CFE_EVS_LONG_EVENT_MSG_MID);
    CHECK_INT(CFE_EVS_SendEventWithAppID(@{3|30}@, CFE_EVS_EventType_@{ERROR|CRITICAL}@, id, "@{a|bc}@ %d", @{5|6}@), CFE_SUCCESS);
    const CFE_EVS_LongEventTlm_t *tlm = heard(CFE_EVS_LONG_EVENT_MSG_MID);
    CHECK(tlm != NULL);
    CHECK_STR(tlm->Payload.PacketID.AppName, "@{NAV|GNC}@");
    CHECK_STR(tlm->Payload.Message, "@{a 5|bc 6}@");
    CHECK_INT(tlm->Payload.PacketID.EventID, @{3|30}@);
    CHECK_INT(tlm->Payload.PacketID.EventType, CFE_EVS_EventType_@{ERROR|CRITICAL}@);
    CHECK_INT(data->EventCount, 1);
    CHECK_INT(CFE_EVS_Global.AppData[UNIT_APP].EventCount, 0);
    data->SquelchTokens             = @{0|-3000}@;
    data->LastSquelchCreditableTime = OS_TimeAssembleFromMilliseconds(4000000000, 0); /* no credit yet */
    CHECK_INT(CFE_EVS_SendEventWithAppID(3, CFE_EVS_EventType_ERROR, id, "x"), CFE_EVS_APP_SQUELCHED);
    data->ActiveFlag = false;
    CHECK_INT(CFE_EVS_SendEventWithAppID(3, CFE_EVS_EventType_ERROR, id, "x"), CFE_SUCCESS); /* filtered */
    CHECK_INT(data->EventCount, 1);
    CHECK_INT(CFE_EVS_SendEventWithAppID(3, CFE_EVS_EventType_ERROR, CFE_ES_APPID_UNDEFINED, "x"), CFE_EVS_APP_ILLEGAL_APP_ID);
    CHECK_INT(CFE_EVS_SendEventWithAppID(3, CFE_EVS_EventType_ERROR, id, NULL), CFE_EVS_INVALID_PARAMETER);
    (void)mine;
}
