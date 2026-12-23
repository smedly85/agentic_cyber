/* Pools of blocks in a few sizes. The store here is plain memory. */
#include "cfe/modules/es/fsw/src/cfe_es_generic_pool.c"
#include "es.h"

enum { DESC = sizeof(CFE_ES_GenPoolBD_t) }; /* 24 bytes before each block */
static CFE_ES_GenPoolRecord_t pool;
static _Alignas(16) unsigned char memory[4096];
static int32 store_status = CFE_SUCCESS, fetch_status = CFE_SUCCESS;

static int32 retrieve(CFE_ES_GenPoolRecord_t *p, size_t offset, CFE_ES_GenPoolBD_t **bd)
{
    (void)p;
    *bd = (CFE_ES_GenPoolBD_t *)(memory + offset);
    return fetch_status;
}
static int32 commit(CFE_ES_GenPoolRecord_t *p, size_t offset, const CFE_ES_GenPoolBD_t *bd) { (void)p, (void)offset, (void)bd; return store_status; }
static const size_t sizes[] = { 64, @{16|24}@, 200 };
static int32 make(size_t size) { return CFE_ES_GenPoolInitialize(&pool, 0, size, 8, 3, sizes, retrieve, commit); }

TEST(CFE_ES_GenPoolCalcMinSize__takes_the_smallest_block)
{
    CHECK_INT(CFE_ES_GenPoolCalcMinSize(3, sizes, @{10|7}@), @{10|7}@ * (@{16|24}@ + DESC));
    CHECK_INT(CFE_ES_GenPoolCalcMinSize(1, sizes, 1), 64 + DESC);
    CHECK_INT(CFE_ES_GenPoolCalcMinSize(4, (size_t[]) { 90, 80, 70, @{8|60}@ }, 1), @{8|60}@ + DESC);
    CHECK_INT(CFE_ES_GenPoolCalcMinSize(0, NULL, @{2|3}@), @{2|3}@ * DESC);
}

TEST(CFE_ES_GenPoolInitialize__sorts_the_sizes)
{
    memset(&pool, 0xFF, sizeof pool);
    CHECK_INT(CFE_ES_GenPoolInitialize(&pool, @{100|300}@, @{1000|2000}@, @{4|16}@, 3, sizes, retrieve, commit), CFE_SUCCESS);
    CHECK_INT(pool.NumBuckets, 3);
    CHECK_INT(pool.Buckets[0].BlockSize, @{16|24}@);
    CHECK_INT(pool.Buckets[1].BlockSize, 64);
    CHECK_INT(pool.Buckets[2].BlockSize, 200);
    CHECK_INT(pool.TailPosition, @{100|300}@);
    CHECK_INT(pool.PoolTotalSize, @{1000|2000}@);
    CHECK_INT(pool.PoolMaxOffset, @{1100|2300}@);
    CHECK_INT(pool.AlignMask, @{3|15}@);
    CHECK_INT(pool.AllocationCount, 0);
    CHECK_INT(CFE_ES_GenPoolInitialize(&pool, 0, 1000, 8, 5, (size_t[]) { @{500, 40, 300, 40, 100|100, 500, 40, 40, 300}@ }, retrieve, commit), CFE_SUCCESS);
    for (int i = 0; i < 5; i++)
        CHECK_INT(pool.Buckets[i].BlockSize, ((size_t[]) { 40, 40, 100, 300, 500 })[i]);
}

TEST(CFE_ES_GenPoolInitialize__refuses_bad_sizes)
{
    static const size_t none[] = { 8, 0 };
    es_up();
    CHECK_INT(CFE_ES_GenPoolInitialize(&pool, 0, 1000, 8, 0, sizes, retrieve, commit), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_GenPoolInitialize(&pool, 0, 1000, @{6|12}@, 3, sizes, retrieve, commit), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_GenPoolInitialize(&pool, 0, 1000, 8, 2, none, retrieve, commit), CFE_ES_ERR_MEM_BLOCK_SIZE);
    CHECK_INT(CFE_ES_GenPoolInitialize(&pool, 0, 1000, @{0|1}@, 3, sizes, retrieve, commit), CFE_SUCCESS); /* no alignment */
    CHECK_INT(pool.AlignMask, 0);
}

