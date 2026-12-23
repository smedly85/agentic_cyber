#include "cfe/modules/config/fsw/src/cfe_config_eds_disabled.c"
#include "unit.h"

TEST(CFE_Config_EdsState__is_disabled_for_every_component)
{
    CHECK_STR(CFE_Config_EdsState("@{cfe|osal}@"), "disabled");
    CHECK_STR(CFE_Config_EdsState(NULL), "disabled");
}
