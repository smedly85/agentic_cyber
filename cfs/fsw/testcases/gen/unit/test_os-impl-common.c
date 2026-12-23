#include "osal/src/os/posix/src/os-impl-common.c"
#include "unit.h"

TEST(OS_API_Impl_Init__prepares_every_object_type)
{
    void OS_BSP_Initialize(void);
    OS_BSP_Initialize();
    OS_SharedGlobalVars.GlobalState = OS_INIT_MAGIC_NUMBER;
    @{for (osal_objtype_t t = 0; t < OS_OBJECT_TYPE_USER; t++)|for (osal_objtype_t t = OS_OBJECT_TYPE_USER; t-- > 0;)}@
        CHECK_INT(OS_API_Impl_Init(t), OS_SUCCESS);
}

TEST(OS_API_Impl_Init__time_base_sets_the_tick)
{
    OS_SharedGlobalVars.TicksPerSecond = OS_SharedGlobalVars.MicroSecPerTick = @{0|3}@;
    CHECK_INT(OS_API_Impl_Init(OS_OBJECT_TYPE_OS_TIMEBASE), OS_SUCCESS);
    CHECK_INT((int64)OS_SharedGlobalVars.TicksPerSecond * OS_SharedGlobalVars.MicroSecPerTick, 1000000);
}

static void *lock(void *arg)
{
    OS_Lock_Global_Impl(@{OS_OBJECT_TYPE_OS_MUTEX|OS_OBJECT_TYPE_OS_QUEUE}@);
    *(volatile int *)arg = 1;
    OS_Unlock_Global_Impl(@{OS_OBJECT_TYPE_OS_MUTEX|OS_OBJECT_TYPE_OS_QUEUE}@);
    return NULL;
}

TEST(OS_API_Impl_Init__gives_the_type_a_working_table_lock)
{
    volatile int got = 0;
    pthread_t    t;
    CHECK_INT(OS_API_Impl_Init(@{OS_OBJECT_TYPE_OS_MUTEX|OS_OBJECT_TYPE_OS_QUEUE}@), OS_SUCCESS);
    OS_Lock_Global_Impl(@{OS_OBJECT_TYPE_OS_MUTEX|OS_OBJECT_TYPE_OS_QUEUE}@);
    pthread_create(&t, NULL, lock, (void *)&got);
    usleep(30000);
    CHECK_INT(got, 0);
    OS_Unlock_Global_Impl(@{OS_OBJECT_TYPE_OS_MUTEX|OS_OBJECT_TYPE_OS_QUEUE}@);
    pthread_join(t, NULL);
    CHECK_INT(got, 1);
}

TEST(OS_Posix_CompAbsDelayTime__is_that_far_from_now)
{
    struct timespec before, at, after;
    for (int i = 0; i < 20; i++) /* so that both sides of a second are seen */
    {
        clock_gettime(CLOCK_REALTIME, &before);
        OS_Posix_CompAbsDelayTime(@{2950|1990}@, &at);
        clock_gettime(CLOCK_REALTIME, &after);
        long long low = before.tv_sec * 1000000000LL + before.tv_nsec, high = after.tv_sec * 1000000000LL + after.tv_nsec;
        long long got = at.tv_sec * 1000000000LL + at.tv_nsec - @{2950|1990}@ * 1000000LL;
        CHECK(got >= low && got <= high);
        CHECK(at.tv_nsec >= 0 && at.tv_nsec < 1000000000L);
        usleep(@{51000|53000}@);
    }
}
