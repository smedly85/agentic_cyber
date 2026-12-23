#include "cfe/modules/es/fsw/src/cfe_es_mempool.c"
#include "core.h"

static _Alignas(16) char memory[@{20000|30000}@];

TEST(CFE_ES_PoolCreate__uses_the_configured_sizes_and_a_lock)
{
    CFE_ES_MemHandle_t h;
    cds_up();
    int n = objects(OS_OBJECT_TYPE_OS_MUTEX);
    CHECK_INT(CFE_ES_PoolCreate(&h, memory, sizeof memory), CFE_SUCCESS);
    CFE_ES_MemPoolRecord_t *p = CFE_ES_LocateMemPoolRecordByID(h);
    CHECK(CFE_ES_MemPoolRecordIsMatch(p, h));
    CHECK_INT(p->Pool.NumBuckets, 17);
    CHECK_INT(p->Pool.PoolTotalSize, sizeof memory);
    CHECK(p->BaseAddr == (cpuaddr)memory);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), n + 1);
    CHECK_INT(CFE_ES_PoolCreate(&h, NULL, @{100|200}@), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_PoolCreate(&h, memory, @{31|8}@), CFE_ES_BAD_ARGUMENT); /* too small for one block */
}

TEST(CFE_ES_PoolCreateEx__uses_the_callers_sizes)
{
    static const size_t sizes[] = { @{32, 128|48, 256}@ };
    CFE_ES_MemHandle_t  h, other;
    cds_up();
    int n = objects(OS_OBJECT_TYPE_OS_MUTEX);
    CHECK_INT(CFE_ES_PoolCreateEx(&h, memory, sizeof memory, 2, sizes, CFE_ES_NO_MUTEX), CFE_SUCCESS);
    CFE_ES_MemPoolRecord_t *p = CFE_ES_LocateMemPoolRecordByID(h);
    CHECK_INT(p->Pool.NumBuckets, 2);
    CHECK_INT(p->Pool.Buckets[1].BlockSize, @{128|256}@);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), n);
    CHECK_INT(CFE_ES_PoolCreateEx(&other, memory, sizeof memory, @{0|5}@, NULL, CFE_ES_USE_MUTEX), CFE_SUCCESS); /* the configured ones */
    CHECK(!CFE_RESOURCEID_TEST_EQUAL(h, other));
    CHECK_INT(CFE_ES_LocateMemPoolRecordByID(other)->Pool.NumBuckets, @{17|5}@);
    CHECK_INT(CFE_ES_PoolCreateEx(&h, memory, sizeof memory, @{18|100}@, sizes, CFE_ES_NO_MUTEX), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_PoolCreateEx(NULL, memory, sizeof memory, 2, sizes, CFE_ES_NO_MUTEX), CFE_ES_BAD_ARGUMENT);
    for (int i = 2; i < CFE_PLATFORM_ES_MAX_MEMORY_POOLS; i++)
        CHECK_INT(CFE_ES_PoolCreateEx(&h, memory, sizeof memory, 2, sizes, CFE_ES_NO_MUTEX), CFE_SUCCESS);
    CHECK_INT(CFE_ES_PoolCreateEx(&h, memory, sizeof memory, 2, sizes, CFE_ES_NO_MUTEX), CFE_ES_NO_RESOURCE_IDS_AVAILABLE);
}

TEST(CFE_ES_CheckMemPoolSlotUsed__is_true_for_used_or_invalid)
{
    CFE_ResourceId_t id = CFE_ResourceId_FromInteger(CFE_ES_POOLID_BASE + @{3|9}@);
    CHECK(!CFE_ES_CheckMemPoolSlotUsed(id));
    CFE_ES_MemPoolRecordSetUsed(&CFE_ES_Global.MemPoolTable[@{3|9}@], id);
    CHECK(CFE_ES_CheckMemPoolSlotUsed(id));
    CHECK(!CFE_ES_CheckMemPoolSlotUsed(CFE_ResourceId_FromInteger(CFE_ES_POOLID_BASE + @{4|8}@)));
    CHECK(CFE_ES_CheckMemPoolSlotUsed(CFE_RESOURCEID_UNDEFINED));
}

