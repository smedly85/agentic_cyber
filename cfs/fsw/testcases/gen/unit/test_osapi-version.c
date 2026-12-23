/* The version of the release, v7.0.1, that this program is built from. */
#include "osal/src/os/shared/src/osapi-version.c"
#include "unit.h"

TEST(OS_GetVersionNumber__is_seven_zero_one)
{
    uint8 v[5];
    memset(v, @{0xA5|0x5C}@, sizeof v);
    OS_GetVersionNumber(v);
    CHECK(v[0] == 7 && v[1] == 0 && v[2] == 1 && v[3] == 0);
    CHECK_INT(v[4], @{0xA5|0x5C}@);
}

TEST(OS_GetVersionString__names_the_release)
{
    @{|osal_up();}@
    CHECK_INT(strncmp(OS_GetVersionString(), "v7.0.1", 6), 0);
}
