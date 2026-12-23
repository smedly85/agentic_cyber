#include "cfe/modules/sb/fsw/src/cfe_sb_msg_id_util.c"
#include "unit.h"

TEST(CFE_SB_IsValidMsgId__is_from_one_to_the_highest)
{
    CHECK(CFE_SB_IsValidMsgId(CFE_SB_ValueToMsgId(@{1|0x1806}@)));
    CHECK(CFE_SB_IsValidMsgId(CFE_SB_ValueToMsgId(CFE_PLATFORM_SB_HIGHEST_VALID_MSGID)));
    CHECK(!CFE_SB_IsValidMsgId(CFE_SB_ValueToMsgId(CFE_PLATFORM_SB_HIGHEST_VALID_MSGID + @{1|100}@)));
    CHECK(!CFE_SB_IsValidMsgId(CFE_SB_ValueToMsgId(0)));
    CHECK(!CFE_SB_IsValidMsgId(CFE_SB_INVALID_MSG_ID));
}
