#include "osal/src/os/shared/src/osapi-timebase.c"
#include "unit.h"

TEST(OS_TimeBaseAPI_Init__empties_the_table)
{
    memset(OS_timebase_table, @{0xA5|0x5C}@, sizeof OS_timebase_table);
    CHECK_INT(OS_TimeBaseAPI_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_timebase_table);
}

static volatile int   ticks;
static volatile int32 inside_create = 1, inside_set = 1;
static osal_id_t      base;
static void on_tick(osal_id_t id, void *arg)
{
    osal_id_t other;
    (void)id, (void)arg;
    if (ticks == 0)
    {
        inside_create = OS_TimeBaseCreate(&other, "inner", NULL);
        inside_set    = OS_TimeBaseSet(base, 1000, 1000);
    }
    ticks++;
}
static void add_timer(void)
{
    osal_id_t timer;
    CHECK_INT(OS_TimerAdd(&timer, "t", base, on_tick, NULL), OS_SUCCESS);
    CHECK_INT(OS_TimerSet(timer, @{5000|10000}@, @{5000|10000}@), OS_SUCCESS);
}
static bool ticked(int n)
{
    for (int i = 0; i < 2000 && ticks < n; i++)
        usleep(2000);
    return ticks >= n;
}

TEST(OS_TimeBaseCreate__makes_a_clock_that_ticks_once_set)
{
    osal_id_t          found;
    OS_timebase_prop_t info;
    osal_up();
    CHECK_INT(OS_TimeBaseCreate(&base, "@{CLK|TICK}@", NULL), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseGetIdByName(&found, "@{CLK|TICK}@"), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(found, base));
    add_timer();
    usleep(50000);
    CHECK_INT(ticks, 0);
    CHECK_INT(OS_TimeBaseSet(base, @{5000|10000}@, @{5000|10000}@), OS_SUCCESS);
    CHECK(ticked(5));
    CHECK_INT(OS_TimeBaseGetInfo(base, &info), OS_SUCCESS);
    CHECK_INT(info.nominal_interval_time, @{5000|10000}@);
}

static uint32 sync_by_hand(osal_id_t id) { (void)id; usleep(1000); return @{5000|2500}@; }

TEST(OS_TimeBaseCreate__accepts_an_outside_clock)
{
    OS_timebase_prop_t info;
    osal_up();
    CHECK_INT(OS_TimeBaseCreate(&base, "@{EXT|PPS}@", sync_by_hand), OS_SUCCESS);
    add_timer();
    CHECK(ticked(3));
    CHECK_INT(OS_TimeBaseGetInfo(base, &info), OS_SUCCESS);
    CHECK_INT(info.accuracy, 0);
    CHECK_INT(info.freerun_time % @{5000|2500}@, 0);
}

TEST(OS_TimeBaseCreate__refuses_bad_arguments_and_its_own_thread)
{
    osal_id_t id;
    char      name[OS_MAX_API_NAME + 1];
    osal_up();
    memset(name, 'c', sizeof name);
    name[sizeof name - 1] = 0;
    CHECK_INT(OS_TimeBaseCreate(NULL, "c", NULL), OS_INVALID_POINTER);
    CHECK_INT(OS_TimeBaseCreate(&id, NULL, NULL), OS_INVALID_POINTER);
    CHECK_INT(OS_TimeBaseCreate(&id, name, NULL), OS_ERR_NAME_TOO_LONG);
    CHECK_INT(OS_TimeBaseCreate(&base, "@{one|uno}@", sync_by_hand), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseCreate(&id, "@{one|uno}@", NULL), OS_ERR_NAME_TAKEN);
    add_timer();
    CHECK(ticked(1));
    CHECK_INT(inside_create, OS_ERR_INCORRECT_OBJ_STATE);
}

TEST(OS_TimeBaseSet__limits_the_times_and_refuses_its_own_thread)
{
    OS_timebase_prop_t info;
    osal_up();
    CHECK_INT(OS_TimeBaseCreate(&base, "S", NULL), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseSet(base, 1000000000, @{0|5}@), OS_TIMER_ERR_INVALID_ARGS);
    CHECK_INT(OS_TimeBaseSet(base, @{0|5}@, 1000000000), OS_TIMER_ERR_INVALID_ARGS);
    CHECK_INT(OS_TimeBaseSet(OS_ObjectIdFromInteger(@{0|0x90003}@), 5, 5), OS_ERR_INVALID_ID);
    CHECK_INT(OS_TimeBaseSet(base, 999999999, 999999999), OS_SUCCESS);
    add_timer();
    CHECK_INT(OS_TimeBaseSet(base, @{3000|4000}@, @{5000|6000}@), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseGetInfo(base, &info), OS_SUCCESS);
    CHECK_INT(info.nominal_interval_time, @{5000|6000}@);
    osal_index_t at;
    CHECK_INT(OS_ObjectIdToArrayIndex(OS_OBJECT_TYPE_OS_TIMEBASE, base, &at), OS_SUCCESS);
    CHECK_INT(OS_timebase_table[at].nominal_start_time, @{3000|4000}@);
    CHECK(ticked(1));
    CHECK_INT(inside_set, OS_ERR_INCORRECT_OBJ_STATE);
}

