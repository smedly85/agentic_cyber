#include "osal/src/os/shared/src/osapi-network.c"
#include "unit.h"

TEST(OS_NetworkAPI_Init__succeeds_before_and_after_start_up)
{
    CHECK_INT(OS_NetworkAPI_Init(), OS_SUCCESS);
    osal_up();
    @{|CHECK_INT(OS_API_Init(), OS_SUCCESS);}@
    CHECK_INT(OS_NetworkAPI_Init(), OS_SUCCESS);
}
