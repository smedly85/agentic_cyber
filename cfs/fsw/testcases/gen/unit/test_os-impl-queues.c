#include "osal/src/os/posix/src/os-impl-queues.c"
#include "bsp-impl.h"
#include "unit.h"

TEST(OS_Posix_QueueAPI_Impl_Init__empties_the_table_and_takes_the_depth_limit)
{
    memset(OS_impl_queue_table, @{0xA5|0x5C}@, sizeof OS_impl_queue_table);
    OS_BSP_Global.MaxQueueDepth = @{10|64}@;
    CHECK_INT(OS_Posix_QueueAPI_Impl_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_impl_queue_table);
    CHECK_INT(POSIX_GlobalVars.TruncateQueueDepth, @{10|64}@); /* a user who is not root cannot have deeper ones */
}

TEST(OS_QueueDelete_Impl__closes_the_hosts_queue)
{
    OS_object_token_t token = { .obj_type = OS_OBJECT_TYPE_OS_QUEUE };
    osal_id_t         id;
    osal_up();
    CHECK_INT(OS_QueueCreate(&id, "@{Q|PIPE}@", @{2|3}@, 8, 0), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_QUEUE, id, &token), OS_SUCCESS);
    CHECK_INT(OS_QueueDelete_Impl(&token), OS_SUCCESS);
    CHECK_INT(OS_QueueDelete_Impl(&token), OS_ERROR); /* already closed */
}

static OS_object_token_t slot = { .obj_type = OS_OBJECT_TYPE_OS_QUEUE, .obj_idx = @{2|OS_MAX_QUEUES - 1}@ };
static int32 queue_in_slot(const char *name, int depth, int size)
{
    OS_queue_internal_record_t *q = OS_OBJECT_TABLE_GET(OS_queue_table, slot);
    strcpy(q->queue_name, name);
    q->max_depth = depth;
    q->max_size  = size;
    return OS_QueueCreate_Impl(&slot, 0);
}
#define QUEUE (OS_OBJECT_TABLE_GET(OS_impl_queue_table, slot)->id)

TEST(OS_QueueCreate_Impl__makes_a_queue_of_that_size)
{
    struct mq_attr a;
    char           path[64];
    CHECK_INT(queue_in_slot("@{CMD|TLM}@", @{4|7}@, @{16|40}@), OS_SUCCESS);
    CHECK_INT(mq_getattr(QUEUE, &a), 0);
    CHECK_INT(a.mq_maxmsg, @{4|7}@);
    CHECK_INT(a.mq_msgsize, @{16|40}@);
    snprintf(path, sizeof path, "/%d.@{CMD|TLM}@", (int)getpid());
    CHECK_INT(mq_open(path, O_RDWR), -1); /* it has no name that would outlive the process */
    POSIX_GlobalVars.TruncateQueueDepth = @{3|2}@;
    CHECK_INT(queue_in_slot("deep", 5, 8), OS_SUCCESS);
    CHECK_INT(mq_getattr(QUEUE, &a), 0);
    CHECK_INT(a.mq_maxmsg, @{3|2}@);
    CHECK_INT(queue_in_slot("shallow", 1, 8), OS_SUCCESS);
    CHECK_INT(mq_getattr(QUEUE, &a), 0);
    CHECK_INT(a.mq_maxmsg, 1);
    CHECK_INT(queue_in_slot("@{a/b|x/y/z}@", 2, 8), OS_ERROR);
    CHECK_INT(queue_in_slot("none", 0, 8), OS_ERROR);
}

TEST(OS_QueuePut_Impl__never_waits_for_room)
{
    char big[9] = { 0 };
    CHECK_INT(queue_in_slot("Q", @{2|3}@, 8), OS_SUCCESS);
    for (int i = 0; i < @{2|3}@; i++)
        CHECK_INT(OS_QueuePut_Impl(&slot, "m", 1, 0), OS_SUCCESS);
    double start = unit_seconds();
    CHECK_INT(OS_QueuePut_Impl(&slot, "m", 1, 0), OS_QUEUE_FULL);
    CHECK(unit_seconds() - start < 1);
    CHECK_INT(OS_QueuePut_Impl(&slot, big, 9, 0), OS_ERROR); /* too long for the queue */
    CHECK_INT(mq_close(QUEUE), 0);
    CHECK_INT(OS_QueuePut_Impl(&slot, "m", 1, 0), OS_ERROR);
}

static void *put_later(void *arg)
{
    usleep(40000);
    OS_QueuePut_Impl(&slot, arg, 3, 0);
    return NULL;
}

TEST(OS_QueueGet_Impl__waits_as_long_as_told)
{
    char      got[16] = "zzzz";
    size_t    n = 99;
    pthread_t t;
    CHECK_INT(queue_in_slot("Q", 3, @{8|12}@), OS_SUCCESS);
    CHECK_INT(OS_QueueGet_Impl(&slot, got, sizeof got, &n, OS_CHECK), OS_QUEUE_EMPTY);
    CHECK_INT(n, 0);
    double start = unit_seconds();
    CHECK_INT(OS_QueueGet_Impl(&slot, got, sizeof got, &n, @{120|70}@), OS_QUEUE_TIMEOUT);
    CHECK(unit_seconds() - start >= @{0.115|0.065}@ && unit_seconds() - start < 5);
    CHECK_INT(OS_QueuePut_Impl(&slot, "ab", 2, 0), OS_SUCCESS);
    CHECK_INT(OS_QueuePut_Impl(&slot, "cde", 3, 0), OS_SUCCESS);
    CHECK_INT(OS_QueueGet_Impl(&slot, got, sizeof got, &n, OS_CHECK), OS_SUCCESS); /* first in, first out */
    CHECK_INT(n, 2);
    CHECK_STR(got, "abzz");
    CHECK_INT(OS_QueueGet_Impl(&slot, got, sizeof got, &n, 1000), OS_SUCCESS);
    CHECK_INT(n, 3);
    pthread_create(&t, NULL, put_later, "@{xyz|uvw}@");
    CHECK_INT(OS_QueueGet_Impl(&slot, got, sizeof got, &n, OS_PEND), OS_SUCCESS);
    CHECK_INT(memcmp(got, "@{xyz|uvw}@", 3), 0);
    pthread_join(t, NULL);
    CHECK_INT(OS_QueueGet_Impl(&slot, got, 1, &n, @{OS_CHECK|OS_PEND}@), OS_QUEUE_INVALID_SIZE);
    CHECK_INT(mq_close(QUEUE), 0);
    CHECK_INT(OS_QueueGet_Impl(&slot, got, sizeof got, &n, OS_PEND), OS_ERROR);
    CHECK_INT(OS_QueueGet_Impl(&slot, got, sizeof got, &n, 10), OS_ERROR);
}
