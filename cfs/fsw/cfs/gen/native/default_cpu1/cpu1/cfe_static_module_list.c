/* This file is auto-generated from CMake build system.  Do not manually edit! */
#include "target_config.h"
#include "target_objtab.h"

extern Target_ObjectTable_t CFE_CONFIG_ModuleEntry;
extern Target_ObjectTable_t CFE_ES_ModuleEntry;
extern Target_ObjectTable_t CFE_EVS_ModuleEntry;
extern Target_ObjectTable_t CFE_FS_ModuleEntry;
extern Target_ObjectTable_t CFE_SB_ModuleEntry;
extern Target_ObjectTable_t CFE_TBL_ModuleEntry;
extern Target_ObjectTable_t CFE_TIME_ModuleEntry;
extern Target_ObjectTable_t CFE_MSG_ModuleEntry;
extern Target_ObjectTable_t CFE_SBR_ModuleEntry;
extern Target_ObjectTable_t CFE_RESOURCEID_ModuleEntry;


CFE_ConfigName_t CFE_CORE_MODULE_LIST[] = {
{ "core_api" },
{ "config" },
{ "es" },
{ "evs" },
{ "fs" },
{ "sb" },
{ "tbl" },
{ "time" },
{ "osal" },
{ "psp" },
{ "msg" },
{ "sbr" },
{ "resourceid" },
{ NULL } /* End of list */
};
CFE_ConfigName_t CFE_STATIC_APP_LIST[] = {
{ "ci_lab" },
{ "to_lab" },
{ "sch_lab" },
{ NULL } /* End of list */
};
const Target_ObjectTable_t * const CFE_CORE_MODULE_OBJTAB[] = {
&CFE_CONFIG_ModuleEntry,
&CFE_ES_ModuleEntry,
&CFE_EVS_ModuleEntry,
&CFE_FS_ModuleEntry,
&CFE_SB_ModuleEntry,
&CFE_TBL_ModuleEntry,
&CFE_TIME_ModuleEntry,
&CFE_MSG_ModuleEntry,
&CFE_SBR_ModuleEntry,
&CFE_RESOURCEID_ModuleEntry,
NULL /* End of list */
};


/* End of file */

