#include "psp/fsw/modules/port_notimpl/cfe_psp_port_notimpl.c"
#include "unit.h"

TEST(port_notimpl_Init__says_that_access_is_not_implemented)
{
    capture();
    port_notimpl_Init(@{1|2}@);
    CHECK_HAS(captured(), "I/O Port access not implemented");
}
