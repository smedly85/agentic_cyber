#include "osal/src/os/shared/src/osapi-clock.c"
#include "unit.h"

TEST(OS_TimeFromRelativeMilliseconds__adds_to_the_present)
{
    OS_time_t before, after;
    osal_up();
    OS_GetLocalTime(&before);
    OS_time_t then = OS_TimeFromRelativeMilliseconds(@{1500|250}@);
    OS_GetLocalTime(&after);
    CHECK(OS_TimeGetTotalMilliseconds(OS_TimeSubtract(then, before)) >= @{1500|250}@);
    CHECK(OS_TimeGetTotalMilliseconds(OS_TimeSubtract(then, after)) <= @{1500|250}@);
}

TEST(OS_TimeFromRelativeMilliseconds__knows_check_and_pend)
{
    CHECK_INT(OS_TimeFromRelativeMilliseconds(OS_CHECK).ticks, 0);
    CHECK_INT(OS_TimeFromRelativeMilliseconds(OS_PEND).ticks, INT64_MAX);
    CHECK_INT(OS_TimeFromRelativeMilliseconds(@{-2|INT32_MIN}@).ticks, INT64_MAX);
}

TEST(OS_TimeToRelativeMilliseconds__is_the_time_left)
{
    OS_time_t now;
    osal_up();
    OS_GetLocalTime(&now);
    int32 left = OS_TimeToRelativeMilliseconds(OS_TimeAdd(now, OS_TimeFromTotalMilliseconds(@{5000|60000}@)));
    CHECK(left > @{4000|59000}@ && left <= @{5000|60000}@);
    CHECK_INT(OS_TimeToRelativeMilliseconds(OS_TimeSubtract(now, OS_TimeFromTotalMilliseconds(@{1|5000}@))), OS_CHECK); /* past */
    CHECK_INT(OS_TimeToRelativeMilliseconds(OS_TIME_ZERO), OS_CHECK);
    CHECK_INT(OS_TimeToRelativeMilliseconds(OS_TIME_MIN), OS_CHECK);
    CHECK_INT(OS_TimeToRelativeMilliseconds(OS_TIME_MAX), OS_PEND);
    /* 2^31 ms do not fit: about @{25|100}@ days */
    CHECK_INT(OS_TimeToRelativeMilliseconds(OS_TimeAdd(now, OS_TimeFromTotalSeconds(@{25|100}@ * 86400LL))), OS_PEND);
}
