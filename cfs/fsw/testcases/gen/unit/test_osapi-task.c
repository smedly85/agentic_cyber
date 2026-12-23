#include "osal/src/os/shared/src/osapi-task.c"
#include "unit.h"

TEST(OS_TaskDelay__waits_at_least_the_time_given)
{
    double start = unit_seconds();
    CHECK_INT(OS_TaskDelay(@{120|90}@), OS_SUCCESS);
    CHECK(unit_seconds() - start >= @{0.120|0.090}@);
}

TEST(OS_TaskDelay__zero_does_not_wait)
{
    double start = unit_seconds();
    for (int i = 0; i < @{100|200}@; i++)
        CHECK_INT(OS_TaskDelay(0), OS_SUCCESS);
    CHECK(unit_seconds() - start < 1);
}

TEST(OS_TaskAPI_Init__empties_the_table)
{
    memset(OS_task_table, @{0xA5|0x5C}@, sizeof OS_task_table);
    CHECK_INT(OS_TaskAPI_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_task_table);
}

static volatile int       ran;
static volatile osal_id_t ran_as;
static void note_task(void)
{
    ran_as = OS_TaskGetId();
    ran    = 1;
    while (1)
        OS_TaskDelay(20);
}
static void wait_until_ran(void)
{
    for (int i = 0; i < 2500 && !ran; i++)
        usleep(2000);
    CHECK_INT(ran, 1);
}

TEST(OS_TaskCreate__runs_the_function_as_a_task)
{
    osal_id_t      id, found;
    OS_task_prop_t info;
    osal_up();
    CHECK_INT(OS_TaskCreate(&id, "@{WORKER|DOER}@", note_task, OSAL_TASK_STACK_ALLOCATE, @{20000|32768}@, @{100|33}@, 0), OS_SUCCESS);
    wait_until_ran();
    CHECK(OS_ObjectIdEqual(ran_as, id));
    CHECK_INT(OS_TaskGetIdByName(&found, "@{WORKER|DOER}@"), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(found, id));
    CHECK_INT(OS_TaskGetInfo(id, &info), OS_SUCCESS);
    CHECK_INT(info.stack_size, @{20000|32768}@);
}

TEST(OS_TaskCreate__refuses_bad_arguments)
{
    osal_id_t id;
    char      name[OS_MAX_API_NAME + 1];
    osal_up();
    memset(name, 't', sizeof name);
    name[sizeof name - 1] = 0;
    CHECK_INT(OS_TaskCreate(NULL, "T", note_task, OSAL_TASK_STACK_ALLOCATE, 16384, 50, 0), OS_INVALID_POINTER);
    CHECK_INT(OS_TaskCreate(&id, NULL, note_task, OSAL_TASK_STACK_ALLOCATE, 16384, 50, 0), OS_INVALID_POINTER);
    CHECK_INT(OS_TaskCreate(&id, "T", NULL, OSAL_TASK_STACK_ALLOCATE, 16384, 50, 0), OS_INVALID_POINTER);
    CHECK_INT(OS_TaskCreate(&id, name, note_task, OSAL_TASK_STACK_ALLOCATE, 16384, 50, 0), OS_ERR_NAME_TOO_LONG);
    CHECK_INT(OS_TaskCreate(&id, "T", note_task, OSAL_TASK_STACK_ALLOCATE, 0, 50, 0), OS_ERR_INVALID_SIZE);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 0);
    CHECK_INT(OS_TaskCreate(&id, "@{T|U}@", note_task, OSAL_TASK_STACK_ALLOCATE, 16384, 50, 0), OS_SUCCESS);
    CHECK_INT(OS_TaskCreate(&id, "@{T|U}@", note_task, OSAL_TASK_STACK_ALLOCATE, 16384, 50, 0), OS_ERR_NAME_TAKEN);
}

TEST(OS_TaskCreate__a_failed_start_leaves_no_task)
{
    static char stack[@{64|100}@]; /* too small for a thread */
    osal_id_t   id;
    osal_up();
    CHECK(OS_TaskCreate(&id, "T", note_task, OSAL_STACKPTR_C(stack), sizeof stack, 50, 0) != OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 0);
}

