#include "cfe/modules/evs/fsw/src/cfe_evs_task.c"
#define UNIT_PANICS
#define UNIT_RESTARTS
#include "core.h"
#include "cfe_psp_memory.h"

static CFE_EVS_Log_t *restart(uint32 reset_type)
{
    es_up();
    CFE_EVS_Log_t *log = &CFE_ES_Global.ResetDataPtr->EVS_Log;
    log->Next = @{3|19}@, log->LogCount = @{3|19}@, log->LogFullFlag = false, log->LogMode = CFE_EVS_LogMode_@{OVERWRITE|DISCARD}@, log->LogOverflowCounter = @{4|6}@;
    CFE_ES_Global.ResetDataPtr->ResetVars.ResetType = reset_type;
    return log;
}

TEST(CFE_EVS_EarlyInit__after_power_on_clears_the_log)
{
    CFE_SB_MsgId_t id;
    CFE_EVS_Log_t *log = restart(CFE_PSP_RST_TYPE_POWERON);
    memset(&CFE_EVS_Global, @{0xFF|0x5A}@, sizeof CFE_EVS_Global);
    CHECK_INT(CFE_EVS_EarlyInit(), CFE_SUCCESS);
    CHECK(CFE_EVS_Global.EVS_LogPtr == log);
    CHECK_INT(log->LogCount, 0);
    CHECK_INT(log->LogMode, CFE_EVS_LogMode_DISCARD); /* the configured mode */
    CHECK_INT(CFE_EVS_Global.EVS_TlmPkt.Payload.MessageSendCounter, 0);
    CHECK_INT(CFE_EVS_Global.EVS_TlmPkt.Payload.MessageFormatMode, CFE_EVS_MsgFormat_LONG);
    CHECK_INT(CFE_EVS_Global.EVS_TlmPkt.Payload.OutputPort, 1);
    CHECK_INT(CFE_EVS_Global.EVS_TlmPkt.Payload.LogMode, CFE_EVS_LogMode_DISCARD);
    CHECK_ZERO(CFE_EVS_Global.AppData);
    CHECK_INT(CFE_EVS_Global.EVS_TlmPkt.Payload.LogEnabled, true);
    CHECK_INT(CFE_EVS_Global.EVS_EventBurstMax, 32);
    CFE_MSG_GetMsgId(CFE_MSG_PTR(CFE_EVS_Global.EVS_TlmPkt.TelemetryHeader), &id);
    CHECK_INT(CFE_SB_MsgIdToValue(id), CFE_EVS_HK_TLM_MID);
}

