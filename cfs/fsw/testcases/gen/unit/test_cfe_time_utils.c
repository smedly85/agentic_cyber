#include "cfe/modules/time/fsw/src/cfe_time_utils.c"
#include "unit.h"
#include "cfe_core_resourceid_basevalues.h"
#include "cfe_psp_memory.h"

static CFE_TIME_ResetVars_t *kept(void) { return &((CFE_ES_ResetData_t *)CFE_PSP_ReservedMemoryMap.ResetMemory.BlockPtr)->TimeResetVars; }
static void keep_times(void)
{
    psp_up();
    *kept() = (CFE_TIME_ResetVars_t) { .Signature = CFE_TIME_RESET_SIGNATURE, .LeapSeconds = @{33|38}@, .ClockSignal = CFE_TIME_ToneSignalSelect_@{REDUNDANT|PRIMARY}@,
                                       .CurrentMET = { @{4000|50}@, 1 }, .CurrentSTCF = { @{70|80}@, 2 }, .CurrentDelay = { @{0|3}@, 4 } };
}
static void check_defaults(int status)
{
    volatile CFE_TIME_ReferenceState_t *r = CFE_TIME_GetReferenceState();
    CHECK_INT(CFE_TIME_Global.DataStoreStatus, status);
    CHECK_INT(r->AtToneMET.Seconds, 1000);
    CHECK_INT(r->AtToneMET.Subseconds, 0);
    CHECK_INT(r->AtToneSTCF.Seconds, 1000000);
    CHECK_INT(r->AtToneLeapSeconds, 37);
    CHECK_INT(r->AtToneDelay.Seconds, 0);
    CHECK_INT(r->AtToneDelay.Subseconds, 0);
    CHECK_INT(CFE_TIME_Global.ClockSignal, CFE_TIME_ToneSignalSelect_PRIMARY);
}

TEST(CFE_TIME_QueryResetVars__takes_up_the_times_from_before_the_reset)
{
    keep_times();
    CFE_TIME_QueryResetVars();
    volatile CFE_TIME_ReferenceState_t *r = CFE_TIME_GetReferenceState();
    CHECK_INT(CFE_TIME_Global.DataStoreStatus, CFE_TIME_RESET_AREA_EXISTING);
    CHECK_INT(r->AtToneMET.Seconds, @{4000|50}@);
    CHECK_INT(r->AtToneMET.Subseconds, 1);
    CHECK_INT(r->AtToneSTCF.Seconds, @{70|80}@);
    CHECK_INT(r->AtToneDelay.Seconds, @{0|3}@);
    CHECK_INT(r->AtToneDelay.Subseconds, 4);
    CHECK_INT(r->AtToneLeapSeconds, @{33|38}@);
    CHECK_INT(CFE_TIME_Global.ClockSignal, CFE_TIME_ToneSignalSelect_@{REDUNDANT|PRIMARY}@);
}
TEST(CFE_TIME_QueryResetVars__starts_from_the_defaults_otherwise)
{
    keep_times();
    kept()->Signature ^= @{1|0x80000000}@;
    CFE_TIME_QueryResetVars();
    check_defaults(CFE_TIME_RESET_AREA_NEW);
    kept()->Signature   = CFE_TIME_RESET_SIGNATURE;
    kept()->ClockSignal = @{0|77}@;
    CFE_TIME_QueryResetVars();
    check_defaults(CFE_TIME_RESET_AREA_NEW);
}

TEST(CFE_TIME_LatchClock__reads_the_local_clock)
{
    OS_time_t before, after;
    CFE_PSP_GetTime(&before);
    usleep(@{2000|5000}@);
    CFE_TIME_SysTime_t now = CFE_TIME_LatchClock();
    usleep(@{2000|5000}@);
    CFE_PSP_GetTime(&after);
    CFE_TIME_SysTime_t from = { OS_TimeGetTotalSeconds(before), OS_TimeGetSubsecondsPart(before) }, to = { OS_TimeGetTotalSeconds(after), OS_TimeGetSubsecondsPart(after) };
    CHECK_INT(CFE_TIME_Compare(from, now), CFE_TIME_A_LT_B);
    CHECK_INT(CFE_TIME_Compare(now, to), CFE_TIME_A_LT_B);
}