TEST(CFE_ES_GenPoolGetBlock__cuts_blocks_until_the_pool_is_used_up)
{
    size_t a = 0, b = 0, c = 0;
    es_up();
    CHECK_INT(make(DESC + 64 + DESC + @{16|24}@), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &a, @{40|64}@), CFE_SUCCESS);
    CHECK_INT(a, DESC);
    CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &b, @{1|24}@), CFE_SUCCESS);
    CHECK_INT(b, DESC + 64 + DESC);
    CHECK_INT(((CFE_ES_GenPoolBD_t *)(memory + a - DESC))->ActualSize, @{40|64}@);
    CHECK_INT(pool.AllocationCount, 2);
    CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &c, 1), CFE_ES_ERR_MEM_BLOCK_SIZE);
    CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &c, @{201|5000}@), CFE_ES_ERR_MEM_BLOCK_SIZE);
    CHECK_HAS(syslog_text(), "size(@{201|5000}@) > max(200)");
    CHECK_INT(c, 0);
}

TEST(CFE_ES_GenPoolPutBlock__lets_the_block_be_used_again)
{
    size_t a, b, again, size = 0;
    CHECK_INT(make(sizeof memory), CFE_SUCCESS);
    CFE_ES_GenPoolGetBlock(&pool, &a, @{50|60}@);
    CFE_ES_GenPoolGetBlock(&pool, &b, @{51|61}@);
    CHECK_INT(CFE_ES_GenPoolPutBlock(&pool, &size, a), CFE_SUCCESS);
    CHECK_INT(size, @{50|60}@);
    CHECK_INT(CFE_ES_GenPoolPutBlock(&pool, &size, b), CFE_SUCCESS);
    CHECK_INT(size, @{51|61}@);
    CHECK_INT(pool.Buckets[1].ReleaseCount, 2);
    CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &again, 64), CFE_SUCCESS);
    CHECK_INT(again, b); /* last in, first out */
    CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &again, 64), CFE_SUCCESS);
    CHECK_INT(again, a);
    CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &again, 64), CFE_SUCCESS);
    CHECK(again > b);
}

TEST(CFE_ES_GenPoolPutBlock__refuses_what_is_not_a_block_in_use)
{
    size_t              a, size = @{77|88}@;
    CHECK_INT(make(sizeof memory), CFE_SUCCESS);
    CFE_ES_GenPoolGetBlock(&pool, &a, 64);
    CHECK_INT(CFE_ES_GenPoolPutBlock(&pool, &size, DESC - 1), CFE_ES_BUFFER_NOT_IN_POOL);
    CHECK_INT(CFE_ES_GenPoolPutBlock(&pool, &size, pool.TailPosition + @{0|50}@), CFE_ES_BUFFER_NOT_IN_POOL);
    CHECK_INT(CFE_ES_GenPoolPutBlock(&pool, &size, a + @{8|16}@), CFE_ES_POOL_BLOCK_INVALID);
    CHECK_INT(pool.ValidationErrorCount, 1);
    CFE_ES_GenPoolBD_t *bd = (CFE_ES_GenPoolBD_t *)(memory + a - DESC);
    bd->ActualSize = @{0|65}@;
    CHECK_INT(CFE_ES_GenPoolPutBlock(&pool, &size, a), CFE_ES_POOL_BLOCK_INVALID);
    bd->ActualSize = 64;
    CHECK_INT(size, @{77|88}@);
    CHECK_INT(CFE_ES_GenPoolPutBlock(&pool, &size, a), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolPutBlock(&pool, &size, a), CFE_ES_POOL_BLOCK_INVALID); /* twice */
    CHECK_INT(pool.ValidationErrorCount, 3);
    CHECK_INT(pool.Buckets[1].ReleaseCount, 1);
}

