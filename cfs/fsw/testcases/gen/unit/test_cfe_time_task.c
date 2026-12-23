#include "cfe/modules/time/fsw/src/cfe_time_task.c"
#define UNIT_RESTARTS
#define COUNTS CFE_TIME_Global
#include "core.h"

TEST(CFE_TIME_EarlyInit__sets_up_the_time_data)
{
    psp_up();
    CFE_TIME_Global.CommandCounter = @{5|6}@;
    CHECK_INT(CFE_TIME_EarlyInit(), CFE_SUCCESS);
    CHECK_INT(CFE_TIME_Global.CommandCounter, 0);
    CHECK_INT(CFE_TIME_Global.VirtualMET, 1000);
    CHECK_INT(CFE_TIME_Global.DataStoreStatus, CFE_TIME_RESET_AREA_NEW);
}

TEST(CFE_TIME_TaskMain__serves_its_pipe)
{
    check_core_task(CFE_TIME_TaskMain, "CFE_TIME", &CFE_TIME_Global.CmdPipe, CFE_TIME_CMD_MID, CFE_TIME_NOOP_CC, sizeof(CFE_TIME_NoopCmd_t), &CFE_TIME_Global.CommandCounter, sizeof CFE_TIME_Global.CommandCounter);
}
TEST(CFE_TIME_TaskMain__restarts_the_processor_when_it_cannot_start) { check_core_task_failure(CFE_TIME_TaskMain, "CFE_TIME", "TIME_CMD_PIPE"); }

static uint32 fast_clock(osal_id_t id) { (void)id; usleep(1000); return @{50000|25000}@; } /* fifty times too fast; or 25 */

TEST(CFE_TIME_TaskInit__starts_the_one_second_beat)
{
    osal_id_t        timer;
    CFE_SB_Buffer_t *got;
    uint32           mids[] = { CFE_TIME_SEND_HK_MID, CFE_TIME_TONE_CMD_MID, CFE_TIME_DATA_CMD_MID, CFE_TIME_SEND_CMD_MID, CFE_TIME_CMD_MID };
    core_up();
    as_app("CFE_TIME");
    master_clock(fast_clock);
    CHECK_INT(CFE_TIME_TaskInit(), CFE_SUCCESS);
    CHECK_HAS(event(CFE_TIME_INIT_EID), "cFE TIME Initialized: ");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 2);
    AWAIT(CFE_TIME_Global.LocalIntCounter >= 3 && CFE_TIME_Global.LocalTaskCounter >= 3);
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, CFE_TIME_Global.CmdPipe, 1000), CFE_SUCCESS); /* it hears its own beat */
    CFE_SB_MsgId_t id;
    CFE_MSG_GetMsgId(&got->Msg, &id);
    CHECK_INT(CFE_SB_MsgIdToValue(id), CFE_TIME_ONEHZ_CMD_MID);
    CHECK_INT(OS_TimerGetIdByName(&timer, "cFS-1Hz"), OS_SUCCESS);
    CHECK_INT(OS_TimerDelete(timer), OS_SUCCESS);
    usleep(100000);
    for (int i = 0; i < 5; i++)
    {
        while (CFE_SB_ReceiveBuffer(&got, CFE_TIME_Global.CmdPipe, CFE_SB_POLL) == CFE_SUCCESS)
            ;
        send_command(mids[i], 0, 8);
        CHECK_INT(CFE_SB_ReceiveBuffer(&got, CFE_TIME_Global.CmdPipe, CFE_SB_POLL), CFE_SUCCESS);
    }
}

