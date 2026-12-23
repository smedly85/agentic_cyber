/* The time of a telemetry packet: four bytes of seconds and two of subseconds, from byte 6. */
#include "cfe/modules/msg/fsw/src/cfe_msg_sechdr_time.c"
#include "unit.h"

union packet { CFE_MSG_Message_t msg; unsigned char byte[24]; };

TEST(CFE_MSG_SetMsgTime__is_for_telemetry_with_a_secondary_header)
{
    static const unsigned char want[] = { @{0x01, 0x02, 0x03, 0x04, 0xAB, 0xCD|0xF0, 0xE0, 0xD0, 0xC0, 0x80, 0x01}@ };
    CFE_TIME_SysTime_t         t      = { .Seconds = @{0x01020304|0xF0E0D0C0}@, .Subseconds = @{0xABCDEF01|0x8001FFFF}@ };
    union packet               m      = { .byte = { 0x08, 6, 0xC0, 0, 0, 9, [12] = 0x77 } };
    CHECK_INT(CFE_MSG_SetMsgTime(&m.msg, t), CFE_SUCCESS);
    CHECK_INT(memcmp(m.byte + 6, want, 6), 0);
    CHECK_INT(m.byte[12], 0x77);
    CHECK_INT(CFE_MSG_SetMsgTime(NULL, t), CFE_MSG_BAD_ARGUMENT);
    static const unsigned char others[] = { 0x18, 0x00, 0x28 }; /* a command; no secondary header; another version */
    for (int i = 0; i < 3; i++)
    {
        m.byte[0] = others[i];
        memset(m.byte + 6, 0x11, 6);
        CHECK_INT(CFE_MSG_SetMsgTime(&m.msg, t), CFE_MSG_WRONG_MSG_TYPE);
        CHECK_INT(m.byte[6], 0x11);
    }
}

TEST(CFE_MSG_GetMsgTime__is_for_telemetry_with_a_secondary_header)
{
    CFE_TIME_SysTime_t t;
    union packet       m = { .byte = { 0x08, 6, 0xC0, 0, 0, 9, @{0x01, 0x02, 0x03, 0x04, 0xAB, 0xCD|0xF0, 0xE0, 0xD0, 0xC0, 0x80, 0x01}@, 0x77 } };
    CHECK_INT(CFE_MSG_GetMsgTime(&m.msg, &t), CFE_SUCCESS);
    CHECK_INT(t.Seconds, @{0x01020304|0xF0E0D0C0}@);
    CHECK_INT(t.Subseconds, @{0xABCD0000|0x80010000}@);
    CHECK_INT(CFE_MSG_GetMsgTime(NULL, &t), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_GetMsgTime(&m.msg, NULL), CFE_MSG_BAD_ARGUMENT);
    static const unsigned char others[] = { 0x18, 0x00, 0x28 };
    for (int i = 0; i < 3; i++)
    {
        m.byte[0] = others[i];
        memset(&t, 0x11, sizeof t);
        CHECK_INT(CFE_MSG_GetMsgTime(&m.msg, &t), CFE_MSG_WRONG_MSG_TYPE);
        CHECK_ZERO(t);
    }
}
