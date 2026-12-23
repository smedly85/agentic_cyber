#include "cfe/modules/tbl/fsw/src/cfe_tbl_internal.c"
#define UNIT_STORE
#include "tbl.h"
#include "cfe_config.h"
#include "cfe_psp_memory.h"

static CFE_TBL_CritRegRec_t *early(int32 expected)
{
    CHECK_INT(CFE_TBL_EarlyInit(), expected);
    return CFE_TBL_Global.CritReg;
}

TEST(CFE_TBL_AllocateTableLoadBuffer__gives_a_clear_buffer)
{
    static _Alignas(16) char memory[@{10000|20000}@];
    CFE_TBL_LoadBuff_t       b = { 0 };
    cds_up();
    memset(memory, 0xFF, sizeof memory);
    CHECK_INT(CFE_ES_PoolCreate(&CFE_TBL_Global.Buf.PoolHdl, memory, sizeof memory), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_AllocateTableLoadBuffer(&b, @{5000|3000}@), CFE_SUCCESS);
    CHECK((char *)b.BufferPtr >= memory && (char *)b.BufferPtr + @{5000|3000}@ <= memory + sizeof memory);
    CHECK_INT(b.AllocationSize, @{5000|3000}@);
    CHECK_INT(((char *)b.BufferPtr)[@{4999|2999}@], 0);
    CFE_TBL_LoadBuff_t was = b;
    CHECK_INT(CFE_TBL_AllocateTableLoadBuffer(&b, @{30000|60000}@), CFE_ES_ERR_MEM_BLOCK_SIZE);
    CHECK_HAS(syslog_text(), "Buf Alloc GetPool fail");
    CHECK(memcmp(&b, &was, sizeof b) == 0);
}

TEST(CFE_TBL_EarlyInit__prepares_registry_buffers_and_locks)
{
    osal_id_t id;
    cds_up();
    memset(&CFE_TBL_Global, @{0xFF|0x5A}@, sizeof CFE_TBL_Global);
    CFE_TBL_CritRegRec_t *critical = early(CFE_SUCCESS);
    for (int i = 0; i < CFE_PLATFORM_TBL_MAX_NUM_TABLES; i++)
        CHECK(!CFE_TBL_RegRecIsUsed(&CFE_TBL_Global.Registry[i]));
    for (int i = 0; i < CFE_PLATFORM_TBL_MAX_NUM_HANDLES; i++)
        CHECK(!CFE_TBL_AccDescIsUsed(&CFE_TBL_Global.Handles[i]));
    for (int i = 0; i < CFE_PLATFORM_TBL_MAX_SIMULTANEOUS_LOADS; i++)
    {
        CHECK_INT(CFE_TBL_Global.LoadBuffs[i].AllocationSize, 16384);
        CHECK_INT(((char *)CFE_TBL_Global.LoadBuffs[i].BufferPtr)[@{0|16383}@], 0);
    }
    CHECK_INT(OS_MutSemGetIdByName(&id, "TBL_@{REG|WRK}@_MUT"), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(id, CFE_TBL_Global.@{RegistryMutex|WorkBufMutex}@));
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(critical[@{0|31}@].CDSHandle));
    CHECK_INT(critical[0].Name[0], 0);
    CHECK(CFE_ES_LocateCDSBlockRecordByID(CFE_TBL_Global.CritRegHandle)->Table); /* no application may delete it */
    early(CFE_STATUS_EXTERNAL_RESOURCE_FAIL); /* its locks exist */
}

TEST(CFE_TBL_EarlyInit__needs_its_second_lock_too)
{
    osal_id_t id;
    cds_up();
    CHECK_INT(OS_MutSemCreate(&id, "TBL_WRK_MUT", @{0|1}@), OS_SUCCESS);
    early(CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
}

static void again(void) /* as after a processor reset: the critical data store is still there */
{
    OS_MutSemDelete(CFE_TBL_Global.RegistryMutex);
    OS_MutSemDelete(CFE_TBL_Global.WorkBufMutex);
}

TEST(CFE_TBL_EarlyInit__recovers_the_critical_tables)
{
    cds_up();
    CFE_TBL_CritRegRec_t *critical = early(CFE_SUCCESS);
    strcpy(critical[@{2|30}@].Name, "APP.@{limits|gains}@");
    CHECK_INT(CFE_ES_CopyToCDS(CFE_TBL_Global.CritRegHandle, critical), CFE_SUCCESS);
    again();
    critical = early(CFE_SUCCESS);
    CHECK_STR(critical[@{2|30}@].Name, "APP.@{limits|gains}@");
}

TEST(CFE_TBL_EarlyInit__goes_on_when_they_are_damaged)
{
    cds_up();
    early(CFE_SUCCESS);
    size_t at = CFE_ES_LocateCDSBlockRecordByID(CFE_TBL_Global.CritRegHandle)->BlockOffset;
    CHECK_INT(CFE_PSP_WriteToCDS("@{x|yz}@", at + @{50|500}@, @{1|2}@), CFE_PSP_SUCCESS);
    again();
    early(CFE_SUCCESS);
    CHECK_HAS(syslog_text(), "Failed to recover Critical Table Registry");
}

TEST(CFE_TBL_EarlyInit__goes_on_without_a_critical_data_store)
{
    cds_up();
    CFE_ES_Global.CDSVars.Pool.PoolMaxOffset = CFE_ES_Global.CDSVars.Pool.TailPosition + @{10|100}@; /* full */
    early(CFE_SUCCESS);
    CHECK_HAS(syslog_text(), "Failed to create Critical Table Registry");
}

TEST(CFE_TBL_EarlyInit__needs_a_memory_pool)
{
    cds_up();
    CFE_ES_Global.LastMemPoolId = @{CFE_RESOURCEID_UNDEFINED|CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE)}@;
    early(CFE_ES_NO_RESOURCE_IDS_AVAILABLE);
}

