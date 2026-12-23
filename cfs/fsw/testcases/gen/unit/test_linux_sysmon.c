#include "psp/fsw/modules/linux_sysmon/linux_sysmon.c"
#include "unit.h"

TEST(linux_sysmon_Init__starts_with_a_clean_state)
{
    memset(&linux_sysmon_global, @{0xA5|0x5C}@, sizeof linux_sysmon_global);
    linux_sysmon_Init(@{0x1100007|0x1200003}@);
    CHECK_INT(linux_sysmon_global.local_module_id, @{0x1100007|0x1200003}@);
    CHECK_ZERO(linux_sysmon_global.cpu_load);
}
