#include "osal/src/os/posix/src/os-impl-mutex.c"
#include "unit.h"

static OS_object_token_t token = { .obj_type = OS_OBJECT_TYPE_OS_MUTEX, .obj_idx = @{0|OS_MAX_MUTEXES - 1}@ };

TEST(OS_Posix_MutexAPI_Impl_Init__empties_the_table)
{
    memset(OS_impl_mutex_table, @{0xA5|0x5C}@, sizeof OS_impl_mutex_table);
    CHECK_INT(OS_Posix_MutexAPI_Impl_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_impl_mutex_table);
}

static int32 theirs = 1;
static void *give(void *arg) { theirs = OS_MutSemGive_Impl(&token); return arg; }
static void give_in_another_thread(void)
{
    pthread_t t;
    pthread_create(&t, NULL, give, NULL);
    pthread_join(t, NULL);
}

TEST(OS_MutSemCreate_Impl__makes_a_recursive_mutex)
{
    CHECK_INT(OS_MutSemCreate_Impl(&token, 0), OS_SUCCESS);
    for (int i = 0; i < @{2|4}@; i++)
        CHECK_INT(OS_MutSemTake_Impl(&token), OS_SUCCESS);
    for (int i = 0; i < @{2|4}@; i++)
        CHECK_INT(OS_MutSemGive_Impl(&token), OS_SUCCESS);
    CHECK_INT(OS_MutSemGive_Impl(&token), OS_SEM_FAILURE); /* no longer held */
}

TEST(OS_MutSemGive_Impl__only_the_owner_may_give)
{
    CHECK_INT(OS_MutSemCreate_Impl(&token, 0), OS_SUCCESS);
    CHECK_INT(OS_MutSemTake_Impl(&token), OS_SUCCESS);
    give_in_another_thread();
    CHECK_INT(theirs, OS_SEM_FAILURE);
    CHECK_INT(OS_MutSemGive_Impl(&token), OS_SUCCESS);
}

static volatile int inside;
static void *take(void *arg)
{
    inside = OS_MutSemTake_Impl(&token) == OS_SUCCESS ? 1 : -1;
    OS_MutSemGive_Impl(&token);
    return arg;
}

TEST(OS_MutSemTake_Impl__waits_for_the_owner)
{
    pthread_t t;
    CHECK_INT(OS_MutSemCreate_Impl(&token, 0), OS_SUCCESS);
    CHECK_INT(OS_MutSemTake_Impl(&token), OS_SUCCESS);
    pthread_create(&t, NULL, take, NULL);
    usleep(@{30000|20000}@);
    CHECK_INT(inside, 0);
    CHECK_INT(OS_MutSemGive_Impl(&token), OS_SUCCESS);
    pthread_join(t, NULL);
    CHECK_INT(inside, 1);
}

TEST(OS_MutSemDelete_Impl__refuses_while_it_is_taken)
{
    CHECK_INT(OS_MutSemCreate_Impl(&token, 0), OS_SUCCESS);
    for (int i = 0; i < @{1|2}@; i++)
        CHECK_INT(OS_MutSemTake_Impl(&token), OS_SUCCESS);
    CHECK_INT(OS_MutSemDelete_Impl(&token), OS_SEM_FAILURE);
    for (int i = 0; i < @{1|2}@; i++)
        CHECK_INT(OS_MutSemGive_Impl(&token), OS_SUCCESS);
    CHECK_INT(OS_MutSemDelete_Impl(&token), OS_SUCCESS);
}
