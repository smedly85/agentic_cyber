/* The function code: the low seven bits of byte 6 of a command. */
#include "cfe/modules/msg/fsw/src/cfe_msg_sechdr_fc.c"
#include "unit.h"

union packet { CFE_MSG_Message_t msg; unsigned char byte[16]; };

TEST(CFE_MSG_SetFcnCode__is_for_commands_with_a_secondary_header)
{
    union packet cmd = { .byte = { 0x18, 6, 0xC0, 0, 0, 1, 0, 0x77 } }, tlm = { .byte = { 0x08, 6, 0xC0, 0, 0, 1, 5 } };
    CHECK_INT(CFE_MSG_SetFcnCode(&cmd.msg, @{1|0x7F}@), CFE_SUCCESS);
    CHECK_INT(cmd.byte[6], @{1|0x7F}@);
    CHECK_INT(cmd.byte[7], 0x77);
    CHECK_INT(CFE_MSG_SetFcnCode(&cmd.msg, @{0x80|0xFFFF}@), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_SetFcnCode(NULL, 1), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_SetFcnCode(&tlm.msg, 1), CFE_MSG_WRONG_MSG_TYPE);
    cmd.byte[0] = @{0x10|0x38}@; /* @{no secondary header|another version}@ */
    CHECK_INT(CFE_MSG_SetFcnCode(&cmd.msg, 1), CFE_MSG_WRONG_MSG_TYPE);
    CHECK_INT(cmd.byte[6], @{1|0x7F}@);
    CHECK_INT(tlm.byte[6], 5);
}

TEST(CFE_MSG_GetFcnCode__is_for_commands_with_a_secondary_header)
{
    CFE_MSG_FcnCode_t code = 99;
    union packet      m    = { .byte = { 0x18, 6, 0xC0, 0, 0, 1, @{0x85|0x7F}@, 0x77 } };
    CHECK_INT(CFE_MSG_GetFcnCode(&m.msg, &code), CFE_SUCCESS);
    CHECK_INT(code, @{5|0x7F}@); /* the top bit is not part of it */
    CHECK_INT(CFE_MSG_GetFcnCode(NULL, &code), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_GetFcnCode(&m.msg, NULL), CFE_MSG_BAD_ARGUMENT);
    static const unsigned char others[] = { 0x08, 0x10, 0x38 }; /* telemetry; no secondary header; another version */
    for (int i = 0; i < 3; i++)
    {
        m.byte[0] = others[i], code = 99;
        CHECK_INT(CFE_MSG_GetFcnCode(&m.msg, &code), CFE_MSG_WRONG_MSG_TYPE);
        CHECK_INT(code, 0);
    }
}
