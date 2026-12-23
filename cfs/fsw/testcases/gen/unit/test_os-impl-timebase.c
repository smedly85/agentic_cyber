/* Timebases on POSIX timers. */
#include "osal/src/os/posix/src/os-impl-timebase.c"
#include "unit.h"

static OS_object_token_t token;
static osal_id_t         base;
static void create(const char *name, OS_TimerSync_t sync)
{
    CHECK_INT(OS_TimeBaseCreate(&base, name, sync), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_TIMEBASE, base, &token), OS_SUCCESS);
}
#define IMPL (OS_OBJECT_TABLE_GET(OS_impl_timebase_table, token))
#define SHARED (OS_OBJECT_TABLE_GET(OS_timebase_table, token))

TEST(OS_Posix_TimeBaseAPI_Impl_Init__finds_the_tick_and_readies_the_locks)
{
    memset(OS_impl_timebase_table, @{0xA5|0x5C}@, sizeof OS_impl_timebase_table);
    CHECK_INT(OS_Posix_TimeBaseAPI_Impl_Init(), OS_SUCCESS);
    CHECK_INT(OS_SharedGlobalVars.TicksPerSecond, sysconf(_SC_CLK_TCK));
    CHECK_INT(OS_SharedGlobalVars.MicroSecPerTick, 1000000 / sysconf(_SC_CLK_TCK));
    for (int i = 0; i < OS_MAX_TIMEBASES; i++)
    {
        CHECK_INT(OS_impl_timebase_table[i].assigned_signal, 0);
        CHECK_INT(pthread_mutex_trylock(&OS_impl_timebase_table[i].handler_mutex), 0);
    }
}

static uint32 outside(osal_id_t id) { (void)id; usleep(2000); return @{2000|1000}@; }

TEST(OS_TimeBaseCreate_Impl__gives_each_simulated_timebase_its_own_signal)
{
    int used[OS_MAX_TIMEBASES];
    osal_up();
    for (int i = 0; i < OS_MAX_TIMEBASES - 1; i++)
    {
        char name[8];
        snprintf(name, sizeof name, "@{t|b}@%d", i);
        create(name, NULL);
        CHECK(SHARED->external_sync != NULL);
        used[i] = IMPL->assigned_signal;
        CHECK(used[i] >= SIGRTMIN && used[i] <= SIGRTMAX);
        for (int k = 0; k < i; k++)
            CHECK(used[k] != used[i]);
    }
    create("ext", outside);
    CHECK_INT(IMPL->assigned_signal, 0);
    CHECK(SHARED->external_sync == outside);
}

TEST(OS_TimeBaseCreate_Impl__fails_without_a_thread)
{
    osal_id_t id;
    osal_up();
    no_more_memory();
    CHECK(OS_TimeBaseCreate(&id, "@{t|u}@", NULL) != OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TIMEBASE), 0);
}

static volatile int inside;
static void *enter(void *arg)
{
    OS_TimeBaseLock_Impl(&token);
    inside = 1;
    OS_TimeBaseUnlock_Impl(&token);
    return arg;
}
static void check_lock(void)
{
    pthread_t t;
    CHECK_INT(OS_Posix_TimeBaseAPI_Impl_Init(), OS_SUCCESS);
    token = (OS_object_token_t) { .obj_type = OS_OBJECT_TYPE_OS_TIMEBASE, .obj_idx = @{0|OS_MAX_TIMEBASES - 1}@ };
    OS_TimeBaseLock_Impl(&token);
    pthread_create(&t, NULL, enter, NULL);
    usleep(@{30000|40000}@);
    CHECK_INT(inside, 0);
    OS_TimeBaseUnlock_Impl(&token);
    pthread_join(t, NULL);
    CHECK_INT(inside, 1);
}
TEST(OS_TimeBaseLock_Impl__excludes_other_threads) { check_lock(); }
TEST(OS_TimeBaseUnlock_Impl__lets_the_next_thread_in) { check_lock(); }

static bool advances(void)
{
    uint32 first = SHARED->freerun_time;
    for (int i = 0; i < 1000 && SHARED->freerun_time == first; i++)
        usleep(2000);
    return SHARED->freerun_time != first;
}

TEST(OS_TimeBasePthreadEntry__drives_the_timebase)
{
    osal_up();
    create("@{run|go}@", outside);
    CHECK(advances());
    CHECK_INT(SHARED->freerun_time % @{2000|1000}@, 0);
    OS_VoidPtrValueWrapper_t arg = { 0 };
    pthread_t                t;
    arg.id = OS_ObjectIdFromInteger(@{0x90044|3}@); /* no such timebase: the thread ends */
    pthread_create(&t, NULL, OS_TimeBasePthreadEntry, arg.opaque_arg);
    CHECK_INT(pthread_join(t, NULL), 0);
}