TEST(CFE_ES_GetPoolBuf__gives_separate_buffers)
{
    CFE_ES_MemHandle_t h;
    char              *a, *b;
    cds_up();
    CHECK_INT(CFE_ES_PoolCreateEx(&h, memory, sizeof memory, 0, NULL, @{CFE_ES_USE_MUTEX|CFE_ES_NO_MUTEX}@), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GetPoolBuf((CFE_ES_MemPoolBuf_t *)&a, h, @{100|300}@), @{100|300}@); /* the size is the result */
    CHECK_INT(CFE_ES_GetPoolBuf((CFE_ES_MemPoolBuf_t *)&b, h, @{100|300}@), @{100|300}@);
    CHECK(a >= memory && b >= a + @{100|300}@ && b + @{100|300}@ <= memory + sizeof memory);
    CHECK_INT((uintptr_t)a % 8, 0);
    memset(a, 1, @{100|300}@), memset(b, 2, @{100|300}@); /* harms nothing */
    CHECK_INT(CFE_ES_PutPoolBuf(h, a), @{100|300}@);
    CHECK_INT(CFE_ES_GetPoolBuf((CFE_ES_MemPoolBuf_t *)&b, h, @{80000|70000}@), CFE_ES_ERR_MEM_BLOCK_SIZE); /* more than the pool */
    CHECK_INT(CFE_ES_GetPoolBuf(NULL, h, 10), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_GetPoolBuf((CFE_ES_MemPoolBuf_t *)&b, CFE_ES_MEMHANDLE_UNDEFINED, 10), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_HAS(syslog_text(), "Bad handle");
}

TEST(CFE_ES_GetPoolBuf__waits_for_the_pools_lock)
{
    CFE_ES_MemHandle_t h;
    CFE_ES_MemPoolBuf_t a;
    cds_up();
    CHECK_INT(CFE_ES_PoolCreateEx(&h, memory, sizeof memory, 0, NULL, CFE_ES_USE_MUTEX), CFE_SUCCESS);
    CHECK_WAITS(CFE_ES_LocateMemPoolRecordByID(h)->MutexId, CFE_ES_GetPoolBuf(&a, h, @{100|300}@));
}

TEST(CFE_ES_MemPoolID_ToIndex__wraps_at_the_table_size)
{
    uint32 at = 99;
    CHECK_INT(CFE_ES_MemPoolID_ToIndex(CFE_ES_MEMHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_POOLID_BASE + @{4|9}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{4|9}@);
    CHECK_INT(CFE_ES_MemPoolID_ToIndex(CFE_ES_MEMHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_POOLID_BASE + 10 + @{9|4}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{9|4}@);
    CHECK_INT(CFE_ES_MemPoolID_ToIndex(CFE_ES_MEMHANDLE_C(CFE_RESOURCEID_UNDEFINED), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ES_MemPoolID_ToIndex(CFE_ES_MEMHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + 1)), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* another kind */
    CHECK_INT(CFE_ES_MemPoolID_ToIndex(CFE_ES_MEMHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_POOLID_BASE + 1)), NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_ES_LocateMemPoolRecordByID__finds_the_slot)
{
    CHECK(CFE_ES_LocateMemPoolRecordByID(CFE_ES_MEMHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_POOLID_BASE + @{4|9}@))) == &CFE_ES_Global.MemPoolTable[@{4|9}@]);
    CHECK(CFE_ES_LocateMemPoolRecordByID(CFE_ES_MEMHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_POOLID_BASE + 10 + 1))) == &CFE_ES_Global.MemPoolTable[1]);
    CHECK(CFE_ES_LocateMemPoolRecordByID(CFE_ES_MEMHANDLE_C(CFE_RESOURCEID_UNDEFINED)) == NULL);
    CHECK(CFE_ES_LocateMemPoolRecordByID(CFE_ES_MEMHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_@{APPID|LIBID}@_BASE + 1))) == NULL);
}