TEST(CFE_ES_GenPoolPutBlock__a_failing_store_releases_nothing)
{
    size_t a, size;
    CHECK_INT(make(sizeof memory), CFE_SUCCESS);
    CFE_ES_GenPoolGetBlock(&pool, &a, 64);
    store_status = CFE_ES_@{CDS_ACCESS_ERROR|BAD_ARGUMENT}@;
    CHECK_INT(CFE_ES_GenPoolPutBlock(&pool, &size, a), CFE_ES_@{CDS_ACCESS_ERROR|BAD_ARGUMENT}@);
    CHECK_INT(pool.Buckets[1].ReleaseCount, 0);
    CHECK_INT(pool.Buckets[1].FirstOffset, 0);
    fetch_status = CFE_ES_CDS_INVALID;
    CHECK_INT(CFE_ES_GenPoolPutBlock(&pool, &size, a), CFE_ES_CDS_INVALID);
}

static CFE_ES_GenPoolBD_t *bd_at(size_t block) { return (CFE_ES_GenPoolBD_t *)(memory + block - DESC); }

TEST(CFE_ES_GenPoolFindBucket__takes_the_smallest_that_is_large_enough)
{
    CHECK_INT(make(sizeof memory), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolFindBucket(&pool, 1), 3); /* numbered from the largest, 1 */
    CHECK_INT(CFE_ES_GenPoolFindBucket(&pool, @{16|24}@), 3);
    CHECK_INT(CFE_ES_GenPoolFindBucket(&pool, @{17|25}@), 2);
    CHECK_INT(CFE_ES_GenPoolFindBucket(&pool, 64), 2);
    CHECK_INT(CFE_ES_GenPoolFindBucket(&pool, @{65|200}@), 1);
    CHECK_INT(CFE_ES_GenPoolFindBucket(&pool, @{201|9999}@), 0); /* none */
}
TEST(CFE_ES_GenPoolGetBucketState__zero_is_no_bucket)
{
    CHECK_INT(make(sizeof memory), CFE_SUCCESS);
    CHECK(CFE_ES_GenPoolGetBucketState(&pool, 1) == &pool.Buckets[2]);
    CHECK(CFE_ES_GenPoolGetBucketState(&pool, @{3|2}@) == &pool.Buckets[@{0|1}@]);
    CHECK(CFE_ES_GenPoolGetBucketState(&pool, 0) == NULL);
    CHECK(CFE_ES_GenPoolGetBucketState(&pool, @{4|60000}@) == NULL);
}
TEST(CFE_ES_GenPoolCreatePoolBlock__cuts_the_next_block)
{
    size_t at = 7;
    CHECK_INT(make(DESC + 64 + DESC + 64 + @{0|15}@), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolCreatePoolBlock(&pool, 2, @{40|64}@, &at), CFE_SUCCESS);
    CHECK_INT(at, DESC);
    CHECK_INT(bd_at(at)->CheckBits, CFE_ES_CHECK_PATTERN);
    CHECK_INT(bd_at(at)->Allocated, CFE_ES_MEMORY_ALLOCATED + 2);
    CHECK_INT(bd_at(at)->ActualSize, @{40|64}@);
    CHECK_INT(bd_at(at)->NextOffset, 0);
    CHECK_INT(pool.TailPosition, DESC + 64);
    CHECK_INT(CFE_ES_GenPoolCreatePoolBlock(&pool, @{0|4}@, 10, &at), CFE_ES_BUFFER_NOT_IN_POOL);
    CHECK_INT(CFE_ES_GenPoolCreatePoolBlock(&pool, 1, 100, &at), CFE_ES_ERR_MEM_BLOCK_SIZE);
    store_status = CFE_ES_CDS_ACCESS_ERROR;
    CHECK_INT(CFE_ES_GenPoolCreatePoolBlock(&pool, 2, 10, &at), CFE_ES_CDS_ACCESS_ERROR);
    store_status = CFE_SUCCESS, fetch_status = CFE_ES_CDS_INVALID;
    CHECK_INT(CFE_ES_GenPoolCreatePoolBlock(&pool, 2, 10, &at), CFE_ES_CDS_INVALID);
    CHECK_INT(at, DESC);
    CHECK_INT(pool.Buckets[1].AllocationCount, 1);
    fetch_status = CFE_SUCCESS;
    CHECK_INT(CFE_ES_GenPoolCreatePoolBlock(&pool, 2, 10, &at), CFE_SUCCESS); /* exactly fits */
    CHECK_INT(at, DESC + 64 + DESC);
    CHECK_INT(pool.AllocationCount, 2);
}
TEST(CFE_ES_GenPoolCreatePoolBlock__aligns_the_block)
{
    size_t at;
    CHECK_INT(CFE_ES_GenPoolInitialize(&pool, @{4|12}@, 2000, 16, 3, sizes, retrieve, commit), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolCreatePoolBlock(&pool, 3, 5, &at), CFE_SUCCESS);
    CHECK_INT(at, @{32|48}@); /* the next multiple of 16 after 4 + 24; after 12 + 24 */
}
TEST(CFE_ES_GenPoolRecyclePoolBlock__takes_the_block_released_last)
{
    size_t a, b, at = 7;
    CHECK_INT(make(sizeof memory), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolRecyclePoolBlock(&pool, 2, 10, &at), CFE_ES_BUFFER_NOT_IN_POOL); /* none yet */
    CHECK_INT(CFE_ES_GenPoolRecyclePoolBlock(&pool, @{0|9}@, 10, &at), CFE_ES_BUFFER_NOT_IN_POOL);
    CFE_ES_GenPoolGetBlock(&pool, &a, 64), CFE_ES_GenPoolGetBlock(&pool, &b, 64);
    CFE_ES_GenPoolPutBlock(&pool, &(size_t) { 0 }, a), CFE_ES_GenPoolPutBlock(&pool, &(size_t) { 0 }, b);
    store_status = CFE_ES_CDS_ACCESS_ERROR;
    CHECK_INT(CFE_ES_GenPoolRecyclePoolBlock(&pool, 2, 10, &at), CFE_ES_CDS_ACCESS_ERROR);
    CHECK_INT(pool.Buckets[1].RecycleCount, 0);
    CHECK_INT(pool.Buckets[1].FirstOffset, b);
    store_status = CFE_SUCCESS;
    bd_at(b)->Allocated = CFE_ES_MEMORY_DEALLOCATED + 2; /* the store here does not undo what failed */
    bd_at(b)->NextOffset = a;
    CHECK_INT(CFE_ES_GenPoolRecyclePoolBlock(&pool, 2, @{33|44}@, &at), CFE_SUCCESS);
    CHECK_INT(at, b);
    CHECK_INT(bd_at(b)->ActualSize, @{33|44}@);
    CHECK_INT(bd_at(b)->Allocated, CFE_ES_MEMORY_ALLOCATED + 2);
    CHECK_INT(bd_at(b)->NextOffset, 0);
    CHECK_INT(pool.Buckets[1].FirstOffset, a);
    CHECK_INT(pool.Buckets[1].RecycleCount, 1);
    bd_at(a)->@{CheckBits ^= 1|Allocated = CFE_ES_MEMORY_DEALLOCATED + 1}@; /* damaged */
    CHECK_INT(CFE_ES_GenPoolRecyclePoolBlock(&pool, 2, 10, &at), CFE_ES_BUFFER_NOT_IN_POOL);
    CHECK_INT(at, b);
}
TEST(CFE_ES_GenPoolGetBlockSize__is_the_size_asked_for)
{
    size_t a, size = @{7|8}@;
    CHECK_INT(make(sizeof memory), CFE_SUCCESS);
    CFE_ES_GenPoolGetBlock(&pool, &a, @{33|64}@);
    CHECK_INT(CFE_ES_GenPoolGetBlockSize(&pool, &size, a), CFE_SUCCESS);
    CHECK_INT(size, @{33|64}@);
    size = @{7|8}@;
    CHECK_INT(CFE_ES_GenPoolGetBlockSize(&pool, &size, DESC - 1), CFE_ES_BUFFER_NOT_IN_POOL);
    CHECK_INT(CFE_ES_GenPoolGetBlockSize(&pool, &size, pool.TailPosition), CFE_ES_BUFFER_NOT_IN_POOL);
    bd_at(a)->ActualSize = @{0|65}@;
    CHECK_INT(CFE_ES_GenPoolGetBlockSize(&pool, &size, a), CFE_ES_POOL_BLOCK_INVALID);
    bd_at(a)->ActualSize = 64, bd_at(a)->Allocated = CFE_ES_MEMORY_@{DEALLOCATED + 2|ALLOCATED + 7}@;
    CHECK_INT(CFE_ES_GenPoolGetBlockSize(&pool, &size, a), CFE_ES_POOL_BLOCK_INVALID);
    bd_at(a)->Allocated = CFE_ES_MEMORY_ALLOCATED + 2, bd_at(a)->CheckBits ^= @{1|0x8000}@;
    CHECK_INT(CFE_ES_GenPoolGetBlockSize(&pool, &size, a), CFE_ES_POOL_BLOCK_INVALID);
    fetch_status = CFE_ES_CDS_INVALID;
    CHECK_INT(CFE_ES_GenPoolGetBlockSize(&pool, &size, a), CFE_ES_CDS_INVALID);
    CHECK_INT(size, @{7|8}@);
}
TEST(CFE_ES_GenPoolRebuild__finds_the_blocks_again)
{
    size_t a, b, c, at;
    CHECK_INT(make(sizeof memory), CFE_SUCCESS);
    CFE_ES_GenPoolGetBlock(&pool, &a, 64), CFE_ES_GenPoolGetBlock(&pool, &b, @{150|200}@), CFE_ES_GenPoolGetBlock(&pool, &c, @{40|50}@);
    CFE_ES_GenPoolPutBlock(&pool, &(size_t) { 0 }, @{a|c}@);
    size_t tail = pool.TailPosition;
    CHECK_INT(make(sizeof memory), CFE_SUCCESS); /* all forgotten, but for the memory */
    CHECK_INT(CFE_ES_GenPoolRebuild(&pool), CFE_SUCCESS);
    CHECK_INT(pool.TailPosition, tail);
    CHECK_INT(pool.AllocationCount, 3);
    CHECK_INT(pool.Buckets[1].AllocationCount, 2);
    CHECK_INT(pool.Buckets[2].AllocationCount, 1);
    CHECK_INT(pool.Buckets[1].ReleaseCount, 1);
    CHECK_INT(pool.Buckets[1].FirstOffset, @{a|c}@);
    CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &at, 64), CFE_SUCCESS);
    CHECK_INT(at, @{a|c}@);
}
TEST(CFE_ES_GenPoolRebuild__stops_at_the_first_thing_that_is_no_block)
{
    size_t a, b;
    CHECK_INT(make(sizeof memory), CFE_SUCCESS);
    CFE_ES_GenPoolGetBlock(&pool, &a, 64), CFE_ES_GenPoolGetBlock(&pool, &b, 64);
    bd_at(b)->@{ActualSize = 65|Allocated = 9}@;
    CHECK_INT(make(sizeof memory), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolRebuild(&pool), CFE_SUCCESS);
    CHECK_INT(pool.AllocationCount, 1);
    CHECK_INT(pool.TailPosition, a + 64);
    CFE_ES_GenPoolPutBlock(&pool, &(size_t) { 0 }, a);
    CHECK_INT(make(sizeof memory), CFE_SUCCESS);
    store_status = CFE_ES_CDS_ACCESS_ERROR; /* it must link the free block */
    CHECK_INT(CFE_ES_GenPoolRebuild(&pool), CFE_ES_CDS_ACCESS_ERROR);
    fetch_status = CFE_ES_CDS_INVALID;
    CHECK_INT(CFE_ES_GenPoolRebuild(&pool), CFE_ES_CDS_INVALID);
}
TEST(CFE_ES_GenPoolRebuild__stops_at_the_end_of_the_memory)
{
    size_t a;
    CHECK_INT(make(DESC + 64 + @{0|20}@), CFE_SUCCESS);
    CFE_ES_GenPoolGetBlock(&pool, &a, 64);
    CHECK_INT(make(DESC + 64 + @{0|20}@), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolRebuild(&pool), CFE_SUCCESS);
    CHECK_INT(pool.AllocationCount, 1);
}