TEST(CFE_TIME_StartReferenceUpdate__prepares_a_copy_that_is_not_in_use_yet)
{
    CFE_TIME_Global.LastVersionCounter     = @{6|7}@;
    volatile CFE_TIME_ReferenceState_t *now = CFE_TIME_GetReferenceState();
    now->AtToneMET.Seconds = @{11|12}@, now->AtToneSTCF.Seconds = 13, now->AtToneDelay.Subseconds = 14, now->AtToneLatch.Seconds = 15;
    now->AtToneLeapSeconds = 16, now->ClockSetState = @{1|2}@, now->ClockFlyState = 3, now->DelayDirection = @{2|1}@;
    volatile CFE_TIME_ReferenceState_t *next = CFE_TIME_StartReferenceUpdate();
    CHECK(next != now);
    CHECK(CFE_TIME_GetReferenceState() == now);
    CHECK_INT(next->StateVersion, @{7|8}@);
    CHECK_INT(next->AtToneMET.Seconds, @{11|12}@);
    CHECK_INT(next->AtToneSTCF.Seconds, 13);
    CHECK_INT(next->AtToneDelay.Subseconds, 14);
    CHECK_INT(next->AtToneLatch.Seconds, 15);
    CHECK_INT(next->AtToneLeapSeconds, 16);
    CHECK_INT(next->ClockSetState, @{1|2}@);
    CHECK_INT(next->ClockFlyState, 3);
    CHECK_INT(next->DelayDirection, @{2|1}@);
    CFE_TIME_FinishReferenceUpdate(next);
    CHECK(CFE_TIME_GetReferenceState() == next);
}

static void has_id(const void *message, unsigned id, size_t size)
{
    CFE_SB_MsgId_t got;
    CFE_MSG_Size_t n;
    CFE_MSG_GetMsgId(message, &got);
    CFE_MSG_GetSize(message, &n);
    CHECK_INT(CFE_SB_MsgIdToValue(got), id);
    CHECK_INT(n, size);
}

TEST(CFE_TIME_InitData__sets_the_clock_going)
{
    psp_up();
    memset(&CFE_TIME_Global, @{0xFF|0x5A}@, sizeof CFE_TIME_Global);
    CFE_TIME_SysTime_t before = CFE_TIME_LatchClock();
    CFE_TIME_InitData();
    check_defaults(CFE_TIME_RESET_AREA_NEW);
    volatile CFE_TIME_ReferenceState_t *r = CFE_TIME_GetReferenceState();
    CHECK(CFE_TIME_Compare(r->AtToneLatch, before) != CFE_TIME_A_LT_B);
    CHECK_INT(r->ClockSetState, CFE_TIME_SetState_NOT_SET);
    CHECK_INT(r->ClockFlyState, CFE_TIME_FlywheelState_IS_FLY);
    CHECK_INT(r->DelayDirection, CFE_TIME_AdjustDirection_ADD);
    CHECK_INT(CFE_TIME_Global.ServerFlyState, CFE_TIME_FlywheelState_IS_FLY);
    CHECK_INT(CFE_TIME_Global.ClockSource, CFE_TIME_SourceSelect_INTERNAL);
    CHECK_INT(CFE_TIME_Global.PendingState, CFE_TIME_ClockState_INVALID);
    CHECK_INT(CFE_TIME_Global.OneTimeDirection, CFE_TIME_AdjustDirection_ADD);
    CHECK_INT(CFE_TIME_Global.OneHzDirection, CFE_TIME_AdjustDirection_ADD);
    CHECK_INT(CFE_TIME_Global.VirtualMET, 1000);
    CHECK_INT(CFE_TIME_Global.MinElapsed, 0);
    CHECK_INT(CFE_TIME_Global.MaxElapsed, CFE_TIME_Micro2SubSecs(200000));
    CHECK_INT(CFE_TIME_Global.MaxLocalClock.Seconds, CFE_PLATFORM_TIME_MAX_LOCAL_SECS);
    CHECK_INT(CFE_TIME_Global.ToneOverLimit, CFE_TIME_Micro2SubSecs(CFE_PLATFORM_TIME_CFG_TONE_LIMIT));
    CHECK_INT(CFE_TIME_Global.ToneUnderLimit, CFE_TIME_Micro2SubSecs(1000000 - CFE_PLATFORM_TIME_CFG_TONE_LIMIT));
    has_id(&CFE_TIME_Global.HkPacket, CFE_TIME_HK_TLM_MID, sizeof CFE_TIME_Global.HkPacket);
    has_id(&CFE_TIME_Global.DiagPacket, CFE_TIME_DIAG_TLM_MID, sizeof CFE_TIME_Global.DiagPacket);
    has_id(&CFE_TIME_Global.ToneSignalCmd, CFE_TIME_TONE_CMD_MID, sizeof CFE_TIME_Global.ToneSignalCmd);
    has_id(&CFE_TIME_Global.ToneDataCmd, CFE_TIME_DATA_CMD_MID, sizeof CFE_TIME_Global.ToneDataCmd);
    has_id(&CFE_TIME_Global.ToneSendCmd, CFE_TIME_SEND_CMD_MID, sizeof CFE_TIME_Global.ToneSendCmd);
    has_id(&CFE_TIME_Global.LocalOneHzCmd, CFE_TIME_ONEHZ_CMD_MID, sizeof CFE_TIME_Global.LocalOneHzCmd);
}

