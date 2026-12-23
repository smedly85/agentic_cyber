/* unit.h plus the Executive Services state that CFE_ES_Main sets up before anything else. */
#ifndef FSW_UNIT_ES_H
#define FSW_UNIT_ES_H

#include "unit.h"
#include "cfe/modules/es/fsw/src/cfe_es_module_all.h"

/* OSAL, PSP and ES as after a power-on reset, before the core applications start. */
static void es_up(void)
{
    psp_up();
    memset(&CFE_ES_Global, 0, sizeof CFE_ES_Global);
    CFE_ES_Global.SystemState = CFE_ES_SystemState_EARLY_INIT;
    CHECK_INT(OS_MutSemCreate(&CFE_ES_Global.SharedDataMutex, "ES_DATA_MUTEX", 0), OS_SUCCESS);
    CFE_ES_SetupResetVariables(CFE_PSP_RST_TYPE_POWERON, CFE_PSP_RST_SUBTYPE_POWER_CYCLE, 1);
    CFE_ES_Global.LastAppId = CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE);
    CFE_ES_Global.LastLibId = CFE_ResourceId_FromInteger(CFE_ES_LIBID_BASE);
    CFE_ES_Global.LastCounterId = CFE_ResourceId_FromInteger(CFE_ES_COUNTID_BASE);
    CFE_ES_Global.LastMemPoolId = CFE_ResourceId_FromInteger(CFE_ES_POOLID_BASE);
}

/* ES with its configuration (which holds the block sizes of memory pools) and critical data store. */
static void cds_up(void)
{
    int32 CFE_Config_Init(void);
    es_up();
    CHECK_INT(CFE_Config_Init(), CFE_SUCCESS);
    CHECK_INT(CFE_ES_CDS_EarlyInit(), CFE_SUCCESS);
}

/* A test file that defines UNIT_STORE replaces the PSP's access to the critical data store with one
   that works the same but refuses whatever reaches past store_limit, as a failing memory would. */
#ifdef UNIT_STORE
#include "cfe_psp_memory.h"
static uint64 store_limit = UINT32_MAX;
static int32 store_access(void *to, const void *from, uint64 end, uint32 size)
{
    if (to == NULL || from == NULL || end > store_limit || end > CFE_PSP_ReservedMemoryMap.CDSMemory.BlockSize)
        return CFE_PSP_ERROR;
    memcpy(to, from, size);
    return CFE_PSP_SUCCESS;
}
int32 CFE_PSP_WriteToCDS(const void *from, uint32 offset, uint32 size)
{
    return store_access((char *)CFE_PSP_ReservedMemoryMap.CDSMemory.BlockPtr + offset, from, (uint64)offset + size, size);
}
int32 CFE_PSP_ReadFromCDS(void *to, uint32 offset, uint32 size)
{
    return store_access(to, (char *)CFE_PSP_ReservedMemoryMap.CDSMemory.BlockPtr + offset, (uint64)offset + size, size);
}
#endif

/* The system log written so far. */
static char *syslog_text(void)
{
    static char text[CFE_PLATFORM_ES_SYSTEM_LOG_SIZE + 1];
    memcpy(text, CFE_ES_Global.ResetDataPtr->SystemLog, CFE_ES_Global.ResetDataPtr->SystemLogEndIdx);
    text[CFE_ES_Global.ResetDataPtr->SystemLogEndIdx] = 0;
    return text;
}

/* An application record in STATE, in the table slot INDEX. */
static CFE_ES_AppRecord_t *app_in(uint32 index, uint32 state)
{
    CFE_ES_AppRecord_t *app = &CFE_ES_Global.AppTable[index];
    CFE_ES_AppRecordSetUsed(app, CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + index));
    app->AppState = state;
    return app;
}

static int occurrences(const char *text, const char *part)
{
    int n = 0;
    while ((text = strstr(text, part)))
        n++, text++;
    return n;
}
static void unit_check_unlocked(osal_id_t id, void *arg)
{
    char name[OS_MAX_API_NAME] = "?";
    (void)arg;
    if (OS_IdentifyObject(id) == OS_OBJECT_TYPE_OS_MUTEX && OS_MutSemGive(id) == OS_SUCCESS)
    {
        OS_GetResourceName(id, name, sizeof name);
        UNIT_FAIL("the lock %s was left taken", name);
    }
}
/* After every test: no lock is left taken, and none was given back without being taken. */
static void es_after(void)
{
    if (!OS_ObjectIdDefined(CFE_ES_Global.SharedDataMutex) || CFE_ES_Global.ResetDataPtr == NULL)
        return;
    CHECK_INT(occurrences(syslog_text(), "Mutex Give Err"), occurrences(syslog_text(), "Mutex Take Err"));
    OS_ForEachObject(OS_OBJECT_CREATOR_ANY, unit_check_unlocked, NULL);
}

__attribute__((constructor)) static void unit_use_es(void) { unit_after = es_after; (void)es_up; (void)cds_up; (void)syslog_text; (void)app_in; }

#endif