TEST(CFE_TBL_EarlyInit__needs_room_for_its_buffers)
{
    static const size_t                  sizes[] = { @{100|8000}@ };
    static const CFE_Config_ArrayValue_t small   = { 1, sizes };
    cds_up();
    CFE_Config_SetArrayValue(CFE_CONFIGID_PLATFORM_ES_MEM_BLOCK_SIZE, &small);
    early(CFE_ES_ERR_MEM_BLOCK_SIZE);
}

TEST(CFE_TBL_EarlyInit__goes_on_when_the_critical_tables_cannot_be_saved)
{
    cds_up();
    store_limit = CDS_POOL_OFFSET + @{100|200}@;
    early(CFE_SUCCESS);
    CHECK_HAS(syslog_text(), "Failed to save Critical Table Registry");
}

TEST(CFE_TBL_LockRegistry__takes_the_lock)
{
    tables_up();
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_LockRegistry(), CFE_SUCCESS); CHECK_INT(CFE_TBL_UnlockRegistry(), CFE_SUCCESS));
    REGISTRY = @{OS_OBJECT_ID_UNDEFINED|OS_ObjectIdFromInteger(5)}@;
    CHECK_INT(CFE_TBL_LockRegistry(), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
}
TEST(CFE_TBL_UnlockRegistry__gives_it_back)
{
    tables_up();
    CHECK_INT(CFE_TBL_LockRegistry(), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_UnlockRegistry(), CFE_SUCCESS);
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_LockRegistry(), CFE_SUCCESS); CHECK_INT(CFE_TBL_UnlockRegistry(), CFE_SUCCESS));
    REGISTRY = @{OS_OBJECT_ID_UNDEFINED|OS_ObjectIdFromInteger(5)}@;
    CHECK_INT(CFE_TBL_UnlockRegistry(), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
}

TEST(CFE_TBL_AcquireGlobalLoadBuff__gives_each_of_the_four)
{
    CFE_TBL_LoadBuff_t *b[4];
    CFE_TBL_RegId_t     id = CFE_TBL_REGID_C(CFE_ResourceId_FromInteger(CFE_TBL_REGID_BASE + @{5|6}@));
    tables_up();
    CHECK_WAITS(CFE_TBL_Global.WorkBufMutex, b[0] = CFE_TBL_AcquireGlobalLoadBuff(id));
    for (int i = 0; i < 4; i++)
    {
        if (i)
            b[i] = CFE_TBL_AcquireGlobalLoadBuff(id);
        CHECK(b[i] >= CFE_TBL_Global.LoadBuffs && b[i] < CFE_TBL_Global.LoadBuffs + 4);
        CHECK(CFE_TBL_LoadBuffIsUsed(b[i]) && CFE_TBL_REGID_EQ(b[i]->OwnerRegId, id) && b[i]->AllocationSize == 16384);
        for (int j = 0; j < i; j++)
            CHECK(b[i] != b[j]);
    }
    CHECK(CFE_TBL_AcquireGlobalLoadBuff(id) == NULL);
    CFE_TBL_LoadBuffSetFree(b[@{1|2}@]);
    CHECK(CFE_TBL_AcquireGlobalLoadBuff(id) == b[@{1|2}@]);
}
TEST(CFE_TBL_AcquireGlobalLoadBuff__tells_of_a_broken_lock)
{
    tables_up();
    CFE_TBL_Global.WorkBufMutex = @{OS_OBJECT_ID_UNDEFINED|OS_ObjectIdFromInteger(5)}@;
    CHECK(CFE_TBL_AcquireGlobalLoadBuff(CFE_TBL_REGID_UNDEFINED) != NULL);
    CHECK_HAS(syslog_text(), "Internal error taking WorkBuf Mutex (Status=");
}
TEST(CFE_TBL_CheckValidationRequest__takes_the_request)
{
    CFE_TBL_ValidationResultId_t id = CFE_TBL_VALRESULTID_UNDEFINED, was;
    CHECK(CFE_TBL_CheckValidationRequest(&id) == NULL);
    was = id = CFE_TBL_VALRESULTID_C(CFE_ResourceId_FromInteger(CFE_TBL_VALRESULTID_BASE + @{3|4}@));
    CHECK(CFE_TBL_CheckValidationRequest(&id) == NULL); /* the block is free */
    CHECK(!CFE_TBL_VALRESULTID_IS_VALID(id));
    id = was;
    CFE_TBL_ValidationResultSetUsed(&CFE_TBL_Global.ValidationResults[@{3|4}@], CFE_RESOURCEID_UNWRAP(was));
    CHECK(CFE_TBL_CheckValidationRequest(&id) == &CFE_TBL_Global.ValidationResults[@{3|4}@]);
    CHECK(!CFE_TBL_VALRESULTID_IS_VALID(id));
}

