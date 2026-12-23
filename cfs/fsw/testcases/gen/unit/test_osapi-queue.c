#include "osal/src/os/shared/src/osapi-queue.c"
#include "unit.h"

TEST(OS_QueueAPI_Init__empties_the_table)
{
    memset(OS_queue_table, @{0xA5|0x5C}@, sizeof OS_queue_table);
    CHECK_INT(OS_QueueAPI_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_queue_table);
}

TEST(OS_QueueDelete__removes_the_object_once)
{
    osal_id_t id, again, other;
    osal_up();
    CHECK_INT(OS_QueueCreate(&id, "@{Q|PIPE}@", 3, 8, 0), OS_SUCCESS);
    CHECK_INT(OS_QueueDelete(id), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_QUEUE), 0);
    CHECK_INT(OS_QueueDelete(id), OS_ERR_INVALID_ID);
    CHECK_INT(OS_QueueCreate(&again, "@{Q|PIPE}@", 3, 8, 0), OS_SUCCESS); /* the name is free again */
    CHECK(!OS_ObjectIdEqual(id, again));
    CHECK_INT(OS_MutSemCreate(&other, "other", 0), OS_SUCCESS);
    CHECK_INT(OS_QueueDelete(@{other|OS_OBJECT_ID_UNDEFINED}@), OS_ERR_INVALID_ID);
    CHECK_INT(OS_QueueDelete(@{OS_ObjectIdFromInteger(12345)|other}@), OS_ERR_INVALID_ID);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_QUEUE), 1);
}

TEST(OS_QueueCreate__checks_the_name_and_the_sizes)
{
    osal_id_t id = OS_ObjectIdFromInteger(5);
    char      name[OS_MAX_API_NAME + 1] = "";
    osal_up();
    memset(name, 'n', OS_MAX_API_NAME);
    CHECK_INT(OS_QueueCreate(NULL, "a", 1, 4, 0), OS_INVALID_POINTER);
    CHECK_INT(OS_QueueCreate(&id, NULL, 1, 4, 0), OS_INVALID_POINTER);
    CHECK_INT(OS_QueueCreate(&id, name, 1, 4, 0), OS_ERR_NAME_TOO_LONG);
    CHECK_INT(OS_QueueCreate(&id, "a", 1, 0, 0), OS_ERR_INVALID_SIZE);
    CHECK_INT(OS_QueueCreate(&id, "a", OS_QUEUE_MAX_DEPTH + @{1|100}@, 4, 0), OS_QUEUE_INVALID_SIZE);
    CHECK_INT(OS_QueueCreate(&id, "a/b", 1, 4, 0), OS_ERROR); /* the host refuses that name */
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_QUEUE), 0);
    CHECK_INT(OS_QueueCreate(&id, name + 1, @{1|5}@, 4, 0), OS_SUCCESS);
    CHECK_INT(OS_IdentifyObject(id), OS_OBJECT_TYPE_OS_QUEUE);
    CHECK_INT(OS_QueueCreate(&id, name + 1, 1, 4, 0), OS_ERR_NAME_TAKEN);
}

TEST(OS_QueueCreate__runs_out_of_ids)
{
    osal_id_t id;
    char      name[4] = "q";
    osal_up();
    for (int i = 0; i < OS_MAX_QUEUES; i++)
    {
        name[1] = '@' + i;
        if (name[1] == '/')
            continue;
        CHECK_INT(OS_QueueCreate(&id, name, 1, @{4|2}@, 0), OS_SUCCESS);
    }
    CHECK_INT(OS_QueueCreate(&id, "@{more|last}@", 1, 4, 0), OS_ERR_NO_FREE_IDS);
}

TEST(OS_QueuePut__refuses_what_does_not_fit)
{
    osal_id_t id;
    char      data[9] = "@{12345678|abcdefgh}@";
    osal_up();
    CHECK_INT(OS_QueueCreate(&id, "Q", @{2|3}@, 8, 0), OS_SUCCESS);
    CHECK_INT(OS_QueuePut(id, NULL, 1, 0), OS_INVALID_POINTER);
    CHECK_INT(OS_QueuePut(id, data, 0, 0), OS_ERR_INVALID_SIZE);
    CHECK_INT(OS_QueuePut(id, data, 9, 0), OS_QUEUE_INVALID_SIZE);
    CHECK_INT(OS_QueuePut(OS_ObjectIdFromInteger(@{3|0x20033}@), data, 8, 0), OS_ERR_INVALID_ID);
    for (int i = 0; i < @{2|3}@; i++)
        CHECK_INT(OS_QueuePut(id, data, 8, 0), OS_SUCCESS);
    CHECK_INT(OS_QueuePut(id, data, 8, 0), OS_QUEUE_FULL);
}

TEST(OS_QueueGet__gives_the_messages_in_order)
{
    osal_id_t id;
    size_t    n = 99;
    char      got[12] = "zzzzzzzzzzz";
    osal_up();
    CHECK_INT(OS_QueueCreate(&id, "Q", 3, 8, 0), OS_SUCCESS);
    CHECK_INT(OS_QueueGet(id, NULL, 8, &n, OS_CHECK), OS_INVALID_POINTER);
    CHECK_INT(OS_QueueGet(id, got, 8, NULL, OS_CHECK), OS_INVALID_POINTER);
    CHECK_INT(OS_QueueGet(id, got, 0, &n, OS_CHECK), OS_ERR_INVALID_SIZE);
    CHECK_INT(OS_QueueGet(OS_ObjectIdFromInteger(@{3|0x20033}@), got, 8, &n, OS_CHECK), OS_ERR_INVALID_ID);
    CHECK_INT(OS_QueueGet(id, got, 7, &n, OS_CHECK), OS_QUEUE_INVALID_SIZE); /* less than a message may have */
    CHECK_INT(n, 0);
    CHECK_INT(OS_QueueGet(id, got, 8, &n, OS_CHECK), OS_QUEUE_EMPTY);
    CHECK_INT(OS_QueueGet(id, got, 8, &n, @{20|5}@), OS_QUEUE_TIMEOUT);
    CHECK_INT(OS_QueuePut(id, "@{first|one}@", @{5|3}@, 0), OS_SUCCESS);
    CHECK_INT(OS_QueuePut(id, "@{second|two}@", @{6|3}@, 0), OS_SUCCESS);
    CHECK_INT(OS_QueueGet(id, got, sizeof got, &n, OS_PEND), OS_SUCCESS);
    CHECK_INT(n, @{5|3}@);
    CHECK_STR(got, "@{firstzzzzzz|onezzzzzzzz}@");
    CHECK_INT(OS_QueueGet(id, got, 8, &n, OS_CHECK), OS_SUCCESS);
    CHECK_INT(n, @{6|3}@);
    CHECK_INT(memcmp(got, "@{second|two}@", n), 0);
}
