/* Times are seconds and 1/2^32 seconds. */
#include "cfe/modules/time/fsw/src/cfe_time_api.c"
#include "unit.h"

/* The tone was now, at mission time MET; TAI is MET plus the correlation factor (STCF). */
static void tone_now(void)
{
    volatile CFE_TIME_ReferenceState_t *r = CFE_TIME_StartReferenceUpdate();
    r->AtToneMET         = (CFE_TIME_SysTime_t) { @{5000|700}@, @{0x40000000|0x80000000}@ };
    r->AtToneSTCF        = (CFE_TIME_SysTime_t) { @{2000000|1000}@, @{0x80000000|0xC0000000}@ };
    r->AtToneLeapSeconds = @{37|20}@;
    r->AtToneLatch       = CFE_TIME_LatchClock();
    CFE_TIME_FinishReferenceUpdate(r);
}
static void check_tai(CFE_TIME_SysTime_t (*get)(void))
{
    tone_now(); /* 5000.25 + 2000000.5; 700.5 + 1000.75 */
    CFE_TIME_SysTime_t at_tone = { @{2005000|1701}@, @{0xC0000000|0x40000000}@ };
    CFE_TIME_SysTime_t first   = CFE_TIME_Subtract(get(), at_tone);
    usleep(@{100000|60000}@);
    CFE_TIME_SysTime_t second = CFE_TIME_Subtract(get(), at_tone);
    CHECK_INT(first.Seconds, 0);
    CHECK(second.Seconds < 5);
    CHECK(CFE_TIME_Compare(CFE_TIME_Subtract(second, first), (CFE_TIME_SysTime_t) { 0, @{429000000|257000000}@ }) == CFE_TIME_A_GT_B);
}
TEST(CFE_TIME_GetTAI__adds_the_correlation_factor) { check_tai(CFE_TIME_GetTAI); }
TEST(CFE_TIME_GetTime__is_tai_as_configured) { check_tai(CFE_TIME_GetTime); }

TEST(CFE_TIME_Micro2SubSecs__converts_fractions)
{
    CHECK_INT(CFE_TIME_Micro2SubSecs(0), 0);
    CHECK_INT(CFE_TIME_Micro2SubSecs(@{500000|250000}@), @{0x80000000|0x40000000}@);
    CHECK_INT(CFE_TIME_Micro2SubSecs(@{125000|750000}@), @{0x20000000|0xC0000000}@);
    CHECK_INT(CFE_TIME_Micro2SubSecs(@{1000000|4000000000u}@), 0xFFFFFFFF);
    CHECK(CFE_TIME_Micro2SubSecs(999999) < 0xFFFFF000); /* 0xFFFFEF39 */
}
TEST(CFE_TIME_Sub2MicroSecs__converts_fractions)
{
    CHECK_INT(CFE_TIME_Sub2MicroSecs(0), 0);
    CHECK_INT(CFE_TIME_Sub2MicroSecs(@{0x80000000|0x40000000}@), @{500000|250000}@);
    CHECK_INT(CFE_TIME_Sub2MicroSecs(@{0x20000000|0xC0000000}@), @{125000|750000}@);
    CHECK_INT(CFE_TIME_Sub2MicroSecs(0xFFFFFFFF), 999999);
}

static void print(uint32 seconds, uint32 subseconds, const char *expected)
{
    char text[CFE_TIME_PRINTED_STRING_SIZE];
    memset(text, 'x', sizeof text);
    CHECK_INT(CFE_TIME_Print(text, (CFE_TIME_SysTime_t) { seconds, subseconds }), CFE_SUCCESS);
    CHECK_STR(text, expected);
}
TEST(CFE_TIME_Print__counts_from_1980)
{
    print(0, 0, "1980-001-00:00:00.00000");
    print(@{86400 * 59 + 3600 * 13 + 60 * 5 + 9|86400 * 365 + 3600 * 23 + 60 * 59 + 58}@, @{0x80000000|0x40000000}@,
          "1980-@{060-13:05:09.50000|366-23:59:58.25000}@"); /* 1980 was a leap year */
    print(1, @{0x1F9ACFFB|0xFCD6E47E}@, "1980-001-00:00:01.@{12345|98765}@"); /* .123456, .987654 */
    print(86400 * @{366|7305}@, 0, "@{1981|2000}@-001-00:00:00.00000");
    CHECK_INT(CFE_TIME_Print(NULL, (CFE_TIME_SysTime_t) { 1, 0 }), CFE_TIME_BAD_ARGUMENT);
}