TEST(CFE_TBL_CleanUpApp__takes_away_all_that_it_had)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), s = table("S", 8, CFE_TBL_OPT_DBL_BUFFER), d = dump_only("D", 8, 1);
    be(OTHER_APP);
    CFE_TBL_Handle_t theirs = table("X", 8, CFE_TBL_OPT_DEFAULT);
    CFE_TBL_Handle_t also   = shared("UNIT.S"), mine = 0;
    CHECK_INT(CFE_TBL_Share(&mine, "OTHER.X"), CFE_SUCCESS);
    CFE_TBL_RegistryRec_t *rt = record(h), *rs = record(s), *rx = record(theirs);
    CFE_TBL_DumpControl_t *c = dumping(d);
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_CleanUpApp(CFE_ES_APPID_BASE + UNIT_APP), CFE_SUCCESS));
    CHECK(!CFE_TBL_RegRecIsUsed(rt) && !CFE_TBL_DumpCtrlBlockIsUsed(c));
    CHECK(CFE_TBL_RegRecIsUsed(rs) && !CFE_RESOURCEID_TEST_DEFINED(rs->OwnerAppId)); /* there is still a user */
    CHECK(CFE_TBL_RegRecIsUsed(rx) && CFE_RESOURCEID_TEST_EQUAL(rx->OwnerAppId, APPID(OTHER_APP)));
    CHECK(!CFE_TBL_AccDescIsUsed(access_of(h)) && !CFE_TBL_AccDescIsUsed(access_of(s)) && !CFE_TBL_AccDescIsUsed(access_of(mine)));
    CHECK(CFE_TBL_AccDescIsUsed(access_of(also)) && CFE_TBL_AccDescIsUsed(access_of(theirs)));
    CHECK_INT(CFE_TBL_CleanUpApp(CFE_ES_APPID_BASE + OTHER_APP), CFE_SUCCESS);
    CHECK(!CFE_TBL_RegRecIsUsed(rs) && !CFE_TBL_RegRecIsUsed(rx));
}
TEST_XFAIL(CFE_TBL_CleanUpApp__gives_back_the_buffer_of_a_dump, "a dump still to be made is forgotten, but the shared buffer it holds is never freed")
{
    tables_up();
    dumping(dump_only("T", @{40|100}@, 1));
    CHECK_INT(buffers_in_use(), 1);
    CHECK_INT(CFE_TBL_CleanUpApp(CFE_ES_APPID_BASE + UNIT_APP), CFE_SUCCESS);
    CHECK_INT(buffers_in_use(), 0);
}

static void sum_up(CFE_TBL_AccessDescriptor_t *a, void *arg)
{
    *(long *)arg = *(long *)arg * 1000 + (CFE_TBL_HandleID_AsInt(a->HandleId) - CFE_TBL_HANDLE_BASE);
}
TEST(CFE_TBL_ForeachAccessDescriptor__goes_through_the_list)
{
    static CFE_TBL_RegistryRec_t r;
    long                         sum = 0;
    CFE_TBL_ForeachAccessDescriptor(&r, sum_up, &sum);
    CHECK_INT(sum, 0);
    static const int each[] = { @{7, 200, 31|99, 5, 250}@ };
    for (int i = 0; i < 3; i++)
    {
        CFE_TBL_AccessDescriptor_t *a = &CFE_TBL_Global.Handles[each[i]];
        CFE_TBL_AccDescSetUsed(a, CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + each[i]));
        CFE_TBL_HandleListInsertLink(&r, a);
    }
    CFE_TBL_ForeachAccessDescriptor(&r, sum_up, &sum); /* the latest first */
    CHECK_INT(sum, @{31200007|250005099}@);
}
TEST(CFE_TBL_CountAccessDescHelper__adds_one)
{
    uint32 n = @{0|7}@;
    CFE_TBL_CountAccessDescHelper(NULL, &n);
    CHECK_INT(n, @{1|8}@);
}
#define HANDLE(n) CFE_TBL_HANDLEID_C(CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + (n)))
TEST(CFE_TBL_HandleListGetNext__follows_the_link)
{
    CFE_TBL_HandleLink_t link = { .Next = HANDLE(@{3|255}@), .Prev = HANDLE(8) };
    CHECK(CFE_TBL_HandleListGetNext(&link) == &CFE_TBL_Global.Handles[@{3|255}@]);
    link.Next = CFE_TBL_HANDLEID_UNDEFINED;
    CHECK(CFE_TBL_HandleListGetNext(&link) == NULL);
}
TEST(CFE_TBL_HandleListGetPrev__follows_the_link)
{
    CFE_TBL_HandleLink_t link = { .Prev = HANDLE(@{3|255}@), .Next = HANDLE(8) };
    CHECK(CFE_TBL_HandleListGetPrev(&link) == &CFE_TBL_Global.Handles[@{3|255}@]);
    link.Prev = CFE_TBL_HANDLEID_UNDEFINED;
    CHECK(CFE_TBL_HandleListGetPrev(&link) == NULL);
}
TEST(CFE_TBL_HandleListGetSafeLink__is_the_head_of_the_list_if_there_is_none)
{
    static CFE_TBL_RegistryRec_t r;
    CFE_TBL_HandleLink_t        *link;
    CFE_TBL_HandleId_t           id = HANDLE(1);
    CFE_TBL_AccessDescriptor_t  *a  = &CFE_TBL_Global.Handles[@{3|255}@];
    CFE_TBL_HandleListGetSafeLink(&r, NULL, &link, &id);
    CHECK(link == &r.AccessList && !CFE_TBL_HandleID_IsDefined(id));
    CFE_TBL_AccDescSetUsed(a, CFE_RESOURCEID_UNWRAP(HANDLE(@{3|255}@)));
    CFE_TBL_HandleListGetSafeLink(&r, a, &link, &id);
    CHECK(link == &a->Link && CFE_TBL_HandleID_IsEqual(id, HANDLE(@{3|255}@)));
}
/* The list has these handles, forwards and backwards. */
static void check_list(CFE_TBL_RegistryRec_t *r, int n, const int *expected)
{
    CFE_TBL_HandleLink_t *next = &r->AccessList, *prev = &r->AccessList;
    for (int i = 0; i < n; i++)
    {
        CHECK(CFE_TBL_HandleID_IsEqual(next->Next, HANDLE(expected[i])));
        CHECK(CFE_TBL_HandleID_IsEqual(prev->Prev, HANDLE(expected[n - 1 - i])));
        next = &CFE_TBL_Global.Handles[expected[i]].Link;
        prev = &CFE_TBL_Global.Handles[expected[n - 1 - i]].Link;
    }
    CHECK(!CFE_TBL_HandleID_IsDefined(next->Next) && !CFE_TBL_HandleID_IsDefined(prev->Prev));
}
static CFE_TBL_AccessDescriptor_t *linked(CFE_TBL_RegistryRec_t *r, int n)
{
    CFE_TBL_AccessDescriptor_t *a = &CFE_TBL_Global.Handles[n];
    CFE_TBL_AccDescSetUsed(a, CFE_RESOURCEID_UNWRAP(HANDLE(n)));
    CFE_TBL_HandleListInsertLink(r, a);
    return a;
}
TEST(CFE_TBL_HandleListInsertLink__puts_it_first)
{
    static CFE_TBL_RegistryRec_t r;
    check_list(&r, 0, NULL);
    linked(&r, @{4|200}@);
    check_list(&r, 1, (int[]) { @{4|200}@ });
    linked(&r, 9);
    check_list(&r, 2, (int[]) { 9, @{4|200}@ });
    linked(&r, 1);
    check_list(&r, 3, (int[]) { 1, 9, @{4|200}@ });
}
TEST(CFE_TBL_HandleListRemoveLink__closes_the_gap)
{
    static CFE_TBL_RegistryRec_t r;
    CFE_TBL_AccessDescriptor_t  *a[4];
    for (int i = 0; i < 4; i++)
        a[i] = linked(&r, 10 * i + @{1|2}@);
    CFE_TBL_HandleListRemoveLink(&r, a[1]);
    check_list(&r, 3, (int[]) { @{31, 21, 1|32, 22, 2}@ });
    CHECK(!CFE_TBL_HandleLinkIsAttached(&a[1]->Link) && !CFE_TBL_HandleID_IsDefined(a[1]->Link.Prev));
    CFE_TBL_HandleListRemoveLink(&r, a[3]);
    check_list(&r, 2, (int[]) { @{21, 1|22, 2}@ });
    CFE_TBL_HandleListRemoveLink(&r, a[0]);
    check_list(&r, 1, (int[]) { @{21|22}@ });
    CFE_TBL_HandleListRemoveLink(&r, a[2]);
    check_list(&r, 0, NULL);
}
TEST(CFE_TBL_SetUpdatedHelper__marks_it)
{
    CFE_TBL_AccessDescriptor_t a = { .BufferIndex = CFE_TBL_LOADBUFFID_UNDEFINED };
    CFE_TBL_SetUpdatedHelper(&a, NULL);
    CHECK(a.Updated);
}
TEST(CFE_TBL_NotifyTblUsersOfUpdate__marks_every_user_of_the_table)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), u = table("U", 8, 0), other = shared("UNIT.T");
    CFE_TBL_NotifyTblUsersOfUpdate(record(h));
    CHECK(access_of(h)->Updated && access_of(other)->Updated && !access_of(u)->Updated);
}