TEST(CFE_EVS_EarlyInit__after_a_processor_reset_keeps_a_good_log)
{
    CFE_EVS_Log_t *log = restart(CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_INT(CFE_EVS_EarlyInit(), CFE_SUCCESS);
    CHECK_INT(log->LogCount, @{3|19}@);
    CHECK_INT(log->LogOverflowCounter, @{4|6}@);
    CHECK_INT(log->LogMode, CFE_EVS_LogMode_@{OVERWRITE|DISCARD}@);
    CHECK_HAS(syslog_text(), "Event Log restored");
}

TEST(CFE_EVS_EarlyInit__after_a_processor_reset_keeps_a_full_log)
{
    CFE_EVS_Log_t *log = restart(CFE_PSP_RST_TYPE_PROCESSOR);
    log->LogFullFlag = true, log->LogCount = CFE_PLATFORM_EVS_LOG_MAX;
    CHECK_INT(CFE_EVS_EarlyInit(), CFE_SUCCESS);
    CHECK_INT(log->LogFullFlag, true);
    CHECK_INT(log->Next, @{3|19}@);
}

static void check_damaged(int what)
{
    CFE_EVS_Log_t *log = restart(CFE_PSP_RST_TYPE_PROCESSOR);
    if (what == 0)
        log->LogMode = @{2|0xFF}@;
    if (what == 1)
        log->LogFullFlag = @{2|0xA5}@;
    if (what == 2)
        log->Next = CFE_PLATFORM_EVS_LOG_MAX + @{0|9}@;
    CHECK_INT(CFE_EVS_EarlyInit(), CFE_SUCCESS);
    CHECK_INT(log->LogCount, 0);
    CHECK_INT(log->Next, 0);
    CHECK_INT(log->LogMode, CFE_EVS_LogMode_DISCARD);
}
TEST(CFE_EVS_EarlyInit__clears_a_log_with_a_bad_mode) { check_damaged(0); }
TEST(CFE_EVS_EarlyInit__clears_a_log_with_a_bad_flag) { check_damaged(1); }
TEST(CFE_EVS_EarlyInit__clears_a_log_with_a_bad_index) { check_damaged(2); }

static void without_lock(void)
{
    osal_id_t id;
    es_up();
    CHECK_INT(OS_MutSemCreate(&id, "CFE_EVS_DataMutex", 0), OS_SUCCESS);
    CFE_EVS_EarlyInit();
}
static void with_small_area(void)
{
    es_up();
    CFE_PSP_ReservedMemoryMap.ResetMemory.BlockSize = sizeof(CFE_ES_ResetData_t) - @{1|100}@;
    CFE_EVS_EarlyInit();
}
TEST(CFE_EVS_EarlyInit__panics_without_its_lock) { CHECK_PANICS(without_lock(), CFE_PSP_PANIC_STARTUP_SEM); }
TEST(CFE_EVS_EarlyInit__panics_without_its_memory) { CHECK_PANICS(with_small_area(), CFE_PSP_PANIC_MEMORY_ALLOC); }

TEST(CFE_EVS_TaskMain__serves_its_pipe)
{
    check_core_task(CFE_EVS_TaskMain, "CFE_EVS", &CFE_EVS_Global.EVS_CommandPipe, CFE_EVS_CMD_MID, CFE_EVS_NOOP_CC, sizeof(CFE_EVS_NoopCmd_t), &CFE_EVS_Global.EVS_TlmPkt.Payload.CommandCounter, 1);
}
TEST(CFE_EVS_TaskMain__restarts_the_processor_when_it_cannot_start) { check_core_task_failure(CFE_EVS_TaskMain, "CFE_EVS", "EVS_CMD_PIPE"); }

TEST(CFE_EVS_TaskInit__may_send_events_afterwards)
{
    core_up();
    as_app("CFE_EVS");
    CHECK_INT(CFE_EVS_TaskInit(), CFE_SUCCESS);
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(CFE_EVS_Global.EVS_AppID), CFE_ES_APPID_BASE + UNIT_APP);
    CHECK_HAS(event(CFE_EVS_STARTUP_EID), "cFE EVS Initialized: ");
    send_command(CFE_EVS_@{CMD|SEND_HK}@_MID, 0, sizeof(CFE_EVS_NoopCmd_t));
    CFE_SB_Buffer_t *got;
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, CFE_EVS_Global.EVS_CommandPipe, CFE_SB_POLL), CFE_SUCCESS);
}

static void cannot(int left, const char *text)
{
    CFE_SB_PipeId_t other;
    core_up();
    if (left != -2)
        as_app("CFE_EVS");
    if (left == -1)
        CHECK_INT(CFE_SB_CreatePipe(&other, 1, "EVS_CMD_PIPE"), CFE_SUCCESS);
    if (left >= 0)
        use_up_routes(left);
    CHECK_INT(CFE_EVS_TaskInit(), left == -2 ? CFE_EVS_APP_ILLEGAL_APP_ID : left == -1 ? CFE_SB_PIPE_CR_ERR : CFE_SB_MAX_MSGS_MET);
    CHECK_HAS(syslog_text(), text);
}
TEST(CFE_EVS_TaskInit__reports_what_it_could_not_do)
{
    CHECK_EXITS(cannot(-1, "CFE_SB_CreatePipe Failed"), 0);
    CHECK_EXITS(cannot(0, "Subscribing to Cmds Failed"), 0);
    CHECK_EXITS(cannot(1, "Subscribing to HK Request Failed"), 0);
}