TEST(CFE_ES_MemPoolDirectCommit__has_nothing_to_do)
{
    CFE_ES_GenPoolBD_t bd = { .ActualSize = @{5|6}@ };
    memset(memory, @{1|2}@, 100);
    CFE_ES_Global.MemPoolTable[1].BaseAddr = (cpuaddr)memory;
    CHECK_INT(CFE_ES_MemPoolDirectCommit(&CFE_ES_Global.MemPoolTable[1].Pool, @{0|8}@, &bd), CFE_SUCCESS);
    CHECK_INT(memory[@{0|8}@], @{1|2}@);
}
TEST(CFE_ES_MemPoolDirectRetrieve__points_into_the_memory)
{
    CFE_ES_GenPoolBD_t *bd = NULL;
    CFE_ES_Global.MemPoolTable[@{1|9}@].BaseAddr = (cpuaddr)memory;
    CHECK_INT(CFE_ES_MemPoolDirectRetrieve(&CFE_ES_Global.MemPoolTable[@{1|9}@].Pool, @{64|800}@, &bd), CFE_SUCCESS);
    CHECK((char *)bd == memory + @{64|800}@);
}

static const size_t two[] = { 32, @{100|200}@ };
static int32 aligned(CFE_ES_MemHandle_t *h, size_t alignment) { return CFE_ES_PoolCreateEx_WithAlignment(h, memory, sizeof memory, 2, two, CFE_ES_NO_MUTEX, alignment); }

TEST(CFE_ES_PoolCreateEx_WithAlignment__aligns_every_block)
{
    CFE_ES_MemHandle_t h;
    char              *block;
    cds_up();
    as_app("A");
    CHECK_INT(aligned(&h, @{64|128}@), CFE_SUCCESS);
    CFE_ES_MemPoolRecord_t *p = CFE_ES_LocateMemPoolRecordByID(h);
    CHECK(CFE_ES_MemPoolRecordIsMatch(p, h));
    CHECK_INT(p->Pool.AlignMask, @{63|127}@);
    CHECK_INT(CFE_RESOURCEID_TO_ULONG(p->OwnerAppID), CFE_ES_APPID_BASE + UNIT_APP);
    for (int i = 0; i < 3; i++)
    {
        CHECK_INT(CFE_ES_GetPoolBuf((CFE_ES_MemPoolBuf_t *)&block, h, @{90|150}@), @{90|150}@);
        CHECK_INT((block - memory) % @{64|128}@, 0);
    }
    CHECK_INT(aligned(&h, @{0|2}@), CFE_SUCCESS); /* there is a least alignment */
    CHECK_INT(CFE_ES_LocateMemPoolRecordByID(h)->Pool.AlignMask, CFE_PLATFORM_ES_MEMPOOL_ALIGN_SIZE_MIN - 1);
}
TEST(CFE_ES_PoolCreateEx_WithAlignment__has_default_sizes_and_a_most)
{
    static size_t      many[CFE_PLATFORM_ES_POOL_MAX_BUCKETS + 1];
    static _Alignas(16) char large[1 << 20];
    CFE_ES_MemHandle_t h;
    cds_up();
    for (int i = 0; i <= CFE_PLATFORM_ES_POOL_MAX_BUCKETS; i++)
        many[i] = 8 * (i + 1);
    CHECK_INT(CFE_ES_PoolCreateEx_WithAlignment(&h, large, sizeof large, CFE_PLATFORM_ES_POOL_MAX_BUCKETS + 1, many, CFE_ES_NO_MUTEX, 8), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_PoolCreateEx_WithAlignment(&h, large, sizeof large, CFE_PLATFORM_ES_POOL_MAX_BUCKETS, many, CFE_ES_NO_MUTEX, 8), CFE_SUCCESS);
    CHECK_INT(CFE_ES_PoolCreateEx_WithAlignment(&h, large, sizeof large, 0, NULL, CFE_ES_NO_MUTEX, @{8|32}@), CFE_SUCCESS);
    CHECK_INT(CFE_ES_LocateMemPoolRecordByID(h)->Pool.NumBuckets, CFE_PLATFORM_ES_POOL_MAX_BUCKETS);
}
TEST(CFE_ES_PoolCreateEx_WithAlignment__a_failure_keeps_no_record)
{
    CFE_ES_MemHandle_t h = CFE_ES_MEMHANDLE_C(CFE_ResourceId_FromInteger(5));
    osal_id_t          other;
    char               name[OS_MAX_API_NAME];
    cds_up();
    CHECK_INT(aligned(&h, @{24|100}@), CFE_ES_BAD_ARGUMENT); /* no power of two */
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(h));
    CHECK(!CFE_ES_MemPoolRecordIsUsed(&CFE_ES_Global.MemPoolTable[1]));
    snprintf(name, sizeof name, "Pool%08lX", (unsigned long)CFE_ES_POOLID_BASE + 2); /* the name of the next pool's lock */
    CHECK_INT(OS_MutSemCreate(&other, name, 0), OS_SUCCESS);
    CHECK_INT(CFE_ES_PoolCreateEx_WithAlignment(&h, memory, sizeof memory, 2, two, CFE_ES_USE_MUTEX, 8), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(h));
    CHECK(!CFE_ES_MemPoolRecordIsUsed(&CFE_ES_Global.MemPoolTable[2]));
    CHECK_INT(CFE_ES_PoolCreateEx_WithAlignment(NULL, memory, sizeof memory, 2, two, CFE_ES_NO_MUTEX, 8), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_PoolCreateEx_WithAlignment(&h, NULL, sizeof memory, 2, two, CFE_ES_NO_MUTEX, 8), CFE_ES_BAD_ARGUMENT);
}