#define T(s, ss) ((CFE_TIME_SysTime_t) { s, ss })
static void same(CFE_TIME_SysTime_t t, uint32 seconds, uint32 subseconds)
{
    CHECK_INT(t.Seconds, seconds);
    CHECK_INT(t.Subseconds, subseconds);
}
TEST(CFE_TIME_Add__carries_into_the_seconds)
{
    same(CFE_TIME_Add(T(@{1|10}@, 5), T(@{2|20}@, 6)), @{3|30}@, 11);
    same(CFE_TIME_Add(T(1, @{0x80000000|0xFFFFFFFF}@), T(2, @{0x80000000|1}@)), 4, 0);
    same(CFE_TIME_Add(T(1, 0x@{C|A}@0000000), T(2, 0x80000000)), 4, 0x@{4|2}@0000000);
    same(CFE_TIME_Add(T(0xFFFFFFFF, 0xFFFFFFFF), T(@{0|1}@, 1)), @{0|1}@, 0);
}
TEST(CFE_TIME_Subtract__borrows_from_the_seconds)
{
    same(CFE_TIME_Subtract(T(@{5|50}@, 9), T(@{2|20}@, @{4|9}@)), @{3|30}@, @{5|0}@);
    same(CFE_TIME_Subtract(T(5, 0), T(2, @{0x80000000|1}@)), 2, @{0x80000000|0xFFFFFFFF}@);
    same(CFE_TIME_Subtract(T(0, 0), T(@{1|0}@, @{0|1}@)), 0xFFFFFFFF, @{0|0xFFFFFFFF}@);
}
static void ordered(CFE_TIME_SysTime_t small, CFE_TIME_SysTime_t large)
{
    CHECK_INT(CFE_TIME_Compare(small, large), CFE_TIME_A_LT_B);
    CHECK_INT(CFE_TIME_Compare(large, small), CFE_TIME_A_GT_B);
    CHECK_INT(CFE_TIME_Compare(large, large), CFE_TIME_EQUAL);
}
TEST(CFE_TIME_Compare__goes_around_like_a_clock)
{
    ordered(T(@{5|70}@, 9), T(@{6|700}@, 2));
    ordered(T(5, @{1|0x7FFFFFFF}@), T(5, @{2|0x80000000}@));
    ordered(T(0, 0), T(0x7FFFFFFF, @{0|5}@));
    ordered(T(0xFFFFFFF@{F|0}@, 0), T(@{0|3}@, 0)); /* after the seconds started again */
    ordered(T(0x8000000@{1|5}@, 0), T(0, 0));
}

TEST(CFE_TIME_GetClockInfo__has_a_flag_for_each_state)
{
    CFE_TIME_ReferenceState_t *r = (void *)CFE_TIME_GetReferenceState();
    CFE_TIME_Global_t         *g = &CFE_TIME_Global;
    CHECK_INT(CFE_TIME_GetClockInfo(), CFE_TIME_FLAG_SERVER);
#define FLAG(field, value, other, flag)                                      \
    do { field = value; CHECK_INT(CFE_TIME_GetClockInfo(), 0x0040 | (flag)); field = other; CHECK_INT(CFE_TIME_GetClockInfo(), 0x0040); } while (0)
    FLAG(r->ClockSetState, CFE_TIME_SetState_WAS_SET, CFE_TIME_SetState_NOT_SET, 0x8000);
    FLAG(r->ClockFlyState, CFE_TIME_FlywheelState_IS_FLY, CFE_TIME_FlywheelState_NO_FLY, 0x4000);
    FLAG(g->ClockSource, CFE_TIME_SourceSelect_INTERNAL, CFE_TIME_SourceSelect_EXTERNAL, 0x2000);
    FLAG(g->ClockSignal, CFE_TIME_ToneSignalSelect_PRIMARY, CFE_TIME_ToneSignalSelect_REDUNDANT, 0x1000);
    FLAG(g->ServerFlyState, CFE_TIME_FlywheelState_IS_FLY, CFE_TIME_FlywheelState_NO_FLY, 0x0800);
    FLAG(g->Forced2Fly, true, false, 0x0400);
    FLAG(g->OneTimeDirection, CFE_TIME_AdjustDirection_ADD, CFE_TIME_AdjustDirection_SUBTRACT, 0x0200);
    FLAG(g->OneHzDirection, CFE_TIME_AdjustDirection_ADD, CFE_TIME_AdjustDirection_SUBTRACT, 0x0100);
    FLAG(r->DelayDirection, CFE_TIME_AdjustDirection_ADD, CFE_TIME_AdjustDirection_SUBTRACT, 0x0080);
    FLAG(g->IsToneGood, true, false, 0x0020);
    FLAG(g->GetReferenceFail, true, false, 0x0010);
    r->ClockSetState = CFE_TIME_SetState_WAS_SET, g->@{IsToneGood|Forced2Fly}@ = true;
    CHECK_INT(CFE_TIME_GetClockInfo(), @{0x8060|0x8440}@);
}
