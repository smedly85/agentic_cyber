#include "osal/src/os/posix/src/os-impl-tasks.c"
#include "unit.h"

static void nothing(int sig) { (void)sig; }

TEST(OS_TaskDelay_Impl__waits_milliseconds)
{
    double start = unit_seconds(), spent;
    CHECK_INT(OS_TaskDelay_Impl(@{150|80}@), OS_SUCCESS);
    spent = unit_seconds() - start;
    CHECK(spent >= @{0.150|0.080}@ && spent < 5);
}

TEST(OS_TaskDelay_Impl__carries_into_seconds)
{
    double start;
    do
        start = unit_seconds();
    while (start - (long)start < @{0.90|0.85}@); /* so that the wait ends in another second */
    CHECK_INT(OS_TaskDelay_Impl(@{1200|1250}@), OS_SUCCESS);
    CHECK(unit_seconds() - start >= @{1.200|1.250}@);
    CHECK(unit_seconds() - start < 5);
}

TEST(OS_TaskDelay_Impl__signals_do_not_shorten_it)
{
    struct sigaction  act   = { .sa_handler = nothing };
    struct itimerspec every = { { 0, 20000000 }, { 0, 20000000 } };
    timer_t           timer;
    sigaction(SIGALRM, &act, NULL);
    CHECK_INT(timer_create(CLOCK_MONOTONIC, NULL, &timer), 0);
    timer_settime(timer, 0, &every, NULL);
    double start = unit_seconds();
    CHECK_INT(OS_TaskDelay_Impl(@{200|170}@), OS_SUCCESS);
    CHECK(unit_seconds() - start >= @{0.200|0.170}@);
}

/* ---- threads ---- */

static bool blocked(int sig)
{
    sigset_t now;
    pthread_sigmask(SIG_SETMASK, NULL, &now);
    return sigismember(&now, sig);
}

TEST(OS_Posix_TaskAPI_Impl_Init__prepares_the_signals_and_limits)
{
    memset(OS_impl_task_table, @{1|0xFF}@, sizeof OS_impl_task_table);
    CHECK_INT(OS_Posix_TaskAPI_Impl_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_impl_task_table);
    CHECK(blocked(@{SIGALRM|SIGUSR1}@) && blocked(SIGHUP) && blocked(SIGRTMIN));
    CHECK(!blocked(@{SIGINT|SIGABRT}@) && !blocked(@{SIGSEGV|SIGFPE}@));
    CHECK(!sigismember(&POSIX_GlobalVars.NormalSigMask, SIGHUP)); /* what tasks start with */
    CHECK(sigismember(&POSIX_GlobalVars.NormalSigMask, SIGRTMIN) && sigismember(&POSIX_GlobalVars.NormalSigMask, SIGRTMAX));
    struct sigaction hangup;
    CHECK_INT(sigaction(SIGHUP, NULL, &hangup), 0);
    CHECK(hangup.sa_handler != SIG_DFL); /* it wakes a task, and must not end the program */
    CHECK_INT(POSIX_GlobalVars.PageSize, sysconf(_SC_PAGESIZE));
    CHECK(!OS_ObjectIdDefined(OS_TaskGetId_Impl()));
}

TEST(OS_Posix_GetSchedulerParams__needs_a_wide_enough_priority_range)
{
    POSIX_PriorityLimits_t limits = { 0 };
    CHECK(OS_Posix_GetSchedulerParams(@{SCHED_FIFO|SCHED_RR}@, &limits));
    CHECK_INT(limits.PriorityMin, 1);
    CHECK_INT(limits.PriorityMax, 99);
    CHECK(!OS_Posix_GetSchedulerParams(SCHED_OTHER, &limits)); /* 0 to 0 */
    CHECK(!OS_Posix_GetSchedulerParams(@{-1|9999}@, &limits));
}

