#include "osal/src/os/shared/src/osapi-mutex.c"
#include "unit.h"

TEST(OS_MutSemCreate__makes_a_named_mutex)
{
    osal_id_t        id, found;
    OS_mut_sem_prop_t prop;
    osal_up();
    CHECK_INT(OS_MutSemCreate(&id, "@{DATA|LOCK}@", 0), OS_SUCCESS);
    CHECK_INT(OS_MutSemGetIdByName(&found, "@{DATA|LOCK}@"), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(id, found));
    CHECK_INT(OS_MutSemGetInfo(id, &prop), OS_SUCCESS);
    CHECK_STR(prop.name, "@{DATA|LOCK}@");
    CHECK_INT(OS_MutSemTake(id), OS_SUCCESS);
    CHECK_INT(OS_MutSemTake(id), OS_SUCCESS); /* the owner may nest */
    CHECK_INT(OS_MutSemGive(id), OS_SUCCESS);
    CHECK_INT(OS_MutSemGive(id), OS_SUCCESS);
}

static osal_id_t    shared;
static volatile int inside;
static void *enter(void *arg)
{
    (void)arg;
    OS_MutSemTake(shared);
    inside = 1;
    OS_MutSemGive(shared);
    return NULL;
}

TEST(OS_MutSemCreate__the_mutex_excludes_other_threads)
{
    pthread_t t;
    osal_up();
    CHECK_INT(OS_MutSemCreate(&shared, "X", 0), OS_SUCCESS);
    CHECK_INT(OS_MutSemTake(shared), OS_SUCCESS);
    pthread_create(&t, NULL, enter, NULL);
    usleep(@{30000|45000}@);
    CHECK_INT(inside, 0);
    CHECK_INT(OS_MutSemGive(shared), OS_SUCCESS);
    pthread_join(t, NULL);
    CHECK_INT(inside, 1);
}

TEST(OS_MutSemCreate__refuses_bad_arguments)
{
    osal_id_t id;
    char      name[OS_MAX_API_NAME + @{5|1}@];
    osal_up();
    memset(name, 'n', sizeof name);
    name[sizeof name - 1] = 0;
    CHECK_INT(OS_MutSemCreate(NULL, "x", 0), OS_INVALID_POINTER);
    CHECK_INT(OS_MutSemCreate(&id, NULL, 0), OS_INVALID_POINTER);
    CHECK_INT(OS_MutSemCreate(&id, name, 0), OS_ERR_NAME_TOO_LONG);
    name[OS_MAX_API_NAME - 1] = 0;
    CHECK_INT(OS_MutSemCreate(&id, name, 0), OS_SUCCESS);
}

TEST(OS_MutSemCreate__refuses_a_name_in_use)
{
    osal_id_t a, b;
    osal_up();
    CHECK_INT(OS_MutSemCreate(&a, "@{SAME|TWIN}@", 0), OS_SUCCESS);
    CHECK_INT(OS_MutSemCreate(&b, "@{SAME|TWIN}@", 0), OS_ERR_NAME_TAKEN);
    CHECK_INT(OS_MutSemDelete(a), OS_SUCCESS);
    CHECK_INT(OS_MutSemCreate(&b, "@{SAME|TWIN}@", 0), OS_SUCCESS);
}

TEST(OS_MutexAPI_Init__empties_the_table)
{
    memset(OS_mutex_table, @{0xA5|0x5C}@, sizeof OS_mutex_table);
    CHECK_INT(OS_MutexAPI_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_mutex_table);
}

static osal_id_t owner(osal_id_t id)
{
    OS_object_token_t token;
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    return OS_OBJECT_TABLE_GET(OS_mutex_table, token)->last_owner;
}
static volatile int32 task_took = 1;
static volatile bool  owned;
static void taking_task(void)
{
    int32 status = OS_MutSemTake(shared);
    owned        = OS_ObjectIdEqual(owner(shared), OS_TaskGetId());
    OS_MutSemGive(shared);
    task_took = status;
}

TEST(OS_MutSemTake__remembers_the_task_that_holds_it)
{
    osal_id_t task;
    osal_up();
    CHECK_INT(OS_MutSemCreate(&shared, "@{H|G}@", 0), OS_SUCCESS);
    CHECK_INT(OS_TaskCreate(&task, "T", taking_task, OSAL_TASK_STACK_ALLOCATE, 16384, @{90|40}@, 0), OS_SUCCESS);
    for (int i = 0; i < 1000 && task_took == 1; i++)
        usleep(2000);
    CHECK_INT(task_took, OS_SUCCESS);
    CHECK(owned);
    CHECK(!OS_ObjectIdDefined(owner(shared)));
}

TEST(OS_MutSemTake__refuses_an_unknown_mutex)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_MutSemTake(OS_ObjectIdFromInteger(@{0|0x50001}@)), OS_ERR_INVALID_ID);
    CHECK_INT(OS_MutSemCreate(&id, "d", 0), OS_SUCCESS);
    CHECK_INT(OS_MutSemDelete(id), OS_SUCCESS);
    CHECK_INT(OS_MutSemTake(id), OS_ERR_INVALID_ID);
}

static int32 give_status = 1;
static void *give_only(void *arg) { give_status = OS_MutSemGive(shared); return arg; }

TEST(OS_MutSemGive__is_for_the_holder)
{
    pthread_t t;
    osal_up();
    CHECK_INT(OS_MutSemGive(OS_ObjectIdFromInteger(@{0x50002|9}@)), OS_ERR_INVALID_ID);
    CHECK_INT(OS_MutSemCreate(&shared, "@{K|L}@", 0), OS_SUCCESS);
    CHECK_INT(OS_MutSemGive(shared), OS_SEM_FAILURE); /* not taken */
    CHECK_INT(OS_MutSemTake(shared), OS_SUCCESS);
    pthread_create(&t, NULL, give_only, NULL);
    pthread_join(t, NULL);
    CHECK_INT(give_status, OS_SEM_FAILURE);
    CHECK_INT(OS_MutSemGive(shared), OS_SUCCESS);
}

TEST(OS_MutSemDelete__removes_the_object_once)
{
    osal_id_t id, again, other;
    osal_up();
    CHECK_INT(OS_MutSemCreate(&id, "@{MX|M}@", 0), OS_SUCCESS);
    CHECK_INT(OS_MutSemDelete(id), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), 0);
    CHECK_INT(OS_MutSemDelete(id), OS_ERR_INVALID_ID);
    CHECK_INT(OS_MutSemCreate(&again, "@{MX|M}@", 0), OS_SUCCESS); /* the name is free again */
    CHECK(!OS_ObjectIdEqual(id, again));
    CHECK_INT(OS_BinSemCreate(&other, "other", 0, 0), OS_SUCCESS);
    CHECK_INT(OS_MutSemDelete(@{other|OS_OBJECT_ID_UNDEFINED}@), OS_ERR_INVALID_ID);
    CHECK_INT(OS_MutSemDelete(@{OS_ObjectIdFromInteger(12345)|other}@), OS_ERR_INVALID_ID);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), 1);
}

TEST(OS_MutSemDelete__keeps_a_mutex_that_is_taken)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_MutSemCreate(&id, "@{BUSY|HELD}@", 0), OS_SUCCESS);
    CHECK_INT(OS_MutSemTake(id), OS_SUCCESS);
    CHECK_INT(OS_MutSemDelete(id), OS_SEM_FAILURE);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), 1);
    CHECK_INT(OS_MutSemGive(id), OS_SUCCESS);
    CHECK_INT(OS_MutSemDelete(id), OS_SUCCESS);
}