static void cannot(int left, int32 expected, const char *text)
{
    CFE_SB_PipeId_t other;
    osal_id_t       id;
    core_up();
    if (left != -6)
        as_app("CFE_TIME");
    if (left == -5)
        CHECK_INT(OS_BinSemCreate(&id, "TIME_TONE_SEM", 0, 0), OS_SUCCESS);
    if (left == -4)
        CHECK_INT(OS_BinSemCreate(&id, "TIME_ONEHZ_SEM", 0, 0), OS_SUCCESS);
    if (left == -3)
        start_app(CFE_TIME_Tone1HzTask, "TIME_TONE_TASK", CFE_ES_AppType_EXTERNAL);
    if (left == -2)
        start_app(CFE_TIME_Tone1HzTask, "TIME_ONEHZ_TASK", CFE_ES_AppType_EXTERNAL);
    if (left == -1)
        CHECK_INT(CFE_SB_CreatePipe(&other, 1, "TIME_CMD_PIPE"), CFE_SUCCESS);
    if (left >= 0)
        use_up_routes(left);
    CHECK_INT(CFE_TIME_TaskInit(), expected);
    CHECK_HAS(syslog_text(), text);
}
TEST(CFE_TIME_TaskInit__reports_what_it_could_not_do)
{
    CHECK_EXITS(cannot(-6, CFE_EVS_APP_ILLEGAL_APP_ID, "CFE_EVS_Register Failed"), 0);
    CHECK_EXITS(cannot(-5, CFE_STATUS_EXTERNAL_RESOURCE_FAIL, "Error creating tone semaphore"), 0);
    CHECK_EXITS(cannot(-4, CFE_STATUS_EXTERNAL_RESOURCE_FAIL, "Error creating local semaphore"), 0);
    CHECK_EXITS(cannot(-3, CFE_STATUS_EXTERNAL_RESOURCE_FAIL, "Error creating tone 1Hz child task"), 0);
    CHECK_EXITS(cannot(-2, CFE_STATUS_EXTERNAL_RESOURCE_FAIL, "Error creating local 1Hz child task"), 0);
    CHECK_EXITS(cannot(-1, CFE_SB_PIPE_CR_ERR, "Error creating cmd pipe"), 0);
    CHECK_EXITS(cannot(0, CFE_SB_MAX_MSGS_MET, "Error subscribing to HK Request"), 0);
    CHECK_EXITS(cannot(1, CFE_SB_MAX_MSGS_MET, "Error subscribing to tone cmd"), 0);
    CHECK_EXITS(cannot(2, CFE_SB_MAX_MSGS_MET, "Error subscribing to time data cmd"), 0);
    CHECK_EXITS(cannot(3, CFE_SB_MAX_MSGS_MET, "Error subscribing to fake tone signal cmds"), 0);
    CHECK_EXITS(cannot(4, CFE_SB_MAX_MSGS_MET, "Error subscribing to time at the tone request data cmds"), 0);
    CHECK_EXITS(cannot(5, CFE_SB_MAX_MSGS_MET, "Error subscribing to time task gnd cmds"), 0);
}

/* ---- commands ---- */
#define NOW CFE_TIME_GetReferenceState()
#define EQUALS(a, seconds, subseconds) CHECK((a).Seconds == (seconds) && (a).Subseconds == (uint32)(subseconds))
#define TIME { .Payload = { .Seconds = @{70|900}@, .MicroSeconds = @{250000|500000}@ } } /* a quarter; a half */
#define PARTS @{0x40000000|0x80000000}@
#define TEXT "secs = @{70, usecs = 250000, ssecs = 0x40000000|900, usecs = 500000, ssecs = 0x80000000}@"
static void ready(void)
{
    core_app("CFE_TIME");
    all_events();
    CFE_TIME_SetSTCF((CFE_TIME_SysTime_t) { @{1000|2000}@, 0 });
}
/* A time with a million microseconds or more is refused. */
#define CHECK_LIMIT(function, id, text)                                      \
    do { cmd.Payload.MicroSeconds = 1000000; CHECK_REFUSED(function(&cmd), id, "Invalid " text " -- secs = @{70|900}@, usecs = 1000000"); \
         cmd.Payload.MicroSeconds = @{0xFFFFFFFF|2000000}@; CHECK_REFUSED(function(&cmd), id, "usecs = @{4294967295|2000000}@"); } while (0)