/* OSAL priorities run from 0, the highest, to 255; the ends are kept for them alone. */
TEST(OS_PriorityRemap__maps_osal_priorities_to_the_hosts_range)
{
    const int low = @{1|10}@, high = @{98|60}@;
    POSIX_GlobalVars.PriLimits.PriorityMin = low, POSIX_GlobalVars.PriLimits.PriorityMax = high;
    CHECK_INT(OS_PriorityRemap(0), high);
    CHECK_INT(OS_PriorityRemap(OS_MAX_TASK_PRIORITY), low);
    CHECK_INT(OS_PriorityRemap(1), high - 1);
    CHECK_INT(OS_PriorityRemap(OS_MAX_TASK_PRIORITY - 1), low + 1);
    for (int i = 1; i < OS_MAX_TASK_PRIORITY; i++)
        CHECK(OS_PriorityRemap(i) <= OS_PriorityRemap(i - 1) && OS_PriorityRemap(i) > low && OS_PriorityRemap(i) < high);
    CHECK_INT(OS_PriorityRemap(@{124|102}@), @{51|40}@); /* 1 + 1 + 130*95/253, 10 + 1 + 152*48/253; both are rounded up */
}

static void *echo(void *arg) { return (char *)arg + 1; }
static void *stack_of(void *arg)
{
    int here;
    return arg = &here;
}
static size_t stack_size;
static void *measure(void *arg)
{
    pthread_attr_t attr;
    pthread_getattr_np(pthread_self(), &attr);
    pthread_attr_getstacksize(&attr, &stack_size);
    return arg;
}

TEST(OS_Posix_InternalTaskCreate_Impl__starts_a_joinable_thread)
{
    pthread_t t;
    void     *result;
    char      word[4];
    CHECK_INT(OS_Posix_TaskAPI_Impl_Init(), OS_SUCCESS);
    CHECK_INT(OS_Posix_InternalTaskCreate_Impl(&t, @{50|200}@, OSAL_TASK_STACK_ALLOCATE, @{16384|50000}@, echo, word), OS_SUCCESS);
    CHECK_INT(pthread_join(t, &result), 0);
    CHECK(result == word + 1);
    CHECK_INT(OS_Posix_InternalTaskCreate_Impl(&t, 50, OSAL_TASK_STACK_ALLOCATE, @{100000|123456}@, measure, NULL), OS_SUCCESS);
    pthread_join(t, NULL);
    CHECK(stack_size >= @{100000|123456}@ + PTHREAD_STACK_MIN); /* what the C library itself needs comes on top */
    CHECK(stack_size < @{100000|123456}@ + PTHREAD_STACK_MIN + 4 * sysconf(_SC_PAGESIZE));
}

TEST(OS_Posix_InternalTaskCreate_Impl__uses_the_callers_stack)
{
    static char stack[@{200000|300000}@] __attribute__((aligned(65536)));
    pthread_t   t;
    void       *at;
    CHECK_INT(OS_Posix_TaskAPI_Impl_Init(), OS_SUCCESS);
    CHECK_INT(OS_Posix_InternalTaskCreate_Impl(&t, 50, OSAL_STACKPTR_C(stack), sizeof stack, stack_of, NULL), OS_SUCCESS);
    pthread_join(t, &at);
    CHECK((char *)at > stack && (char *)at < stack + sizeof stack);
    CHECK_INT(OS_Posix_InternalTaskCreate_Impl(&t, 50, OSAL_STACKPTR_C(stack), @{100|1000}@, echo, NULL), OS_ERROR); /* too small */
}

TEST(OS_Posix_InternalTaskCreate_Impl__reports_a_thread_that_cannot_start)
{
    pthread_t t;
    CHECK_INT(OS_Posix_TaskAPI_Impl_Init(), OS_SUCCESS);
    no_more_memory();
    CHECK_INT(OS_Posix_InternalTaskCreate_Impl(&t, 50, OSAL_TASK_STACK_ALLOCATE, @{1000000|2000000}@, echo, NULL), OS_ERROR);
}

