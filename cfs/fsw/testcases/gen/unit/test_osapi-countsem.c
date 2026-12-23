#include "osal/src/os/shared/src/osapi-countsem.c"
#include "unit.h"

TEST(OS_CountSemAPI_Init__empties_the_table)
{
    memset(OS_count_sem_table, @{0xA5|0x5C}@, sizeof OS_count_sem_table);
    CHECK_INT(OS_CountSemAPI_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_count_sem_table);
}

TEST(OS_CountSemDelete__removes_the_object_once)
{
    osal_id_t id, again, other;
    osal_up();
    CHECK_INT(OS_CountSemCreate(&id, "@{CS|N}@", 0, 0), OS_SUCCESS);
    CHECK_INT(OS_CountSemDelete(id), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_COUNTSEM), 0);
    CHECK_INT(OS_CountSemDelete(id), OS_ERR_INVALID_ID);
    CHECK_INT(OS_CountSemCreate(&again, "@{CS|N}@", 0, 0), OS_SUCCESS); /* the name is free again */
    CHECK(!OS_ObjectIdEqual(id, again));
    CHECK_INT(OS_MutSemCreate(&other, "other", 0), OS_SUCCESS);
    CHECK_INT(OS_CountSemDelete(@{other|OS_OBJECT_ID_UNDEFINED}@), OS_ERR_INVALID_ID);
    CHECK_INT(OS_CountSemDelete(@{OS_ObjectIdFromInteger(12345)|other}@), OS_ERR_INVALID_ID);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_COUNTSEM), 1);
}

static osal_id_t    sem;
static volatile int taken;
static void *take_one(void *arg)
{
    CHECK_INT(OS_CountSemTake(sem), OS_SUCCESS);
    taken = 1;
    return arg;
}

TEST(OS_CountSemGive__counts_every_give)
{
    OS_count_sem_prop_t info;
    osal_up();
    CHECK_INT(OS_CountSemCreate(&sem, "C", @{0|2}@, 0), OS_SUCCESS);
    for (int i = 0; i < @{3|5}@; i++)
        CHECK_INT(OS_CountSemGive(sem), OS_SUCCESS);
    CHECK_INT(OS_CountSemGetInfo(sem, &info), OS_SUCCESS);
    CHECK_INT(info.value, @{3|7}@);
    for (int i = 0; i < @{3|7}@; i++)
        CHECK_INT(OS_CountSemTimedWait(sem, 1000), OS_SUCCESS);
    CHECK_INT(OS_CountSemTimedWait(sem, 10), OS_SEM_TIMEOUT);
    CHECK_INT(OS_CountSemGive(OS_ObjectIdFromInteger(@{0|0x40002}@)), OS_ERR_INVALID_ID);
}

TEST(OS_CountSemTake__waits_when_the_count_is_zero)
{
    pthread_t t;
    osal_up();
    CHECK_INT(OS_CountSemCreate(&sem, "C", @{1|2}@, 0), OS_SUCCESS);
    for (int i = 0; i < @{1|2}@; i++)
        CHECK_INT(OS_CountSemTake(sem), OS_SUCCESS);
    pthread_create(&t, NULL, take_one, NULL);
    usleep(@{30000|40000}@);
    CHECK_INT(taken, 0);
    CHECK_INT(OS_CountSemGive(sem), OS_SUCCESS);
    pthread_join(t, NULL);
    CHECK_INT(taken, 1);
    CHECK_INT(OS_CountSemTake(OS_ObjectIdFromInteger(@{0|0x40002}@)), OS_ERR_INVALID_ID);
}

TEST(OS_CountSemCreate__needs_a_new_name_and_a_free_slot)
{
    osal_id_t id = OS_ObjectIdFromInteger(5);
    char      name[OS_MAX_API_NAME + 1] = "", shorter[4] = "s";
    osal_up();
    memset(name, 'n', OS_MAX_API_NAME);
    CHECK_INT(OS_CountSemCreate(NULL, "a", 0, 0), OS_INVALID_POINTER);
    CHECK_INT(OS_CountSemCreate(&id, NULL, 0, 0), OS_INVALID_POINTER);
    CHECK_INT(OS_CountSemCreate(&id, name, 0, 0), OS_ERR_NAME_TOO_LONG);
    CHECK_INT(OS_CountSemCreate(&id, "a", @{0x80000000|UINT32_MAX}@, 0), OS_INVALID_SEM_VALUE);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_COUNTSEM), 0); /* a failure uses nothing up */
    CHECK_INT(OS_CountSemCreate(&id, name + 1, @{2|3}@, 0), OS_SUCCESS); /* the longest one */
    CHECK_INT(OS_IdentifyObject(id), OS_OBJECT_TYPE_OS_COUNTSEM);
    for (int i = 0; i < @{2|3}@; i++)
        CHECK_INT(OS_CountSemTimedWait(id, 1000), OS_SUCCESS);
    CHECK_INT(OS_CountSemTimedWait(id, 10), OS_SEM_TIMEOUT);
    CHECK_INT(OS_CountSemCreate(&id, name + 1, 0, 0), OS_ERR_NAME_TAKEN);
    for (int i = 1; i < OS_MAX_COUNT_SEMAPHORES; i++)
    {
        shorter[1] = '@' + i;
        CHECK_INT(OS_CountSemCreate(&id, shorter, 0, 0), OS_SUCCESS);
    }
    CHECK_INT(OS_CountSemCreate(&id, "@{one more|last}@", 0, 0), OS_ERR_NO_FREE_IDS);
}