TEST(OS_TaskGetId__is_undefined_outside_a_task)
{
    osal_id_t id;
    osal_up();
    CHECK(!OS_ObjectIdDefined(OS_TaskGetId()));
    CHECK_INT(OS_TaskCreate(&id, "@{A|B}@", note_task, OSAL_TASK_STACK_ALLOCATE, 16384, 50, 0), OS_SUCCESS);
    wait_until_ran();
    CHECK(OS_ObjectIdEqual(ran_as, id));
}

static volatile int hook_calls, tasks_at_hook = -1, spinning;
static void hook(void)
{
    hook_calls++;
    tasks_at_hook = objects(OS_OBJECT_TYPE_OS_TASK);
}
static void spin_with_hook(void)
{
    CHECK_INT(OS_TaskInstallDeleteHandler(hook), OS_SUCCESS);
    spinning = 1;
    while (1)
        OS_TaskDelay(5);
}
static void spin(void)
{
    spinning = 1;
    while (1)
        OS_TaskDelay(5);
}
static osal_id_t spinner(void (*function)(void))
{
    osal_id_t id;
    CHECK_INT(OS_TaskCreate(&id, "@{SPIN|LOOP}@", function, OSAL_TASK_STACK_ALLOCATE, 32768, 50, 0), OS_SUCCESS);
    for (int i = 0; i < 2500 && !spinning; i++)
        usleep(2000);
    CHECK_INT(spinning, 1);
    return id;
}
static int threads(void)
{
    struct stat s;
    CHECK_INT(stat("/proc/self/task", &s), 0);
    return s.st_nlink - 2;
}

TEST(OS_TaskDelete__ends_the_task_then_calls_its_handler)
{
    osal_up();
    int       n  = threads();
    osal_id_t id = spinner(spin_with_hook), other;
    CHECK_INT(threads(), n + 1);
    CHECK_INT(OS_TaskDelete(id), OS_SUCCESS);
    CHECK_INT(hook_calls, 1);
    CHECK_INT(tasks_at_hook, 0);
    for (int i = 0; i < 2500 && threads() > n; i++)
        usleep(2000);
    CHECK_INT(threads(), n);
    CHECK_INT(OS_TaskDelete(id), OS_ERR_INVALID_ID);
    CHECK_INT(hook_calls, 1);
    spinning = 0;
    CHECK_INT(OS_TaskDelete(spinner(spin)), OS_SUCCESS); /* the handler is optional */
    CHECK_INT(hook_calls, 1);
    CHECK_INT(OS_MutSemCreate(&other, "m", 0), OS_SUCCESS);
    CHECK_INT(OS_TaskDelete(@{other|OS_OBJECT_ID_UNDEFINED}@), OS_ERR_INVALID_ID);
}

static volatile int after_exit;
static void exit_early(void)
{
    OS_TaskExit();
    after_exit = 1;
}
static void wait_until_gone(void)
{
    for (int i = 0; i < 2500 && objects(OS_OBJECT_TYPE_OS_TASK); i++)
        usleep(2000);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 0);
}

TEST(OS_TaskExit__ends_the_calling_task_for_good)
{
    osal_id_t id, again;
    osal_up();
    int n = threads();
    CHECK_INT(OS_TaskCreate(&id, "@{EXIT|END}@", exit_early, OSAL_TASK_STACK_ALLOCATE, 32768, 50, 0), OS_SUCCESS);
    wait_until_gone();
    CHECK_INT(OS_TaskCreate(&again, "@{EXIT|END}@", exit_early, OSAL_TASK_STACK_ALLOCATE, 32768, 50, 0), OS_SUCCESS);
    wait_until_gone();
    for (int i = 0; i < 2500 && threads() > n; i++)
        usleep(2000);
    CHECK_INT(threads(), n);
    CHECK_INT(after_exit, 0);
}

static volatile int past_entry;
static void *enter(void *arg)
{
    OS_TaskEntryPoint(*(osal_id_t *)arg);
    past_entry = 1; /* a task never returns from its entry point */
    return NULL;
}

TEST(OS_TaskEntryPoint__runs_only_in_the_tasks_own_thread)
{
    pthread_t t;
    osal_up();
    osal_id_t id = spinner(spin);
    spinning     = 0;
    pthread_create(&t, NULL, enter, &id);
    pthread_join(t, NULL);
    CHECK_INT(spinning, 0);
    CHECK_INT(past_entry, 0);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 1); /* the task itself goes on */
}