static CFE_ES_MemHandle_t two_sizes(bool lock)
{
    CFE_ES_MemHandle_t h;
    cds_up();
    CHECK_INT(CFE_ES_PoolCreateEx(&h, memory, sizeof memory, 2, two, lock), CFE_SUCCESS);
    return h;
}

TEST(CFE_ES_PutPoolBuf__takes_a_buffer_back_once)
{
    CFE_ES_MemHandle_t h = two_sizes(CFE_ES_@{USE|NO}@_MUTEX);
    CFE_ES_MemPoolBuf_t a, b;
    CHECK_INT(CFE_ES_GetPoolBuf(&a, h, @{20|32}@), @{20|32}@);
    CHECK_INT(CFE_ES_PutPoolBuf(h, a), @{20|32}@); /* the size asked for */
    CHECK_INT(CFE_ES_PutPoolBuf(h, a), CFE_ES_POOL_BLOCK_INVALID);
    CHECK_HAS(syslog_text(), "Deallocating invalid or corrupt memory block");
    CHECK_INT(CFE_ES_GetPoolBuf(&b, h, 32), 32);
    CHECK(a == b); /* it is used again */
    CHECK_INT(CFE_ES_PutPoolBuf(h, @{memory - 8|memory + sizeof memory + 8}@), CFE_ES_BUFFER_NOT_IN_POOL);
    CHECK_HAS(syslog_text(), "outside pool boundary");
    CHECK_INT(CFE_ES_PutPoolBuf(h, NULL), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_PutPoolBuf(CFE_ES_MEMHANDLE_UNDEFINED, b), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_HAS(syslog_text(), "Invalid Memory Handle");
}

TEST(CFE_ES_PutPoolBuf__waits_for_the_pools_lock)
{
    CFE_ES_MemHandle_t  h = two_sizes(CFE_ES_USE_MUTEX);
    CFE_ES_MemPoolBuf_t a;
    CHECK_INT(CFE_ES_GetPoolBuf(&a, h, 20), 20);
    CHECK_WAITS(CFE_ES_LocateMemPoolRecordByID(h)->MutexId, CHECK_INT(CFE_ES_PutPoolBuf(h, a), 20));
}

TEST(CFE_ES_GetMemPoolStats__counts_the_blocks_smallest_first)
{
    CFE_ES_MemPoolStats_t s;
    CFE_ES_MemHandle_t    h = two_sizes(CFE_ES_USE_MUTEX);
    CFE_ES_MemPoolBuf_t   a;
    for (int i = 0; i < @{3|2}@; i++)
        CHECK_INT(CFE_ES_GetPoolBuf(&a, h, 30), 30);
    CHECK_INT(CFE_ES_PutPoolBuf(h, a), 30);
    CHECK_INT(CFE_ES_PutPoolBuf(h, a), CFE_ES_POOL_BLOCK_INVALID);
    memset(&s, 0xFF, sizeof s);
    CHECK_WAITS(CFE_ES_LocateMemPoolRecordByID(h)->MutexId, CHECK_INT(CFE_ES_GetMemPoolStats(&s, h), CFE_SUCCESS));
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(s.PoolSize), sizeof memory);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(s.NumFreeBytes), sizeof memory - @{3|2}@ * 64); /* a block and its descriptor, aligned */
    CHECK_INT(s.NumBlocksRequested, @{3|2}@);
    CHECK_INT(s.CheckErrCtr, 1);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(s.BlockStats[1].BlockSize), @{100|200}@);
    CHECK_INT(s.BlockStats[1].NumCreated, 0);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(s.BlockStats[0].BlockSize), 32);
    CHECK_INT(s.BlockStats[0].NumCreated, @{3|2}@);
    CHECK_INT(s.BlockStats[0].NumFree, 1);
    for (int i = 2; i < 17; i++)
        CHECK_ZERO(s.BlockStats[i]);
    CHECK_INT(CFE_ES_GetMemPoolStats(NULL, h), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_GetMemPoolStats(&s, CFE_ES_MEMHANDLE_UNDEFINED), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_HAS(syslog_text(), "Bad handle");
}