TEST(CFE_TBL_DeallocateBuffer__returns_the_memory)
{
    tables_up();
    CFE_TBL_LoadBuff_t b = { 0 };
    CHECK_INT(CFE_TBL_AllocateTableLoadBuffer(&b, @{5000|16384}@), CFE_SUCCESS);
    void *was = b.BufferPtr;
    CFE_TBL_DeallocateBuffer(&b);
    CHECK(b.BufferPtr == NULL && b.AllocationSize == 0);
    CHECK_LACKS(syslog_text(), "PutPoolBuf");
    CHECK_INT(CFE_TBL_AllocateTableLoadBuffer(&b, @{5000|16384}@), CFE_SUCCESS);
    CHECK(b.BufferPtr == was);
    CFE_TBL_LoadBuffSetAllocatedBlock(&b, filled(0) + 100, 8); /* that was never the pool's */
    CFE_TBL_DeallocateBuffer(&b);
    CHECK_HAS(syslog_text(), "PutPoolBuf() Fail Stat=0x");
    CHECK(b.BufferPtr == NULL);
}
TEST(CFE_TBL_DeallocateAllBuffers__returns_all_that_the_table_has)
{
    tables_up();
    CFE_TBL_RegistryRec_t *r = record(table("T", @{40|100}@, CFE_TBL_OPT_DBL_BUFFER)), *s = record(table("S", 8, CFE_TBL_OPT_DEFAULT));
    r->Buffers[1].LoadBufferId = CFE_TBL_LOADBUFFID_C(CFE_ResourceId_FromInteger(CFE_TBL_LOADBUFFID_BASE + 5));
    CFE_TBL_DeallocateAllBuffers(r);
    for (int i = 0; i < 2; i++)
        CHECK(r->Buffers[i].BufferPtr == NULL && !CFE_TBL_LoadBuffIsUsed(&r->Buffers[i]));
    CFE_TBL_SetActiveBuffer(s, CFE_TBL_GetInactiveBufferExclusive(s));
    CHECK_INT(CFE_TBL_GetWorkingBuffer(NULL, s), CFE_SUCCESS);
    CHECK_INT(buffers_in_use(), 1);
    CFE_TBL_DeallocateAllBuffers(s);
    CHECK(s->Buffers[0].BufferPtr == NULL && !CFE_TBL_RegRecIsLoadInProgress(s));
    CHECK_INT(buffers_in_use(), 0);
    CHECK_LACKS(syslog_text(), "PutPoolBuf");
}
TEST(CFE_TBL_DiscardWorkingBuffer__ends_the_load)
{
    tables_up();
    for (int i = 0; i < 2; i++)
    {
        CFE_TBL_Handle_t h = table(i ? "D" : "S", @{40|100}@, i ? CFE_TBL_OPT_DBL_BUFFER : CFE_TBL_OPT_DEFAULT);
        load(h, 1), load(h, 2);
        loading(h, 3);
        CHECK_INT(buffers_in_use(), !i);
        CFE_TBL_DiscardWorkingBuffer(record(h));
        CHECK(!CFE_TBL_RegRecIsLoadInProgress(record(h)) && value_of(h) == 2);
        CHECK_INT(buffers_in_use(), 0);
        CFE_TBL_DiscardWorkingBuffer(record(h)); /* there is none */
        CHECK(CFE_TBL_LoadBuffIsUsed(CFE_TBL_GetActiveBuffer(record(h))));
    }
}
TEST_XFAIL(CFE_TBL_DiscardWorkingBuffer__keeps_the_buffer_of_the_table, "after the first load of a table with one buffer, that buffer itself is marked free: the table cannot be dumped, and a reader's lock is not seen")
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1);
    CHECK(CFE_TBL_LoadBuffIsUsed(CFE_TBL_GetActiveBuffer(record(h))));
}
TEST(CFE_TBL_GetWorkingBuffer__starts_a_load_or_goes_on_with_it)
{
    CFE_TBL_LoadBuff_t *b, *same;
    tables_up();
    CFE_TBL_Handle_t       h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CFE_TBL_RegistryRec_t *r = record(h);
    CHECK_INT(CFE_TBL_GetWorkingBuffer(&b, r), CFE_SUCCESS);
    CHECK(b == &r->Buffers[0]); /* the first time it goes straight into the table */
    CHECK(CFE_TBL_LOADBUFFID_EQ(r->Status.NextBufferId, b->LoadBufferId));
    CHECK_INT(CFE_TBL_GetWorkingBuffer(&same, r), CFE_SUCCESS);
    CHECK(same == b);
    CFE_TBL_RegRecClearLoadInProgress(r);
    load(h, @{5|6}@);
    CHECK_INT(CFE_TBL_GetWorkingBuffer(&b, r), CFE_SUCCESS);
    CHECK(b != &r->Buffers[0] && value_in(b) == @{5|6}@);
    CFE_TBL_DiscardWorkingBuffer(r);
    use_up_buffers();
    CHECK_INT(CFE_TBL_GetWorkingBuffer(&b, r), CFE_TBL_ERR_NO_BUFFER_AVAIL);
    CHECK(b == NULL && !CFE_TBL_RegRecIsLoadInProgress(r));
}
TEST(CFE_TBL_FindTableInRegistry__gives_its_id)
{
    tables_up();
    CFE_TBL_Handle_t h = table("@{T|U}@", 40, CFE_TBL_OPT_DEFAULT);
    CHECK(CFE_TBL_REGID_EQ(CFE_TBL_FindTableInRegistry("UNIT.@{T|U}@"), access_of(h)->RegIndex));
    CHECK(!CFE_TBL_REGID_IS_VALID(CFE_TBL_FindTableInRegistry("@{T|U}@")));
}

