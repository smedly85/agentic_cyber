#include "psp/fsw/modules/ram_notimpl/cfe_psp_ram_notimpl.c"
#include "unit.h"

TEST(ram_notimpl_Init__says_that_access_is_not_implemented)
{
    capture();
    ram_notimpl_Init(@{1|2}@);
    CHECK_HAS(captured(), "Physical RAM access not implemented");
}
