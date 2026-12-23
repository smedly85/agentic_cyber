#include "cfe/modules/config/fsw/src/cfe_config_lookup.c"
#include "unit.h"

TEST(CFE_Config_LocateConfigRecordByID__finds_the_entry)
{
    CHECK(CFE_Config_LocateConfigRecordByID(CFE_CONFIGID_C(CFE_ResourceId_FromInteger(CFE_CONFIGID_BASE + @{0|3}@))) == &CFE_Config_Global.Table[@{0|3}@]);
    CHECK(CFE_Config_LocateConfigRecordByID(CFE_CONFIGID_C(CFE_ResourceId_FromInteger(CFE_CONFIGID_BASE + CFE_ConfigIdOffset_MAX - 1))) == &CFE_Config_Global.Table[CFE_ConfigIdOffset_MAX - 1]);
    CHECK(CFE_Config_LocateConfigRecordByID(CFE_CONFIGID_C(CFE_ResourceId_FromInteger(CFE_CONFIGID_BASE + CFE_ConfigIdOffset_MAX + @{0|7}@))) == NULL);
    CHECK(CFE_Config_LocateConfigRecordByID(CFE_CONFIGID_UNDEFINED) == NULL);
}
