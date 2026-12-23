/* The clock behind cFE's time: nanoseconds, so the low part turns over each second. */
#include "psp/fsw/modules/timebase_posix_clock/cfe_psp_timebase_posix_clock.c"
#include "unit.h"

TEST(CFE_PSP_GetTimerTicksPerSecond__matches_the_running_clock)
{
    OS_time_t a, b;
    CHECK_INT(CFE_PSP_GetTimerTicksPerSecond(), 1000000000);
    CFE_PSP_GetTime(&a);
    usleep(@{50000|80000}@);
    CFE_PSP_GetTime(&b);
    CHECK(OS_TimeGetTotalMilliseconds(OS_TimeSubtract(b, a)) >= @{50|80}@);
}
TEST(CFE_PSP_GetTimerLow32Rollover__is_one_second)
{
    uint32 high, low;
    CHECK_INT(CFE_PSP_GetTimerLow32Rollover(), CFE_PSP_GetTimerTicksPerSecond());
    for (int i = 0; i < @{100|200}@; i++, usleep(500))
    {
        CFE_PSP_Get_Timebase(&high, &low);
        CHECK(low < CFE_PSP_GetTimerLow32Rollover());
    }
}
TEST(timebase_posix_clock_Init__announces_the_clock)
{
    capture();
    timebase_posix_clock_Init(@{0|3}@);
    CHECK_HAS(captured(), "POSIX monotonic clock");
}

TEST(CFE_PSP_GetTime__is_the_hosts_steady_clock)
{
    struct timespec before, after;
    OS_time_t       now;
    clock_gettime(CLOCK_MONOTONIC, &before);
    usleep(@{1000|3000}@);
    CFE_PSP_GetTime(&now);
    clock_gettime(CLOCK_MONOTONIC, &after);
    long long us = OS_TimeGetTotalMicroseconds(now);
    CHECK(us >= before.tv_sec * 1000000LL + before.tv_nsec / 1000 + @{900|2900}@);
    CHECK(us <= after.tv_sec * 1000000LL + after.tv_nsec / 1000 + 1);
}

TEST(CFE_PSP_Get_Timebase__is_seconds_and_nanoseconds)
{
    uint32          up, low;
    struct timespec before, after;
    for (int i = 0; i < @{10|20}@; i++, usleep(@{60000|35000}@))
    {
        clock_gettime(CFE_PSP_TIMEBASE_REF_CLOCK, &before);
        CFE_PSP_Get_Timebase(&up, &low);
        clock_gettime(CFE_PSP_TIMEBASE_REF_CLOCK, &after);
        CHECK(low < 1000000000);
        double t = up + low / 1e9;
        CHECK(t >= (uint32)before.tv_sec + before.tv_nsec / 1e9 && t <= (uint32)after.tv_sec + after.tv_nsec / 1e9);
    }
}