TEST(CFE_TIME_CalculateTAI__adds_the_correlation_factor)
{
    CFE_TIME_Reference_t r = { .CurrentMET = { @{100|7}@, 0x80000000 }, .AtToneSTCF = { @{1000000|3}@, 0x@{C|8}@0000000 } };
    CFE_TIME_SysTime_t   t = CFE_TIME_CalculateTAI(&r);
    CHECK_INT(t.Seconds, @{1000101|11}@);
    CHECK_INT(t.Subseconds, @{0x40000000|0}@);
}

static volatile CFE_TIME_ReferenceState_t *tone(uint32 back)
{
    psp_up();
    capture();
    CFE_PSP_ModuleInit();
    CHECK_INT(CFE_TIME_EarlyInit(), CFE_SUCCESS);
    volatile CFE_TIME_ReferenceState_t *r = CFE_TIME_StartReferenceUpdate();
    r->AtToneMET         = (CFE_TIME_SysTime_t) { @{500|900}@, 0 };
    r->AtToneSTCF        = (CFE_TIME_SysTime_t) { @{11|22}@, 33 };
    r->AtToneLeapSeconds = @{37|18}@;
    r->AtToneDelay       = (CFE_TIME_SysTime_t) { 0, 0 };
    r->ClockSetState     = CFE_TIME_SetState_WAS_SET;
    r->ClockFlyState     = CFE_TIME_FlywheelState_IS_FLY;
    r->DelayDirection    = CFE_TIME_AdjustDirection_ADD;
    r->AtToneLatch       = CFE_TIME_Subtract(CFE_TIME_LatchClock(), (CFE_TIME_SysTime_t) { back, 0 });
    CFE_TIME_FinishReferenceUpdate(r);
    return r;
}

TEST(CFE_TIME_GetReference__measures_the_time_since_the_tone)
{
    CFE_TIME_Reference_t now;
    if (CFE_TIME_LatchClock().Seconds == 0)
        sleep(1);
    volatile CFE_TIME_ReferenceState_t *r = tone(0);
    usleep(@{100000|150000}@);
    CFE_TIME_GetReference(&now);
    CHECK_INT(now.TimeSinceTone.Seconds, 0);
    CHECK(now.TimeSinceTone.Subseconds > @{420000000|640000000}@); /* of 2^32 a second */
    CHECK_INT(now.CurrentMET.Seconds, @{500|900}@);
    CHECK_INT(now.CurrentMET.Subseconds, now.TimeSinceTone.Subseconds);
    CHECK_INT(CFE_TIME_Compare(now.AtToneLatch, *(CFE_TIME_SysTime_t *)&r->AtToneLatch), CFE_TIME_EQUAL);
    CHECK_INT(now.AtToneMET.Seconds, @{500|900}@);
    CHECK_INT(now.AtToneSTCF.Seconds, @{11|22}@);
    CHECK_INT(now.AtToneSTCF.Subseconds, 33);
    CHECK_INT(now.AtToneLeapSeconds, @{37|18}@);
    CHECK_INT(now.ClockSetState, CFE_TIME_SetState_WAS_SET);
    CHECK_INT(now.ClockFlyState, CFE_TIME_FlywheelState_IS_FLY);
    CHECK_INT(now.DelayDirection, CFE_TIME_AdjustDirection_ADD);
    CHECK_INT(CFE_TIME_Global.GetReferenceFail, false);
}

