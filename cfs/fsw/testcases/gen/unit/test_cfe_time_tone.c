#include "cfe/modules/time/fsw/src/cfe_time_tone.c"
#include "core.h"

static void semaphores(void)
{
    core_app("CFE_TIME");
    CHECK_INT(OS_BinSemCreate(&CFE_TIME_Global.LocalSemaphore, "LOCAL", 0, 0), OS_SUCCESS);
    CHECK_INT(OS_BinSemCreate(&CFE_TIME_Global.ToneSemaphore, "TONE", 0, 0), OS_SUCCESS);
}
static void check_beat(void (*beat)(void))
{
    semaphores();
    CFE_TIME_Global.LocalIntCounter = @{4|40}@;
    for (int i = 0; i < @{2|3}@; i++)
    {
        beat();
        CHECK_INT(OS_BinSemTimedWait(CFE_TIME_Global.LocalSemaphore, 1000), OS_SUCCESS);
    }
    CHECK_INT(CFE_TIME_Global.LocalIntCounter, @{6|43}@);
    CHECK_INT(OS_BinSemTimedWait(CFE_TIME_Global.ToneSemaphore, 5), OS_SEM_TIMEOUT);
}
static void callback(void) { CFE_TIME_Local1HzTimerCallback(OS_ObjectIdFromInteger(@{1|0}@), NULL); }
TEST(CFE_TIME_Local1HzISR__counts_and_wakes_the_task) { check_beat(CFE_TIME_Local1HzISR); }
TEST(CFE_TIME_Local1HzTimerCallback__is_one_beat) { check_beat(callback); }

/* Beat COUNT times, then take the semaphore away, which ends the task. */
static CFE_ES_AppRecord_t *run(void (*task)(void), osal_id_t *semaphore, volatile uint32 *done, int count)
{
    CFE_ES_AppRecord_t *app = start_app(task, "@{BEAT|TICK}@", CFE_ES_AppType_CORE);
    for (int i = 1; i <= count; i++)
    {
        CHECK_INT(OS_BinSemGive(*semaphore), OS_SUCCESS);
        AWAIT(*done == i);
    }
    CHECK_INT(CFE_ES_LocateTaskRecordByID(app->MainTaskId)->ExecutionCounter, count + 1);
    osal_id_t old = *semaphore;
    usleep(20000);
    *semaphore = OS_OBJECT_ID_UNDEFINED;
    CHECK_INT(OS_BinSemGive(old), OS_SUCCESS);
    AWAIT(objects(OS_OBJECT_TYPE_OS_TASK) == 0);
    CHECK_INT(*done, count + 1);
    return app;
}

TEST(CFE_TIME_Local1HzTask__sends_the_local_beat)
{
    semaphores();
    hear(CFE_TIME_ONEHZ_CMD_MID);
    run(CFE_TIME_Local1HzTask, &CFE_TIME_Global.LocalSemaphore, &CFE_TIME_Global.LocalTaskCounter, @{2|1}@);
    for (int i = 0; i < @{3|2}@; i++)
        CHECK(heard(CFE_TIME_ONEHZ_CMD_MID) != NULL);
    CHECK(heard(CFE_TIME_ONEHZ_CMD_MID) == NULL);
    CHECK_STR(event(CFE_TIME_FLY_ON_EID), "");
}
static volatile int32 registered = 1;
static void registers_first(void)
{
    registered = CFE_EVS_Register(NULL, 0, CFE_EVS_EventFilter_BINARY);
    CFE_TIME_Local1HzTask();
}
TEST(CFE_TIME_Local1HzTask__announces_the_flywheel_once)
{
    semaphores();
    CFE_TIME_Global.AutoStartFly = true;
    run(registers_first, &CFE_TIME_Global.LocalSemaphore, &CFE_TIME_Global.LocalTaskCounter, @{1|3}@);
    CHECK_INT(registered, CFE_SUCCESS);
    CHECK_STR(event(CFE_TIME_FLY_ON_EID), "Start FLYWHEEL");
    CHECK_INT(CFE_TIME_Global.AutoStartFly, false);
    CHECK_INT(CFE_EVS_Global.AppData[10].EventCount, 1);
}
TEST(CFE_TIME_Tone1HzTask__sends_the_tone_and_asks_for_its_time)
{
    semaphores();
    hear(CFE_TIME_TONE_CMD_MID);
    hear(CFE_TIME_SEND_CMD_MID);
    run(CFE_TIME_Tone1HzTask, &CFE_TIME_Global.ToneSemaphore, &CFE_TIME_Global.ToneTaskCounter, @{1|2}@);
    for (int i = 0; i < @{2|3}@; i++)
    {
        CHECK(heard(CFE_TIME_TONE_CMD_MID) != NULL);
        CHECK(heard(CFE_TIME_SEND_CMD_MID) != NULL);
    }
    CHECK(heard(0) == NULL);
}