TEST(CFE_TIME_NoopCmd__tells_the_version)
{
    static CFE_TIME_NoopCmd_t cmd;
    ready();
    CHECK_DONE(CFE_TIME_NoopCmd(&cmd), CFE_TIME_NOOP_EID, "No-op Cmd Rcvd: CFE_TIME");
    CHECK_HAS(event(CFE_TIME_NOOP_EID), CFE_SRC_VERSION);
}
TEST(CFE_TIME_ResetCountersCmd__clears_the_counters)
{
    static CFE_TIME_ResetCountersCmd_t cmd;
    CFE_TIME_Global_t                 *g = &CFE_TIME_Global;
    ready();
    g->CommandCounter = g->CommandErrorCounter = g->ToneMatchCounter = g->ToneMatchErrorCounter = g->ToneSignalCounter = g->ToneDataCounter = @{3|200}@;
    g->ToneIntCounter = g->ToneIntErrorCounter = g->ToneTaskCounter = g->LocalIntCounter = g->LocalTaskCounter = g->InternalCount = g->ExternalCount = @{4|100}@;
    g->VirtualMET = @{55|66}@;
    CHECK_INT(CFE_TIME_ResetCountersCmd(&cmd), CFE_SUCCESS);
    CHECK(g->CommandCounter == 0 && g->CommandErrorCounter == 0 && g->ToneMatchCounter == 0 && g->ToneMatchErrorCounter == 0 && g->ToneSignalCounter == 0 && g->ToneDataCounter == 0);
    CHECK(g->ToneIntCounter == 0 && g->ToneIntErrorCounter == 0 && g->ToneTaskCounter == 0 && g->LocalIntCounter == 0 && g->LocalTaskCounter == 0 && g->InternalCount == 0 && g->ExternalCount == 0);
    CHECK_INT(g->ResetVersionCounter, g->LastVersionCounter);
    CHECK_INT(g->VirtualMET, @{55|66}@); /* a clock, not a counter */
    CHECK_STR(event(CFE_TIME_RESET_EID), "Reset Counters command");
}

TEST(CFE_TIME_SetTimeCmd__sets_the_clock)
{
    CFE_TIME_SetTimeCmd_t cmd = TIME;
    ready();
    CHECK_DONE(CFE_TIME_SetTimeCmd(&cmd), CFE_TIME_TIME_EID, "Set Time -- " TEXT);
    CHECK(CFE_TIME_Subtract(CFE_TIME_GetTAI(), (CFE_TIME_SysTime_t) { @{70|900}@, PARTS }).Seconds < 5);
    CHECK_LIMIT(CFE_TIME_SetTimeCmd, CFE_TIME_TIME_ERR_EID, "Time");
}
TEST(CFE_TIME_SetMETCmd__sets_the_mission_time)
{
    CFE_TIME_SetMETCmd_t cmd = TIME;
    ready();
    CHECK_DONE(CFE_TIME_SetMETCmd(&cmd), CFE_TIME_MET_EID, "Set MET -- " TEXT);
    EQUALS(NOW->AtToneMET, @{70|900}@, PARTS);
    EQUALS(NOW->AtToneSTCF, @{1000|2000}@, 0);
    CHECK_LIMIT(CFE_TIME_SetMETCmd, CFE_TIME_MET_ERR_EID, "MET");
    EQUALS(NOW->AtToneMET, @{70|900}@, PARTS);
}
TEST(CFE_TIME_SetSTCFCmd__sets_the_correlation_factor)
{
    CFE_TIME_SetSTCFCmd_t cmd = TIME;
    ready();
    CHECK_DONE(CFE_TIME_SetSTCFCmd(&cmd), CFE_TIME_STCF_EID, "Set STCF -- " TEXT);
    EQUALS(NOW->AtToneSTCF, @{70|900}@, PARTS);
    CHECK_LIMIT(CFE_TIME_SetSTCFCmd, CFE_TIME_STCF_ERR_EID, "STCF");
    EQUALS(NOW->AtToneSTCF, @{70|900}@, PARTS);
}
TEST(CFE_TIME_SetLeapSecondsCmd__sets_them)
{
    CFE_TIME_SetLeapSecondsCmd_t cmd = { .Payload.LeapSeconds = @{38|-2}@ };
    ready();
    CHECK_DONE(CFE_TIME_SetLeapSecondsCmd(&cmd), CFE_TIME_LEAPS_EID, "Set Leap Seconds = @{38|-2}@");
    CHECK_INT(NOW->AtToneLeapSeconds, @{38|-2}@);
}

