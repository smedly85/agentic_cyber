/* OSAL start-up, clean-up and event notification. */
#include "osal/src/os/shared/src/osapi-common.c"
#include "unit.h"

static int       events[8];
static osal_id_t last_id;
static int32     answer;
static int32 on_event(OS_Event_t event, osal_id_t id, void *data)
{
    (void)data;
    events[event]++;
    last_id = id;
    return event == OS_EVENT_RESOURCE_ALLOCATED ? answer : OS_SUCCESS;
}

TEST(OS_API_Init__makes_every_object_type_usable)
{
    osal_id_t mutex, sem, count, queue, file, dir;
    osal_up();
    CHECK_INT(OS_MutSemCreate(&mutex, "M", 0), OS_SUCCESS);
    CHECK_INT(OS_BinSemCreate(&sem, "B", @{1|0}@, 0), OS_SUCCESS);
    CHECK_INT(OS_CountSemCreate(&count, "C", @{2|5}@, 0), OS_SUCCESS);
    CHECK_INT(OS_QueueCreate(&queue, "Q", @{3|4}@, @{16|32}@, 0), OS_SUCCESS);
    CHECK_INT(OS_FileSysAddFixedMap(&dir, ".", "/here"), OS_SUCCESS);
    CHECK_INT(OS_OpenCreate(&file, "/here/f", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_SUCCESS);
    CHECK_INT(OS_DirectoryOpen(&dir, "/here"), OS_SUCCESS);
}

TEST(OS_API_Init__sets_a_tick_that_divides_the_second)
{
    osal_up();
    CHECK(OS_SharedGlobalVars.TicksPerSecond > 0);
    CHECK_INT(OS_SharedGlobalVars.DebugLevel, 1);
    CHECK_INT((int64)OS_SharedGlobalVars.TicksPerSecond * OS_SharedGlobalVars.MicroSecPerTick, 1000000);
}

TEST(OS_API_Init__called_again_keeps_the_objects)
{
    osal_id_t id, found;
    osal_up();
    CHECK_INT(OS_MutSemCreate(&id, "@{KEEP|STAY}@", 0), OS_SUCCESS);
    CHECK_INT(OS_API_Init(), OS_SUCCESS);
    CHECK_INT(OS_MutSemGetIdByName(&found, "@{KEEP|STAY}@"), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(id, found));
}

TEST(OS_DeleteAllObjects__deletes_objects_of_every_type)
{
    osal_id_t id;
    char      name[OS_MAX_API_NAME];
    osal_up();
    for (int i = 0; i < @{3|5}@; i++)
    {
        snprintf(name, sizeof name, "N%d", i);
        CHECK_INT(OS_MutSemCreate(&id, name, 0), OS_SUCCESS);
        CHECK_INT(OS_QueueCreate(&id, name, 2, 8, 0), OS_SUCCESS);
        CHECK_INT(OS_BinSemCreate(&id, name, 0, 0), OS_SUCCESS);
    }
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), @{3|5}@);
    OS_DeleteAllObjects();
    for (osal_objtype_t type = 0; type < OS_OBJECT_TYPE_USER; type++)
        if (type != OS_OBJECT_TYPE_OS_CONSOLE) /* there is no call to delete a console */
            CHECK_INT(objects(type), 0);
}

static void idle_task(void)
{
    while (1)
        OS_TaskDelay(20);
}

TEST(OS_DeleteAllObjects__ends_running_tasks)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_TaskCreate(&id, "@{WORK|LOOP}@", idle_task, OSAL_TASK_STACK_ALLOCATE, 16384, OSAL_PRIORITY_C(50), 0), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 1);
    OS_DeleteAllObjects();
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TASK), 0);
}

static osal_objtype_t deleted[8];
static int            n_deleted;
static int32 note_deleted(OS_Event_t event, osal_id_t id, void *data)
{
    (void)data;
    if (event == OS_EVENT_RESOURCE_DELETED && n_deleted < 8)
        deleted[n_deleted++] = OS_IdentifyObject(id);
    return OS_SUCCESS;
}