TEST(CFE_ES_GenPoolGetUsage__counts_what_was_never_cut)
{
    CFE_ES_MemOffset_t free1, free2, total;
    size_t             at;
    CHECK_INT(make(@{2048|3000}@), CFE_SUCCESS);
    CFE_ES_GenPoolGetUsage(&pool, &free1, &total);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(total), @{2048|3000}@);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(free1), @{2048|3000}@);
    CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &at, 64), CFE_SUCCESS);
    CFE_ES_GenPoolGetUsage(&pool, &free2, NULL);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(free1) - CFE_ES_MEMOFFSET_TO_SIZET(free2), at + 64); /* with its descriptor */
    CFE_ES_GenPoolGetUsage(&pool, NULL, &total);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(total), @{2048|3000}@);
}

TEST(CFE_ES_GenPoolGetCounts__gives_each_that_is_asked_for)
{
    uint16 buckets = 0;
    uint32 blocks = 9, errors = 9;
    size_t at, size;
    CHECK_INT(make(2048), CFE_SUCCESS);
    for (int i = 0; i < @{3|4}@; i++)
        CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &at, 50), CFE_SUCCESS);
    CHECK(CFE_ES_GenPoolPutBlock(&pool, &size, at + 8) != CFE_SUCCESS); /* no block there */
    CFE_ES_GenPoolGetCounts(&pool, &buckets, &blocks, &errors);
    CHECK_INT(buckets, 3);
    CHECK_INT(blocks, @{3|4}@);
    CHECK_INT(errors, 1);
    CFE_ES_GenPoolGetCounts(&pool, NULL, NULL, NULL);
}

