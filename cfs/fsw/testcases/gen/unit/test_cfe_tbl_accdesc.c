#include "cfe/modules/tbl/fsw/src/cfe_tbl_accdesc.c"
#include "tbl.h"

TEST(CFE_TBL_CheckAccessDescriptorSlotUsed__is_true_for_used_or_invalid)
{
    CFE_ResourceId_t id = CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + @{3|255}@);
    CHECK(!CFE_TBL_CheckAccessDescriptorSlotUsed(id));
    CFE_TBL_AccDescSetUsed(&CFE_TBL_Global.Handles[@{3|255}@], id);
    CHECK(CFE_TBL_CheckAccessDescriptorSlotUsed(id));
    CHECK(!CFE_TBL_CheckAccessDescriptorSlotUsed(CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + @{4|254}@)));
    CHECK(CFE_TBL_CheckAccessDescriptorSlotUsed(CFE_ResourceId_FromInteger(CFE_TBL_@{REGID|DUMPCTRLID}@_BASE)));
}

TEST(CFE_TBL_InitAccessDescriptor__is_free_and_linked_to_nothing)
{
    CFE_TBL_AccessDescriptor_t d[2];
    memset(d, @{0xFF|0x5A}@, sizeof d);
    CFE_TBL_InitAccessDescriptor(&d[0]);
    CHECK(!CFE_TBL_AccDescIsUsed(&d[0]));
    CHECK(!d[0].LockFlag && !d[0].Updated);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(d[0].AppId));
    CHECK(CFE_TBL_HandleLinkIsAttached(&d[0].Link) == false);
    CHECK_INT(*(uint8 *)&d[1], @{0xFF|0x5A}@);
}

TEST(CFE_TBL_Handle_ToIndex__wraps_at_the_table_size)
{
    uint32 at = 99;
    CHECK_INT(CFE_TBL_Handle_ToIndex(CFE_TBL_HANDLEID_C(CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + @{7|255}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{7|255}@);
    CHECK_INT(CFE_TBL_Handle_ToIndex(CFE_TBL_HANDLEID_C(CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + 256 + @{255|7}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{255|7}@);
    CHECK_INT(CFE_TBL_Handle_ToIndex(CFE_TBL_HANDLEID_C(CFE_RESOURCEID_UNDEFINED), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_TBL_Handle_ToIndex(CFE_TBL_HANDLEID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + 1)), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* another kind */
    CHECK_INT(CFE_TBL_Handle_ToIndex(CFE_TBL_HANDLEID_C(CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + 1)), NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_TBL_LocateAccDescByHandle__finds_the_slot)
{
    CHECK(CFE_TBL_LocateAccDescByHandle(CFE_TBL_HANDLEID_C(CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + @{7|255}@))) == &CFE_TBL_Global.Handles[@{7|255}@]);
    CHECK(CFE_TBL_LocateAccDescByHandle(CFE_TBL_HANDLEID_C(CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + 256 + 1))) == &CFE_TBL_Global.Handles[1]);
    CHECK(CFE_TBL_LocateAccDescByHandle(CFE_TBL_HANDLEID_C(CFE_RESOURCEID_UNDEFINED)) == NULL);
    CHECK(CFE_TBL_LocateAccDescByHandle(CFE_TBL_HANDLEID_C(CFE_ResourceId_FromInteger(CFE_ES_@{APPID|LIBID}@_BASE + 1))) == NULL);
}

#define HANDLE(n) CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + (n))
static void take_all(void)
{
    for (int i = 0; i < CFE_PLATFORM_TBL_MAX_NUM_HANDLES; i++)
        CFE_TBL_AccDescSetUsed(&CFE_TBL_Global.Handles[i], HANDLE(i));
}
TEST(CFE_TBL_GetNextTableHandle__skips_those_in_use)
{
    CFE_TBL_Global.LastHandle = HANDLE(@{4|254}@);
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_GetNextTableHandle()), CFE_TBL_HANDLE_BASE + @{5|255}@);
    CFE_TBL_AccDescSetUsed(&CFE_TBL_Global.Handles[@{5|255}@], HANDLE(@{5|255}@));
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_GetNextTableHandle()), CFE_TBL_HANDLE_BASE + @{6|256}@);
    take_all();
    CHECK(!CFE_ResourceId_IsDefined(CFE_TBL_GetNextTableHandle()));
}
TEST(CFE_TBL_TxnAllocateAccDesc__takes_a_free_descriptor)
{
    tables_up();
    CFE_TBL_Global.LastHandle = HANDLE(@{7|100}@);
    memset(&CFE_TBL_Global.Handles[@{8|101}@].Link, 0xFF, sizeof(CFE_TBL_HandleLink_t));
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_TxnAllocateAccDesc(on_none()), CFE_SUCCESS));
    CHECK(txn.AccDescPtr == &CFE_TBL_Global.Handles[@{8|101}@]);
    CHECK_INT(CFE_TBL_HandleID_AsInt(txn.Handle), CFE_TBL_HANDLE_BASE + @{8|101}@);
    CHECK(CFE_TBL_AccDescIsMatch(txn.AccDescPtr, txn.Handle));
    CHECK(!CFE_TBL_HandleLinkIsAttached(&txn.AccDescPtr->Link));
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_Global.LastHandle), CFE_TBL_HANDLE_BASE + @{8|101}@);
    take_all();
    CHECK_INT(CFE_TBL_TxnAllocateAccDesc(&txn), CFE_TBL_ERR_HANDLES_FULL);
    CHECK(txn.AccDescPtr == NULL && !CFE_TBL_HandleID_IsDefined(txn.Handle));
}
TEST(CFE_TBL_TxnReleaseAccDesc__the_last_one_takes_the_table_along)
{
    tables_up();
    CFE_TBL_Handle_t            h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), other = shared("UNIT.T");
    CFE_TBL_RegistryRec_t      *r = record(h);
    CFE_TBL_AccessDescriptor_t *a = access_of(h), *b = access_of(other);
    on(h);
    CFE_TBL_TxnReleaseAccDesc(&txn);
    CHECK(!CFE_TBL_AccDescIsUsed(a) && CFE_TBL_AccDescIsUsed(b));
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(a->AppId));
    CHECK(CFE_TBL_RegRecIsUsed(r) && !CFE_RESOURCEID_TEST_DEFINED(r->OwnerAppId));
    on(other)->AppId = APPID(OTHER_APP);
    CFE_TBL_TxnReleaseAccDesc(&txn);
    CHECK(!CFE_TBL_AccDescIsUsed(b) && !CFE_TBL_RegRecIsUsed(r));
}
TEST(CFE_TBL_TxnReleaseAccDesc__leaves_the_owner_his_table)
{
    tables_up();
    CFE_TBL_Handle_t            h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), other = shared("UNIT.T");
    CFE_TBL_AccessDescriptor_t *b = access_of(other);
    on(other)->AppId = APPID(OTHER_APP);
    CFE_TBL_TxnReleaseAccDesc(&txn);
    CHECK(!CFE_TBL_AccDescIsUsed(b));
    CHECK(CFE_TBL_RegRecIsUsed(record(h)) && CFE_RESOURCEID_TEST_EQUAL(record(h)->OwnerAppId, APPID(UNIT_APP)));
}
