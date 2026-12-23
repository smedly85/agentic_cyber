#include "cfe/modules/sb/fsw/src/cfe_sb_util.c"
#include "core.h"

TEST(CFE_SB_MessageStringGet__copies_a_field_that_may_have_no_end)
{
    char got[8];
    CHECK_INT(CFE_SB_MessageStringGet(got, "@{abcdef|wxyz12}@", "std", sizeof got, @{4|3}@), @{4|3}@);
    CHECK_STR(got, "@{abcd|wxy}@");
    CHECK_INT(CFE_SB_MessageStringGet(got, "@{ab|x}@", "std", sizeof got, 20), @{2|1}@);
    CHECK_STR(got, "@{ab|x}@");
    CHECK_INT(CFE_SB_MessageStringGet(got, "@{abcdefghij|0123456789}@", NULL, sizeof got, 10), 7);
    CHECK_STR(got, "@{abcdefg|0123456}@");
}
TEST(CFE_SB_MessageStringGet__uses_the_default_for_an_empty_field)
{
    char got[8];
    CHECK_INT(CFE_SB_MessageStringGet(got, "", "@{std|usual}@", sizeof got, 5), @{3|5}@);
    CHECK_STR(got, "@{std|usual}@");
    CHECK_INT(CFE_SB_MessageStringGet(got, "x", "@{std|usual}@", sizeof got, 0), @{3|5}@);
    CHECK_INT(CFE_SB_MessageStringGet(got, "", NULL, sizeof got, 5), 0);
    CHECK_STR(got, "");
    CHECK_INT(CFE_SB_MessageStringGet(@{NULL, "x", "y", 8|got, "x", "y", 0}@, 1), CFE_SB_BAD_ARGUMENT);
}
TEST(CFE_SB_MessageStringSet__fills_the_rest_with_zeros)
{
    char got[9];
    memset(got, 'x', sizeof got);
    CHECK_INT(CFE_SB_MessageStringSet(got, "@{abc|vwxyz}@", 8, 20), @{3|5}@);
    CHECK_INT(memcmp(got, "@{abc\0\0\0\0\0x|vwxyz\0\0\0x}@", 9), 0);
    CHECK_INT(CFE_SB_MessageStringSet(got, "@{0123456789|abcdefghij}@", 8, 10), 8); /* full, without an end */
    CHECK_INT(memcmp(got, "@{01234567x|abcdefghx}@", 9), 0);
    CHECK_INT(CFE_SB_MessageStringSet(got, "@{0123456789|abcdefghij}@", 8, 2), 2);
    CHECK_STR(got, "@{01|ab}@");
    CHECK_INT(CFE_SB_MessageStringSet(@{NULL, "x"|got, NULL}@, 8, 2), CFE_SB_BAD_ARGUMENT);
}
TEST(CFE_SB_TimeStampMsg__puts_in_the_present_time)
{
    CFE_MSG_TelemetryHeader_t m;
    CFE_TIME_SysTime_t        time;
    core_up();
    CFE_MSG_Init(CFE_MSG_PTR(m), CFE_SB_ValueToMsgId(@{0x0801|0x08A5}@), sizeof m);
    CFE_SB_TimeStampMsg(CFE_MSG_PTR(m));
    CFE_MSG_GetMsgTime(CFE_MSG_PTR(m), &time);
    CHECK(time.Seconds > 0 && CFE_TIME_GetTime().Seconds - time.Seconds <= 5);
}