TEST(CFE_TBL_FindCriticalTblInfo__looks_for_the_handle)
{
    CFE_TBL_CritRegRec_t *c = NULL;
    tables_up();
    CFE_TBL_FindCriticalTblInfo(&c, CFE_ES_CDS_BAD_HANDLE);
    CHECK(c == &CFE_TBL_Global.CritReg[0]); /* a free one */
    CFE_ES_CDSHandle_t h              = CFE_ES_CDSHANDLE_C(CFE_ResourceId_FromInteger(@{1234|777}@));
    CFE_TBL_Global.CritReg[@{5|31}@].CDSHandle = h;
    CFE_TBL_FindCriticalTblInfo(&c, h);
    CHECK(c == &CFE_TBL_Global.CritReg[@{5|31}@]);
    CFE_TBL_FindCriticalTblInfo(&c, CFE_ES_CDSHANDLE_C(CFE_ResourceId_FromInteger(99)));
    CHECK(c == NULL);
}
TEST(CFE_TBL_RegisterWithCriticalTableRegistry__takes_a_free_place)
{
    static CFE_TBL_CritRegRec_t saved[CFE_PLATFORM_TBL_MAX_CRITICAL_TABLES];
    tables_up();
    CFE_TBL_RegistryRec_t *r = record(table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT));
    r->CDSHandle             = CFE_ES_CDSHANDLE_C(CFE_ResourceId_FromInteger(@{1234|777}@));
    CFE_TBL_Global.CritReg[0].CDSHandle = CFE_ES_CDSHANDLE_C(CFE_ResourceId_FromInteger(1));
    memset(CFE_TBL_Global.CritReg[1].Name, 'x', sizeof CFE_TBL_Global.CritReg[1].Name);
    strcpy(CFE_TBL_Global.CritReg[1].LastFileLoaded, "old");
    CFE_TBL_RegisterWithCriticalTableRegistry(NULL, r, "UNIT.@{T|U}@");
    CHECK(CFE_RESOURCEID_TEST_EQUAL(CFE_TBL_Global.CritReg[1].CDSHandle, r->CDSHandle) && r->Config.Critical);
    CHECK_STR(CFE_TBL_Global.CritReg[1].Name, "UNIT.@{T|U}@");
    CHECK_STR(CFE_TBL_Global.CritReg[1].LastFileLoaded, "");
    CHECK_INT(CFE_ES_RestoreFromCDS(saved, CFE_TBL_Global.CritRegHandle), CFE_SUCCESS);
    CHECK(memcmp(saved, CFE_TBL_Global.CritReg, sizeof saved) == 0);
    for (int i = 0; i < CFE_PLATFORM_TBL_MAX_CRITICAL_TABLES; i++)
        CFE_TBL_Global.CritReg[i].CDSHandle = CFE_ES_CDSHANDLE_C(CFE_ResourceId_FromInteger(1));
    r->Config.Critical = false;
    CFE_TBL_RegisterWithCriticalTableRegistry(NULL, r, "UNIT.T");
    CHECK_HAS(syslog_text(), "Failed to find a free Crit Tbl Reg Rec for 'UNIT.T'");
    CHECK(r->Config.Critical);
}
/* A second table that has its content in the store of a critical one. */
static CFE_TBL_RegistryRec_t *twin(CFE_TBL_Handle_t critical, size_t size)
{
    CFE_TBL_RegistryRec_t *r = record(table("TWIN", size, CFE_TBL_OPT_DEFAULT));
    r->CDSHandle             = record(critical)->CDSHandle;
    return r;
}
TEST(CFE_TBL_RestoreTableDataFromCDS__brings_the_content_back)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_CRITICAL);
    file("UNIT.T", 0, @{40|100}@, @{40|100}@, @{5|6}@);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_FILE, "/cf/t.tbl"), CFE_SUCCESS);
    CFE_TBL_RegistryRec_t *r = twin(h, @{40|100}@);
    CHECK_INT(CFE_TBL_RestoreTableDataFromCDS(r), CFE_TBL_INFO_RECOVERED_TBL);
    CFE_TBL_LoadBuff_t *b = CFE_TBL_GetActiveBuffer(r);
    CHECK(value_in(b) == @{5|6}@ && r->Config.Critical && !CFE_TBL_RegRecIsLoadInProgress(r));
    CHECK_STR(r->Status.LastFileLoaded, "/cf/t.tbl");
    CHECK_STR(b->DataSource, "/cf/t.tbl");
    CHECK(CFE_TIME_Compare(r->Status.TimeOfLastUpdate, record(h)->Status.TimeOfLastUpdate) == CFE_TIME_EQUAL);
    CHECK(CFE_TIME_Compare(b->FileTime, CFE_TBL_GetActiveBuffer(record(h))->FileTime) == CFE_TIME_EQUAL);
}
TEST(CFE_TBL_RestoreTableDataFromCDS__goes_on_when_it_cannot)
{
    tables_up();
    CFE_TBL_Handle_t       h = table("T", @{40|100}@, CFE_TBL_OPT_CRITICAL);
    CFE_TBL_RegistryRec_t *r = twin(h, @{40|100}@);
    CHECK_INT(CFE_ES_CopyToCDS(r->CDSHandle, filled(1)), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_RestoreTableDataFromCDS(r), CFE_SUCCESS); /* it was never loaded */
    CHECK_HAS(syslog_text(), "Failed to recover 'UNIT.TWIN' info from CDS TblReg");
    CFE_TBL_DiscardWorkingBuffer(r);
    store_limit = @{0|10}@;
    CHECK_INT(CFE_TBL_RestoreTableDataFromCDS(r), CFE_SUCCESS);
    CHECK_HAS(syslog_text(), "Failed to recover 'UNIT.TWIN' from CDS (ErrCode=0x");
    CHECK(!CFE_TBL_RegRecIsTableLoaded(r) && r->Config.Critical);
    CFE_TBL_DiscardWorkingBuffer(r);
    CFE_TBL_SetActiveBuffer(r, CFE_TBL_GetInactiveBufferExclusive(r));
    use_up_buffers();
    CHECK_INT(CFE_TBL_RestoreTableDataFromCDS(r), CFE_TBL_ERR_NO_BUFFER_AVAIL);
    CHECK_HAS(syslog_text(), "Failed to get work buffer for 'UNIT.TWIN'");
}
TEST_XFAIL(CFE_TBL_RestoreTableDataFromCDS__leaves_no_load_behind, "when it cannot restore the table its load stays in progress, and the application's own load is refused")
{
    tables_up();
    CFE_TBL_RegistryRec_t *r = twin(table("T", @{40|100}@, CFE_TBL_OPT_CRITICAL), @{40|100}@);
    CHECK_INT(CFE_TBL_RestoreTableDataFromCDS(r), CFE_SUCCESS);
    CHECK(!CFE_TBL_RegRecIsLoadInProgress(r));
}
TEST(CFE_TBL_UpdateCriticalTblCDS__stores_content_and_origin)
{
    char got[@{40|100}@];
    tables_up();
    CFE_TBL_Handle_t       h = table("T", @{40|100}@, CFE_TBL_OPT_CRITICAL);
    CFE_TBL_RegistryRec_t *r = record(h);
    CFE_TBL_CritRegRec_t  *c;
    CFE_TBL_UpdateCriticalTblCDS(r);
    CHECK_HAS(syslog_text(), "Unable to update Critical Table 'UNIT.T' in CDS (Err=0xCC000005)");
    load(h, 1);
    memset(CFE_TBL_GetActiveBuffer(r)->BufferPtr, @{5|6}@, @{40|100}@);
    CFE_TBL_GetActiveBuffer(r)->FileTime.Seconds = @{7|8}@;
    r->Status.TimeOfLastUpdate.Seconds           = @{9|10}@;
    strcpy(r->Status.LastFileLoaded, "/cf/@{x|y}@");
    CFE_TBL_UpdateCriticalTblCDS(r);
    CHECK_INT(CFE_ES_RestoreFromCDS(got, r->CDSHandle), CFE_SUCCESS);
    CHECK(got[0] == @{5|6}@ && got[@{39|99}@] == @{5|6}@);
    CFE_TBL_FindCriticalTblInfo(&c, r->CDSHandle);
    CHECK(c != NULL && c->FileTime.Seconds == @{7|8}@ && c->TimeOfLastUpdate.Seconds == @{9|10}@ && c->TableLoadedOnce);
    CHECK_STR(c->LastFileLoaded, "/cf/@{x|y}@");
    CFE_ES_CDSHandle_t registry = CFE_TBL_Global.CritRegHandle;
    CFE_TBL_Global.CritRegHandle = CFE_ES_CDS_BAD_HANDLE;
    CFE_TBL_UpdateCriticalTblCDS(r);
    CHECK_HAS(syslog_text(), "Unable to update Critical Table Registry in CDS (Err=0x");
    CFE_TBL_Global.CritRegHandle = registry;
    c->CDSHandle                 = CFE_ES_CDS_BAD_HANDLE;
    CFE_TBL_UpdateCriticalTblCDS(r);
    CHECK_HAS(syslog_text(), "Error finding 'UNIT.T' in Critical Table Registry");
    store_limit = 0;
    CFE_TBL_UpdateCriticalTblCDS(r);
    CHECK_INT(occurrences(syslog_text(), "Unable to update Critical Table 'UNIT.T' in CDS"), 2);
}

