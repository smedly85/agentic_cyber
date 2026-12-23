#include "osal/src/os/posix/src/os-impl-countsem.c"
#include <limits.h>
#include "unit.h"

TEST(OS_Posix_CountSemAPI_Impl_Init__empties_the_table)
{
    memset(OS_impl_count_sem_table, @{0xA5|0x5C}@, sizeof OS_impl_count_sem_table);
    CHECK_INT(OS_Posix_CountSemAPI_Impl_Init(), OS_SUCCESS);
    CHECK_INT(sizeof OS_impl_count_sem_table / sizeof *OS_impl_count_sem_table, OS_MAX_COUNT_SEMAPHORES);
    CHECK_ZERO(OS_impl_count_sem_table);
}

static OS_object_token_t token = { .obj_type = OS_OBJECT_TYPE_OS_COUNTSEM, .obj_idx = @{2|5}@ };

TEST(OS_CountSemGive_Impl__adds_one_up_to_the_hosts_limit)
{
    sem_t *sem = &OS_OBJECT_TABLE_GET(OS_impl_count_sem_table, token)->id;
    int    value;
    CHECK_INT(sem_init(sem, 0, SEM_VALUE_MAX - @{1|2}@), 0);
    for (int i = 0; i < @{1|2}@; i++)
        CHECK_INT(OS_CountSemGive_Impl(&token), OS_SUCCESS);
    CHECK_INT(OS_CountSemGive_Impl(&token), OS_SEM_FAILURE);
    sem_getvalue(sem, &value);
    CHECK_INT(value, SEM_VALUE_MAX);
}
TEST(OS_CountSemDelete_Impl__succeeds_and_the_slot_can_be_used_again)
{
    for (int i = 0; i < @{2|3}@; i++)
    {
        CHECK_INT(OS_CountSemCreate_Impl(&token, i, 0), OS_SUCCESS);
        CHECK_INT(OS_CountSemDelete_Impl(&token), OS_SUCCESS);
    }
}

TEST(OS_CountSemCreate_Impl__starts_with_the_count)
{
    int value = -1;
    CHECK_INT(OS_CountSemCreate_Impl(&token, @{3|0}@, 0), OS_SUCCESS);
    CHECK_INT(sem_getvalue(&OS_OBJECT_TABLE_GET(OS_impl_count_sem_table, token)->id, &value), 0);
    CHECK_INT(value, @{3|0}@);
    CHECK_INT(OS_CountSemCreate_Impl(&token, SEM_VALUE_MAX, 0), OS_SUCCESS);
    CHECK_INT(OS_CountSemCreate_Impl(&token, (uint32)SEM_VALUE_MAX + @{1|9}@, 0), OS_INVALID_SEM_VALUE);
}

static void *take_count(void *arg)
{
    *(volatile int *)arg = OS_CountSemTake_Impl(&token) == OS_SUCCESS ? 1 : -1;
    return NULL;
}

TEST(OS_CountSemTake_Impl__takes_one_or_waits)
{
    volatile int done = 0;
    int          value;
    pthread_t    t;
    CHECK_INT(OS_CountSemCreate_Impl(&token, @{2|3}@, 0), OS_SUCCESS);
    for (int left = @{1|2}@; left >= 0; left--)
    {
        CHECK_INT(OS_CountSemTake_Impl(&token), OS_SUCCESS);
        sem_getvalue(&OS_OBJECT_TABLE_GET(OS_impl_count_sem_table, token)->id, &value);
        CHECK_INT(value, left);
    }
    pthread_create(&t, NULL, take_count, (void *)&done);
    usleep(50000);
    CHECK_INT(done, 0);
    CHECK_INT(OS_CountSemGive_Impl(&token), OS_SUCCESS);
    pthread_join(t, NULL);
    CHECK_INT(done, 1);
}