TEST(CFE_ES_GenPoolGetBucketUsage__counts_the_blocks_of_a_size)
{
    CFE_ES_BlockStats_t s;
    size_t              a, b, size;
    CHECK_INT(make(2048), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &a, 64), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &b, 60), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolPutBlock(&pool, &size, a), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolPutBlock(&pool, &size, b), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolGetBlock(&pool, &b, 64), CFE_SUCCESS); /* one of them again */
    CFE_ES_GenPoolGetBucketUsage(&pool, 2, &s);
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(s.BlockSize), 64);
    CHECK_INT(s.NumCreated, 2);
    CHECK_INT(s.NumFree, 1);
    CFE_ES_GenPoolGetBucketUsage(&pool, 3, &s); /* the smallest is the last */
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(s.BlockSize), @{16|24}@);
    CHECK_INT(s.NumCreated, 0);
    CFE_ES_GenPoolGetBucketUsage(&pool, @{0|4}@, &s); /* no such size */
    CHECK_ZERO(s);
    CFE_ES_GenPoolGetBucketUsage(&pool, 1, NULL);
}

TEST(CFE_ES_GenPoolValidateState__wants_a_size_and_buckets)
{
    CHECK(!CFE_ES_GenPoolValidateState(&pool)); /* never made */
    CHECK_INT(make(2048), CFE_SUCCESS);
    CHECK(CFE_ES_GenPoolValidateState(&pool));
    CFE_ES_GenPoolRecord_t good = pool;
    pool.TailPosition = pool.PoolMaxOffset;
    CHECK(CFE_ES_GenPoolValidateState(&pool)); /* used up, but fine */
    pool.TailPosition++;
    CHECK(!CFE_ES_GenPoolValidateState(&pool));
    pool = good, pool.PoolTotalSize = 0;
    CHECK(!CFE_ES_GenPoolValidateState(&pool));
    pool = good, pool.NumBuckets = @{0|18}@;
    CHECK(!CFE_ES_GenPoolValidateState(&pool));
    pool = good, pool.NumBuckets = 17;
    CHECK(CFE_ES_GenPoolValidateState(&pool));
}
