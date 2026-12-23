#include "osal/src/os/posix/src/os-impl-loader.c"
#include "unit.h"

TEST(OS_Posix_ModuleAPI_Impl_Init__empties_the_table)
{
    memset(OS_impl_module_table, @{0xA5|0x5C}@, sizeof OS_impl_module_table);
    CHECK_INT(OS_Posix_ModuleAPI_Impl_Init(), OS_SUCCESS);
    CHECK_INT(sizeof OS_impl_module_table / sizeof *OS_impl_module_table, OS_MAX_MODULES);
    CHECK_ZERO(OS_impl_module_table);
}