TEST(CFE_TIME_GetReference__allows_for_a_clock_that_started_again)
{
    CFE_TIME_Reference_t now;
    volatile CFE_TIME_ReferenceState_t *r = tone(0);
    CFE_TIME_SysTime_t   latch    = CFE_TIME_LatchClock();
    CFE_TIME_Global.MaxLocalClock = CFE_TIME_Add(latch, (CFE_TIME_SysTime_t) { @{1000|2000}@, 0 });
    r->AtToneLatch                = CFE_TIME_Add(latch, (CFE_TIME_SysTime_t) { @{990|1995}@, 0 }); /* later than now */
    CFE_TIME_GetReference(&now);
    CHECK_INT(now.TimeSinceTone.Seconds, latch.Seconds + @{10|5}@ + (now.TimeSinceTone.Subseconds < latch.Subseconds));
    CHECK_INT(now.CurrentMET.Seconds, now.TimeSinceTone.Seconds + @{500|900}@);
}

TEST(CFE_TIME_GetReference__gives_up_when_the_state_keeps_changing)
{
    CFE_TIME_Reference_t now;
    tone(0)->StateVersion += @{1|8}@;
    memset(&now, 7, sizeof now);
    CFE_TIME_GetReference(&now);
    CHECK_ZERO(now);
    CHECK_INT(CFE_TIME_Global.GetReferenceFail, true);
}

#define EQUALS(a, seconds, subseconds) CHECK((a).Seconds == (seconds) && (a).Subseconds == (uint32)(subseconds))
#define NOW CFE_TIME_GetReferenceState()

TEST(CFE_TIME_CalculateState__is_valid_only_with_a_good_tone)
{
    CFE_TIME_Reference_t r = { .ClockSetState = CFE_TIME_SetState_WAS_SET, .ClockFlyState = CFE_TIME_FlywheelState_NO_FLY };
    CFE_TIME_Global.ServerFlyState = @{CFE_TIME_FlywheelState_IS_FLY|CFE_TIME_FlywheelState_NO_FLY}@; /* matters to clients alone */
    CHECK_INT(CFE_TIME_CalculateState(&r), CFE_TIME_ClockState_VALID);
    r.ClockFlyState = CFE_TIME_FlywheelState_IS_FLY;
    CHECK_INT(CFE_TIME_CalculateState(&r), CFE_TIME_ClockState_FLYWHEEL);
    r.ClockSetState = CFE_TIME_SetState_NOT_SET;
    CHECK_INT(CFE_TIME_CalculateState(&r), CFE_TIME_ClockState_INVALID);
    r.ClockFlyState = CFE_TIME_FlywheelState_NO_FLY;
    CHECK_INT(CFE_TIME_CalculateState(&r), CFE_TIME_ClockState_INVALID);
}
TEST(CFE_TIME_CalculateUTC__is_tai_without_the_leap_seconds)
{
    CFE_TIME_Reference_t r = { .CurrentMET = { @{100|70}@, 0x80000000 }, .AtToneSTCF = { @{1000000|30}@, 0x@{C|8}@0000000 }, .AtToneLeapSeconds = @{37|-4}@ };
    CFE_TIME_SysTime_t   t = CFE_TIME_CalculateUTC(&r);
    EQUALS(t, @{1000064|105}@, @{0x40000000|0}@);
}
TEST(CFE_TIME_CleanUpApp__forgets_the_callback_of_the_application)
{
    for (int i = 0; i < CFE_PLATFORM_ES_MAX_APPLICATIONS; i++)
        CFE_TIME_Global.SynchCallback[i].Ptr = (CFE_TIME_SynchCallbackPtr_t)abort;
    CHECK_INT(CFE_TIME_CleanUpApp(CFE_ES_APPID_BASE + @{3|31}@), CFE_SUCCESS);
    for (int i = 0; i < CFE_PLATFORM_ES_MAX_APPLICATIONS; i++)
        CHECK_INT(CFE_TIME_Global.SynchCallback[i].Ptr == NULL, i == @{3|31}@);
    CHECK_INT(CFE_TIME_CleanUpApp(@{0|CFE_ES_TASKID_BASE + 3}@), CFE_ES_ERR_RESOURCEID_NOT_VALID);
}

