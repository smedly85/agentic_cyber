#include "osal/src/os/shared/src/osapi-binsem.c"
#include "unit.h"

TEST(OS_BinSemAPI_Init__empties_the_table)
{
    memset(OS_bin_sem_table, @{0xA5|0x5C}@, sizeof OS_bin_sem_table);
    CHECK_INT(OS_BinSemAPI_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_bin_sem_table);
}

static osal_id_t    sem;
static volatile int woken;
static void *wait_for_it(void *arg)
{
    if (OS_BinSemTimedWait(sem, 5000) == OS_SUCCESS)
        woken = 1;
    return arg;
}

static void *give_later(void *arg)
{
    usleep(30000);
    OS_BinSemGive(sem);
    return arg;
}

TEST(OS_BinSemGive__wakes_a_waiting_thread)
{
    pthread_t t;
    osal_up();
    CHECK_INT(OS_BinSemCreate(&sem, "@{GO|START}@", 0, 0), OS_SUCCESS);
    pthread_create(&t, NULL, wait_for_it, NULL);
    usleep(@{30000|50000}@);
    CHECK_INT(woken, 0);
    CHECK_INT(OS_BinSemGive(sem), OS_SUCCESS);
    pthread_join(t, NULL);
    CHECK_INT(woken, 1);
}

TEST(OS_BinSemGive__refuses_an_unknown_semaphore)
{
    osal_id_t mutex;
    osal_up();
    CHECK_INT(OS_BinSemGive(@{OS_OBJECT_ID_UNDEFINED|OS_ObjectIdFromInteger(0x30007)}@), OS_ERR_INVALID_ID);
    CHECK_INT(OS_MutSemCreate(&mutex, "m", 0), OS_SUCCESS);
    CHECK_INT(OS_BinSemGive(mutex), OS_ERR_INVALID_ID);
}

TEST(OS_BinSemDelete__removes_the_object_once)
{
    osal_id_t id, again, other;
    osal_up();
    CHECK_INT(OS_BinSemCreate(&id, "@{GO|S}@", 0, 0), OS_SUCCESS);
    CHECK_INT(OS_BinSemDelete(id), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_BINSEM), 0);
    CHECK_INT(OS_BinSemDelete(id), OS_ERR_INVALID_ID);
    CHECK_INT(OS_BinSemCreate(&again, "@{GO|S}@", 0, 0), OS_SUCCESS); /* the name is free again */
    CHECK(!OS_ObjectIdEqual(id, again));
    CHECK_INT(OS_MutSemCreate(&other, "other", 0), OS_SUCCESS);
    CHECK_INT(OS_BinSemDelete(@{other|OS_OBJECT_ID_UNDEFINED}@), OS_ERR_INVALID_ID);
    CHECK_INT(OS_BinSemDelete(@{OS_ObjectIdFromInteger(12345)|other}@), OS_ERR_INVALID_ID);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_BINSEM), 1);
}

TEST(OS_BinSemTake__takes_what_was_given)
{
    pthread_t t;
    osal_id_t mutex;
    osal_up();
    CHECK_INT(OS_BinSemCreate(&sem, "@{GO|START}@", 1, 0), OS_SUCCESS);
    CHECK_INT(OS_BinSemTake(sem), OS_SUCCESS);
    CHECK_INT(OS_BinSemTimedWait(sem, @{20|10}@), OS_SEM_TIMEOUT); /* it is empty now */
    pthread_create(&t, NULL, give_later, NULL);
    double start = unit_seconds();
    CHECK_INT(OS_BinSemTake(sem), OS_SUCCESS); /* until the other thread gives it */
    CHECK(unit_seconds() - start > 0.02);
    pthread_join(t, NULL);
    CHECK_INT(OS_BinSemTake(@{OS_OBJECT_ID_UNDEFINED|OS_ObjectIdFromInteger(0x30007)}@), OS_ERR_INVALID_ID);
    CHECK_INT(OS_MutSemCreate(&mutex, "m", 0), OS_SUCCESS);
    CHECK_INT(OS_BinSemTake(mutex), OS_ERR_INVALID_ID);
}

TEST(OS_BinSemTimedWait__waits_that_long_at_most)
{
    osal_up();
    CHECK_INT(OS_BinSemCreate(&sem, "W", 0, 0), OS_SUCCESS);
    double start = unit_seconds();
    CHECK_INT(OS_BinSemTimedWait(sem, @{100|60}@), OS_SEM_TIMEOUT);
    CHECK(unit_seconds() - start > @{0.095|0.055}@ && unit_seconds() - start < 5);
    CHECK_INT(OS_BinSemGive(sem), OS_SUCCESS);
    CHECK_INT(OS_BinSemTimedWait(sem, @{5000|9000}@), OS_SUCCESS);
    CHECK_INT(OS_BinSemTimedWait(OS_ObjectIdFromInteger(@{7|0x30009}@), 10), OS_ERR_INVALID_ID);
}

TEST(OS_BinSemCreate__needs_a_new_name_and_a_free_slot)
{
    osal_id_t id = OS_ObjectIdFromInteger(5);
    char      name[OS_MAX_API_NAME + 1] = "", shorter[4] = "s";
    osal_up();
    memset(name, 'n', OS_MAX_API_NAME);
    CHECK_INT(OS_BinSemCreate(NULL, "a", 0, 0), OS_INVALID_POINTER);
    CHECK_INT(OS_BinSemCreate(&id, NULL, 0, 0), OS_INVALID_POINTER);
    CHECK_INT(OS_BinSemCreate(&id, name, 0, 0), OS_ERR_NAME_TOO_LONG);
    CHECK_INT(OS_BinSemCreate(&id, name + 1, @{0|1}@, 0), OS_SUCCESS); /* the longest one */
    CHECK_INT(OS_IdentifyObject(id), OS_OBJECT_TYPE_OS_BINSEM);
    CHECK_INT(OS_BinSemCreate(&id, name + 1, 0, 0), OS_ERR_NAME_TAKEN);
    for (int i = 1; i < OS_MAX_BIN_SEMAPHORES; i++)
    {
        shorter[1] = '@' + i;
        CHECK_INT(OS_BinSemCreate(&id, shorter, 0, 0), OS_SUCCESS);
    }
    CHECK_INT(OS_BinSemCreate(&id, "@{one more|last}@", 0, 0), OS_ERR_NO_FREE_IDS);
}

TEST(OS_BinSemCreate__starts_with_the_value)
{
    osal_id_t full, empty;
    osal_up();
    CHECK_INT(OS_BinSemCreate(&full, "@{F|full}@", @{1|7}@, 0), OS_SUCCESS); /* above one is one */
    CHECK_INT(OS_BinSemCreate(&empty, "@{E|empty}@", 0, 0), OS_SUCCESS);
    CHECK_INT(OS_BinSemTimedWait(full, 1000), OS_SUCCESS);
    CHECK_INT(OS_BinSemTimedWait(full, 10), OS_SEM_TIMEOUT);
    CHECK_INT(OS_BinSemTimedWait(empty, 10), OS_SEM_TIMEOUT);
}