TEST(CFE_TBL_SendNotificationMsg__tells_the_application_if_it_wants_to_know)
{
    CFE_MSG_FcnCode_t code;
    tables_up();
    CFE_TBL_RegistryRec_t *r = record(table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT));
    CHECK_INT(CFE_TBL_SendNotificationMsg(r), CFE_STATUS_INCORRECT_STATE);
    hear(0x1A0@{1|2}@);
    r->Notify = (CFE_TBL_TableUpdateNotify_t) { true, @{3|4}@, CFE_SB_ValueToMsgId(0x1A0@{1|2}@), @{99|0x12345678}@ };
    CHECK_INT(CFE_TBL_SendNotificationMsg(r), CFE_SUCCESS);
    const CFE_TBL_NotifyCmd_t *m = heard(0x1A0@{1|2}@);
    CHECK(m != NULL);
    CHECK_INT(CFE_MSG_GetFcnCode(CFE_MSG_PTR(m->CommandHeader), &code), CFE_SUCCESS);
    CHECK_INT(code, @{3|4}@);
    CHECK_INT(m->Payload.Parameter, @{99|0x12345678}@);
    CHECK_INT(CFE_MSG_SetSize(CFE_MSG_PTR(CFE_TBL_Global.NotifyMsg.CommandHeader), @{50000|65000}@), CFE_SUCCESS); /* too long to send */
    CHECK(CFE_TBL_SendNotificationMsg(r) < 0);
    CHECK_HAS(event(CFE_TBL_FAIL_NOTIFY_SEND_ERR_EID), "Manage Notification Pkt Error(Status=0x");
}

