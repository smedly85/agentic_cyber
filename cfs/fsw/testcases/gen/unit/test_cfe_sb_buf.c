#include "cfe/modules/sb/fsw/src/cfe_sb_buf.c"
#include "core.h"

TEST(CFE_SB_TrackingListReset__makes_a_ring_of_one)
{
    CFE_SB_BufferLink_t link[2] = { { &link[1], &link[1] }, { &link[0], &link[0] } };
    CFE_SB_TrackingListReset(&link[@{0|1}@]);
    CHECK(link[@{0|1}@].Next == &link[@{0|1}@] && link[@{0|1}@].Prev == &link[@{0|1}@]);
    CHECK(link[@{1|0}@].Next == &link[@{0|1}@]);
}

#define STATS CFE_SB_Global.StatTlmMsg.Payload
#define HEAD offsetof(CFE_SB_BufferD_t, Content)

TEST(CFE_SB_TrackingListAdd__adds_at_the_end)
{
    CFE_SB_BufferLink_t list = { &list, &list }, a, b;
    CFE_SB_TrackingListAdd(&list, &a);
    CHECK(list.Next == &a && list.Prev == &a && a.Next == &list && a.Prev == &list);
    CFE_SB_TrackingListAdd(&list, &b);
    CHECK(list.Next == &a && a.Next == &b && b.Next == &list);
    CHECK(list.Prev == &b && b.Prev == &a && a.Prev == &list);
}
TEST(CFE_SB_TrackingListRemove__closes_the_gap)
{
    CFE_SB_BufferLink_t n[4]; /* a ring; the first one is the list */
    for (int i = 0; i < 4; i++)
        n[i].Next = &n[(i + 1) % 4], n[i].Prev = &n[(i + 3) % 4];
    CFE_SB_TrackingListRemove(&n[@{1|2}@]);
    CHECK(n[@{0|1}@].Next == &n[@{2|3}@] && n[@{2|3}@].Prev == &n[@{0|1}@]);
    CHECK(n[@{1|2}@].Next == &n[@{1|2}@] && n[@{1|2}@].Prev == &n[@{1|2}@]);
    CHECK(n[@{3|0}@].Prev == &n[@{2|3}@]);
    CFE_SB_TrackingListRemove(&n[@{1|2}@]); /* alone: nothing happens */
    CHECK(n[@{1|2}@].Next == &n[@{1|2}@]);
}

TEST(CFE_SB_GetBufferFromPool__counts_buffers_and_memory)
{
    core_up();
    STATS.PeakSBBuffersInUse = @{0|1}@;
    CFE_SB_BufferD_t *a = CFE_SB_GetBufferFromPool(@{100|7}@), *b = CFE_SB_GetBufferFromPool(@{8|2000}@);
    CHECK(a != NULL && b != NULL && a != b);
    CHECK_INT(a->UseCount, 1);
    CHECK_INT(a->AllocatedSize, @{100|7}@ + HEAD);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(a->AppId));
    CHECK(a->Link.Next == &a->Link && a->Link.Prev == &a->Link);
    CHECK(STATS.SBBuffersInUse == 2 && STATS.PeakSBBuffersInUse == 2);
    CHECK(STATS.MemInUse == 2 * HEAD + @{108|2007}@ && STATS.PeakMemInUse == STATS.MemInUse);
    CHECK(CFE_SB_GetBufferFromPool(@{40000|1000000}@) == NULL);
    CHECK_INT(STATS.SBBuffersInUse, 2);
}
TEST(CFE_SB_ReturnBufferToPool__counts_back_but_keeps_the_peak)
{
    CFE_SB_BufferLink_t list = { &list, &list };
    core_up();
    CFE_SB_BufferD_t *a = CFE_SB_GetBufferFromPool(@{100|7}@), *b = CFE_SB_GetBufferFromPool(8);
    CFE_SB_TrackingListAdd(&list, &a->Link);
    CFE_SB_ReturnBufferToPool(a);
    CHECK(list.Next == &list && list.Prev == &list);
    CHECK_INT(STATS.SBBuffersInUse, 1);
    CHECK_INT(STATS.MemInUse, HEAD + 8);
    CHECK_INT(STATS.PeakMemInUse, 2 * HEAD + @{108|15}@);
    CHECK(CFE_SB_GetBufferFromPool(@{100|7}@) == a); /* the pool has it again */
    CHECK(b->UseCount == 1);
}
TEST(CFE_SB_IncrBufUseCnt__stops_at_the_top)
{
    CFE_SB_BufferD_t d = { .UseCount = @{1|7}@ };
    CFE_SB_IncrBufUseCnt(&d);
    CHECK_INT(d.UseCount, @{2|8}@);
    d.UseCount = 0x7FFE;
    for (int i = 0; i < 3; i++)
        CFE_SB_IncrBufUseCnt(&d);
    CHECK_INT(d.UseCount, 0x7FFF);
}
TEST(CFE_SB_DecrBufUseCnt__the_last_user_returns_the_buffer)
{
    CFE_SB_BufferD_t none = { .UseCount = 0 };
    core_up();
    CFE_SB_BufferD_t *a = CFE_SB_GetBufferFromPool(@{100|7}@);
    a->UseCount = 3;
    CFE_SB_DecrBufUseCnt(a), CFE_SB_DecrBufUseCnt(a);
    CHECK_INT(a->UseCount, 1);
    CHECK_INT(STATS.SBBuffersInUse, 1);
    CFE_SB_DecrBufUseCnt(a);
    CHECK_INT(STATS.SBBuffersInUse, 0);
    CFE_SB_DecrBufUseCnt(&none);
    CHECK_INT(none.UseCount, 0);
    CHECK_INT(STATS.SBBuffersInUse, 0);
}

TEST(CFE_SB_GetDestinationBlk__comes_from_the_pool)
{
    CFE_ES_MemPoolBuf_t b;
    core_up();
    CFE_SB_DestinationD_t *one = CFE_SB_GetDestinationBlk(), *two = CFE_SB_GetDestinationBlk();
    CHECK(one != NULL && two != NULL && one != two);
    memset(one, 0xFF, sizeof *one);
    CHECK(STATS.MemInUse >= 2 * sizeof *one && STATS.PeakMemInUse == STATS.MemInUse);
    CHECK_INT(STATS.SBBuffersInUse, 0);
    for (size_t size = 32768; size >= 8; size /= 2)
        while (CFE_ES_GetPoolBuf(&b, CFE_SB_Global.Mem.PoolHdl, size) > 0)
            ;
    CHECK(CFE_SB_GetDestinationBlk() == NULL);
}
TEST(CFE_SB_PutDestinationBlk__gives_it_back)
{
    core_up();
    CFE_SB_DestinationD_t *one = CFE_SB_GetDestinationBlk();
    unsigned               peak = STATS.PeakMemInUse;
    CHECK_INT(CFE_SB_PutDestinationBlk(one), CFE_SUCCESS);
    CHECK_INT(STATS.MemInUse, 0);
    CHECK_INT(STATS.PeakMemInUse, peak);
    CHECK(CFE_SB_GetDestinationBlk() == one);
    CHECK_INT(CFE_SB_PutDestinationBlk(NULL), CFE_SB_BAD_ARGUMENT);
}