TEST(CFE_TIME_AdjustImpl__moves_the_correlation_factor)
{
    CFE_TIME_TimeCmd_Payload_t p = { @{70|900}@, @{250000|500000}@ };
    ready();
    CHECK_ANSWER(CFE_TIME_AdjustImpl(&p, CFE_TIME_AdjustDirection_ADD), 1, 0, CFE_TIME_DELTA_EID, "STCF Adjust -- " TEXT ", dir[1=Pos, 2=Neg] = 1");
    EQUALS(NOW->AtToneSTCF, @{1070|2900}@, PARTS);
    p.Seconds++;
    CHECK_ANSWER(CFE_TIME_AdjustImpl(&p, CFE_TIME_AdjustDirection_SUBTRACT), 1, 0, CFE_TIME_DELTA_EID, "dir[1=Pos, 2=Neg] = 2");
    EQUALS(NOW->AtToneSTCF, @{999|1999}@, 0);
    p.MicroSeconds = 1000000;
    CHECK_ANSWER(CFE_TIME_AdjustImpl(&p, CFE_TIME_AdjustDirection_ADD), 0, 1, CFE_TIME_DELTA_ERR_EID, "Invalid STCF Adjust -- secs = @{71|901}@, usecs = 1000000, dir[1=Pos, 2=Neg] = 1");
    EQUALS(NOW->AtToneSTCF, @{999|1999}@, 0);
}
TEST(CFE_TIME_AddAdjustCmd__moves_the_clock_forward)
{
    CFE_TIME_AddAdjustCmd_t cmd = TIME;
    ready();
    CHECK_DONE(CFE_TIME_AddAdjustCmd(&cmd), CFE_TIME_DELTA_EID, TEXT ", dir[1=Pos, 2=Neg] = 1");
    EQUALS(NOW->AtToneSTCF, @{1070|2900}@, PARTS);
    CHECK_LIMIT(CFE_TIME_AddAdjustCmd, CFE_TIME_DELTA_ERR_EID, "STCF Adjust");
}
TEST(CFE_TIME_SubAdjustCmd__moves_the_clock_back)
{
    CFE_TIME_SubAdjustCmd_t cmd = TIME;
    ready();
    CHECK_DONE(CFE_TIME_SubAdjustCmd(&cmd), CFE_TIME_DELTA_EID, TEXT ", dir[1=Pos, 2=Neg] = 2");
    EQUALS(NOW->AtToneSTCF, @{929|1099}@, @{0xC0000000|0x80000000}@);
    CHECK_LIMIT(CFE_TIME_SubAdjustCmd, CFE_TIME_DELTA_ERR_EID, "STCF Adjust");
}
#define RATE { @{0|3}@, @{0x1234|0xABC}@ }
static void check_rate(int direction, const char *text)
{
    EQUALS(CFE_TIME_Global.OneHzAdjust, @{0|3}@, @{0x1234|0xABC}@);
    CHECK_INT(CFE_TIME_Global.OneHzDirection, direction);
    CHECK_STR(event(CFE_TIME_ONEHZ_EID), text);
}
TEST(CFE_TIME_1HzAdjImpl__sets_the_change_for_every_second)
{
    CFE_TIME_OneHzAdjustmentCmd_Payload_t p = RATE;
    ready();
    CHECK_ANSWER(CFE_TIME_1HzAdjImpl(&p, CFE_TIME_AdjustDirection_SUBTRACT), 1, 0, 0, "");
    check_rate(CFE_TIME_AdjustDirection_SUBTRACT, "STCF 1Hz Adjust -- secs = @{0, ssecs = 0x1234|3, ssecs = 0xABC}@, dir[1=Pos, 2=Neg] = 2");
    CHECK_ANSWER(CFE_TIME_1HzAdjImpl(&p, CFE_TIME_AdjustDirection_ADD), 1, 0, 0, "");
    check_rate(CFE_TIME_AdjustDirection_ADD, "STCF 1Hz Adjust -- secs = @{0, ssecs = 0x1234|3, ssecs = 0xABC}@, dir[1=Pos, 2=Neg] = 1");
}
TEST(CFE_TIME_AddOneHzAdjustmentCmd__makes_the_clock_faster)
{
    CFE_TIME_AddOneHzAdjustmentCmd_t cmd = { .Payload = RATE };
    ready();
    CHECK_DONE(CFE_TIME_AddOneHzAdjustmentCmd(&cmd), 0, "");
    check_rate(CFE_TIME_AdjustDirection_ADD, "STCF 1Hz Adjust -- secs = @{0, ssecs = 0x1234|3, ssecs = 0xABC}@, dir[1=Pos, 2=Neg] = 1");
}
TEST(CFE_TIME_SubOneHzAdjustmentCmd__makes_the_clock_slower)
{
    CFE_TIME_SubOneHzAdjustmentCmd_t cmd = { .Payload = RATE };
    ready();
    CHECK_DONE(CFE_TIME_SubOneHzAdjustmentCmd(&cmd), 0, "");
    check_rate(CFE_TIME_AdjustDirection_SUBTRACT, "STCF 1Hz Adjust -- secs = @{0, ssecs = 0x1234|3, ssecs = 0xABC}@, dir[1=Pos, 2=Neg] = 2");
}

