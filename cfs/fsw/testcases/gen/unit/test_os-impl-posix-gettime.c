#include "osal/src/os/portable/os-impl-posix-gettime.c"
#include "unit.h"

TEST(OS_GetLocalTime_Impl__is_the_hosts_time_of_day)
{
    struct timespec before, after;
    OS_time_t       now;
    for (int i = 0; i < @{3|5}@; i++, usleep(1000))
    {
        clock_gettime(CLOCK_REALTIME, &before);
        CHECK_INT(OS_GetLocalTime_Impl(&now), OS_SUCCESS);
        clock_gettime(CLOCK_REALTIME, &after);
        long long us = OS_TimeGetTotalMicroseconds(now);
        CHECK(us >= before.tv_sec * 1000000LL + before.tv_nsec / 1000);
        CHECK(us <= after.tv_sec * 1000000LL + after.tv_nsec / 1000 + 1);
    }
}