#define NOW CFE_TIME_GetReferenceState()
#define EQUALS(a, seconds, subseconds) CHECK((a).Seconds == (seconds) && (a).Subseconds == (uint32)(subseconds))
#define MILLISECONDS(n) ((uint32)((n) * 4294967296ull / 1000))
static CFE_TIME_SysTime_t ago(uint32 seconds, uint32 milliseconds) { return CFE_TIME_Subtract(CFE_TIME_LatchClock(), (CFE_TIME_SysTime_t) { seconds, MILLISECONDS(milliseconds) }); }
/* The last tone was some time ago, at mission time 500 or 900. */
static void tone(CFE_TIME_SysTime_t latch, int flywheel)
{
    semaphores();
    volatile CFE_TIME_ReferenceState_t *r = CFE_TIME_StartReferenceUpdate();
    r->AtToneMET         = (CFE_TIME_SysTime_t) { @{500|900}@, 0 };
    r->AtToneSTCF        = (CFE_TIME_SysTime_t) { @{11|22}@, 33 };
    r->AtToneLeapSeconds = @{37|18}@;
    r->ClockSetState     = CFE_TIME_SetState_WAS_SET;
    r->ClockFlyState     = CFE_TIME_Global.ServerFlyState = flywheel;
    r->AtToneLatch       = latch;
    CFE_TIME_FinishReferenceUpdate(r);
}

TEST(CFE_TIME_Local1HzStateMachine__adjusts_the_correlation_factor)
{
    tone(ago(0, 0), CFE_TIME_FlywheelState_NO_FLY);
    uint32 version = CFE_TIME_Global.LastVersionCounter;
    CFE_TIME_Local1HzStateMachine();
    CHECK_INT(CFE_TIME_Global.LastVersionCounter, version); /* nothing to do */
    CFE_TIME_Global.OneHzAdjust = (CFE_TIME_SysTime_t) { @{0|1}@, 30 };
    for (int i = 0; i < 2; i++)
        CFE_TIME_Local1HzStateMachine();
    EQUALS(NOW->AtToneSTCF, @{11|24}@, 93);
    CFE_TIME_Global.OneHzDirection = CFE_TIME_AdjustDirection_SUBTRACT;
    CFE_TIME_Global.OneHzAdjust    = (CFE_TIME_SysTime_t) { @{2|0}@, 94 };
    CFE_TIME_Local1HzStateMachine();
    EQUALS(NOW->AtToneSTCF, @{8|23}@, 0xFFFFFFFF);
}
TEST(CFE_TIME_Local1HzStateMachine__starts_the_flywheel_after_two_seconds)
{
    tone(ago(1, 0), CFE_TIME_FlywheelState_NO_FLY);
    CFE_TIME_Local1HzStateMachine();
    CHECK_INT(NOW->ClockFlyState, CFE_TIME_FlywheelState_NO_FLY);
    CHECK(!CFE_TIME_Global.AutoStartFly);
    NOW->AtToneLatch = ago(@{2|9}@, 0);
    CFE_TIME_Local1HzStateMachine();
    CHECK_INT(NOW->ClockFlyState, CFE_TIME_FlywheelState_IS_FLY);
    CHECK_INT(CFE_TIME_Global.ServerFlyState, CFE_TIME_FlywheelState_IS_FLY);
    CHECK(CFE_TIME_Global.AutoStartFly);
    EQUALS(NOW->AtToneMET, @{500|900}@, 0);
}
TEST(CFE_TIME_Local1HzStateMachine__moves_the_reference_every_eight_seconds)
{
    tone(ago(@{3|6}@, 0), CFE_TIME_FlywheelState_IS_FLY);
    CFE_TIME_Local1HzStateMachine();
    EQUALS(NOW->AtToneMET, @{500|900}@, 0);
    CFE_TIME_SysTime_t latch = ago(@{8|100}@, 0);
    NOW->AtToneLatch         = latch;
    CFE_TIME_Local1HzStateMachine();
    CHECK(NOW->AtToneMET.Seconds >= @{508|1000}@ && NOW->AtToneMET.Seconds < @{513|1005}@);
    CFE_TIME_SysTime_t moved = CFE_TIME_Subtract(*(CFE_TIME_SysTime_t *)&NOW->AtToneLatch, latch);
    EQUALS(NOW->AtToneMET, @{500|900}@ + moved.Seconds, moved.Subseconds);
    CHECK(!CFE_TIME_Global.AutoStartFly);
}

