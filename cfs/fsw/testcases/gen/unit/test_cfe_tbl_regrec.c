#include "cfe/modules/tbl/fsw/src/cfe_tbl_regrec.c"
#include "tbl.h"

TEST(CFE_TBL_CheckRegistrySlotUsed__is_true_for_used_or_invalid)
{
    CFE_ResourceId_t id = CFE_ResourceId_FromInteger(CFE_TBL_REGID_BASE + @{3|127}@);
    CHECK(!CFE_TBL_CheckRegistrySlotUsed(id));
    CFE_TBL_RegRecSetUsed(&CFE_TBL_Global.Registry[@{3|127}@], id);
    CHECK(CFE_TBL_CheckRegistrySlotUsed(id));
    CHECK(!CFE_TBL_CheckRegistrySlotUsed(CFE_ResourceId_FromInteger(CFE_TBL_REGID_BASE + @{4|126}@)));
    CHECK(CFE_TBL_CheckRegistrySlotUsed(CFE_RESOURCEID_UNDEFINED));
}

TEST(CFE_TBL_InitRegistryRecord__is_free_with_nothing_pending)
{
    CFE_TBL_RegistryRec_t r;
    memset(&r, @{0xFF|0x5A}@, sizeof r);
    CFE_TBL_InitRegistryRecord(&r);
    CHECK(!CFE_TBL_RegRecIsUsed(&r));
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(r.OwnerAppId));
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(r.PendingValId));
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(r.DumpControlId));
    CHECK(CFE_RESOURCEID_TEST_EQUAL(r.CDSHandle, CFE_ES_CDS_BAD_HANDLE));
    CHECK(!CFE_TBL_RegRecIsLoadInProgress(&r));
    CHECK(!CFE_TBL_HandleLinkIsAttached(&r.AccessList));
    CHECK_STR(CFE_TBL_RegRecGetName(&r), "");
}

