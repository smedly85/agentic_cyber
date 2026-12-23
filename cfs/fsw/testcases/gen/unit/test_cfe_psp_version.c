/* The version of the release, v7.0.1, that this program is built from. */
#include "psp/fsw/shared/src/cfe_psp_version.c"
#include "unit.h"

TEST(CFE_PSP_GetVersionNumber__is_seven_zero_one)
{
    uint8 v[5];
    memset(v, @{0xA5|0x5C}@, sizeof v);
    CFE_PSP_GetVersionNumber(v);
    CHECK(v[0] == 7 && v[1] == 0 && v[2] == 1 && v[3] == 0);
    CHECK_INT(v[4], @{0xA5|0x5C}@);
}

TEST(CFE_PSP_GetVersionString__names_the_release)
{
    @{|osal_up();}@
    CHECK_INT(strncmp(CFE_PSP_GetVersionString(), "v7.0.1", 6), 0);
}