TEST(OS_TimeBaseSet_Impl__arms_the_timer)
{
    osal_up();
    create("@{s|w}@", NULL);
    usleep(30000);
    CHECK_INT(SHARED->freerun_time, 0);
    SHARED->nominal_start_time = SHARED->nominal_interval_time = @{4000|7000}@;
    CHECK_INT(OS_TimeBaseSet_Impl(&token, @{4000|7000}@, @{4000|7000}@), OS_SUCCESS);
    CHECK_INT(SHARED->accuracy_usec, @{4000|7000}@);
    CHECK(advances());
    CHECK_INT(SHARED->freerun_time % @{4000|7000}@, 0);
}

TEST(OS_TimeBaseSet_Impl__one_shot_or_outside_clock)
{
    osal_up();
    create("one", NULL);
    CHECK_INT(OS_TimeBaseSet_Impl(&token, @{250000|90000}@, 0), OS_SUCCESS);
    CHECK_INT(SHARED->accuracy_usec, @{250000|90000}@);
    create("ext", outside);
    SHARED->accuracy_usec = @{5|6}@;
    CHECK_INT(OS_TimeBaseSet_Impl(&token, 1000, 1000), OS_SUCCESS);
    CHECK_INT(SHARED->accuracy_usec, @{5|6}@); /* only known for its own timer */
    CHECK_INT(IMPL->reset_flag, 1);
}

TEST(OS_TimeBaseCreate_Impl__fails_when_the_host_has_no_timer_left)
{
    osal_id_t     id;
    struct rlimit none = { 0, 0 };
    osal_up();
    CHECK_INT(setrlimit(RLIMIT_SIGPENDING, &none), 0);
    CHECK_INT(OS_TimeBaseCreate(&id, "@{t|u}@", NULL), OS_TIMER_ERR_UNAVAILABLE);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TIMEBASE), 0);
}

TEST(OS_UsecToTimespec__splits_off_the_seconds)
{
    struct timespec t;
    OS_UsecToTimespec(@{999999|250}@, &t);
    CHECK_INT(t.tv_sec, 0);
    CHECK_INT(t.tv_nsec, @{999999000|250000}@);
    OS_UsecToTimespec(1000000, &t);
    CHECK_INT(t.tv_sec, 1);
    CHECK_INT(t.tv_nsec, 0);
    OS_UsecToTimespec(@{2500000|3000007}@, &t);
    CHECK_INT(t.tv_sec, @{2|3}@);
    CHECK_INT(t.tv_nsec, @{500000000|7000}@);
}

TEST(OS_TimeBaseDelete_Impl__stops_the_timer_and_frees_its_signal)
{
    struct itimerspec left;
    osal_up();
    create("@{S|T}@", NULL);
    timer_t host = IMPL->host_timerid;
    CHECK_INT(timer_gettime(host, &left), 0);
    CHECK_INT(OS_TimeBaseDelete_Impl(&token), OS_SUCCESS);
    CHECK_INT(IMPL->assigned_signal, 0);
    CHECK_INT(timer_gettime(host, &left), -1);
}
TEST(OS_TimeBaseDelete_Impl__an_outside_clock_has_no_timer)
{
    void *result = NULL;
    osal_up();
    create("@{X|Y}@", outside);
    CHECK_INT(OS_TimeBaseDelete_Impl(&token), OS_SUCCESS);
    CHECK_INT(pthread_join(IMPL->handler_thread, &result), 0);
    CHECK(result == PTHREAD_CANCELED);
}

static uint32 never(osal_id_t id) { (void)id; while (1) usleep(1000000); }
TEST(OS_TimeBase_SigWaitImpl__gives_the_first_time_then_the_interval)
{
    osal_up();
    create("W", never);
    sigemptyset(&IMPL->sigset);
    sigaddset(&IMPL->sigset, SIGRTMIN + @{3|5}@);
    pthread_sigmask(SIG_BLOCK, &IMPL->sigset, NULL);
    SHARED->nominal_start_time = @{700|50}@, SHARED->nominal_interval_time = @{300|2000}@;
    IMPL->reset_flag = 1;
    uint32 expected[] = { @{700|50}@, @{300|2000}@, @{300|2000}@ };
    for (int i = 0; i < 3; i++)
    {
        pthread_kill(pthread_self(), SIGRTMIN + @{3|5}@);
        CHECK_INT(OS_TimeBase_SigWaitImpl(base), expected[i]);
        CHECK_INT(IMPL->reset_flag, 0);
    }
    CHECK_INT(OS_TimeBase_SigWaitImpl(OS_ObjectIdFromInteger(@{0|0x90006}@)), 0);
}