TEST(CFE_EVS_TaskInit__needs_an_application)
{
    core_up();
    CHECK_INT(CFE_EVS_TaskInit(), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_HAS(syslog_text(), "CFE_ES_GetAppID Failed");
}

/* ---- commands ---- */
#define CMD(type) static CFE_EVS_##type##Cmd_t cmd
#define APP (&CFE_EVS_Global.AppData[5])
/* The test is EVS; application 5 is registered with one filter, 6 is not registered. */
static void ready(void)
{
    core_app("CFE_EVS");
    CHECK_INT(CFE_EVS_TaskInit(), CFE_SUCCESS);
    all_events();
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
    strcpy(app_in(5, CFE_ES_AppState_RUNNING)->AppName, "@{NAV|GNC}@");
    strcpy(app_in(6, CFE_ES_AppState_RUNNING)->AppName, "@{LATE|NEW}@");
    *APP                       = CFE_EVS_Global.AppData[UNIT_APP];
    APP->BinFilters[0].EventID = @{7|70}@, APP->BinFilters[0].Mask = CFE_EVS_FIRST_ONE_STOP, APP->BinFilters[0].Count = 9;
    memset(APP->EventTypesActive, false, sizeof APP->EventTypesActive);
    APP->EventCount = @{44|55}@, APP->SquelchedCount = @{4|5}@;
    EVS_AppDataSetUsed(APP, CFE_ES_AppRecordGetID(&CFE_ES_Global.AppTable[5]));
}
/* The command CC names an application: one that EVS does not know, and one that nobody knows. */
#define CHECK_NAMES(function, cc)                                            \
    do { strcpy(cmd.Payload.AppName, "@{LATE|NEW}@");                        \
         CHECK_INT(function(&cmd), CFE_EVS_APP_NOT_REGISTERED);              \
         CHECK_HAS(event(CFE_EVS_ERR_APPNOREGS_EID), "@{LATE|NEW}@ not registered with EVS"); \
         CHECK_HAS(event(CFE_EVS_ERR_APPNOREGS_EID), "CC = " #cc);           \
         strcpy(cmd.Payload.AppName, "@{nav|gnc}@");                         \
         CHECK_INT(function(&cmd), CFE_ES_ERR_NAME_NOT_FOUND);               \
         CHECK_HAS(event(CFE_EVS_ERR_NOAPPIDFOUND_EID), "nable to retrieve application ID for @{nav|gnc}@: CC = " #cc); \
         strcpy(cmd.Payload.AppName, "@{NAV|GNC}@"); } while (0)

TEST(CFE_EVS_AddEventFilterCmd__adds_up_to_eight_filters)
{
    CMD(AddEventFilter);
    ready();
    CHECK_NAMES(CFE_EVS_AddEventFilterCmd, 15);
    cmd.Payload.EventID = @{12|21}@, cmd.Payload.Mask = @{0xFFF0|1}@;
    CHECK_INT(CFE_EVS_AddEventFilterCmd(&cmd), CFE_SUCCESS);
    CHECK_HAS(event(CFE_EVS_ADDFILTER_EID), "AppName = @{NAV|GNC}@, EventID = 0x@{0000000c|00000015}@, Mask = 0x@{fff0|0001}@");
    CHECK_INT(APP->BinFilters[1].EventID, @{12|21}@);
    CHECK_INT(APP->BinFilters[1].Mask, @{0xFFF0|1}@);
    CHECK_INT(APP->BinFilters[1].Count, 0);
    CHECK_INT(CFE_EVS_AddEventFilterCmd(&cmd), CFE_EVS_EVT_NOT_REGISTERED);
    CHECK_HAS(event(CFE_EVS_EVT_FILTERED_EID), "is already registered for filtering");
    for (int i = 2; i < 8; i++)
    {
        cmd.Payload.EventID++;
        CHECK_INT(CFE_EVS_AddEventFilterCmd(&cmd), CFE_SUCCESS);
    }
    cmd.Payload.EventID++;
    CHECK_INT(CFE_EVS_AddEventFilterCmd(&cmd), CFE_EVS_APP_FILTER_OVERLOAD);
    CHECK_HAS(event(CFE_EVS_ERR_MAXREGSFILTER_EID), "max = 8");
}

TEST(CFE_EVS_DeleteEventFilterCmd__frees_the_filter)
{
    CMD(DeleteEventFilter);
    ready();
    CHECK_NAMES(CFE_EVS_DeleteEventFilterCmd, 16);
    cmd.Payload.EventID = @{7|70}@;
    CHECK_INT(CFE_EVS_DeleteEventFilterCmd(&cmd), CFE_SUCCESS);
    CHECK_HAS(event(CFE_EVS_DELFILTER_EID), "AppName = @{NAV|GNC}@, EventID = 0x@{00000007|00000046}@");
    CHECK(APP->BinFilters[0].EventID == 0xFFFF && APP->BinFilters[0].Mask == 0 && APP->BinFilters[0].Count == 0);
    CHECK_INT(CFE_EVS_DeleteEventFilterCmd(&cmd), CFE_EVS_EVT_NOT_REGISTERED);
    CHECK_HAS(event(CFE_EVS_ERR_EVTIDNOREGS_EID), "@{NAV Event ID 7|GNC Event ID 70}@ not registered for filtering: CC = 16");
}

TEST(CFE_EVS_SetFilterCmd__changes_the_mask)
{
    CMD(SetFilter);
    ready();
    CHECK_NAMES(CFE_EVS_SetFilterCmd, 10);
    cmd.Payload.EventID = @{7|70}@, cmd.Payload.Mask = @{3|0xFF00}@;
    CHECK_INT(CFE_EVS_SetFilterCmd(&cmd), CFE_SUCCESS);
    CHECK_HAS(event(CFE_EVS_SETFILTERMSK_EID), "AppName=@{NAV|GNC}@, EventID=0x@{00000007|00000046}@, Mask=0x@{0003|ff00}@");
    CHECK_INT(APP->BinFilters[0].Mask, @{3|0xFF00}@);
    CHECK_INT(APP->BinFilters[0].Count, 9);
    cmd.Payload.EventID = @{8|71}@;
    CHECK_INT(CFE_EVS_SetFilterCmd(&cmd), CFE_EVS_EVT_NOT_REGISTERED);
    CHECK_HAS(event(CFE_EVS_ERR_EVTIDNOREGS_EID), "@{NAV Event ID 8|GNC Event ID 71}@ not registered for filtering: CC = 10");
}

TEST(CFE_EVS_ResetFilterCmd__starts_counting_anew)
{
    CMD(ResetFilter);
    ready();
    APP->BinFilters[1] = (EVS_BinFilter_t) { .EventID = 1, .Count = 6 };
    CHECK_NAMES(CFE_EVS_ResetFilterCmd, 13);
    cmd.Payload.EventID = @{7|70}@;
    CHECK_INT(CFE_EVS_ResetFilterCmd(&cmd), CFE_SUCCESS);
    CHECK_HAS(event(CFE_EVS_RSTFILTER_EID), "AppName = @{NAV|GNC}@, EventID = 0x@{00000007|00000046}@");
    CHECK_INT(APP->BinFilters[0].Count, 0);
    CHECK_INT(APP->BinFilters[0].Mask, CFE_EVS_FIRST_ONE_STOP);
    CHECK_INT(APP->BinFilters[1].Count, 6);
    cmd.Payload.EventID = @{8|71}@;
    CHECK_INT(CFE_EVS_ResetFilterCmd(&cmd), CFE_EVS_EVT_NOT_REGISTERED);
    CHECK_HAS(event(CFE_EVS_ERR_EVTIDNOREGS_EID), "@{NAV Event ID 8|GNC Event ID 71}@ not registered for filtering: CC = 13");
}

TEST(CFE_EVS_ResetAllFiltersCmd__starts_counting_anew)
{
    CMD(ResetAllFilters);
    ready();
    for (int i = 0; i < 8; i++)
        APP->BinFilters[i].Count = i + 1;
    CHECK_NAMES(CFE_EVS_ResetAllFiltersCmd, 14);
    CHECK_INT(CFE_EVS_ResetAllFiltersCmd(&cmd), CFE_SUCCESS);
    CHECK_HAS(event(CFE_EVS_RSTALLFILTER_EID), "AppName = @{NAV|GNC}@");
    for (int i = 0; i < 8; i++)
        CHECK_INT(APP->BinFilters[i].Count, 0);
    CHECK_INT(APP->BinFilters[0].EventID, @{7|70}@);
}

TEST(CFE_EVS_ResetAppCounterCmd__clears_the_counters_of_the_application)
{
    CMD(ResetAppCounter);
    ready();
    CHECK_NAMES(CFE_EVS_ResetAppCounterCmd, 9);
    CHECK_INT(CFE_EVS_ResetAppCounterCmd(&cmd), CFE_SUCCESS);
    CHECK_HAS(event(CFE_EVS_RSTEVTCNT_EID), "AppName = @{NAV|GNC}@");
    CHECK_INT(APP->EventCount, 0);
    CHECK_INT(APP->SquelchedCount, 0);
    CHECK(CFE_EVS_Global.AppData[UNIT_APP].EventCount > 0);
}

TEST(CFE_EVS_DisableAppEventsCmd__silences_the_application)
{
    CMD(DisableAppEvents);
    ready();
    CHECK_NAMES(CFE_EVS_DisableAppEventsCmd, 8);
    CHECK_INT(APP->ActiveFlag, true);
    CHECK_INT(CFE_EVS_DisableAppEventsCmd(&cmd), CFE_SUCCESS);
    CHECK_HAS(event(CFE_EVS_DISAPPEVT_EID), "AppName = @{NAV|GNC}@");
    CHECK_INT(APP->ActiveFlag, false);
    CHECK_INT(CFE_EVS_Global.AppData[UNIT_APP].ActiveFlag, true);
}

TEST(CFE_EVS_EnableAppEventsCmd__lets_the_application_speak)
{
    CMD(EnableAppEvents);
    ready();
    APP->ActiveFlag = false;
    CHECK_NAMES(CFE_EVS_EnableAppEventsCmd, 7);
    CHECK_INT(APP->ActiveFlag, false);
    CHECK_INT(CFE_EVS_EnableAppEventsCmd(&cmd), CFE_SUCCESS);
    CHECK_HAS(event(CFE_EVS_ENAAPPEVT_EID), "AppName = @{NAV|GNC}@");
    CHECK_INT(APP->ActiveFlag, true);
}

static int types(const EVS_AppData_t *app) { return app->EventTypesActive[0] + 2 * app->EventTypesActive[1] + 4 * app->EventTypesActive[2] + 8 * app->EventTypesActive[3]; }

TEST(CFE_EVS_EnableAppEventTypeCmd__turns_types_on)
{
    CMD(EnableAppEventType);
    ready();
    CHECK_NAMES(CFE_EVS_EnableAppEventTypeCmd, 5);
    APP->EventTypesActive[1] = true;
    cmd.Payload.BitMask      = @{9|4}@;
    CHECK_INT(CFE_EVS_EnableAppEventTypeCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(types(APP), @{11|6}@);
    CHECK_HAS(event(CFE_EVS_ENAAPPEVTTYPE_EID), "AppName = @{NAV|GNC}@, EventType Bit Mask = 0x@{09|04}@");
    cmd.Payload.BitMask = @{0|16}@;
    CHECK_INT(CFE_EVS_EnableAppEventTypeCmd(&cmd), CFE_EVS_INVALID_PARAMETER);
    CHECK_HAS(event(CFE_EVS_ERR_INVALID_BITMASK_EID), "CC = 5");
    CHECK_INT(types(APP), @{11|6}@);
}

TEST(CFE_EVS_DisableAppEventTypeCmd__turns_types_off)
{
    CMD(DisableAppEventType);
    ready();
    CHECK_NAMES(CFE_EVS_DisableAppEventTypeCmd, 6);
    memset(APP->EventTypesActive, true, sizeof APP->EventTypesActive);
    cmd.Payload.BitMask = @{9|4}@;
    CHECK_INT(CFE_EVS_DisableAppEventTypeCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(types(APP), @{6|11}@);
    CHECK_HAS(event(CFE_EVS_DISAPPENTTYPE_EID), "AppName = @{NAV|GNC}@, EventType Bit Mask = 0x@{09|04}@");
    cmd.Payload.BitMask = @{0|16}@;
    CHECK_INT(CFE_EVS_DisableAppEventTypeCmd(&cmd), CFE_EVS_INVALID_PARAMETER);
    CHECK_HAS(event(CFE_EVS_ERR_INVALID_BITMASK_EID), "CC = 6");
    CHECK_INT(types(APP), @{6|11}@);
}

TEST(CFE_EVS_EnableEventTypeCmd__turns_types_on_for_all)
{
    CMD(EnableEventType);
    ready();
    CFE_EVS_Global.AppData[UNIT_APP].EventTypesActive[3] = false;
    cmd.Payload.BitMask                                  = @{10|8}@;
    CHECK_INT(CFE_EVS_EnableEventTypeCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(types(APP), @{10|8}@);
    CHECK_INT(types(&CFE_EVS_Global.AppData[UNIT_APP]), 15);
    CHECK_INT(types(&CFE_EVS_Global.AppData[6]), 0); /* not registered */
    CHECK_HAS(event(CFE_EVS_ENAEVTTYPE_EID), "Event Type Bit Mask = 0x@{0a|08}@");
    cmd.Payload.BitMask = @{0|16}@;
    CHECK_INT(CFE_EVS_EnableEventTypeCmd(&cmd), CFE_EVS_INVALID_PARAMETER);
    CHECK_HAS(event(CFE_EVS_ERR_INVALID_BITMASK_EID), "CC = 2");
}

TEST(CFE_EVS_DisableEventTypeCmd__turns_types_off_for_all)
{
    CMD(DisableEventType);
    ready();
    memset(APP->EventTypesActive, true, sizeof APP->EventTypesActive);
    memset(CFE_EVS_Global.AppData[6].EventTypesActive, true, 4);
    cmd.Payload.BitMask = @{10|8}@;
    CHECK_INT(CFE_EVS_DisableEventTypeCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(types(APP), @{5|7}@);
    CHECK_INT(types(&CFE_EVS_Global.AppData[UNIT_APP]), @{5|7}@);
    CHECK_INT(types(&CFE_EVS_Global.AppData[6]), 15);
    CHECK_HAS(event(CFE_EVS_DISEVTTYPE_EID), "Event Type Bit Mask = 0x@{0a|08}@");
    cmd.Payload.BitMask = @{0|16}@;
    CHECK_INT(CFE_EVS_DisableEventTypeCmd(&cmd), CFE_EVS_INVALID_PARAMETER);
    CHECK_HAS(event(CFE_EVS_ERR_INVALID_BITMASK_EID), "CC = 3");
}

#define PORTS CFE_EVS_Global.EVS_TlmPkt.Payload.OutputPort
TEST(CFE_EVS_EnablePortsCmd__turns_ports_on)
{
    CMD(EnablePorts);
    ready();
    cmd.Payload.BitMask = @{6|8}@;
    CHECK_INT(CFE_EVS_EnablePortsCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(PORTS, @{7|9}@); /* the first one is on by default */
    CHECK_HAS(event(CFE_EVS_ENAPORT_EID), "Port Bit Mask = 0x@{06|08}@");
    cmd.Payload.BitMask = @{0|16}@;
    CHECK_INT(CFE_EVS_EnablePortsCmd(&cmd), CFE_EVS_INVALID_PARAMETER);
    CHECK_HAS(event(CFE_EVS_ERR_INVALID_BITMASK_EID), "CC = 11");
    CHECK_INT(PORTS, @{7|9}@);
}

TEST(CFE_EVS_DisablePortsCmd__turns_ports_off)
{
    CMD(DisablePorts);
    ready();
    PORTS               = 15;
    cmd.Payload.BitMask = @{6|8}@;
    CHECK_INT(CFE_EVS_DisablePortsCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(PORTS, @{9|7}@);
    CHECK_HAS(event(CFE_EVS_DISPORT_EID), "Port Bit Mask = 0x@{06|08}@");
    cmd.Payload.BitMask = @{0|16}@;
    CHECK_INT(CFE_EVS_DisablePortsCmd(&cmd), CFE_EVS_INVALID_PARAMETER);
    CHECK_HAS(event(CFE_EVS_ERR_INVALID_BITMASK_EID), "CC = 12");
    CHECK_INT(PORTS, @{9|7}@);
}

TEST(CFE_EVS_CleanUpApp__forgets_the_application)
{
    ready();
    CHECK_INT(CFE_EVS_CleanUpApp(CFE_ES_APPID_BASE + 5 + 32), CFE_SUCCESS); /* a later one in the same place */
    CHECK(EVS_AppDataIsUsed(APP));
    CHECK_INT(CFE_EVS_CleanUpApp(CFE_ES_APPID_BASE + 5), CFE_SUCCESS);
    CHECK(!EVS_AppDataIsUsed(APP));
    CHECK_INT(CFE_EVS_CleanUpApp(CFE_ES_APPID_BASE + 6), CFE_SUCCESS); /* never registered */
    CHECK_INT(CFE_EVS_CleanUpApp(@{0|5}@), CFE_EVS_APP_ILLEGAL_APP_ID);
}

TEST(CFE_EVS_ClearLogCmd__empties_the_log)
{
    CMD(ClearLog);
    ready();
    CHECK(CFE_EVS_Global.EVS_LogPtr->LogCount > 0);
    CHECK_INT(CFE_EVS_ClearLogCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(CFE_EVS_Global.EVS_LogPtr->LogCount, 0);
}

TEST(CFE_EVS_EventTypeToArrayIndex__counts_from_the_debug_type)
{
    CHECK_INT(CFE_EVS_EventTypeToArrayIndex(CFE_EVS_EventType_DEBUG), 0);
    CHECK_INT(CFE_EVS_EventTypeToArrayIndex(CFE_EVS_EventType_@{INFORMATION|ERROR}@), @{1|2}@);
    CHECK_INT(CFE_EVS_EventTypeToArrayIndex(CFE_EVS_EventType_CRITICAL), 3);
}

TEST(CFE_EVS_GetTypeEnable__tells_which_types_the_caller_may_send)
{
    core_app("A");
    CHECK(!CFE_EVS_GetTypeEnable(CFE_EVS_EventType_DEBUG)); /* as configured */
    CHECK(CFE_EVS_GetTypeEnable(CFE_EVS_EventType_@{INFORMATION|CRITICAL}@));
    CFE_EVS_Global.AppData[UNIT_APP].EventTypesActive[2] = false;
    CHECK(!CFE_EVS_GetTypeEnable(CFE_EVS_EventType_ERROR));
    memset(&CFE_EVS_Global.AppData[UNIT_APP + 1], 0xFF, sizeof(EVS_AppData_t));
    CHECK(!CFE_EVS_GetTypeEnable(@{5|0}@)); /* no such type */
    CFE_ES_AppRecordSetFree(&CFE_ES_Global.AppTable[UNIT_APP]);
    CHECK(!CFE_EVS_GetTypeEnable(CFE_EVS_EventType_INFORMATION));
}

TEST(CFE_EVS_NoopCmd__tells_the_version)
{
    CMD(Noop);
    ready();
    CHECK_INT(CFE_EVS_NoopCmd(&cmd), CFE_SUCCESS);
    CHECK_HAS(event(CFE_EVS_NOOP_EID), "No-op Cmd Rcvd: CFE_EVS");
    CHECK_HAS(event(CFE_EVS_NOOP_EID), CFE_SRC_VERSION);
}

TEST(CFE_EVS_ResetCountersCmd__clears_the_counters)
{
    CMD(ResetCounters);
    ready();
    CFE_EVS_HousekeepingTlm_Payload_t *hk = &CFE_EVS_Global.EVS_TlmPkt.Payload;
    hk->CommandCounter = @{1|11}@, hk->CommandErrorCounter = @{2|12}@, hk->MessageSendCounter = 3, hk->MessageTruncCounter = @{4|14}@, hk->UnregisteredAppCounter = @{5|15}@;
    CHECK_INT(CFE_EVS_ResetCountersCmd(&cmd), CFE_STATUS_NO_COUNTER_INCREMENT);
    CHECK(hk->CommandCounter == 0 && hk->CommandErrorCounter == 0 && hk->MessageTruncCounter == 0 && hk->UnregisteredAppCounter == 0);
    CHECK_INT(hk->MessageSendCounter, 1); /* the event about it */
    CHECK_HAS(event(CFE_EVS_RSTCNT_EID), "Reset Counters Command Received");
}

TEST(CFE_EVS_SendHkCmd__sends_the_state_of_the_applications)
{
    CMD(SendHk);
    ready();
    hear(CFE_EVS_HK_TLM_MID);
    CFE_EVS_Log_t *log = CFE_EVS_Global.EVS_LogPtr;
    log->LogFullFlag = true, log->LogMode = CFE_EVS_LogMode_@{OVERWRITE|DISCARD}@, log->LogOverflowCounter = @{321|654}@;
    APP->ActiveFlag = false;
    CHECK_INT(CFE_EVS_SendHkCmd(&cmd), CFE_STATUS_NO_COUNTER_INCREMENT);
    const CFE_EVS_HousekeepingTlm_t *hk = heard(CFE_EVS_HK_TLM_MID);
    CHECK(hk != NULL);
    CHECK_INT(hk->Payload.LogFullFlag, true);
    CHECK_INT(hk->Payload.LogMode, CFE_EVS_LogMode_@{OVERWRITE|DISCARD}@);
    CHECK_INT(hk->Payload.LogOverflowCounter, @{321|654}@);
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(hk->Payload.AppData[0].AppID), CFE_ES_APPID_BASE + 5);
    CHECK_INT(hk->Payload.AppData[0].AppEnableStatus, false);
    CHECK_INT(hk->Payload.AppData[0].AppMessageSentCounter, @{44|55}@);
    CHECK_INT(hk->Payload.AppData[0].AppMessageSquelchedCounter, @{4|5}@);
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(hk->Payload.AppData[1].AppID), CFE_ES_APPID_BASE + UNIT_APP);
    CHECK_INT(hk->Payload.AppData[1].AppEnableStatus, true);
    CHECK_ZERO(hk->Payload.AppData[2]);
    for (int i = 0; i < 32; i++) /* more than the packet holds */
        EVS_AppDataSetUsed(&CFE_EVS_Global.AppData[i], CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + i)));
    CHECK_INT(CFE_EVS_SendHkCmd(&cmd), CFE_STATUS_NO_COUNTER_INCREMENT);
    CHECK((hk = heard(CFE_EVS_HK_TLM_MID)) != NULL);
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(hk->Payload.AppData[15].AppID), CFE_ES_APPID_BASE + 15);
    CHECK_ZERO(CFE_EVS_Global.AppData[UNIT_APP + 5].BinFilters); /* what follows the packet is untouched */
}

TEST_XFAIL(CFE_EVS_SendHkCmd__clears_every_unused_entry, "only the first unused entry is cleared")
{
    CMD(SendHk);
    ready();
    hear(CFE_EVS_HK_TLM_MID);
    memset(CFE_EVS_Global.EVS_TlmPkt.Payload.AppData, @{0xFF|1}@, sizeof CFE_EVS_Global.EVS_TlmPkt.Payload.AppData); /* earlier applications */
    CHECK_INT(CFE_EVS_SendHkCmd(&cmd), CFE_STATUS_NO_COUNTER_INCREMENT);
    const CFE_EVS_HousekeepingTlm_t *hk = heard(CFE_EVS_HK_TLM_MID);
    CHECK(hk != NULL);
    for (int i = 2; i < 16; i++)
        CHECK(!CFE_RESOURCEID_TEST_DEFINED(hk->Payload.AppData[i].AppID) && hk->Payload.AppData[i].AppMessageSentCounter == 0);
}

TEST(CFE_EVS_SetEventFormatModeCmd__sets_the_format)
{
    CMD(SetEventFormatMode);
    ready();
    for (int i = 0; i < 2; i++)
    {
        cmd.Payload.MsgFormat = i ? CFE_EVS_MsgFormat_@{LONG|SHORT}@ : CFE_EVS_MsgFormat_@{SHORT|LONG}@;
        CHECK_INT(CFE_EVS_SetEventFormatModeCmd(&cmd), CFE_SUCCESS);
        CHECK_INT(CFE_EVS_Global.EVS_TlmPkt.Payload.MessageFormatMode, cmd.Payload.MsgFormat);
        CHECK_HAS(event(CFE_EVS_SETEVTFMTMOD_EID), i ? "Mode = 0x@{01|00}@" : "Mode = 0x@{00|01}@");
    }
    cmd.Payload.MsgFormat = @{2|0xFF}@;
    CHECK_INT(CFE_EVS_SetEventFormatModeCmd(&cmd), CFE_EVS_INVALID_PARAMETER);
    CHECK_HAS(event(CFE_EVS_ERR_ILLEGALFMTMOD_EID), "Invalid Event Format Mode = 0x@{02|ff}@");
    CHECK_INT(CFE_EVS_Global.EVS_TlmPkt.Payload.MessageFormatMode, CFE_EVS_MsgFormat_@{LONG|SHORT}@);
}

TEST(CFE_EVS_WriteAppDataFileCmd__writes_the_registered_applications)
{
    CMD(WriteAppDataFile);
    struct { CFE_FS_Header_t header; CFE_EVS_AppDataFile_t app[3]; } got;
    ready();
    APP->EventTypesActive[@{1|3}@] = true;
    strcpy(cmd.Payload.AppDataFilename, "/cf/@{evs|e2}@.dat");
    CHECK_INT(CFE_EVS_WriteAppDataFileCmd(&cmd), CFE_SUCCESS);
    CHECK_STR(event(CFE_EVS_WRDAT_EID), "Write App Data Command: 2 application data entries written to /cf/@{evs|e2}@.dat");
    int fd = open("cf/@{evs|e2}@.dat", O_RDONLY);
    CHECK_INT(read(fd, &got, sizeof got), sizeof got.header + 2 * sizeof got.app[0]);
    close(fd);
    CHECK_INT(got.header.SubType, __builtin_bswap32(CFE_FS_SubType_EVS_APPDATA));
    CHECK_STR(got.app[0].AppName, "@{NAV|GNC}@");
    CHECK_INT(got.app[0].ActiveFlag, true);
    CHECK_INT(got.app[0].EventTypesActiveFlag, @{2|8}@);
    CHECK_INT(got.app[0].EventCount, @{44|55}@);
    CHECK_INT(got.app[0].SquelchedCount, @{4|5}@);
    CHECK_INT(got.app[0].Filters[0].EventID, @{7|70}@);
    CHECK_INT(got.app[0].Filters[0].Count, 9);
    CHECK_STR(got.app[1].AppName, "CFE_EVS");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
}

TEST(CFE_EVS_WriteAppDataFileCmd__reports_a_file_it_cannot_write)
{
    CMD(WriteAppDataFile);
    ready();
    CHECK_INT(CFE_EVS_WriteAppDataFileCmd(&cmd), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    CHECK_HAS(event(CFE_EVS_ERR_CRDATFILE_EID), "filename = /ram/cfe_evs_app.dat"); /* the configured one */
    strcpy(cmd.Payload.AppDataFilename, "/cf/");
    CHECK_INT(CFE_EVS_WriteAppDataFileCmd(&cmd), CFE_FS_INVALID_PATH);
    CHECK_HAS(event(CFE_EVS_ERR_CRDATFILE_EID), "CFE_FS_ParseInputFileNameEx() = 0x");
    strcpy(cmd.Payload.AppDataFilename, "/cf/e.dat");
    file_limit(@{20|63}@);
    int32 header = CFE_EVS_WriteAppDataFileCmd(&cmd);
    file_limit(64 + sizeof(CFE_EVS_AppDataFile_t) + @{0|9}@);
    int32 body = CFE_EVS_WriteAppDataFileCmd(&cmd);
    file_limit(0);
    CHECK_INT(header, CFE_EVS_FILE_WRITE_ERROR);
    CHECK_INT(body, CFE_EVS_FILE_WRITE_ERROR);
    CHECK_HAS(event(CFE_EVS_ERR_WRDATFILE_EID), "At entry = 1, OS_write = ");
    CHECK_STR(event(CFE_EVS_WRDAT_EID), "");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
}
