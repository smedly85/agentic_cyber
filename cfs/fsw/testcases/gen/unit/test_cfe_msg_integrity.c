#include "cfe/modules/msg/fsw/src/cfe_msg_integrity.c"
#include "core.h"

TEST(CFE_MSG_OriginationAction__stamps_telemetry_and_signs_commands)
{
    CFE_MSG_CommandHeader_t   cmd;
    CFE_MSG_TelemetryHeader_t tlm;
    CFE_TIME_SysTime_t        before, stamp, after;
    bool                      ok = false, valid = false;
    core_up();
    memset(&cmd, 0, sizeof cmd), memset(&tlm, 0, sizeof tlm);
    CFE_MSG_Init(CFE_MSG_PTR(cmd), CFE_SB_ValueToMsgId(@{0x1888|0x1901}@), sizeof cmd);
    CFE_MSG_Init(CFE_MSG_PTR(tlm), CFE_SB_ValueToMsgId(@{0x0888|0x0901}@), sizeof tlm);
    cmd.Sec.FunctionCode = @{3|9}@, cmd.Sec.Checksum = 0x5A;
    before = CFE_TIME_GetTime();
    CHECK_INT(CFE_MSG_OriginationAction(CFE_MSG_PTR(tlm), sizeof tlm, &ok), CFE_SUCCESS);
    after = CFE_TIME_GetTime();
    CHECK(ok);
    CHECK_INT(CFE_MSG_GetMsgTime(CFE_MSG_PTR(tlm), &stamp), CFE_SUCCESS);
    before.Subseconds &= 0xFFFF0000;
    CHECK(CFE_TIME_Compare(stamp, before) != CFE_TIME_A_LT_B && CFE_TIME_Compare(stamp, after) != CFE_TIME_A_GT_B);
    ok = false;
    CHECK_INT(CFE_MSG_OriginationAction(CFE_MSG_PTR(cmd), sizeof cmd, &ok), CFE_SUCCESS);
    CHECK(ok);
    CHECK_INT(CFE_MSG_ValidateChecksum(CFE_MSG_PTR(cmd), &valid), CFE_SUCCESS);
    CHECK(valid);
    CHECK_INT(cmd.Sec.FunctionCode, @{3|9}@);
    CHECK_INT(CFE_MSG_OriginationAction(NULL, 8, &ok), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_OriginationAction(CFE_MSG_PTR(cmd), 8, NULL), CFE_MSG_BAD_ARGUMENT);
}

TEST(CFE_MSG_VerificationAction__accepts_every_message)
{
    CFE_MSG_CommandHeader_t cmd, same;
    bool                    ok = false;
    memset(&cmd, @{0xA5|0x5C}@, sizeof cmd); /* its checksum is wrong, which is left to the receiver */
    same = cmd;
    CHECK_INT(CFE_MSG_VerificationAction(CFE_MSG_PTR(cmd), sizeof cmd, &ok), CFE_SUCCESS);
    CHECK(ok);
    CHECK_INT(memcmp(&cmd, &same, sizeof cmd), 0);
    CHECK_INT(CFE_MSG_VerificationAction(NULL, 8, &ok), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_VerificationAction(CFE_MSG_PTR(cmd), 8, NULL), CFE_MSG_BAD_ARGUMENT);
}