/* The delay, the source and the signal can be set in other configurations than this one. */
#define NOT_HERE(what, option) "Set " what " commands invalid without CFE_PLATFORM_TIME_CFG_" option " set to TRUE"
TEST(CFE_TIME_SetDelayImpl__is_for_clients)
{
    CFE_TIME_TimeCmd_Payload_t p = { @{70|900}@, 999999 };
    ready();
    CHECK_ANSWER(CFE_TIME_SetDelayImpl(&p, CFE_TIME_AdjustDirection_@{ADD|SUBTRACT}@), 0, 1, CFE_TIME_DELAY_CFG_EID, NOT_HERE("Delay", "CLIENT"));
    p.MicroSeconds++;
    CHECK_ANSWER(CFE_TIME_SetDelayImpl(&p, CFE_TIME_AdjustDirection_@{ADD|SUBTRACT}@), 0, 1, CFE_TIME_DELAY_ERR_EID, "Invalid Tone Delay -- secs = @{70|900}@, usecs = 1000000");
}
TEST(CFE_TIME_AddDelayCmd__is_for_clients)
{
    CFE_TIME_AddDelayCmd_t cmd = TIME;
    ready();
    CHECK_REFUSED(CFE_TIME_AddDelayCmd(&cmd), CFE_TIME_DELAY_CFG_EID, NOT_HERE("Delay", "CLIENT"));
    CHECK_LIMIT(CFE_TIME_AddDelayCmd, CFE_TIME_DELAY_ERR_EID, "Tone Delay");
}
TEST(CFE_TIME_SubDelayCmd__is_for_clients)
{
    CFE_TIME_SubDelayCmd_t cmd = TIME;
    ready();
    CHECK_REFUSED(CFE_TIME_SubDelayCmd(&cmd), CFE_TIME_DELAY_CFG_EID, NOT_HERE("Delay", "CLIENT"));
    CHECK_LIMIT(CFE_TIME_SubDelayCmd, CFE_TIME_DELAY_ERR_EID, "Tone Delay");
}
TEST(CFE_TIME_SetSourceCmd__is_for_other_configurations)
{
    CFE_TIME_SetSourceCmd_t cmd = { .Payload.TimeSource = CFE_TIME_SourceSelect_INTERNAL };
    ready();
    CHECK_REFUSED(CFE_TIME_SetSourceCmd(&cmd), CFE_TIME_SOURCE_CFG_EID, NOT_HERE("Source", "SOURCE"));
    cmd.Payload.TimeSource = CFE_TIME_SourceSelect_EXTERNAL;
    CHECK_REFUSED(CFE_TIME_SetSourceCmd(&cmd), CFE_TIME_SOURCE_CFG_EID, NOT_HERE("Source", "SOURCE"));
    cmd.Payload.TimeSource = @{3|0x1F}@;
    CHECK_REFUSED(CFE_TIME_SetSourceCmd(&cmd), CFE_TIME_SOURCE_ERR_EID, "Invalid Time Source = 0x@{3|1F}@");
    CHECK_INT(CFE_TIME_Global.ClockSource, CFE_TIME_SourceSelect_INTERNAL);
}
TEST(CFE_TIME_SetSignalCmd__is_for_other_configurations)
{
    CFE_TIME_SetSignalCmd_t cmd = { .Payload.ToneSource = CFE_TIME_ToneSignalSelect_PRIMARY };
    ready();
    CHECK_REFUSED(CFE_TIME_SetSignalCmd(&cmd), CFE_TIME_SIGNAL_CFG_EID, NOT_HERE("Signal", "SIGNAL"));
    cmd.Payload.ToneSource = CFE_TIME_ToneSignalSelect_REDUNDANT;
    CHECK_REFUSED(CFE_TIME_SetSignalCmd(&cmd), CFE_TIME_SIGNAL_CFG_EID, NOT_HERE("Signal", "SIGNAL"));
    cmd.Payload.ToneSource = @{3|0x1F}@;
    CHECK_REFUSED(CFE_TIME_SetSignalCmd(&cmd), CFE_TIME_SIGNAL_ERR_EID, "Invalid Tone Source = 0x@{3|1F}@");
    CHECK_INT(CFE_TIME_Global.ClockSignal, CFE_TIME_ToneSignalSelect_PRIMARY);
}
TEST(CFE_TIME_SetStateCmd__sets_the_state_of_the_clock)
{
    CFE_TIME_SetStateCmd_t cmd = { .Payload.ClockState = CFE_TIME_ClockState_VALID };
    ready();
    NOW->ClockFlyState = CFE_TIME_FlywheelState_NO_FLY;
    CHECK_DONE(CFE_TIME_SetStateCmd(&cmd), CFE_TIME_STATE_EID, "Set Clock State = VALID");
    CHECK_INT(CFE_TIME_GetClockState(), CFE_TIME_ClockState_VALID);
    cmd.Payload.ClockState = CFE_TIME_ClockState_FLYWHEEL;
    CHECK_DONE(CFE_TIME_SetStateCmd(&cmd), CFE_TIME_STATE_EID, "Set Clock State = FLYWHEEL");
    CHECK_INT(CFE_TIME_GetClockState(), CFE_TIME_ClockState_FLYWHEEL);
    cmd.Payload.ClockState = CFE_TIME_ClockState_INVALID;
    CHECK_DONE(CFE_TIME_SetStateCmd(&cmd), CFE_TIME_STATE_EID, "Set Clock State = INVALID");
    CHECK_INT(CFE_TIME_GetClockState(), CFE_TIME_ClockState_INVALID);
    cmd.Payload.ClockState = @{2|100}@;
    CHECK_REFUSED(CFE_TIME_SetStateCmd(&cmd), CFE_TIME_STATE_ERR_EID, "Invalid Clock State = 0x@{2|64}@");
}

