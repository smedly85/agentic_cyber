#include "psp/fsw/modules/endian_api/cfe_psp_endian_common.c"
#include "unit.h"

static void check_report(uint8 seen, bool big, bool little, const char *name)
{
    capture();
    CFE_PSP_ReportEndian(seen);
    CHECK_INT(CFE_PSP_IsBigEndian(), big);
    CHECK_INT(CFE_PSP_IsLittleEndian(), little);
    CHECK_HAS(captured(), name);
}
TEST(CFE_PSP_ReportEndian__names_the_byte_order)
{
    check_report(CFE_PSP_@{BIG|LITTLE}@_INDICATOR, @{true, false|false, true}@, "@{BIG|LITTLE}@");
    check_report(CFE_PSP_@{LITTLE|BIG}@_INDICATOR, @{false, true|true, false}@, "@{LITTLE|BIG}@");
    check_report(@{0|0xFF}@, false, false, "UNDEFINED");
}
TEST(CFE_PSP_IsBigEndian__follows_the_check)
{
    CFE_PSP_ENDIAN_INDICATOR = CFE_PSP_BIG_INDICATOR;
    CHECK_INT(CFE_PSP_IsBigEndian(), true);
    CFE_PSP_ENDIAN_INDICATOR = @{0|CFE_PSP_LITTLE_INDICATOR}@;
    CHECK_INT(CFE_PSP_IsBigEndian(), false);
}
TEST(CFE_PSP_IsLittleEndian__follows_the_check)
{
    CFE_PSP_ENDIAN_INDICATOR = CFE_PSP_LITTLE_INDICATOR;
    CHECK_INT(CFE_PSP_IsLittleEndian(), true);
    CFE_PSP_ENDIAN_INDICATOR = @{0|CFE_PSP_BIG_INDICATOR}@;
    CHECK_INT(CFE_PSP_IsLittleEndian(), false);
}
TEST(endian_api_Init__finds_the_order_of_this_machine)
{
    const uint16 one = 1;
    capture();
    endian_api_Init(@{0|5}@);
    CHECK_INT(CFE_PSP_IsLittleEndian(), *(const char *)&one);
    CHECK_INT(CFE_PSP_IsBigEndian(), !*(const char *)&one);
}
