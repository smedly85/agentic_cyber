#include "cfe/modules/tbl/fsw/src/cfe_tbl_dumpctl.c"
#include "tbl.h"

TEST(CFE_TBL_CheckDumpCtrlSlotUsed__is_true_for_used_or_invalid)
{
    CFE_ResourceId_t id = CFE_ResourceId_FromInteger(CFE_TBL_DUMPCTRLID_BASE + @{1|3}@);
    CHECK(!CFE_TBL_CheckDumpCtrlSlotUsed(id));
    CFE_TBL_DumpCtrlBlockSetUsed(&CFE_TBL_Global.DumpControlBlocks[@{1|3}@], id);
    CHECK(CFE_TBL_CheckDumpCtrlSlotUsed(id));
    CHECK(!CFE_TBL_CheckDumpCtrlSlotUsed(CFE_ResourceId_FromInteger(CFE_TBL_DUMPCTRLID_BASE + @{2|0}@)));
    CHECK(CFE_TBL_CheckDumpCtrlSlotUsed(CFE_RESOURCEID_UNDEFINED));
}

TEST(CFE_TBL_DumpCtrlId_ToIndex__wraps_at_the_table_size)
{
    uint32 at = 99;
    CHECK_INT(CFE_TBL_DumpCtrlId_ToIndex(CFE_TBL_DUMPCTRLID_C(CFE_ResourceId_FromInteger(CFE_TBL_DUMPCTRLID_BASE + @{1|3}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{1|3}@);
    CHECK_INT(CFE_TBL_DumpCtrlId_ToIndex(CFE_TBL_DUMPCTRLID_C(CFE_ResourceId_FromInteger(CFE_TBL_DUMPCTRLID_BASE + 4 + @{3|1}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{3|1}@);
    CHECK_INT(CFE_TBL_DumpCtrlId_ToIndex(CFE_TBL_DUMPCTRLID_C(CFE_RESOURCEID_UNDEFINED), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_TBL_DumpCtrlId_ToIndex(CFE_TBL_DUMPCTRLID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + 1)), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* another kind */
    CHECK_INT(CFE_TBL_DumpCtrlId_ToIndex(CFE_TBL_DUMPCTRLID_C(CFE_ResourceId_FromInteger(CFE_TBL_DUMPCTRLID_BASE + 1)), NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_TBL_LocateDumpCtrlByID__finds_the_slot)
{
    CHECK(CFE_TBL_LocateDumpCtrlByID(CFE_TBL_DUMPCTRLID_C(CFE_ResourceId_FromInteger(CFE_TBL_DUMPCTRLID_BASE + @{2|3}@))) == &CFE_TBL_Global.DumpControlBlocks[@{2|3}@]);
    CHECK(CFE_TBL_LocateDumpCtrlByID(CFE_TBL_DUMPCTRLID_C(CFE_ResourceId_FromInteger(CFE_TBL_DUMPCTRLID_BASE + 4 + 1))) == &CFE_TBL_Global.DumpControlBlocks[1]);
    CHECK(CFE_TBL_LocateDumpCtrlByID(CFE_TBL_DUMPCTRLID_C(CFE_RESOURCEID_UNDEFINED)) == NULL);
    CHECK(CFE_TBL_LocateDumpCtrlByID(CFE_TBL_DUMPCTRLID_C(CFE_ResourceId_FromInteger(CFE_ES_@{APPID|LIBID}@_BASE + 1))) == NULL);
}

TEST(CFE_TBL_GetNextDumpCtrlBlock__skips_those_in_use)
{
#define BLOCK(n) CFE_ResourceId_FromInteger(CFE_TBL_DUMPCTRLID_BASE + (n))
    CFE_TBL_Global.LastDumpCtrlBlockId = BLOCK(@{1|2}@);
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_GetNextDumpCtrlBlock()), CFE_TBL_DUMPCTRLID_BASE + @{2|3}@);
    CFE_TBL_DumpCtrlBlockSetUsed(&CFE_TBL_Global.DumpControlBlocks[@{2|3}@], BLOCK(@{2|3}@));
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_GetNextDumpCtrlBlock()), CFE_TBL_DUMPCTRLID_BASE + @{3|4}@);
    for (int i = 0; i < 4; i++)
        CFE_TBL_DumpCtrlBlockSetUsed(&CFE_TBL_Global.DumpControlBlocks[i], BLOCK(i));
    CHECK(!CFE_ResourceId_IsDefined(CFE_TBL_GetNextDumpCtrlBlock()));
}