TEST(CFE_TBL_SetupTableBuffers__allocates_one_or_two_or_none)
{
    tables_up();
    for (int i = 0; i < 3; i++)
    {
        CFE_TBL_RegistryRec_t *r = &CFE_TBL_Global.Registry[50 + i];
        CFE_TBL_TableConfig_t  c = { .Size = @{40|100}@, .DoubleBuffered = i == 1, .UserDefAddr = i == 2, .DumpOnly = i != 1 };
        CHECK_INT(CFE_TBL_SetupTableBuffers(r, &c), CFE_SUCCESS);
        CHECK((r->Buffers[0].AllocationSize == (i == 2 ? 0 : @{40|100}@)) && (r->Buffers[1].AllocationSize == (i == 1 ? @{40|100}@ : 0)));
        CHECK(r->Config.Size == @{40|100}@ && r->Config.DoubleBuffered == (i == 1) && r->Config.UserDefAddr == (i == 2) && r->Config.DumpOnly == (i != 1));
    }
    CFE_TBL_RegistryRec_t *r = &CFE_TBL_Global.Registry[60];
    CHECK(CFE_TBL_SetupTableBuffers(r, &(CFE_TBL_TableConfig_t) { .Size = @{600000|900000}@ }) < 0);
    CHECK(r->Config.Size == 0 && r->Buffers[0].BufferPtr == NULL);
}
TEST(CFE_TBL_UpdateInternal__makes_the_loaded_image_the_active_one)
{
    tables_up();
    for (int i = 0; i < 2; i++)
    {
        CFE_TBL_Handle_t       h = table(i ? "D" : "S", @{40|100}@, i ? CFE_TBL_OPT_DBL_BUFFER : CFE_TBL_OPT_DEFAULT);
        CFE_TBL_RegistryRec_t *r = record(h);
        load(h, 1);
        access_of(h)->Updated = false;
        CHECK_INT(CFE_TBL_UpdateInternal(access_of(h)->HandleId, r, access_of(h)), CFE_TBL_INFO_NO_UPDATE_PENDING);
        CHECK(!access_of(h)->Updated);
        CFE_TBL_LoadBuff_t *b = loading(h, @{2|3}@);
        b->FileTime.Seconds   = @{77|88}@;
        b->Crc                = @{7|8}@;
        CHECK_INT(CFE_TBL_UpdateInternal(access_of(h)->HandleId, r, access_of(h)), CFE_SUCCESS);
        CFE_TBL_LoadBuff_t *now = CFE_TBL_GetActiveBuffer(r);
        CHECK(value_in(now) == @{2|3}@ && now->FileTime.Seconds == @{77|88}@ && now->Crc == @{7|8}@ && now->ContentSize == @{40|100}@);
        CHECK_INT(now == b, i); /* only the double buffer needs no copy */
        CHECK_STR(r->Status.LastFileLoaded, "somewhere");
        CHECK(access_of(h)->Updated && !CFE_TBL_RegRecIsLoadInProgress(r));
        CHECK_INT(buffers_in_use(), 0);
    }
}
TEST(CFE_TBL_UpdateInternal__waits_for_a_reader_and_keeps_a_critical_table_safe)
{
    char  got[@{40|100}@];
    void *at;
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_CRITICAL);
    load(h, 1), load(h, 2);
    CHECK_INT(CFE_TBL_GetAddress(&at, h), CFE_TBL_INFO_UPDATED);
    loading(h, @{3|4}@);
    CHECK_INT(CFE_TBL_UpdateInternal(access_of(h)->HandleId, record(h), access_of(h)), CFE_TBL_INFO_TABLE_LOCKED);
    CHECK_HAS(syslog_text(), "Unable to update locked table Handle=");
    CHECK(value_of(h) == 2 && CFE_TBL_RegRecIsLoadInProgress(record(h)));
    CHECK_INT(CFE_TBL_ReleaseAddress(h), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_UpdateInternal(access_of(h)->HandleId, record(h), access_of(h)), CFE_SUCCESS);
    CHECK_INT(CFE_ES_RestoreFromCDS(got, record(h)->CDSHandle), CFE_SUCCESS);
    CHECK_INT(got[0], @{3|4}@);
}