static int   called;
static int32 synch_1(void) { called += 1; return 0; }
static int32 synch_2(void) { called += 10; return 0; }
TEST(CFE_TIME_NotifyTimeSynchApps__calls_everyone_at_a_good_tone)
{
    CFE_TIME_Global.SynchCallback[0].Ptr        = synch_1;
    CFE_TIME_Global.SynchCallback[@{31|7}@].Ptr = synch_2;
    CFE_TIME_NotifyTimeSynchApps();
    CHECK_INT(called, 0);
    CFE_TIME_Global.IsToneGood = true;
    CFE_TIME_NotifyTimeSynchApps();
    CHECK_INT(called, 11);
}

TEST(CFE_TIME_Tone1HzISR__accepts_a_tone_after_about_a_second)
{
    static const struct { uint32 seconds, milliseconds; bool good; } all[] = {
        { 1, 0, true }, { 0, 900, true }, { 1, 100, true }, { 1, @{300|500}@, false }, { 0, @{700|10}@, false }, { @{2|5}@, 0, false }, { 1, 50, true } };
    semaphores();
    CFE_TIME_Global.SynchCallback[1].Ptr = synch_1;
    for (int i = 0; i < 7; i++)
    {
        CFE_TIME_Global.ToneIntCounter = CFE_TIME_Global.ToneIntErrorCounter = 0;
        CFE_TIME_Global.VirtualMET = @{40|50}@;
        called = 0;
        CFE_TIME_SysTime_t before = CFE_TIME_LatchClock();
        CFE_TIME_Global.ToneSignalLatch = ago(all[i].seconds, all[i].milliseconds);
        CFE_TIME_Tone1HzISR(); /* the limit is a fifth of a second on both sides */
        CHECK(CFE_TIME_Compare(CFE_TIME_Global.ToneSignalLatch, before) != CFE_TIME_A_LT_B);
        CHECK_INT(CFE_TIME_Global.IsToneGood, all[i].good);
        CHECK_INT(CFE_TIME_Global.ToneIntCounter, all[i].good);
        CHECK_INT(CFE_TIME_Global.ToneIntErrorCounter, !all[i].good);
        CHECK_INT(CFE_TIME_Global.VirtualMET, @{40|50}@ + all[i].good);
        CHECK_INT(called, all[i].good);
        CHECK_INT(OS_BinSemTimedWait(CFE_TIME_Global.ToneSemaphore, 5), all[i].good ? OS_SUCCESS : OS_SEM_TIMEOUT);
    }
}
TEST(CFE_TIME_Tone1HzISR__allows_for_a_clock_that_started_again)
{
    semaphores();
    CFE_TIME_Global.MaxLocalClock   = (CFE_TIME_SysTime_t) { @{5|9}@, MILLISECONDS(985) };
    CFE_TIME_Global.ToneSignalLatch = CFE_TIME_Add(CFE_TIME_LatchClock(), (CFE_TIME_SysTime_t) { @{5|9}@, 0 }); /* later than now */
    CFE_TIME_Tone1HzISR(); /* (largest - then) + now = 0.985 */
    CHECK(CFE_TIME_Global.IsToneGood);
    CHECK_INT(CFE_TIME_Global.ToneIntCounter, 1);
}