TEST(OS_TaskIdMatchSystemData_Impl__compares_the_thread)
{
    OS_object_token_t token = { .obj_type = OS_OBJECT_TYPE_OS_TASK, .obj_idx = @{4|OS_MAX_TASKS - 1}@ };
    pthread_t         me = pthread_self(), other;
    pthread_create(&other, NULL, echo, NULL);
    OS_impl_task_table[@{4|OS_MAX_TASKS - 1}@].id = me;
    CHECK(OS_TaskIdMatchSystemData_Impl(&me, &token, NULL));
    CHECK(!OS_TaskIdMatchSystemData_Impl(&other, &token, NULL));
    pthread_join(other, NULL);
}

static volatile int       ran;
static volatile osal_id_t ran_as;
static void note_task(void)
{
    ran_as = OS_TaskGetId_Impl();
    ran    = 1;
}
static osal_id_t start_task(void)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_TaskCreate(&id, "@{T1|T2}@", note_task, OSAL_TASK_STACK_ALLOCATE, 16384, @{80|20}@, 0), OS_SUCCESS);
    for (int i = 0; i < 2500 && !ran; i++)
        usleep(2000);
    CHECK_INT(ran, 1);
    return id;
}

TEST(OS_TaskGetId_Impl__is_the_id_of_the_running_task)
{
    osal_id_t id = start_task();
    CHECK(OS_ObjectIdEqual(ran_as, id));
    CHECK(!OS_ObjectIdDefined(OS_TaskGetId_Impl()));
}

TEST(OS_PthreadTaskEntry__runs_the_function_and_ends_the_task)
{
    start_task();
    for (int i = 0; i < 2500 && objects(OS_OBJECT_TYPE_OS_TASK); i++)
        usleep(2000);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 0); /* it returned */
    pthread_t                t;
    OS_VoidPtrValueWrapper_t arg = { 0 };
    ran    = 0;
    arg.id = OS_ObjectIdFromInteger(@{0x10044|7}@); /* no such task: nothing to run */
    pthread_create(&t, NULL, OS_PthreadTaskEntry, arg.opaque_arg);
    pthread_join(t, NULL);
    CHECK_INT(ran, 0);
}

TEST(OS_TaskCreate_Impl__without_real_time_priorities_uses_the_lowest)
{
    osal_id_t    id;
    osal_index_t at;
    osal_up();
    POSIX_GlobalVars.EnableTaskPriorities = false;
    CHECK_INT(OS_TaskCreate(&id, "P", note_task, OSAL_TASK_STACK_ALLOCATE, 16384, @{80|20}@, 0), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdToArrayIndex(OS_OBJECT_TYPE_OS_TASK, id, &at), OS_SUCCESS);
    CHECK_INT(OS_task_table[at].priority, OS_MAX_TASK_PRIORITY);
}

TEST(OS_TaskCreate_Impl__asks_for_the_priority_when_the_host_allows_it)
{
    osal_id_t     id;
    struct rlimit none = { 0, 0 };
    osal_up();
    setrlimit(RLIMIT_RTPRIO, &none);
    POSIX_GlobalVars.EnableTaskPriorities = true;
    POSIX_GlobalVars.SelectedRtScheduler  = @{SCHED_FIFO|SCHED_RR}@;
    POSIX_GlobalVars.PriLimits.PriorityMin = 1, POSIX_GlobalVars.PriLimits.PriorityMax = 98;
    CHECK_INT(OS_TaskCreate(&id, "P", note_task, OSAL_TASK_STACK_ALLOCATE, 16384, 80, 0), OS_ERROR); /* this user may not */
}

static volatile int stop, cleaned;
static void note_cleanup(void *arg) { (void)arg; cleaned = 1; }
static void *sleeper(void *arg)
{
    pthread_cleanup_push(note_cleanup, NULL);
    while (!stop)
        usleep(1000);
    pthread_cleanup_pop(0);
    return arg;
}
static OS_object_token_t               slot = { .obj_type = OS_OBJECT_TYPE_OS_TASK, .obj_idx = @{4|OS_MAX_TASKS - 1}@ };
static OS_impl_task_internal_record_t *in_slot(void) { return OS_OBJECT_TABLE_GET(OS_impl_task_table, slot); }

