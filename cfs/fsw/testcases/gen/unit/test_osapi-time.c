#include "osal/src/os/shared/src/osapi-time.c"
#include "unit.h"

TEST(OS_TimerCbAPI_Init__empties_the_table)
{
    memset(OS_timecb_table, @{0xA5|0x5C}@, sizeof OS_timecb_table);
    CHECK_INT(OS_TimerCbAPI_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_timecb_table);
}

static osal_id_t    base, timers[4];
static volatile int calls[4];
static int32        inside = 1;
static uint32 by_hand(osal_id_t id) { (void)id; usleep(1000); return 1000; }
static void note(osal_id_t id, void *arg) { (void)id; calls[(intptr_t)arg]++; }
static void three_timers(void)
{
    osal_up();
    CHECK_INT(OS_TimeBaseCreate(&base, "@{BASE|CLOCK}@", by_hand), OS_SUCCESS);
    for (intptr_t i = 0; i < 3; i++)
    {
        char name[4] = { 't', '0' + i };
        CHECK_INT(OS_TimerAdd(&timers[i], name, base, note, (void *)i), OS_SUCCESS);
        CHECK_INT(OS_TimerSet(timers[i], @{1000|2000}@, @{1000|2000}@), OS_SUCCESS);
    }
}
static bool all_called(int except)
{
    memset((void *)calls, 0, sizeof calls);
    for (int tries = 0; tries < 2500; tries++, usleep(2000))
        if ((except == 0 || calls[0] > 1) && (except == 1 || calls[1] > 1) && (except == 2 || calls[2] > 1))
            break;
    for (int i = 0; i < 3; i++)
        if ((calls[i] > 0) != (i != except))
            return false;
    return true;
}
static void check_timer_delete(int which)
{
    three_timers();
    CHECK(all_called(-1));
    CHECK_INT(OS_TimerDelete(timers[which]), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TIMECB), 2);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TIMEBASE), 1); /* shared, so it stays */
    CHECK(all_called(which));
    CHECK_INT(OS_TimerDelete(timers[which]), OS_ERR_INVALID_ID);
    for (int i = 0; i < 3; i++)
        if (i != which)
            CHECK_INT(OS_TimerDelete(timers[i]), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseDelete(base), OS_SUCCESS); /* nothing refers to it any more */
}
TEST(OS_TimerDelete__the_newest_leaves_the_others_running) { check_timer_delete(2); }
TEST(OS_TimerDelete__the_middle_leaves_the_others_running) { check_timer_delete(1); }
TEST(OS_TimerDelete__the_oldest_leaves_the_others_running) { check_timer_delete(0); }

static void simple(osal_id_t id) { calls[3]++; timers[3] = id; }

TEST(OS_TimerDelete__takes_the_timers_own_timebase_along)
{
    osal_id_t id;
    uint32    accuracy;
    osal_up();
    CHECK_INT(OS_TimerCreate(&id, "@{ONE|OWN}@", &accuracy, simple), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TIMEBASE), 1);
    CHECK_INT(OS_TimerDelete(id), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TIMEBASE), 0);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TIMECB), 0);
    CHECK_INT(OS_TimerDelete(OS_ObjectIdFromInteger(@{0|0xB0003}@)), OS_ERR_INVALID_ID);
}

static void delete_inside(osal_id_t id, void *arg)
{
    (void)arg;
    if (inside == 1)
        inside = OS_TimerDelete(id);
}

TEST(OS_TimerDelete__is_refused_inside_a_timer)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_TimeBaseCreate(&base, "B", by_hand), OS_SUCCESS);
    CHECK_INT(OS_TimerAdd(&id, "@{x|y}@", base, delete_inside, NULL), OS_SUCCESS);
    CHECK_INT(OS_TimerSet(id, 1000, 1000), OS_SUCCESS);
    for (int i = 0; i < 2500 && inside == 1; i++)
        usleep(2000);
    CHECK_INT(inside, OS_ERR_INCORRECT_OBJ_STATE);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TIMECB), 1);
}

TEST(OS_Timer_NoArgCallback__calls_the_function_with_the_timer)
{
    OS_Timer_ArgWrapper_t conv = { .opaque_arg = NULL };
    conv.timer_callback_func   = simple;
    OS_Timer_NoArgCallback(OS_ObjectIdFromInteger(@{0xB0001|0xB0007}@), conv.opaque_arg);
    CHECK_INT(calls[3], 1);
    CHECK_INT(OS_ObjectIdToInteger(timers[3]), @{0xB0001|0xB0007}@);
}