TEST(CFE_TBL_RegId_ToIndex__wraps_at_the_table_size)
{
    uint32 at = 99;
    CHECK_INT(CFE_TBL_RegId_ToIndex(CFE_TBL_REGID_C(CFE_ResourceId_FromInteger(CFE_TBL_REGID_BASE + @{9|127}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{9|127}@);
    CHECK_INT(CFE_TBL_RegId_ToIndex(CFE_TBL_REGID_C(CFE_ResourceId_FromInteger(CFE_TBL_REGID_BASE + 128 + @{127|9}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{127|9}@);
    CHECK_INT(CFE_TBL_RegId_ToIndex(CFE_TBL_REGID_C(CFE_RESOURCEID_UNDEFINED), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_TBL_RegId_ToIndex(CFE_TBL_REGID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + 1)), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* another kind */
    CHECK_INT(CFE_TBL_RegId_ToIndex(CFE_TBL_REGID_C(CFE_ResourceId_FromInteger(CFE_TBL_REGID_BASE + 1)), NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_TBL_LocateRegRecByID__finds_the_slot)
{
    CHECK(CFE_TBL_LocateRegRecByID(CFE_TBL_REGID_C(CFE_ResourceId_FromInteger(CFE_TBL_REGID_BASE + @{9|127}@))) == &CFE_TBL_Global.Registry[@{9|127}@]);
    CHECK(CFE_TBL_LocateRegRecByID(CFE_TBL_REGID_C(CFE_ResourceId_FromInteger(CFE_TBL_REGID_BASE + 128 + 1))) == &CFE_TBL_Global.Registry[1]);
    CHECK(CFE_TBL_LocateRegRecByID(CFE_TBL_REGID_C(CFE_RESOURCEID_UNDEFINED)) == NULL);
    CHECK(CFE_TBL_LocateRegRecByID(CFE_TBL_REGID_C(CFE_ResourceId_FromInteger(CFE_ES_@{APPID|LIBID}@_BASE + 1))) == NULL);
}

#define REG(n) CFE_ResourceId_FromInteger(CFE_TBL_REGID_BASE + (n))
#define BUFFER(n) CFE_TBL_LOADBUFFID_C(CFE_ResourceId_FromInteger(CFE_TBL_LOADBUFFID_BASE + (n)))
TEST(CFE_TBL_GetNextRegId__skips_those_in_use)
{
    CFE_TBL_Global.LastRegId = REG(@{4|126}@);
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_GetNextRegId()), CFE_TBL_REGID_BASE + @{5|127}@);
    CFE_TBL_RegRecSetUsed(&CFE_TBL_Global.Registry[@{5|127}@], REG(@{5|127}@));
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_GetNextRegId()), CFE_TBL_REGID_BASE + @{6|128}@);
    for (int i = 0; i < CFE_PLATFORM_TBL_MAX_NUM_TABLES; i++)
        CFE_TBL_RegRecSetUsed(&CFE_TBL_Global.Registry[i], REG(i));
    CHECK(!CFE_ResourceId_IsDefined(CFE_TBL_GetNextRegId()));
}
TEST(CFE_TBL_LocateRegRecByName__finds_a_table_in_use)
{
    CFE_TBL_RegistryRec_t *r = &CFE_TBL_Global.Registry[@{3|127}@];
    strcpy(r->Config.Name, "NAV.@{LIMITS|GAINS}@");
    CHECK(CFE_TBL_LocateRegRecByName("NAV.@{LIMITS|GAINS}@") == NULL); /* a free record */
    CFE_TBL_RegRecSetUsed(r, REG(@{3|127}@));
    CHECK(CFE_TBL_LocateRegRecByName("NAV.@{LIMITS|GAINS}@") == r);
    CHECK(CFE_TBL_LocateRegRecByName("NAV.@{LIMIT|GAINS2}@") == NULL);
}
TEST(CFE_TBL_RegRecIsPendingActivation__needs_a_valid_buffer_and_a_request)
{
    CFE_TBL_RegistryRec_t r = { .Status.NextBufferId = BUFFER(@{2|3}@) };
    CFE_TBL_LoadBuff_t   *b = &CFE_TBL_Global.LoadBuffs[@{2|3}@];
    b->IsValid = b->ActivateReq = true;
    CHECK(!CFE_TBL_RegRecIsPendingActivation(&r)); /* the buffer is not in use */
    b->LoadBufferId = BUFFER(@{2|3}@);
    CHECK(CFE_TBL_RegRecIsPendingActivation(&r));
    b->IsValid = false;
    CHECK(!CFE_TBL_RegRecIsPendingActivation(&r));
    b->IsValid = true, b->ActivateReq = false;
    CHECK(!CFE_TBL_RegRecIsPendingActivation(&r));
    b->ActivateReq        = true;
    r.Status.NextBufferId = CFE_TBL_LOADBUFFID_UNDEFINED;
    CHECK(!CFE_TBL_RegRecIsPendingActivation(&r));
}
TEST(CFE_TBL_RegRecResetLoadInfo__notes_source_and_time)
{
    CFE_TBL_RegistryRec_t r = { .Status.IsModified = true };
    char                  text[100];
    CFE_TBL_RegRecResetLoadInfo(&r, "/cf/@{a|b}@.tbl", (CFE_TIME_SysTime_t) { @{5|6}@, 7 });
    CHECK_STR(r.Status.LastFileLoaded, "/cf/@{a|b}@.tbl");
    CHECK(r.Status.TimeOfLastUpdate.Seconds == @{5|6}@ && r.Status.TimeOfLastUpdate.Subseconds == 7 && !r.Status.IsModified);
    memset(text, '@{x|y}@', 99), text[99] = 0;
    CFE_TBL_RegRecResetLoadInfo(&r, text, CFE_TIME_ZERO_VALUE);
    CHECK_INT(strlen(r.Status.LastFileLoaded), OS_MAX_PATH_LEN - 1);
}
TEST(CFE_TBL_SetupTableRegistryRecord__takes_over_the_configuration)
{
    CFE_TBL_TableConfig_t c = { .Name = "UNIT.@{LIMITS|GAINS}@", .ValidationFuncPtr = (CFE_TBL_CallbackFuncPtr_t)abort };
    CFE_TBL_RegistryRec_t *r = &CFE_TBL_Global.Registry[@{2|9}@];
    CFE_TBL_InitRegistryRecord(r);
    CFE_TBL_RegRecSetUsed(r, REG(@{2|9}@));
    CFE_TBL_SetupTableRegistryRecord(r, APPID(@{3|4}@), &c);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(r->OwnerAppId, APPID(@{3|4}@)));
    CHECK_STR(CFE_TBL_RegRecGetName(r), "UNIT.@{LIMITS|GAINS}@");
    CHECK(CFE_TBL_RegRecGetValidationFunc(r) == (CFE_TBL_CallbackFuncPtr_t)abort);
    CHECK(!CFE_TBL_RegRecIsTableLoaded(r));
    c.DumpOnly = c.UserDefAddr = true;
    CFE_TBL_SetupTableRegistryRecord(r, APPID(3), &c);
    CHECK(!CFE_TBL_RegRecIsTableLoaded(r)); /* its address is still to come */
    c.UserDefAddr = false;
    CFE_TBL_SetupTableRegistryRecord(r, APPID(3), &c);
    CHECK(CFE_TBL_GetActiveBuffer(r) == &r->Buffers[0]);
}

TEST(CFE_TBL_CheckInactiveBufferHelper__finds_who_locks_the_buffer)
{
    CFE_TBL_AccessDescriptor_t    a = { .AppId = APPID(@{3|4}@), .BufferIndex = BUFFER(2) };
    CFE_TBL_CheckInactiveBuffer_t s = { .BufferPtr = &CFE_TBL_Global.LoadBuffs[2] };
    CFE_TBL_CheckInactiveBufferHelper(&a, &s);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(s.LockingAppId));
    a.LockFlag = true, a.BufferIndex = BUFFER(@{1|3}@);
    CFE_TBL_CheckInactiveBufferHelper(&a, &s);
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(s.LockingAppId));
    a.BufferIndex = BUFFER(2);
    CFE_TBL_CheckInactiveBufferHelper(&a, &s);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(s.LockingAppId, APPID(@{3|4}@)));
}
TEST(CFE_TBL_GetInactiveBufferExclusive__gives_the_other_buffer_unless_someone_reads_it)
{
    void *at;
    tables_up();
    CFE_TBL_Handle_t       h = table("T", @{40|100}@, CFE_TBL_OPT_DBL_BUFFER);
    CFE_TBL_RegistryRec_t *r = record(h);
    load(h, 1);
    CFE_TBL_LoadBuff_t *first = CFE_TBL_GetActiveBuffer(r), *second = &r->Buffers[first == &r->Buffers[0]];
    CHECK(CFE_TBL_GetInactiveBufferExclusive(r) == second);
    CHECK(CFE_TBL_LoadBuffIsUsed(second) && CFE_TBL_REGID_EQ(second->OwnerRegId, CFE_TBL_RegRecGetID(r)));
    CFE_TBL_Handle_t other = shared("UNIT.T");
    be(OTHER_APP);
    CHECK_INT(CFE_TBL_GetAddress(&at, other), CFE_TBL_INFO_UPDATED);
    CHECK(at == first->BufferPtr);
    be(UNIT_APP);
    load(h, 2); /* the reader stays in the first one */
    CHECK(CFE_TBL_GetActiveBuffer(r) == second);
    CHECK(CFE_TBL_GetInactiveBufferExclusive(r) == NULL);
    CHECK_HAS(syslog_text(), "Inactive Buff Locked for 'UNIT.T' by AppId=");
    access_of(other)->LockFlag = false;
    CHECK(CFE_TBL_GetInactiveBufferExclusive(r) == first);
}
TEST(CFE_TBL_GetLoadInProgressBuffer__forgets_one_that_is_no_more)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK(CFE_TBL_GetLoadInProgressBuffer(record(h)) == NULL);
    CHECK_LACKS(syslog_text(), "stale");
    load(h, 1);
    CFE_TBL_LoadBuff_t *b = loading(h, 2);
    CHECK(CFE_TBL_GetLoadInProgressBuffer(record(h)) == b);
    CFE_TBL_LoadBuffSetFree(b);
    CHECK(CFE_TBL_GetLoadInProgressBuffer(record(h)) == NULL);
    CHECK_HAS(syslog_text(), "WARNING: Cleared stale load in progress on table UNIT.T");
    CHECK(!CFE_TBL_RegRecIsLoadInProgress(record(h)));
}
TEST(CFE_TBL_GetInactiveBuffer__is_the_one_being_loaded_or_the_one_before)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DBL_BUFFER);
    CHECK(CFE_TBL_GetInactiveBuffer(record(h)) == NULL);
    load(h, @{1|11}@), load(h, @{2|12}@);
    CHECK_INT(value_in(CFE_TBL_GetInactiveBuffer(record(h))), @{1|11}@);
    CFE_TBL_LoadBuff_t *b = loading(h, @{3|13}@);
    CHECK(CFE_TBL_GetInactiveBuffer(record(h)) == b);
}
TEST(CFE_TBL_GetSelectedBuffer__knows_active_and_inactive)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, @{1|11}@), loading(h, @{2|12}@);
    CHECK_INT(value_in(CFE_TBL_GetSelectedBuffer(record(h), CFE_TBL_BufferSelect_ACTIVE)), @{1|11}@);
    CHECK_INT(value_in(CFE_TBL_GetSelectedBuffer(record(h), CFE_TBL_BufferSelect_INACTIVE)), @{2|12}@);
    CHECK(CFE_TBL_GetSelectedBuffer(record(h), @{2|99}@) == NULL);
}

TEST_XFAIL(CFE_TBL_GetInactiveBuffer__knows_that_a_single_buffer_is_not_inactive, "once loaded twice, a table with one buffer gives its active buffer as the inactive one")
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1), load(h, 2);
    CHECK(CFE_TBL_GetInactiveBuffer(record(h)) == NULL);
}