TEST(OS_DeleteAllObjects__stops_timers_and_tasks_before_what_they_use)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_@{QueueCreate(&id, "Q", 2, 8, 0)|MutSemCreate(&id, "M", 0)}@, OS_SUCCESS);
    CHECK_INT(OS_TaskCreate(&id, "T", idle_task, OSAL_TASK_STACK_ALLOCATE, 16384, OSAL_PRIORITY_C(50), 0), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseCreate(&id, "B", NULL), OS_SUCCESS);
    CHECK_INT(OS_RegisterEventHandler(note_deleted), OS_SUCCESS);
    OS_DeleteAllObjects();
    CHECK_INT(n_deleted, 3);
    CHECK_INT(deleted[0], OS_OBJECT_TYPE_OS_TIMEBASE);
    CHECK_INT(deleted[1], OS_OBJECT_TYPE_OS_TASK);
    CHECK_INT(deleted[2], OS_OBJECT_TYPE_OS_@{QUEUE|MUTEX}@);
}

TEST(OS_RegisterEventHandler__refuses_no_handler)
{
    CHECK_INT(OS_RegisterEventHandler(NULL), OS_INVALID_POINTER);
}

TEST(OS_RegisterEventHandler__handler_sees_objects_come_and_go)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_RegisterEventHandler(on_event), OS_SUCCESS);
    CHECK_INT(OS_@{Mut|Bin}@SemCreate(&id, "E", 0@{|, 0}@), OS_SUCCESS);
    CHECK_INT(events[OS_EVENT_RESOURCE_ALLOCATED], 1);
    CHECK_INT(events[OS_EVENT_RESOURCE_CREATED], 1);
    CHECK(OS_ObjectIdEqual(last_id, id));
    CHECK_INT(OS_@{Mut|Bin}@SemDelete(id), OS_SUCCESS);
    CHECK_INT(events[OS_EVENT_RESOURCE_DELETED], 1);
}

/* osapi-common.h: "If the handler returns non-success, the error will be returned to the caller and
   the creation process is aborted." OS_ObjectIdAllocateNew then calls OS_ObjectIdFinalizeNew with
   the table still locked, which locks it again. */
TEST_XFAIL(OS_RegisterEventHandler__handler_can_refuse_an_object, "refusing an object deadlocks")
{
    osal_id_t id;
    osal_up();
    answer = @{OS_ERROR|OS_ERR_INVALID_PRIORITY}@;
    CHECK_INT(OS_RegisterEventHandler(on_event), OS_SUCCESS);
    CHECK_INT(OS_MutSemCreate(&id, "E", 0), @{OS_ERROR|OS_ERR_INVALID_PRIORITY}@);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), 0);
}

TEST(OS_API_Init__fails_cleanly_when_a_layer_cannot_start)
{
    void OS_BSP_Initialize(void);
    osal_id_t id;
    OS_BSP_Initialize();
    no_more_memory(); /* no stack for the console's thread */
    CHECK(OS_API_Init() != OS_SUCCESS);
    CHECK(OS_@{MutSemCreate(&id, "m", 0)|CountSemCreate(&id, "c", 1, 0)}@ != OS_SUCCESS);
}

static void *seen_data;
static int32 answer_all(OS_Event_t event, osal_id_t id, void *data)
{
    on_event(event, id, data);
    seen_data = data;
    return @{-7|42}@;
}

TEST(OS_NotifyEvent__passes_everything_to_the_handler)
{
    int something;
    CHECK_INT(OS_NotifyEvent(OS_EVENT_TASK_STARTUP, OS_ObjectIdFromInteger(1), NULL), OS_SUCCESS); /* no handler */
    CHECK_INT(OS_RegisterEventHandler(answer_all), OS_SUCCESS);
    CHECK_INT(OS_NotifyEvent(OS_EVENT_@{TASK_STARTUP|RESOURCE_DELETED}@, OS_ObjectIdFromInteger(@{0x10005|0x20006}@), &something), @{-7|42}@);
    CHECK_INT(events[OS_EVENT_@{TASK_STARTUP|RESOURCE_DELETED}@], 1);
    CHECK_INT(OS_ObjectIdToInteger(last_id), @{0x10005|0x20006}@);
    CHECK(seen_data == &something);
}