static CFE_TIME_ToneDataCmd_Payload_t data = { .AtToneMET = { @{71|72}@, 1 }, .AtToneSTCF = { 73, @{2|3}@ }, .AtToneLeapSeconds = @{36|-6}@, .AtToneState = CFE_TIME_ClockState_@{VALID|FLYWHEEL}@ };
TEST(CFE_TIME_ToneData__belongs_to_the_tone_before_it)
{
    tone(ago(1, 0), CFE_TIME_FlywheelState_NO_FLY);
    CFE_TIME_SysTime_t last = CFE_TIME_Global.ToneSignalLatch = ago(0, @{50|80}@), from = CFE_TIME_LatchClock();
    CFE_TIME_ToneData(&data);
    CHECK(CFE_TIME_Compare(CFE_TIME_Global.ToneDataLatch, from) != CFE_TIME_A_LT_B);
    EQUALS(CFE_TIME_Global.PendingMET, @{71|72}@, 1);
    EQUALS(CFE_TIME_Global.PendingSTCF, 73, @{2|3}@);
    CHECK(CFE_TIME_Global.PendingLeaps == @{36|-6}@ && CFE_TIME_Global.PendingState == CFE_TIME_ClockState_@{VALID|FLYWHEEL}@);
    CHECK(CFE_TIME_Global.ToneDataCounter == 1 && CFE_TIME_Global.ToneMatchCounter == 1 && CFE_TIME_Global.ToneMatchErrorCounter == 0);
    EQUALS(NOW->AtToneLatch, last.Seconds, last.Subseconds);
    CFE_TIME_ToneData(&data); /* no tone since */
    CHECK(CFE_TIME_Global.ToneDataCounter == 2 && CFE_TIME_Global.ToneMatchCounter == 1 && CFE_TIME_Global.ToneMatchErrorCounter == 1);
}
TEST(CFE_TIME_ToneSend__sends_the_time_at_the_tone)
{
    const CFE_TIME_ToneDataCmd_t *m;
    tone(ago(@{3|4}@, 0), CFE_TIME_FlywheelState_NO_FLY);
    hear(CFE_TIME_DATA_CMD_MID);
    CFE_TIME_Global.VirtualMET = @{777|888}@;
    for (int flywheel = 0; flywheel < 2; flywheel++)
    {
        NOW->ClockFlyState = flywheel;
        CFE_TIME_ToneSend();
        CHECK((m = heard(CFE_TIME_DATA_CMD_MID)) != NULL);
        if (flywheel)
            CHECK(m->Payload.AtToneMET.Seconds >= @{503|904}@ && m->Payload.AtToneMET.Seconds < @{508|909}@);
        else
            CHECK_INT(m->Payload.AtToneMET.Seconds, @{777|888}@);
        CHECK_INT(m->Payload.AtToneMET.Subseconds, 0);
        EQUALS(m->Payload.AtToneSTCF, @{11|22}@, 33);
        CHECK_INT(m->Payload.AtToneLeapSeconds, @{37|18}@);
        CHECK_INT(m->Payload.AtToneState, flywheel ? CFE_TIME_ClockState_FLYWHEEL : CFE_TIME_ClockState_VALID);
    }
    CHECK_INT(CFE_TIME_Global.InternalCount, 2);
}
TEST(CFE_TIME_ToneSignal__is_counted)
{
    CFE_TIME_Global.ToneSignalCounter = @{4|40}@;
    CFE_TIME_ToneSignal();
    CHECK_INT(CFE_TIME_Global.ToneSignalCounter, @{5|41}@);
    CHECK(CFE_TIME_Global.ToneMatchCounter == 0 && CFE_TIME_Global.ToneMatchErrorCounter == 0); /* that is for the data */
}
TEST(CFE_TIME_ToneUpdate__makes_the_tone_the_reference)
{
    tone(ago(1, 0), CFE_TIME_FlywheelState_NO_FLY);
    CFE_TIME_SysTime_t last    = CFE_TIME_Global.ToneSignalLatch = ago(0, @{50|80}@);
    CFE_TIME_Global.VirtualMET = @{501|902}@;
    CFE_TIME_Global.PendingMET.Seconds = CFE_TIME_Global.PendingSTCF.Seconds = CFE_TIME_Global.PendingLeaps = 7; /* a server has its own */
    CFE_TIME_ToneUpdate();
    EQUALS(NOW->AtToneLatch, last.Seconds, last.Subseconds);
    EQUALS(NOW->AtToneMET, @{501|902}@, 0);
    EQUALS(NOW->AtToneSTCF, @{11|22}@, 33);
    CHECK_INT(NOW->AtToneLeapSeconds, @{37|18}@);
    CHECK_STR(event(CFE_TIME_FLY_OFF_EID), "");
}
TEST(CFE_TIME_ToneUpdate__ends_the_flywheel)
{
    tone(ago(@{3|4}@, 0), CFE_TIME_FlywheelState_IS_FLY);
    CFE_TIME_Global.ToneSignalLatch = ago(0, 50);
    CFE_TIME_Global.VirtualMET      = 1;
    CFE_TIME_ToneUpdate();
    CHECK(NOW->AtToneMET.Seconds >= @{503|904}@ && NOW->AtToneMET.Seconds < @{508|909}@); /* goes on from where it was */
    CHECK_INT(NOW->AtToneMET.Subseconds, 0);
    CHECK_INT(CFE_TIME_Global.VirtualMET, NOW->AtToneMET.Seconds);
    CHECK_INT(NOW->ClockFlyState, CFE_TIME_FlywheelState_NO_FLY);
    CHECK_INT(CFE_TIME_Global.ServerFlyState, CFE_TIME_FlywheelState_NO_FLY);
    CHECK_STR(event(CFE_TIME_FLY_OFF_EID), "Stop FLYWHEEL");
}
TEST(CFE_TIME_ToneVerify__wants_a_new_tone_and_its_data_within_the_limits)
{
#define AT(seconds, milliseconds) (CFE_TIME_SysTime_t) { seconds, MILLISECONDS(milliseconds) }
    static const struct { uint32 seconds1, ms1, seconds2, ms2; bool match; } all[] = {
        { 10, 0, 10, @{100|190}@, true }, { 10, 0, 10, 195, false } /* the same tone */, { 10, 100, 10, 195, false } /* the same data */,
        { 11, 0, 11, @{210|900}@, false }, { 12, 0, @{13|15}@, 100, false }, { 16, 0, 16, 0, true },
        { 26, 950, 0, @{50|100}@, true } /* the clock started again at 27 */, { 26, 960, 0, @{400|700}@, false } };
    uint32 matches = 0, errors = 0;
    tone(ago(1, 0), CFE_TIME_FlywheelState_NO_FLY);
    CFE_TIME_Global.MaxLocalClock = AT(27, 0);
    for (int i = 0; i < 8; i++)
    {
        uint32 version = CFE_TIME_Global.LastVersionCounter;
        CFE_TIME_ToneVerify(AT(all[i].seconds1, all[i].ms1), AT(all[i].seconds2, all[i].ms2));
        all[i].match ? matches++ : errors++;
        CHECK_INT(CFE_TIME_Global.ToneMatchCounter, matches);
        CHECK_INT(CFE_TIME_Global.ToneMatchErrorCounter, errors);
        CHECK_INT(CFE_TIME_Global.LastVersionCounter, version + all[i].match);
    }
    uint32 version             = CFE_TIME_Global.LastVersionCounter;
    CFE_TIME_Global.Forced2Fly = true;
    CFE_TIME_ToneVerify(AT(18, 0), AT(18, 100));
    CHECK_INT(CFE_TIME_Global.ToneMatchCounter, matches + 1);
    CHECK_INT(CFE_TIME_Global.LastVersionCounter, version); /* the flywheel goes on */
}