static volatile int32 inside_delete = 1;
static void delete_base(osal_id_t id, void *arg)
{
    (void)id, (void)arg;
    if (ticks++ == 0)
        inside_delete = OS_TimeBaseDelete(base);
}

TEST(OS_TimeBaseDelete__ends_the_clock)
{
    osal_id_t other, timer;
    osal_up();
    CHECK_INT(OS_TimeBaseCreate(&base, "@{D|E}@", @{NULL|sync_by_hand}@), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseDelete(base), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TIMEBASE), 0);
    CHECK_INT(OS_TimeBaseDelete(base), OS_ERR_INVALID_ID);
    CHECK_INT(OS_MutSemCreate(&other, "m", 0), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseDelete(@{other|OS_OBJECT_ID_UNDEFINED}@), OS_ERR_INVALID_ID);
    CHECK_INT(OS_TimeBaseCreate(&base, "@{D|E}@", sync_by_hand), OS_SUCCESS);
    CHECK_INT(OS_TimerAdd(&timer, "t", base, delete_base, NULL), OS_SUCCESS);
    CHECK_INT(OS_TimerSet(timer, 1000, 1000), OS_SUCCESS);
    CHECK(ticked(1));
    CHECK_INT(inside_delete, OS_ERR_INCORRECT_OBJ_STATE);
}

/* The thread's loop, driven one tick at a time: each entry of STEPS is the time that passed. */
static const uint32  *steps;
static int            n_steps, at_step, order[64], n_order;
static OS_object_token_t loop_token;
static uint32 next_step(osal_id_t id)
{
    CHECK(OS_ObjectIdEqual(id, base));
    if (at_step < n_steps)
        return steps[at_step++];
    OS_OBJECT_TABLE_GET(OS_global_timebase_table, loop_token)->active_id = OS_OBJECT_ID_UNDEFINED; /* deleted meanwhile */
    return 0;
}
static volatile bool waiting;
static uint32 never(osal_id_t id) { (void)id; waiting = true; while (1) usleep(1000000); }
static void record(osal_id_t id, void *arg) { (void)id; if (n_order < 64) order[n_order++] = (int)(intptr_t)arg; }
static OS_timebase_internal_record_t *loop_base(void)
{
    osal_up();
    CHECK_INT(OS_TimeBaseCreate(&base, "L", never), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_TIMEBASE, base, &loop_token), OS_SUCCESS);
    for (int i = 0; i < 5000 && !waiting; i++)
        usleep(1000);
    CHECK(waiting); /* the timebase's own thread, which would otherwise take steps of the test */
    OS_timebase_internal_record_t *record = OS_OBJECT_TABLE_GET(OS_timebase_table, loop_token);
    record->external_sync                 = next_step;
    return record;
}
static void run_loop(const uint32 *s, int n)
{
    steps = s, n_steps = n, at_step = 0;
    OS_TimeBase_CallbackThread(base);
}
static OS_timecb_internal_record_t *timer_in_loop(int number, uint32 start, uint32 interval)
{
    osal_id_t    id;
    osal_index_t at;
    char         name[4] = { 'n', '0' + number };
    CHECK_INT(OS_TimerAdd(&id, name, base, record, (void *)(intptr_t)number), OS_SUCCESS);
    CHECK_INT(OS_TimerSet(id, start, interval), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdToArrayIndex(OS_OBJECT_TYPE_OS_TIMECB, id, &at), OS_SUCCESS);
    return &OS_timecb_table[at];
}

