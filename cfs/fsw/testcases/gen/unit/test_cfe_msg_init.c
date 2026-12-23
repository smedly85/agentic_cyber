#include "cfe/modules/msg/fsw/src/cfe_msg_init.c"
#include "unit.h"

TEST(CFE_MSG_Init__clears_the_message_and_fills_the_header)
{
    static const uint8 expected[] = { @{0x18|0x08}@, @{0x06|0x0A}@, 0xC0, 0, 0, @{23|33}@ }; /* 30 - 7, 40 - 7 */
    _Alignas(8) uint8  m[64];
    memset(m, 0xFF, sizeof m);
    CHECK_INT(CFE_MSG_Init((CFE_MSG_Message_t *)m, CFE_SB_ValueToMsgId(@{0x1806|0x080A}@), @{30|40}@), CFE_SUCCESS);
    CHECK(memcmp(m, expected, 6) == 0);
    for (int i = 6; i < 64; i++)
        CHECK_INT(m[i], i < @{30|40}@ ? 0 : 0xFF);
}
TEST(CFE_MSG_Init__may_leave_the_id_open)
{
    _Alignas(8) uint8 m[64];
    CHECK_INT(CFE_MSG_Init((CFE_MSG_Message_t *)m, CFE_SB_INVALID_MSG_ID, @{12|20}@), CFE_SUCCESS);
    CHECK_INT(m[0], 0);
    CHECK_INT(m[5], @{5|13}@);
    CHECK_INT(CFE_MSG_Init(NULL, CFE_SB_INVALID_MSG_ID, 12), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_Init((CFE_MSG_Message_t *)m, CFE_SB_ValueToMsgId(@{0x2000|0x7FFF}@), 12), CFE_MSG_BAD_ARGUMENT);
}