TEST(OS_strnlen__stops_at_the_end_or_the_limit)
{
    char open_ended[4] = { 'a', 'b', 'c', 'd' };
    CHECK_INT(OS_strnlen("@{hello|cFS}@", 10), @{5|3}@);
    CHECK_INT(OS_strnlen("@{hello|cFS}@", @{3|2}@), @{3|2}@);
    CHECK_INT(OS_strnlen("", @{4|1}@), 0);
    CHECK_INT(OS_strnlen(open_ended, sizeof open_ended), 4);
    CHECK_INT(OS_strnlen("x", 0), 0);
}

static void on_tick(osal_id_t id, uint32 *accuracy) { (void)id, (void)accuracy; }

TEST(OS_CleanUpObject__deletes_an_object_of_any_type)
{
    static const osal_objtype_t types[] = { OS_OBJECT_TYPE_OS_TASK, OS_OBJECT_TYPE_OS_QUEUE, OS_OBJECT_TYPE_OS_BINSEM, OS_OBJECT_TYPE_OS_COUNTSEM, OS_OBJECT_TYPE_OS_MUTEX,
                                            OS_OBJECT_TYPE_OS_TIMECB, OS_OBJECT_TYPE_OS_TIMEBASE, OS_OBJECT_TYPE_OS_STREAM, OS_OBJECT_TYPE_OS_DIR, OS_OBJECT_TYPE_OS_CONDVAR, OS_OBJECT_TYPE_OS_MODULE };
    enum { N = sizeof types / sizeof *types };
    osal_id_t id[N], map;
    uint32    count = @{0|10}@, accuracy;
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&map, ".", "/c"), OS_SUCCESS);
    CHECK_INT(OS_TaskCreate(&id[0], "T", idle_task, OSAL_TASK_STACK_ALLOCATE, 16384, OSAL_PRIORITY_C(50), 0), OS_SUCCESS);
    CHECK_INT(OS_QueueCreate(&id[1], "Q", 2, 8, 0), OS_SUCCESS);
    CHECK_INT(OS_BinSemCreate(&id[2], "B", 0, 0), OS_SUCCESS);
    CHECK_INT(OS_CountSemCreate(&id[3], "C", 0, 0), OS_SUCCESS);
    CHECK_INT(OS_MutSemCreate(&id[4], "M", 0), OS_SUCCESS);
    CHECK_INT(OS_TimerCreate(&id[5], "TC", &accuracy, on_tick), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseCreate(&id[6], "TB", NULL), OS_SUCCESS);
    CHECK_INT(OS_OpenCreate(&id[7], "/c/f", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_SUCCESS);
    CHECK_INT(OS_DirectoryOpen(&id[8], "/c"), OS_SUCCESS);
    CHECK_INT(OS_CondVarCreate(&id[9], "CV", 0), OS_SUCCESS);
    CHECK_INT(system("cp /lib/*-linux-gnu/libm.so.6 lib.so"), 0);
    CHECK_INT(OS_ModuleLoad(&id[10], "MOD", "/c/lib.so", OS_MODULE_FLAG_LOCAL_SYMBOLS), OS_SUCCESS);
    for (int i = 0; i < N; i++)
    {
        int before = objects(types[i]);
        OS_CleanUpObject(id[i], &count);
        CHECK_INT(objects(types[i]), before - 1);
        CHECK_INT(count, @{0|10}@ + i + 1);
    }
    OS_CleanUpObject(OS_SharedGlobalVars.PrintfConsoleId, &count); /* counted, but there is no way to delete it */
    CHECK_INT(count, @{0|10}@ + N + 1);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_CONSOLE), 1);
}
