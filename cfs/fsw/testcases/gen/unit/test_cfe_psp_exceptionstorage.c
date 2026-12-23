#include "psp/fsw/shared/src/cfe_psp_exceptionstorage.c"
#include "unit.h"

TEST(CFE_PSP_Exception_Reset__discards_what_was_not_read)
{
    psp_up();
    CFE_PSP_ReservedMemoryMap.ExceptionStoragePtr->NumWritten = @{7|12}@;
    CFE_PSP_ReservedMemoryMap.ExceptionStoragePtr->NumRead    = @{4|9}@;
    CHECK_INT(CFE_PSP_Exception_GetCount(), 3);
    CFE_PSP_Exception_Reset();
    CHECK_INT(CFE_PSP_Exception_GetCount(), 0);
    CHECK_INT(CFE_PSP_ReservedMemoryMap.ExceptionStoragePtr->NumWritten, @{7|12}@); /* numbers are not reused */
}

/* An exception that this thread had, with CODE to tell it apart. */
static uint32 had(int code)
{
    CFE_PSP_Exception_LogData_t *log = CFE_PSP_Exception_GetNextContextBuffer();
    CHECK(log != NULL);
    log->sys_task_id                 = pthread_self();
    log->context_size                = @{64|100}@;
    log->context_info.si.si_signo    = code;
    uint32 id                        = log->context_id;
    CFE_PSP_Exception_WriteComplete();
    return id;
}

TEST(CFE_PSP_Exception_GetBuffer__goes_round_the_entries)
{
    psp_up();
    CFE_PSP_Exception_LogData_t *all = CFE_PSP_ReservedMemoryMap.ExceptionStoragePtr->Entries;
    CHECK(CFE_PSP_Exception_GetBuffer(0) == &all[0]);
    CHECK(CFE_PSP_Exception_GetBuffer(@{3|2}@) == &all[@{3|2}@]);
    CHECK(CFE_PSP_Exception_GetBuffer(@{4|9}@) == &all[@{0|1}@]);
    CHECK(CFE_PSP_Exception_GetBuffer(UINT32_MAX) == &all[3]);
}

TEST(CFE_PSP_Exception_GetCount__is_what_was_not_read)
{
    psp_up();
    CHECK_INT(CFE_PSP_Exception_GetCount(), 0);
    had(1), had(2);
    CHECK_INT(CFE_PSP_Exception_GetCount(), 2);
    CHECK_INT(CFE_PSP_Exception_GetSummary(NULL, NULL, NULL, 0), CFE_PSP_SUCCESS);
    CHECK_INT(CFE_PSP_Exception_GetCount(), 1);
    CFE_PSP_ReservedMemoryMap.ExceptionStoragePtr->NumWritten = @{1|2}@; /* the numbers may wrap */
    CFE_PSP_ReservedMemoryMap.ExceptionStoragePtr->NumRead    = UINT32_MAX;
    CHECK_INT(CFE_PSP_Exception_GetCount(), @{2|3}@);
}

TEST(CFE_PSP_Exception_GetSummary__reads_the_oldest_once)
{
    int32     OS_TaskRegister_Impl(osal_id_t);
    uint32    id = 0, first, second;
    osal_id_t task = OS_ObjectIdFromInteger(7);
    char      why[40] = "zz";
    psp_up();
    CHECK_INT(CFE_PSP_Exception_GetSummary(&id, &task, why, sizeof why), CFE_PSP_NO_EXCEPTION_DATA);
    CHECK_STR(why, "zz");
    first = had(@{6|8 + 3}@), second = had(@{11|6}@);
    CHECK_INT(CFE_PSP_Exception_GetSummary(&id, &task, why, sizeof why), CFE_PSP_SUCCESS);
    CHECK_INT(id, first);
    CHECK_STR(why, "Caught Signal @{6|11}@");
    CHECK(!OS_ObjectIdDefined(task)); /* this thread is not a task */
    strcpy(why, "zz");
    CHECK_INT(CFE_PSP_Exception_GetSummary(&id, NULL, why, 0), CFE_PSP_SUCCESS);
    CHECK_INT(id, second);
    CHECK_STR(why, "zz"); /* no room at all */
    CHECK_INT(CFE_PSP_Exception_GetSummary(&id, &task, why, sizeof why), CFE_PSP_NO_EXCEPTION_DATA);
}

static volatile int ready;
static void failing_task(void)
{
    had(@{11|6}@);
    ready = 1;
    while (1)
        OS_TaskDelay(10);
}

TEST(CFE_PSP_Exception_GetSummary__tells_which_task_it_was)
{
    osal_id_t id, task;
    psp_up();
    CHECK_INT(OS_TaskCreate(&id, "@{BAD|WORSE}@", failing_task, OSAL_TASK_STACK_ALLOCATE, 32768, 50, 0), OS_SUCCESS);
    for (int i = 0; i < 2500 && !ready; i++)
        usleep(2000);
    CHECK_INT(CFE_PSP_Exception_GetSummary(NULL, &task, NULL, 40), CFE_PSP_SUCCESS);
    CHECK(OS_ObjectIdEqual(task, id));
}

TEST(CFE_PSP_Exception_CopyContext__copies_what_fits)
{
    unsigned char got[128];
    uint32        id;
    capture();
    psp_up();
    had(1);
    id = had(@{5|9}@);
    CFE_PSP_Exception_ContextDataEntry_t *kept = &CFE_PSP_Exception_GetBuffer(1)->context_info;
    memset(got, 0xEE, sizeof got);
    CHECK_INT(CFE_PSP_Exception_CopyContext(id, got, sizeof got), @{64|100}@);
    CHECK_INT(memcmp(got, kept, @{64|100}@), 0);
    CHECK_INT(got[@{64|100}@], 0xEE);
    memset(got, 0xEE, sizeof got);
    CHECK_INT(CFE_PSP_Exception_CopyContext(id, got, 20), 20); /* a small buffer gets the start */
    CHECK_INT(memcmp(got, kept, 20), 0);
    CHECK_INT(got[20], 0xEE);
    CHECK_HAS(captured_with("saved=20"), "total=@{64|100}@ bytes, saved=20");
}

TEST(CFE_PSP_Exception_CopyContext__needs_an_id_that_is_still_stored)
{
    char   got[128];
    uint32 id;
    psp_up();
    id = had(1);
    CHECK_INT(CFE_PSP_Exception_CopyContext(id, NULL, 128), CFE_PSP_INVALID_POINTER);
    CHECK_INT(CFE_PSP_Exception_CopyContext(@{0|12}@, got, 128), CFE_PSP_NO_EXCEPTION_DATA);
    CHECK_INT(CFE_PSP_Exception_CopyContext(id + @{1|4}@, got, 128), CFE_PSP_NO_EXCEPTION_DATA);
    CHECK_INT(CFE_PSP_Exception_CopyContext(id + 0x10000, got, 128), CFE_PSP_NO_EXCEPTION_DATA);
    CHECK_INT(CFE_PSP_Exception_CopyContext(UINT32_MAX, got, 128), CFE_PSP_NO_EXCEPTION_DATA);
    for (int i = 0; i < CFE_PSP_MAX_EXCEPTION_ENTRIES; i++)
    {
        CFE_PSP_Exception_GetSummary(NULL, NULL, NULL, 0);
        had(2);
    }
    CHECK_INT(CFE_PSP_Exception_CopyContext(id, got, 128), CFE_PSP_NO_EXCEPTION_DATA); /* written over since */
}
