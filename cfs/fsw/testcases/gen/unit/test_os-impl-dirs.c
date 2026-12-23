#include "osal/src/os/posix/src/os-impl-dirs.c"
#include "unit.h"

TEST(OS_Posix_DirAPI_Impl_Init__empties_the_table)
{
    memset(OS_impl_dir_table, @{0xA5|0x5C}@, sizeof OS_impl_dir_table);
    CHECK_INT(OS_Posix_DirAPI_Impl_Init(), OS_SUCCESS);
    CHECK_INT(sizeof OS_impl_dir_table / sizeof *OS_impl_dir_table, OS_MAX_NUM_OPEN_DIRS);
    CHECK_ZERO(OS_impl_dir_table);
}