/* What is set, changes the clock at once and nothing else in it. */
static CFE_TIME_ReferenceState_t was;
static uint32                    version;
static void before(void)
{
    tone(0);
    was     = *(CFE_TIME_ReferenceState_t *)NOW;
    version = CFE_TIME_Global.LastVersionCounter;
}
static void only(CFE_TIME_ReferenceState_t expected)
{
    CFE_TIME_ReferenceState_t now = *(CFE_TIME_ReferenceState_t *)NOW;
    CHECK_INT(CFE_TIME_Global.LastVersionCounter, version + 1);
    expected.StateVersion = version + 1;
    CHECK(memcmp(&now, &expected, sizeof now) == 0);
}
TEST(CFE_TIME_SetLeapSeconds__changes_only_them)
{
    before();
    CFE_TIME_SetLeapSeconds(@{38|-5}@);
    CHECK_INT(NOW->AtToneLeapSeconds, @{38|-5}@);
    was.AtToneLeapSeconds = @{38|-5}@;
    only(was);
}
TEST(CFE_TIME_SetSTCF__changes_only_the_correlation_factor)
{
    before();
    CFE_TIME_SetSTCF((CFE_TIME_SysTime_t) { @{77|88}@, @{5|0xFFFFFFFF}@ });
    was.AtToneSTCF = (CFE_TIME_SysTime_t) { @{77|88}@, @{5|0xFFFFFFFF}@ };
    only(was);
}
TEST(CFE_TIME_SetMET__starts_the_mission_time_from_now)
{
    before();
    usleep(2000);
    CFE_TIME_SysTime_t from = CFE_TIME_LatchClock();
    CFE_TIME_SetMET((CFE_TIME_SysTime_t) { @{12345|99}@, @{0x80000000|7}@ });
    EQUALS(NOW->AtToneMET, @{12345|99}@, @{0x80000000|7}@);
    CHECK_INT(CFE_TIME_Global.VirtualMET, @{12345|99}@);
    CHECK(CFE_TIME_Compare(*(CFE_TIME_SysTime_t *)&NOW->AtToneLatch, from) != CFE_TIME_A_LT_B);
    was.AtToneMET   = *(CFE_TIME_SysTime_t *)&NOW->AtToneMET;
    was.AtToneLatch = *(CFE_TIME_SysTime_t *)&NOW->AtToneLatch;
    only(was);
}
TEST(CFE_TIME_SetTime__changes_the_factor_so_that_tai_is_right)
{
    CFE_TIME_Reference_t now;
    before();
    CFE_TIME_SetTime((CFE_TIME_SysTime_t) { @{3000000|100}@, 0 }); /* the second one is before the start of the mission */
    CFE_TIME_GetReference(&now);
    CFE_TIME_SysTime_t late = CFE_TIME_Subtract(CFE_TIME_CalculateTAI(&now), (CFE_TIME_SysTime_t) { @{3000000|100}@, 0 });
    CHECK(late.Seconds < 5);
    was.AtToneSTCF = *(CFE_TIME_SysTime_t *)&NOW->AtToneSTCF;
    only(was);
}
TEST(CFE_TIME_SetAdjust__moves_the_correlation_factor_once)
{
    before();
    CFE_TIME_SetAdjust((CFE_TIME_SysTime_t) { @{5|6}@, 34 }, CFE_TIME_AdjustDirection_ADD);
    was.AtToneSTCF = (CFE_TIME_SysTime_t) { @{16|28}@, 67 };
    only(was);
    CHECK_INT(CFE_TIME_Global.OneTimeDirection, CFE_TIME_AdjustDirection_ADD);
    EQUALS(CFE_TIME_Global.OneTimeAdjust, @{5|6}@, 34);
    version++;
    CFE_TIME_SetAdjust((CFE_TIME_SysTime_t) { @{2|3}@, 68 }, CFE_TIME_AdjustDirection_SUBTRACT);
    was.AtToneSTCF = (CFE_TIME_SysTime_t) { @{13|24}@, 0xFFFFFFFF };
    only(was);
    CHECK_INT(CFE_TIME_Global.OneTimeDirection, CFE_TIME_AdjustDirection_SUBTRACT);
    EQUALS(CFE_TIME_Global.OneTimeAdjust, @{2|3}@, 68);
}
TEST(CFE_TIME_Set1HzAdj__is_kept_for_every_second)
{
    before();
    CFE_TIME_Set1HzAdj((CFE_TIME_SysTime_t) { @{0|1}@, @{500|600}@ }, CFE_TIME_AdjustDirection_@{SUBTRACT|ADD}@);
    EQUALS(CFE_TIME_Global.OneHzAdjust, @{0|1}@, @{500|600}@);
    CHECK_INT(CFE_TIME_Global.OneHzDirection, CFE_TIME_AdjustDirection_@{SUBTRACT|ADD}@);
    CHECK_INT(CFE_TIME_Global.LastVersionCounter, version); /* not yet */
}
TEST(CFE_TIME_SetState__sets_the_clock_or_forces_the_flywheel)
{
    before();
    CFE_TIME_Global.ServerFlyState = CFE_TIME_FlywheelState_NO_FLY;
    NOW->ClockFlyState = was.ClockFlyState = CFE_TIME_FlywheelState_NO_FLY;
    CFE_TIME_SetState(CFE_TIME_ClockState_INVALID);
    was.ClockSetState = CFE_TIME_SetState_NOT_SET;
    only(was);
    version++;
    CFE_TIME_SetState(CFE_TIME_ClockState_FLYWHEEL);
    was.ClockFlyState = CFE_TIME_FlywheelState_IS_FLY;
    only(was);
    CHECK(CFE_TIME_Global.Forced2Fly && CFE_TIME_Global.ServerFlyState == CFE_TIME_FlywheelState_IS_FLY);
    version++;
    CFE_TIME_SetState(CFE_TIME_ClockState_@{VALID|INVALID}@);
    was.ClockSetState = CFE_TIME_SetState_@{WAS|NOT}@_SET; /* it goes on without a tone until one comes */
    only(was);
    CHECK(!CFE_TIME_Global.Forced2Fly);
    CFE_TIME_SetState(CFE_TIME_ClockState_VALID);
    CHECK_INT(NOW->ClockSetState, CFE_TIME_SetState_WAS_SET);
}