TEST(OS_TaskDelete_Impl__cancels_the_thread_and_waits_for_it)
{
    pthread_create(&in_slot()->id, NULL, sleeper, NULL);
    usleep(@{10000|20000}@);
    CHECK_INT(OS_TaskDelete_Impl(&slot), OS_SUCCESS);
    CHECK_INT(cleaned, 1); /* it has ended by now */
}

TEST(OS_TaskMatch_Impl__is_for_the_running_thread)
{
    in_slot()->id = pthread_self();
    CHECK_INT(OS_TaskMatch_Impl(&slot), OS_SUCCESS);
    pthread_create(&in_slot()->id, NULL, sleeper, NULL);
    CHECK_INT(OS_TaskMatch_Impl(&slot), OS_@{ERROR|ERROR}@);
    stop = 1;
    pthread_join(in_slot()->id, NULL);
}

TEST(OS_TaskDetach_Impl__lets_the_thread_end_alone)
{
    pthread_create(&in_slot()->id, NULL, sleeper, NULL);
    CHECK_INT(OS_TaskDetach_Impl(&slot), OS_SUCCESS);
    CHECK_INT(pthread_join(in_slot()->id, NULL), EINVAL);
    CHECK_INT(OS_TaskDetach_Impl(&slot), OS_ERROR); /* only once */
    stop = @{1|2}@;
}

static volatile int after_exit;
static void *exits(void *arg)
{
    OS_TaskExit_Impl();
    after_exit = 1;
    return arg;
}
TEST(OS_TaskExit_Impl__ends_the_thread)
{
    pthread_t t;
    void     *result = &t;
    pthread_create(&t, NULL, exits, (void *)@{7|9}@);
    CHECK_INT(pthread_join(t, &result), 0);
    CHECK_INT(after_exit, 0);
    CHECK(result == NULL);
}

static void *register_and_ask(void *arg)
{
    int state = -1, kind = -1;
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, NULL);
    pthread_setcanceltype(PTHREAD_CANCEL_ASYNCHRONOUS, NULL);
    CHECK_INT(OS_TaskRegister_Impl(OS_ObjectIdFromInteger(@{0x10007|0x10022}@)), OS_SUCCESS);
    pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, &state);
    pthread_setcanceltype(PTHREAD_CANCEL_DEFERRED, &kind);
    CHECK_INT(state, PTHREAD_CANCEL_ENABLE);
    CHECK_INT(kind, PTHREAD_CANCEL_DEFERRED);
    CHECK_INT(OS_ObjectIdToInteger(OS_TaskGetId_Impl()), @{0x10007|0x10022}@);
    return arg;
}
TEST(OS_TaskRegister_Impl__gives_the_thread_its_id)
{
    pthread_t t;
    CHECK_INT(OS_Posix_TaskAPI_Impl_Init(), OS_SUCCESS);
    pthread_create(&t, NULL, register_and_ask, NULL);
    pthread_join(t, NULL);
    CHECK(!OS_ObjectIdDefined(OS_TaskGetId_Impl())); /* only that thread */
    pthread_key_delete(POSIX_GlobalVars.ThreadKey);
    CHECK_INT(OS_TaskRegister_Impl(OS_ObjectIdFromInteger(0x10001)), OS_ERROR);
}

TEST(OS_TaskValidateSystemData_Impl__wants_a_thread)
{
    pthread_t self = pthread_self();
    CHECK_INT(OS_TaskValidateSystemData_Impl(&self, sizeof self), OS_SUCCESS);
    CHECK_INT(OS_TaskValidateSystemData_Impl(NULL, sizeof self), OS_INVALID_POINTER);
    CHECK_INT(OS_TaskValidateSystemData_Impl(&self, sizeof self @{- 1|+ 8}@), OS_INVALID_POINTER);
}
