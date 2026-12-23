/* Command-line access for the application (osal/src/bsp/shared). */
#include "osal/src/bsp/shared/src/osapi-bsp.c"
#include "unit.h"

TEST(OS_BSP_GetArgC__is_the_argument_count_main_saved)
{
    OS_BSP_Global.ArgC = 7;
    CHECK_INT(OS_BSP_GetArgC(), 7);
    OS_BSP_Global.ArgC = 1;
    CHECK_INT(OS_BSP_GetArgC(), 1);
}

TEST(OS_BSP_GetArgV__is_the_argument_list_main_saved)
{
    char *argv[] = { "core", "-C", "3", NULL };
    OS_BSP_Global.ArgV = argv;
    CHECK(OS_BSP_GetArgV() == argv);
    CHECK_STR(OS_BSP_GetArgV()[2], "3");
}
