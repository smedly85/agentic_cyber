#include "osal/src/os/posix/src/os-impl-binsem.c"
#include "unit.h"

TEST(OS_Posix_BinSemAPI_Impl_Init__empties_the_table)
{
    memset(OS_impl_bin_sem_table, @{0xA5|0x5C}@, sizeof OS_impl_bin_sem_table);
    CHECK_INT(OS_Posix_BinSemAPI_Impl_Init(), OS_SUCCESS);
    CHECK_INT(sizeof OS_impl_bin_sem_table / sizeof *OS_impl_bin_sem_table, OS_MAX_BIN_SEMAPHORES);
    CHECK_ZERO(OS_impl_bin_sem_table);
}

static osal_id_t                         sem;
static OS_object_token_t                 token;
static OS_impl_binsem_internal_record_t *made(int32 value)
{
    osal_up();
    CHECK_INT(OS_BinSemCreate(&sem, "B", value, 0), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_BINSEM, sem, &token), OS_SUCCESS);
    return OS_OBJECT_TABLE_GET(OS_impl_bin_sem_table, token);
}

TEST(OS_BinSemGive_Impl__fills_the_semaphore_once)
{
    OS_impl_binsem_internal_record_t *impl = made(@{0|1}@);
    for (int i = 0; i < @{3|2}@; i++)
        CHECK_INT(OS_BinSemGive_Impl(&token), OS_SUCCESS);
    CHECK_INT(impl->current_value, 1);
    CHECK_INT(OS_BinSemTimedWait(sem, 1000), OS_SUCCESS);
    CHECK_INT(OS_BinSemTimedWait(sem, @{30|20}@), OS_SEM_TIMEOUT); /* binary: it held one */
}

TEST(OS_BinSemGive_Impl__fails_when_the_semaphore_is_stuck)
{
    OS_impl_binsem_internal_record_t *impl = made(0);
    pthread_mutex_lock(&impl->id);
    CHECK_INT(OS_BinSemGive_Impl(&token), OS_SEM_FAILURE);
    CHECK_INT(impl->current_value, 0);
}

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static void *unlock_later(void *arg)
{
    pthread_mutex_lock(&lock);
    *(volatile int *)arg = 1;
    usleep(@{80000|120000}@);
    pthread_mutex_unlock(&lock);
    return NULL;
}

TEST(OS_Posix_BinSemAcquireMutex__waits_but_not_forever)
{
    volatile int locked = 0;
    pthread_t    t;
    pthread_create(&t, NULL, unlock_later, (void *)&locked);
    while (!locked)
        usleep(1000);
    CHECK_INT(OS_Posix_BinSemAcquireMutex(&lock), OS_SUCCESS);
    double start = unit_seconds();
    CHECK_INT(OS_Posix_BinSemAcquireMutex(&lock), OS_SEM_FAILURE); /* held by this thread */
    CHECK(unit_seconds() - start > OS_POSIX_BINSEM_MAX_WAIT_SECONDS - 0.1);
    pthread_join(t, NULL);
}

TEST(OS_BinSemDelete_Impl__frees_the_host_objects)
{
    OS_impl_binsem_internal_record_t *impl = made(@{0|1}@);
    CHECK_INT(OS_BinSemDelete_Impl(&token), OS_SUCCESS);
    CHECK_INT(pthread_mutex_lock(&impl->id), EINVAL);
}

TEST(OS_BinSemCreate_Impl__starts_full_or_empty)
{
    OS_impl_binsem_internal_record_t *impl;
    token = (OS_object_token_t) { .obj_type = OS_OBJECT_TYPE_OS_BINSEM, .obj_idx = @{3|OS_MAX_BIN_SEMAPHORES - 1}@ };
    impl  = OS_OBJECT_TABLE_GET(OS_impl_bin_sem_table, token);
    memset(impl, @{0xA5|0x5C}@, sizeof *impl);
    CHECK_INT(OS_BinSemCreate_Impl(&token, 0, 0), OS_SUCCESS);
    CHECK_INT(impl->current_value, 0);
    CHECK_INT(pthread_mutex_trylock(&impl->id), 0);
    CHECK_INT(pthread_mutex_unlock(&impl->id), 0);
    CHECK_INT(OS_BinSemCreate_Impl(&token, 1, 0), OS_SUCCESS);
    CHECK_INT(impl->current_value, 1);
    CHECK_INT(OS_BinSemCreate_Impl(&token, @{2|1000}@, 0), OS_SUCCESS);
    CHECK_INT(impl->current_value, 1); /* it holds one at most */
}

TEST(OS_BinSemTake_Impl__empties_the_semaphore)
{
    OS_impl_binsem_internal_record_t *impl = made(1);
    CHECK_INT(OS_BinSemTake_Impl(&token), OS_SUCCESS);
    CHECK_INT(impl->current_value, 0);
    CHECK_INT(pthread_mutex_trylock(&impl->id), 0); /* and leaves it unlocked */
    CHECK_INT(OS_BinSemTake_Impl(&token), OS_SEM_FAILURE); /* it is stuck now */
}

TEST(OS_BinSemTimedWait_Impl__waits_that_long_at_most)
{
    OS_impl_binsem_internal_record_t *impl = made(1);
    CHECK_INT(OS_BinSemTimedWait_Impl(&token, @{50|0}@), OS_SUCCESS);
    double start = unit_seconds();
    CHECK_INT(OS_BinSemTimedWait_Impl(&token, @{120|80}@), OS_SEM_TIMEOUT);
    CHECK(unit_seconds() - start >= @{0.115|0.075}@ && unit_seconds() - start < 5);
    CHECK_INT(pthread_mutex_trylock(&impl->id), 0);
}

static volatile int freed;
static void *take_until_flushed(void *arg)
{
    if (OS_GenericBinSemTake_Impl(&token, arg) == OS_SUCCESS)
        freed++;
    return NULL;
}

TEST(OS_GenericBinSemTake_Impl__a_flush_frees_all_without_a_give)
{
    OS_impl_binsem_internal_record_t *impl = made(0);
    pthread_t                         t[2];
    struct timespec                   end;
    OS_Posix_CompAbsDelayTime(@{9000|8000}@, &end);
    pthread_create(&t[0], NULL, take_until_flushed, NULL);
    pthread_create(&t[1], NULL, take_until_flushed, &end);
    usleep(50000);
    CHECK_INT(freed, 0);
    CHECK_INT(OS_BinSemFlush(sem), OS_SUCCESS);
    pthread_join(t[0], NULL);
    pthread_join(t[1], NULL);
    CHECK_INT(freed, 2);
    CHECK_INT(impl->current_value, 0);
}

TEST(OS_GenericBinSemTake_Impl__a_give_frees_one)
{
    OS_impl_binsem_internal_record_t *impl = made(0);
    pthread_t                         t[2];
    struct timespec                   end;
    OS_Posix_CompAbsDelayTime(@{300|400}@, &end);
    pthread_create(&t[0], NULL, take_until_flushed, &end);
    pthread_create(&t[1], NULL, take_until_flushed, &end);
    usleep(50000);
    CHECK_INT(OS_BinSemGive_Impl(&token), OS_SUCCESS);
    pthread_join(t[0], NULL);
    pthread_join(t[1], NULL);
    CHECK_INT(freed, 1);
    CHECK_INT(impl->current_value, 0);
}

TEST(OS_Posix_BinSemReleaseMutex__unlocks_it)
{
    pthread_mutex_lock(&lock);
    OS_Posix_BinSemReleaseMutex(&lock);
    CHECK_INT(pthread_mutex_trylock(&lock), 0);
}