TEST(CFE_TIME_SendDiagnosticTlm__sends_the_diagnostic_packet)
{
    static CFE_TIME_SendDiagnosticCmd_t cmd;
    ready();
    hear(CFE_TIME_DIAG_TLM_MID);
    CHECK_DONE(CFE_TIME_SendDiagnosticTlm(&cmd), CFE_TIME_DIAG_EID, "Request diagnostics command");
    const CFE_TIME_DiagnosticTlm_t *m = heard(CFE_TIME_DIAG_TLM_MID);
    CHECK(m != NULL);
    CHECK_INT(m->Payload.AtToneSTCF.Seconds, @{1000|2000}@);
    CHECK_INT(m->Payload.VirtualMET, 1000);
}
TEST(CFE_TIME_SendHkCmd__sends_the_housekeeping_packet_and_keeps_the_time)
{
    static CFE_TIME_SendHkCmd_t cmd;
    ready();
    hear(CFE_TIME_HK_TLM_MID);
    CFE_TIME_ResetVars_t *kept = &CFE_ES_Global.ResetDataPtr->TimeResetVars;
    memset(kept, 0, sizeof *kept);
    CHECK_ANSWER(CHECK_INT(CFE_TIME_SendHkCmd(&cmd), CFE_SUCCESS), 0, 0, 0, "");
    const CFE_TIME_HousekeepingTlm_t *m = heard(CFE_TIME_HK_TLM_MID);
    CHECK(m != NULL);
    CHECK(m->Payload.MET.Seconds >= 1000 && m->Payload.MET.Seconds < 1010);
    CHECK_INT(m->Payload.STCF.Seconds, @{1000|2000}@);
    CHECK_INT(m->Payload.LeapSeconds, 37);
    CHECK_INT(kept->Signature, CFE_TIME_RESET_SIGNATURE);
    EQUALS(kept->CurrentMET, m->Payload.MET.Seconds, m->Payload.MET.Subseconds);
    CHECK_INT(kept->CurrentSTCF.Seconds, @{1000|2000}@);
}
TEST(CFE_TIME_OneHzCmd__runs_the_second_and_makes_the_tone)
{
    static CFE_TIME_OneHzCmd_t cmd;
    ready();
    CFE_TIME_Set1HzAdj((CFE_TIME_SysTime_t) { @{3|4}@, 0 }, CFE_TIME_AdjustDirection_ADD);
    CHECK_INT(CFE_TIME_OneHzCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(NOW->AtToneSTCF.Seconds, @{1003|2004}@);
    CHECK_INT(CFE_TIME_Global.ToneIntCounter + CFE_TIME_Global.ToneIntErrorCounter, 1);
}
TEST(CFE_TIME_ToneDataCmd__takes_the_time_at_the_tone)
{
    static CFE_TIME_ToneDataCmd_t cmd = { .Payload.AtToneMET.Seconds = @{44|45}@ };
    ready();
    CHECK_INT(CFE_TIME_ToneDataCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(CFE_TIME_Global.PendingMET.Seconds, @{44|45}@);
    CHECK_INT(CFE_TIME_Global.ToneDataCounter, 1);
}
TEST(CFE_TIME_ToneSendCmd__sends_the_time_at_the_tone)
{
    static CFE_TIME_FakeToneCmd_t cmd;
    ready();
    hear(CFE_TIME_DATA_CMD_MID);
    CHECK_INT(CFE_TIME_ToneSendCmd(&cmd), CFE_SUCCESS);
    const CFE_TIME_ToneDataCmd_t *m = heard(CFE_TIME_DATA_CMD_MID);
    CHECK(m != NULL);
    CHECK_INT(m->Payload.AtToneSTCF.Seconds, @{1000|2000}@);
}
TEST(CFE_TIME_ToneSignalCmd__is_counted)
{
    static CFE_TIME_ToneSignalCmd_t cmd;
    CFE_TIME_Global.ToneSignalCounter = @{8|9}@;
    CHECK_INT(CFE_TIME_ToneSignalCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(CFE_TIME_Global.ToneSignalCounter, @{9|10}@);
}