TEST(CFE_ES_PoolDelete__frees_the_record_and_the_lock)
{
    CFE_ES_MemHandle_t h = two_sizes(CFE_ES_@{USE|NO}@_MUTEX), again;
    int                n = objects(OS_OBJECT_TYPE_OS_MUTEX);
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_INT(CFE_ES_PoolDelete(h), CFE_SUCCESS));
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), n - @{1|0}@);
    CHECK_INT(CFE_ES_PoolDelete(h), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ES_PoolCreateEx(&again, memory, sizeof memory, 2, two, CFE_ES_USE_MUTEX), CFE_SUCCESS);
    CHECK_INT(OS_MutSemDelete(CFE_ES_LocateMemPoolRecordByID(again)->MutexId), OS_SUCCESS);
    CHECK_INT(CFE_ES_PoolDelete(again), CFE_SUCCESS);
    CHECK_HAS(syslog_text(), "deleting mutex"); /* but it was gone already */
}

TEST(CFE_ES_ValidateHandle__wants_a_pool_in_known_memory)
{
    CFE_ES_MemHandle_t      h = two_sizes(CFE_ES_NO_MUTEX);
    CFE_ES_MemPoolRecord_t *p = CFE_ES_LocateMemPoolRecordByID(h);
    CHECK(CFE_ES_ValidateHandle(h));
    CHECK(!CFE_ES_ValidateHandle(CFE_ES_MEMHANDLE_UNDEFINED));
    p->Pool.NumBuckets = 0;
    CHECK(!CFE_ES_ValidateHandle(h));
    p->Pool.NumBuckets = 2;
    CHECK_INT(CFE_PSP_MemRangeSet(0, CFE_PSP_MEM_RAM, (cpuaddr)memory, sizeof memory @{- 1|- 100}@, CFE_PSP_MEM_SIZE_DWORD, CFE_PSP_MEM_ATTR_READWRITE), CFE_PSP_SUCCESS);
    CHECK(!CFE_ES_ValidateHandle(h)); /* its end is not in memory */
    CHECK_INT(CFE_PSP_MemRangeSet(0, CFE_PSP_MEM_RAM, (cpuaddr)memory, sizeof memory, CFE_PSP_MEM_SIZE_DWORD, CFE_PSP_MEM_ATTR_READWRITE), CFE_PSP_SUCCESS);
    CHECK(CFE_ES_ValidateHandle(h));
}