static volatile int   prepared, started_events;
static int32          event_answer, prepare_status;
static osal_task_entry prepared_entry;
static osal_id_t      started_id;
static int32 on_event(OS_Event_t event, osal_id_t id, void *data)
{
    (void)data;
    if (event != OS_EVENT_TASK_STARTUP)
        return OS_SUCCESS;
    started_events++;
    started_id = id;
    return prepared == 0 ? OS_SUCCESS : event_answer;
}
static void prepare_again(void)
{
    osal_id_t me = OS_TaskGetId();
    prepared     = 1;
    prepare_status = OS_TaskPrepare(me, &prepared_entry);
    prepared     = 2;
    while (1)
        OS_TaskDelay(5);
}
static void run_prepare(int32 answer)
{
    osal_id_t id;
    osal_up();
    event_answer = answer;
    CHECK_INT(OS_RegisterEventHandler(on_event), OS_SUCCESS);
    CHECK_INT(OS_TaskCreate(&id, "P", prepare_again, OSAL_TASK_STACK_ALLOCATE, 32768, 50, 0), OS_SUCCESS);
    for (int i = 0; i < 2500 && prepared != 2; i++)
        usleep(2000);
    CHECK_INT(prepared, 2);
    CHECK_INT(started_events, 2);
    CHECK(OS_ObjectIdEqual(started_id, id));
}

TEST(OS_TaskPrepare__gives_the_function_and_announces_the_start)
{
    run_prepare(OS_SUCCESS);
    CHECK_INT(prepare_status, OS_SUCCESS);
    CHECK(prepared_entry == prepare_again);
}

TEST(OS_TaskPrepare__the_event_handler_can_stop_the_task)
{
    run_prepare(@{OS_ERROR|OS_ERR_NOT_IMPLEMENTED}@);
    CHECK_INT(prepare_status, @{OS_ERROR|OS_ERR_NOT_IMPLEMENTED}@);
    CHECK(prepared_entry == NULL);
}

TEST(OS_TaskPrepare__refuses_another_thread_or_an_unknown_task)
{
    osal_task_entry entry = spin;
    osal_up();
    osal_id_t id = spinner(spin);
    CHECK_INT(OS_TaskPrepare(id, &entry), OS_ERROR);
    CHECK(entry == NULL);
    entry = spin;
    CHECK_INT(OS_TaskPrepare(OS_ObjectIdFromInteger(@{0|0x10009}@), &entry), OS_ERR_INVALID_ID);
    CHECK(entry == NULL);
}

static volatile pthread_t spinner_thread;
static void spin_and_tell(void)
{
    spinner_thread = pthread_self();
    spin();
}

TEST(OS_TaskFindIdBySystemData__finds_the_task_of_a_thread)
{
    osal_id_t id, found;
    osal_up();
    id = spinner(spin_and_tell);
    pthread_t thread = spinner_thread, self = pthread_self();
    CHECK_INT(OS_TaskFindIdBySystemData(&found, &thread, sizeof thread), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(found, id));
    CHECK_INT(OS_TaskFindIdBySystemData(&found, &self, sizeof self), OS_ERR_NAME_NOT_FOUND); /* no task */
    CHECK_INT(OS_TaskFindIdBySystemData(NULL, &thread, sizeof thread), OS_INVALID_POINTER);
    CHECK_INT(OS_TaskFindIdBySystemData(&found, NULL, sizeof thread), OS_INVALID_POINTER);
    CHECK_INT(OS_TaskFindIdBySystemData(&found, &thread, sizeof thread @{- 1|+ 1}@), OS_INVALID_POINTER);
    CHECK_INT(OS_TaskDelete(id), OS_SUCCESS); /* the search kept nothing */
}

TEST(OS_TaskInstallDeleteHandler__is_for_the_calling_task)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_TaskInstallDeleteHandler(hook), OS_ERR_INVALID_ID); /* no task */
    id = spinner(spin_with_hook);
    CHECK_INT(hook_calls, 0);
    CHECK_INT(OS_TaskDelete(id), OS_SUCCESS);
    CHECK_INT(hook_calls, 1);
}
