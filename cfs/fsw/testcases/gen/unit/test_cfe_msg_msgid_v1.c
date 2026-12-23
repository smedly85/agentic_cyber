#include "cfe/modules/msg/fsw/src/cfe_msg_msgid_v1.c"
#include "unit.h"

TEST(CFE_MSG_SetMsgId__sets_the_first_two_bytes)
{
    CFE_MSG_Message_t m;
    memset(&m, 0x55, sizeof m);
    CHECK_INT(CFE_MSG_SetMsgId(&m, CFE_SB_ValueToMsgId(@{0x1806|0x0A7F}@)), CFE_SUCCESS);
    CHECK_INT(m.CCSDS.Pri.StreamId[0], @{0x18|0x0A}@);
    CHECK_INT(m.CCSDS.Pri.StreamId[1], @{0x06|0x7F}@);
    CHECK_INT(m.CCSDS.Pri.Sequence[0], 0x55);
    CHECK_INT(CFE_MSG_SetMsgId(&m, CFE_SB_ValueToMsgId(0x1FFF)), CFE_SUCCESS); /* the highest */
    CHECK_INT(CFE_MSG_SetMsgId(&m, CFE_SB_ValueToMsgId(@{0x2000|0x12345}@)), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_SetMsgId(&m, CFE_SB_INVALID_MSG_ID), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_SetMsgId(NULL, CFE_SB_ValueToMsgId(0x1806)), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(m.CCSDS.Pri.StreamId[0], 0x1F);
}

TEST(CFE_MSG_GetMsgId__is_the_first_two_bytes)
{
    union { CFE_MSG_Message_t msg; unsigned char byte[16]; } m = { .byte = { @{0x18, 0x06|0x08, 0xFF}@, 0xFF, 0xFF } };
    CFE_SB_MsgId_t id = CFE_SB_ValueToMsgId(0);
    CHECK_INT(CFE_MSG_GetMsgId(&m.msg, &id), CFE_SUCCESS);
    CHECK_INT(CFE_SB_MsgIdToValue(id), @{0x1806|0x08FF}@);
    CHECK_INT(CFE_MSG_GetMsgId(NULL, &id), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_GetMsgId(&m.msg, NULL), CFE_MSG_BAD_ARGUMENT);
}