static int32 add_flagless(osal_id_t *id, const char *name, osal_id_t b, OS_ArgCallback_t f, void *arg) { return OS_DoTimerAdd(id, name, b, f, arg, 0); }
static void check_timer_add(int32 (*add)(osal_id_t *, const char *, osal_id_t, OS_ArgCallback_t, void *))
{
    osal_id_t id;
    char      name[OS_MAX_API_NAME + 1] = "";
    osal_up();
    CHECK_INT(OS_TimeBaseCreate(&base, "B", by_hand), OS_SUCCESS);
    memset(name, 'n', OS_MAX_API_NAME);
    CHECK_INT(add(NULL, "a", base, note, NULL), OS_INVALID_POINTER);
    CHECK_INT(add(&id, NULL, base, note, NULL), OS_INVALID_POINTER);
    CHECK_INT(add(&id, name, base, note, NULL), OS_ERR_NAME_TOO_LONG);
    CHECK_INT(add(&id, "a", base, NULL, NULL), OS_INVALID_POINTER);
    CHECK_INT(add(&id, "a", OS_ObjectIdFromInteger(@{0|0xA0004}@), note, NULL), OS_ERR_INVALID_ID);
    CHECK_INT(add(&timers[1], "@{a|tick}@", base, note, (void *)1), OS_SUCCESS);
    CHECK_INT(OS_IdentifyObject(timers[1]), OS_OBJECT_TYPE_OS_TIMECB);
    CHECK_INT(add(&id, "@{a|tick}@", base, note, NULL), OS_ERR_NAME_TAKEN);
    usleep(20000);
    CHECK_INT(calls[1], 0); /* not before it is set */
    CHECK_INT(OS_TimerSet(timers[1], 1000, 0), OS_SUCCESS);
    for (int i = 0; i < 2500 && !calls[1]; i++)
        usleep(2000);
    CHECK_INT(calls[1], 1);
    for (int i = 1; i < OS_MAX_TIMERS; i++)
    {
        name[0] = 'A' + i, name[1] = 0;
        CHECK_INT(add(&id, name, base, note, NULL), OS_SUCCESS);
    }
    CHECK_INT(add(&id, "@{more|last}@", base, note, NULL), OS_ERR_NO_FREE_IDS);
}
TEST(OS_TimerAdd__adds_a_timer_that_waits_to_be_set) { check_timer_add(OS_TimerAdd); }
TEST(OS_DoTimerAdd__adds_a_timer_that_waits_to_be_set) { check_timer_add(add_flagless); }

static volatile int32 inside_add = 1, inside_set = 1;
static void add_and_set_inside(osal_id_t id, void *arg)
{
    osal_id_t other;
    inside_set = OS_TimerSet(id, 1000, 1000);
    inside_add = OS_TimerAdd(&other, "other", base, note, arg);
}

TEST(OS_TimerAdd__and_OS_TimerSet_are_refused_inside_a_timer)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_TimeBaseCreate(&base, "B", by_hand), OS_SUCCESS);
    CHECK_INT(OS_TimerAdd(&id, "@{x|y}@", base, add_and_set_inside, NULL), OS_SUCCESS);
    CHECK_INT(OS_TimerSet(id, @{1000|3000}@, 0), OS_SUCCESS);
    for (int i = 0; i < 2500 && inside_add == 1; i++)
        usleep(2000);
    CHECK_INT(inside_add, OS_ERR_INCORRECT_OBJ_STATE);
    CHECK_INT(inside_set, OS_ERR_INCORRECT_OBJ_STATE);
}

TEST(OS_TimerSet__checks_the_times)
{
    osal_up();
    CHECK_INT(OS_TimeBaseCreate(&base, "B", by_hand), OS_SUCCESS);
    CHECK_INT(OS_TimerAdd(&timers[0], "a", base, note, NULL), OS_SUCCESS);
    CHECK_INT(OS_TimerSet(timers[0], 0, 0), OS_TIMER_ERR_INVALID_ARGS);
    CHECK_INT(OS_TimerSet(timers[0], UINT32_MAX / 2, 1), OS_TIMER_ERR_INVALID_ARGS);
    CHECK_INT(OS_TimerSet(timers[0], 1, @{UINT32_MAX / 2|UINT32_MAX}@), OS_TIMER_ERR_INVALID_ARGS);
    CHECK_INT(OS_TimerSet(timers[0], UINT32_MAX / 2 - 1, 0), OS_SUCCESS);
    CHECK_INT(OS_TimerSet(OS_ObjectIdFromInteger(@{0|0xB0007}@), 1, 1), OS_ERR_INVALID_ID);
    CHECK_INT(calls[0], 0);
}

TEST(OS_TimerSet__drives_a_timer_with_its_own_clock)
{
    osal_id_t id;
    uint32    accuracy;
    osal_up();
    CHECK_INT(OS_TimerCreate(&id, "@{OWN|ONE}@", &accuracy, simple), OS_SUCCESS);
    usleep(50000);
    CHECK_INT(calls[3], 0);
    double start = unit_seconds();
    CHECK_INT(OS_TimerSet(id, @{40000|30000}@, @{20000|30000}@), OS_SUCCESS);
    for (int i = 0; i < 2500 && calls[3] < 4; i++)
        usleep(2000);
    CHECK(calls[3] >= 4);
    CHECK(unit_seconds() - start >= @{0.09|0.11}@); /* four calls: first after the start time, then each interval */
    CHECK_INT(OS_TimerDelete(id), OS_SUCCESS);
}
