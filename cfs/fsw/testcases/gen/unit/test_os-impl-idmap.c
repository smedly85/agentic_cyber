/* The lock of each object table. */
#include "osal/src/os/posix/src/os-impl-idmap.c"
#include "unit.h"

static osal_objtype_t type = OS_OBJECT_TYPE_OS_@{TASK|DIR}@;
static volatile int   entered;
static void *lock_it(void *arg)
{
    OS_Lock_Global_Impl(type);
    entered = 1;
    OS_Unlock_Global_Impl(type);
    return arg;
}

TEST(OS_Posix_TableMutex_Init__works_for_every_type)
{
    for (osal_objtype_t t = 0; t < OS_OBJECT_TYPE_USER; t++) /* some have no lock */
    {
        CHECK_INT(OS_Posix_TableMutex_Init(t), OS_SUCCESS);
        OS_Lock_Global_Impl(t);
        OS_Unlock_Global_Impl(t);
    }
}

static void check_exclusion(void)
{
    pthread_t t;
    CHECK_INT(OS_Posix_TableMutex_Init(type), OS_SUCCESS);
    OS_Lock_Global_Impl(type);
    pthread_create(&t, NULL, lock_it, NULL);
    usleep(@{30000|45000}@);
    CHECK_INT(entered, 0);
    OS_Unlock_Global_Impl(type);
    pthread_join(t, NULL);
    CHECK_INT(entered, 1);
}
TEST(OS_Lock_Global_Impl__excludes_other_threads) { check_exclusion(); }
TEST(OS_Unlock_Global_Impl__lets_the_next_thread_in) { type = OS_OBJECT_TYPE_OS_@{QUEUE|MUTEX}@; check_exclusion(); }

TEST(OS_WaitForStateChange_Impl__waits_longer_with_each_attempt)
{
    CHECK_INT(OS_Posix_TableMutex_Init(type), OS_SUCCESS);
    OS_Lock_Global_Impl(type);
    for (int attempts = @{1|2}@; attempts <= @{5|6}@; attempts += 2)
    {
        double start = unit_seconds();
        OS_WaitForStateChange_Impl(type, attempts); /* nobody unlocks: attempts squared, times 10 ms */
        double spent = unit_seconds() - start;
        CHECK(spent > attempts * attempts * 0.010 - 0.005 && spent < attempts * attempts * 0.010 + 2);
    }
    double start = unit_seconds();
    OS_WaitForStateChange_Impl(type, @{11|40}@); /* at most a second */
    CHECK(unit_seconds() - start > 0.9 && unit_seconds() - start < 4);
    OS_Unlock_Global_Impl(type);
}

TEST(OS_WaitForStateChange_Impl__ends_when_another_thread_unlocks)
{
    pthread_t t;
    CHECK_INT(OS_Posix_TableMutex_Init(type), OS_SUCCESS);
    OS_Lock_Global_Impl(type);
    pthread_create(&t, NULL, lock_it, NULL);
    double start = unit_seconds();
    OS_WaitForStateChange_Impl(type, @{10|20}@);
    CHECK(unit_seconds() - start < 0.8);
    CHECK_INT(entered, 1);
    OS_Unlock_Global_Impl(type);
    pthread_join(t, NULL);
}

TEST(OS_Posix_ReleaseTableMutex__unlocks)
{
    pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    for (int i = 0; i < @{1|3}@; i++)
    {
        CHECK_INT(pthread_mutex_lock(&m), 0);
        OS_Posix_ReleaseTableMutex(&m);
    }
    CHECK_INT(pthread_mutex_trylock(&m), 0);
}
