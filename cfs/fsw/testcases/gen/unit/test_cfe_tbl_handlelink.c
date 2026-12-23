#include "cfe/modules/tbl/fsw/src/cfe_tbl_handlelink.c"
#include "tbl.h"

TEST(CFE_TBL_HandleLinkInit__points_nowhere)
{
    CFE_TBL_HandleLink_t link;
    memset(&link, @{0xFF|0x5A}@, sizeof link);
    CFE_TBL_HandleLinkInit(&link);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(link.@{Prev|Next}@));
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(link.@{Next|Prev}@));
}

TEST(CFE_TBL_HandleLinkIsAttached__is_true_when_it_points_somewhere)
{
    CFE_TBL_HandleLink_t link = { .Next = CFE_TBL_HANDLEID_C(CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + @{0|9}@)) };
    CHECK(CFE_TBL_HandleLinkIsAttached(&link));
    link.Prev = link.Next;
    link.Next = CFE_TBL_HANDLEID_UNDEFINED;
    CHECK(!CFE_TBL_HandleLinkIsAttached(&link));
}