TEST(CFE_TIME_UpdateResetVars__keeps_the_times_for_after_a_reset)
{
    CFE_TIME_Reference_t r = { .CurrentMET = { @{11|12}@, 1 }, .AtToneSTCF = { 13, @{2|3}@ }, .AtToneDelay = { @{14|15}@, 4 }, .AtToneLeapSeconds = @{37|-3}@, .AtToneMET = { 99, 99 } };
    tone(0);
    CFE_TIME_Global.ClockSignal = CFE_TIME_ToneSignalSelect_@{REDUNDANT|PRIMARY}@;
    memset(kept(), 0, sizeof *kept());
    CFE_TIME_Global.DataStoreStatus = CFE_TIME_RESET_AREA_ERROR;
    CFE_TIME_UpdateResetVars(&r);
    CHECK_ZERO(*kept());
    CFE_TIME_Global.DataStoreStatus = CFE_TIME_RESET_AREA_@{NEW|EXISTING}@;
    CFE_TIME_UpdateResetVars(&r);
    CHECK_INT(kept()->Signature, CFE_TIME_RESET_SIGNATURE);
    EQUALS(kept()->CurrentMET, @{11|12}@, 1);
    EQUALS(kept()->CurrentSTCF, 13, @{2|3}@);
    EQUALS(kept()->CurrentDelay, @{14|15}@, 4);
    CHECK_INT(kept()->LeapSeconds, @{37|-3}@);
    CHECK_INT(kept()->ClockSignal, CFE_TIME_ToneSignalSelect_@{REDUNDANT|PRIMARY}@);
}