TEST(CFE_TBL_ValidateTableName__puts_the_application_before_it)
{
    CFE_TBL_TableConfig_t c = { "" };
    CHECK_INT(CFE_TBL_ValidateTableName(&c, "@{LIMITS|FIFTEEN_LETTERS}@", "@{NAV|GUIDE}@"), CFE_SUCCESS);
    CHECK_STR(c.Name, "@{NAV.LIMITS|GUIDE.FIFTEEN_LETTERS}@");
    CHECK_INT(CFE_TBL_ValidateTableName(&c, "", "NAV"), CFE_TBL_ERR_INVALID_NAME);
    CHECK_INT(CFE_TBL_ValidateTableName(&c, "@{SIXTEEN__LETTERS|SEVENTEEN__LETTERS}@", "NAV"), CFE_TBL_ERR_INVALID_NAME);
    CHECK_INT(CFE_TBL_ValidateTableName(&c, "T", "@{AN_APPLICATION_WITH_A_VERY_LONG_NAME_INDEED|FORTY_LETTERS_ARE_TOO_MANY_FOR_THIS_NAME}@"), CFE_TBL_ERR_INVALID_NAME);
}
TEST_XFAIL(CFE_TBL_ValidateTableName__refuses_a_name_one_too_long, "a full name of exactly forty letters loses its last one instead of being refused")
{
    CFE_TBL_TableConfig_t c = { "" };
    CHECK_INT(CFE_TBL_ValidateTableName(&c, "@{FIFTEEN_LETTERS|TEN_LETTER}@", "@{TWENTY_FOUR_LETTERS_HERE|TWENTY_NINE_LETTERS_FROM_HERE}@"), CFE_TBL_ERR_INVALID_NAME);
}
TEST(CFE_TBL_ValidateTableOptions__knows_which_go_together)
{
    static const struct { int options, status; } each[] = { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 6, 0 }, { 8, 0 }, { 9, 0 },
        { 3, 1 }, { 4, 1 }, { 5, 1 }, { 7, 1 }, { 10, 1 }, { 14, 1 }, { 15, 1 } };
    for (size_t i = @{0|1}@; i < sizeof each / sizeof *each; i += @{1|2}@)
    {
        CFE_TBL_TableConfig_t c = { "" };
        CHECK_INT(CFE_TBL_ValidateTableOptions(&c, each[i].options), each[i].status ? CFE_TBL_ERR_INVALID_OPTIONS : CFE_SUCCESS);
        CHECK(c.DoubleBuffered == (each[i].options & 1) && c.DumpOnly == !!(each[i].options & 2) && c.UserDefAddr == !!(each[i].options & 4) && c.Critical == !!(each[i].options & 8));
    }
}
TEST(CFE_TBL_ValidateTableSize__has_a_limit)
{
    CFE_TBL_TableConfig_t c = { .DoubleBuffered = @{true|false}@ };
    CHECK_INT(CFE_TBL_ValidateTableSize(&c, 0), CFE_TBL_ERR_INVALID_SIZE);
    CHECK_INT(CFE_TBL_ValidateTableSize(&c, 16385), CFE_TBL_ERR_INVALID_SIZE);
    CHECK_INT(c.Size, 0);
    CHECK_INT(CFE_TBL_ValidateTableSize(&c, @{16384|1}@), CFE_SUCCESS);
    CHECK_INT(c.Size, @{16384|1}@);
}