TEST(OS_TimeBase_CallbackThread__calls_each_timer_when_it_is_due)
{
    OS_timebase_internal_record_t *b   = loop_base();
    OS_timecb_internal_record_t   *two = timer_in_loop(2, @{250|300}@, 200), *one = timer_in_loop(1, 100, 100);
    run_loop((uint32[]) { 100, 100, 100, 100 }, 4);
    CHECK_INT(b->freerun_time, 400);
    CHECK_INT(n_order, 5); /* 1 at 100, 200, 300 and 400; 2 at 300 (next at 450, or at 500) */
    int expected[] = { 1, 1, 1, 2, 1 };
    for (int i = 0; i < 5; i++)
        CHECK_INT(order[i], expected[i]);
    CHECK_INT(one->wait_time, 100);
    CHECK_INT(two->wait_time, @{50|100}@);
}

TEST(OS_TimeBase_CallbackThread__a_timer_without_an_interval_fires_once)
{
    loop_base();
    OS_timecb_internal_record_t *t = timer_in_loop(@{3|4}@, @{150|100}@, 0);
    run_loop((uint32[]) { 100, 100, 100 }, 3);
    CHECK_INT(n_order, 1);
    CHECK_INT(order[0], @{3|4}@);
    CHECK(t->wait_time <= 0);
}

TEST(OS_TimeBase_CallbackThread__makes_up_for_missed_calls)
{
    loop_base();
    OS_timecb_internal_record_t *t = timer_in_loop(1, @{40|50}@, @{40|50}@);
    run_loop((uint32[]) { 100 }, 1); /* due at 40 and 80; or at 50 and 100 */
    CHECK_INT(n_order, 2);
    CHECK_INT(t->wait_time, @{20|50}@);
    CHECK_INT(t->backlog_resets, 0);
}

TEST(OS_TimeBase_CallbackThread__does_not_fall_behind_without_end)
{
    loop_base();
    OS_timecb_internal_record_t *t = timer_in_loop(1, 10, 10);
    run_loop((uint32[]) { @{1000|505}@ }, 1);
    CHECK_INT(t->backlog_resets, 1); /* one interval late is the most it remembers */
    CHECK_INT(t->wait_time, 10);
    CHECK_INT(n_order, 3);
}

TEST(OS_TimeBase_CallbackThread__slows_down_when_the_clock_stands_still)
{
    static const uint32 zeros[OS_TIMEBASE_SPIN_LIMIT + @{5|8}@];
    capture();
    loop_base();
    double start = unit_seconds();
    run_loop(zeros, OS_TIMEBASE_SPIN_LIMIT + @{5|8}@);
    CHECK(unit_seconds() - start > @{0.05|0.08}@); /* @{5|8}@ delays of 10 ms */
}

TEST(OS_TimeBase_CallbackThread__ends_when_there_is_no_such_timebase)
{
    loop_base();
    osal_id_t real = base;
    base           = OS_ObjectIdFromInteger(@{0x90005|0}@);
    run_loop((uint32[]) { 1 }, 1);
    CHECK_INT(at_step, 0);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TIMEBASE), 1);
    (void)real;
}

static volatile int32 inside_find = 1;
static void find_base(osal_id_t id, void *arg)
{
    osal_id_t found;
    (void)id, (void)arg;
    inside_find = OS_TimeBaseGetIdByName(&found, "B");
}

TEST(OS_TimeBaseGetIdByName__finds_a_timebase)
{
    osal_id_t id, found;
    char      name[OS_MAX_API_NAME + 1] = "";
    osal_up();
    CHECK_INT(OS_TimeBaseCreate(&id, "@{A|other}@", NULL), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseCreate(&base, "B", sync_by_hand), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseGetIdByName(&found, "@{A|other}@"), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(found, id));
    CHECK_INT(OS_TimeBaseGetIdByName(&found, "B"), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(found, base));
    CHECK_INT(OS_TimeBaseGetIdByName(&found, "@{C|b}@"), OS_ERR_NAME_NOT_FOUND);
    CHECK_INT(OS_TimeBaseGetIdByName(NULL, "B"), OS_INVALID_POINTER);
    CHECK_INT(OS_TimeBaseGetIdByName(&found, NULL), OS_INVALID_POINTER);
    memset(name, 'n', OS_MAX_API_NAME);
    CHECK_INT(OS_TimeBaseGetIdByName(&found, name), OS_ERR_NAME_TOO_LONG);
    CHECK_INT(OS_TimerAdd(&id, "t", base, find_base, NULL), OS_SUCCESS);
    CHECK_INT(OS_TimerSet(id, 1, 1), OS_SUCCESS);
    for (int i = 0; i < 2500 && inside_find == 1; i++)
        usleep(2000);
    CHECK_INT(inside_find, OS_ERR_INCORRECT_OBJ_STATE); /* not from a timer */
}