TEST(CFE_TIME_GetHkData__fills_the_housekeeping_packet)
{
    const CFE_TIME_HousekeepingTlm_Payload_t *p = &CFE_TIME_Global.HkPacket.Payload;
    CFE_TIME_Reference_t r = { .CurrentMET = { @{11|12}@, 1 }, .AtToneSTCF = { 13, @{2|3}@ }, .AtToneLeapSeconds = @{37|-3}@, .ClockSetState = CFE_TIME_SetState_WAS_SET, .ClockFlyState = CFE_TIME_FlywheelState_@{IS|NO}@_FLY };
    tone(0);
    CFE_TIME_Global.CommandCounter = @{4|5}@, CFE_TIME_Global.CommandErrorCounter = 6;
    CFE_TIME_Global.OneHzAdjust = (CFE_TIME_SysTime_t) { 7, @{8|9}@ };
    CFE_TIME_GetHkData(&r);
    CHECK(p->CommandCounter == @{4|5}@ && p->CommandErrorCounter == 6);
    CHECK_INT(p->ClockStateAPI, CFE_TIME_ClockState_@{FLYWHEEL|VALID}@);
    CHECK_INT(p->ClockStateFlags, CFE_TIME_GetClockInfo());
    CHECK_INT(p->LeapSeconds, @{37|-3}@);
    EQUALS(p->MET, @{11|12}@, 1);
    EQUALS(p->STCF, 13, @{2|3}@);
    EQUALS(p->AdjustmentFactor, 7, @{8|9}@);
}
TEST(CFE_TIME_GetDiagData__fills_the_diagnostic_packet)
{
    const CFE_TIME_DiagnosticTlm_Payload_t *p = &CFE_TIME_Global.DiagPacket.Payload;
    CFE_TIME_Global_t                      *g = &CFE_TIME_Global;
    volatile CFE_TIME_ReferenceState_t     *r = tone(@{3|5}@);
    int                                     n = @{100|200}@;
    CFE_TIME_SysTime_t                      latch = *(CFE_TIME_SysTime_t *)&r->AtToneLatch;
#define NUMBERS(X) X(ToneMatchCounter) X(ToneMatchErrorCounter) X(ToneSignalCounter) X(ToneDataCounter) X(ToneIntCounter) X(ToneIntErrorCounter) \
    X(ToneTaskCounter) X(LocalIntCounter) X(LocalTaskCounter) X(VirtualMET) X(MinElapsed) X(MaxElapsed) X(ToneOverLimit) X(ToneUnderLimit) X(DataStoreStatus) \
    X(ClockSource) X(ClockSignal) X(ServerFlyState) X(OneTimeDirection) X(OneHzDirection)
#define TIMES(X) X(OneTimeAdjust) X(OneHzAdjust) X(ToneSignalLatch) X(ToneDataLatch)
#define SET(field) g->field = n++;
#define SET_TIME(field) g->field.Seconds = n++, g->field.Subseconds = n++;
#define SAME(field) CHECK_INT(p->field, n); n++;
#define SAME_TIME(field) CHECK_INT(p->field.Seconds, n); CHECK_INT(p->field.Subseconds, n + 1); n += 2;
    NUMBERS(SET) TIMES(SET_TIME)
    g->Forced2Fly             = @{true|false}@;
    g->ResetVersionCounter    = g->LastVersionCounter - @{2|1}@;
    CFE_TIME_GetDiagData();
    n = @{100|200}@;
    NUMBERS(SAME) TIMES(SAME_TIME)
    CHECK_INT(p->Forced2Fly, @{true|false}@);
    CHECK_INT(p->VersionCounter, @{2|1}@);
    EQUALS(p->MaxLocalClock, g->MaxLocalClock.Seconds, g->MaxLocalClock.Subseconds);
    EQUALS(p->AtToneMET, @{500|900}@, 0);
    EQUALS(p->AtToneSTCF, @{11|22}@, 33);
    EQUALS(p->AtToneDelay, 0, 0);
    EQUALS(p->AtToneLatch, latch.Seconds, latch.Subseconds);
    CHECK_INT(p->AtToneLeapSeconds, @{37|18}@);
    CHECK(p->ClockSetState == CFE_TIME_SetState_WAS_SET && p->ClockFlyState == CFE_TIME_FlywheelState_IS_FLY && p->DelayDirection == CFE_TIME_AdjustDirection_ADD);
    CHECK_INT(p->ClockStateAPI, CFE_TIME_ClockState_FLYWHEEL);
    CHECK_INT(p->ClockStateFlags, CFE_TIME_GetClockInfo());
    CHECK(p->TimeSinceTone.Seconds >= @{3|5}@ && p->TimeSinceTone.Seconds < @{8|10}@);
    CHECK_INT(CFE_TIME_Compare(p->CurrentLatch, CFE_TIME_Add(latch, p->TimeSinceTone)), CFE_TIME_EQUAL);
    EQUALS(p->CurrentMET, @{500|900}@ + p->TimeSinceTone.Seconds, p->TimeSinceTone.Subseconds);
    CHECK_INT(CFE_TIME_Compare(p->CurrentTAI, CFE_TIME_Add(p->CurrentMET, p->AtToneSTCF)), CFE_TIME_EQUAL);
    EQUALS(p->CurrentUTC, p->CurrentTAI.Seconds - @{37|18}@, p->CurrentTAI.Subseconds);
}
