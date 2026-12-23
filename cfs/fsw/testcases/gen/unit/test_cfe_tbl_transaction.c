#include "cfe/modules/tbl/fsw/src/cfe_tbl_transaction.c"
#include "tbl.h"

TEST(CFE_TBL_TxnInit__starts_afresh_for_the_calling_application)
{
    tables_up();
    memset(&txn, 0xFF, sizeof txn);
    CHECK_INT(CFE_TBL_TxnInit(&txn, true), CFE_SUCCESS);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(txn.AppId, APPID(UNIT_APP)));
    CHECK(txn.RegLockCount == 0 && txn.NumPendingEvents == 0 && txn.RegRecPtr == NULL && txn.AccDescPtr == NULL && txn.AppNameBuffer[0] == 0);
    CHECK_INT(CFE_TBL_TxnInit(&txn, false), CFE_SUCCESS);
    CHECK_ZERO(txn);
    CFE_ES_TaskRecordSetFree(&CFE_ES_Global.TaskTable[UNIT_TASK]);
    CHECK_INT(CFE_TBL_TxnInit(&txn, true), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_TBL_TxnInit(&txn, false), CFE_SUCCESS);
}
TEST(CFE_TBL_TxnFinish__gives_the_registry_free)
{
    tables_up();
    on_none();
    CHECK_WAITS(REGISTRY, CFE_TBL_TxnLockRegistry(&txn); CFE_TBL_TxnFinish(&txn));
    CHECK_INT(txn.RegLockCount, 0);
    CFE_TBL_TxnFinish(&txn); /* once more does no harm */
    CHECK_INT(txn.RegLockCount, 0);
}
TEST_XFAIL(CFE_TBL_TxnFinish__undoes_every_lock, "it takes back one lock and forgets the others, so the registry stays locked")
{
    tables_up();
    on_none();
    for (int i = 0; i < @{2|3}@; i++)
        CFE_TBL_TxnLockRegistry(&txn);
    CFE_TBL_TxnFinish(&txn);
    CHECK(OS_MutSemGive(REGISTRY) != OS_SUCCESS); /* it is free already */
}

#define START(h, allowed) CFE_TBL_TxnStartFromHandle(&txn, CFE_TBL_HANDLE_IMPORT(h), allowed)
TEST(CFE_TBL_TxnStartFromHandle__locks_the_registry_for_the_table)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), other = shared("UNIT.T");
    CHECK_WAITS(REGISTRY, CHECK_INT(START(h, CFE_TBL_TxnContext_OWNER_APP), CFE_SUCCESS); CFE_TBL_TxnFinish(&txn));
    CHECK(txn.RegRecPtr == record(h) && txn.AccDescPtr == access_of(h));
    CHECK_INT(CFE_TBL_TxnHandleAsULong(&txn), CFE_TBL_HANDLE_BASE + h);
    CHECK(CFE_TBL_RegRecIsMatch(txn.RegRecPtr, txn.RegId));
    CHECK_INT(txn.CallContext, CFE_TBL_TxnContext_OWNER_APP | CFE_TBL_TxnContext_ACCESSOR_APP);
    be(OTHER_APP);
    CHECK_INT(START(other, CFE_TBL_TxnContext_ACCESSOR_APP), CFE_SUCCESS);
    CHECK_INT(txn.RegLockCount, 1);
    CFE_TBL_TxnFinish(&txn);
    CHECK_INT(txn.CallContext, CFE_TBL_TxnContext_ACCESSOR_APP);
    be(SERVICE);
    CHECK_INT(START(@{h|other}@, CFE_TBL_TxnContext_ALL), CFE_SUCCESS); /* the table service may do anything */
    CFE_TBL_TxnFinish(&txn);
    CHECK_INT(txn.CallContext, CFE_TBL_TxnContext_TABLE_SERVICES);
}
TEST(CFE_TBL_TxnStartFromHandle__refuses_those_who_may_not)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), other = shared("UNIT.T");
    be(OTHER_APP);
    CHECK_INT(START(other, CFE_TBL_TxnContext_OWNER_APP), CFE_TBL_ERR_NO_ACCESS);
    CHECK_INT(txn.RegLockCount, 0);
    CHECK_PENDING(CFE_TBL_HANDLE_ACCESS_ERR_EID, CFE_TBL_ERR_NO_ACCESS, CFE_TBL_TxnContext_ACCESSOR_APP);
    CHECK_INT(START(h, CFE_TBL_TxnContext_ACCESSOR_APP), CFE_TBL_ERR_NO_ACCESS);
    CHECK_PENDING(CFE_TBL_HANDLE_ACCESS_ERR_EID, CFE_TBL_ERR_NO_ACCESS, 0);
    CHECK_INT(START(h, CFE_TBL_TxnContext_UNDEFINED), CFE_SUCCESS); /* anyone may */
    CFE_TBL_TxnFinish(&txn);
}
TEST(CFE_TBL_TxnStartFromHandle__refuses_a_handle_that_is_no_more)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK_INT(CFE_TBL_TxnStartFromHandle(&txn, CFE_TBL_HANDLEID_UNDEFINED, 0), CFE_TBL_ERR_INVALID_HANDLE);
    CHECK_INT(START(h + @{1|256}@, CFE_TBL_TxnContext_OWNER_APP), CFE_TBL_ERR_INVALID_HANDLE);
    CHECK_PENDING(CFE_TBL_NO_SUCH_TABLE_ERR_EID, CFE_TBL_ERR_INVALID_HANDLE, 0);
    CHECK_INT(txn.RegLockCount, 0);
    CFE_TBL_RegRecSetFree(record(h));
    CHECK_INT(START(h, CFE_TBL_TxnContext_ACCESSOR_APP), CFE_TBL_ERR_UNREGISTERED);
    CHECK_INT(txn.RegLockCount, 0);
    CFE_ES_TaskRecordSetFree(&CFE_ES_Global.TaskTable[UNIT_TASK]);
    CHECK_INT(START(h, CFE_TBL_TxnContext_ACCESSOR_APP), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(txn.RegLockCount, 0);
}
TEST(CFE_TBL_TxnStartFromName__locks_the_registry_for_the_table)
{
    tables_up();
    CFE_TBL_Handle_t h = table("@{LIMITS|GAINS}@", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_TxnStartFromName(&txn, "UNIT.@{LIMITS|GAINS}@", CFE_TBL_TxnContext_ALL), CFE_SUCCESS); CFE_TBL_TxnFinish(&txn));
    CHECK(txn.RegRecPtr == record(h) && CFE_RESOURCEID_TEST_EQUAL(txn.AppId, APPID(UNIT_APP)));
    CHECK_INT(CFE_TBL_TxnStartFromName(&txn, "@{LIMITS|UNIT.GAIN}@", CFE_TBL_TxnContext_UNDEFINED), CFE_TBL_ERR_INVALID_NAME);
    CHECK_PENDING(CFE_TBL_NO_SUCH_TABLE_ERR_EID, CFE_TBL_ERR_INVALID_NAME, 0);
    CHECK_INT(txn.RegLockCount, 0);
    CFE_ES_TaskRecordSetFree(&CFE_ES_Global.TaskTable[UNIT_TASK]);
    CHECK_INT(CFE_TBL_TxnStartFromName(&txn, "UNIT.@{LIMITS|GAINS}@", CFE_TBL_TxnContext_ALL), CFE_ES_ERR_RESOURCEID_NOT_VALID);
}

TEST(CFE_TBL_FindAccessDescHelper__takes_the_one_of_the_application)
{
    CFE_TBL_AccessDescriptor_t mine = { .AppId = APPID(UNIT_APP) }, other = { .AppId = APPID(OTHER_APP) };
    on_none();
    CFE_TBL_FindAccessDescHelper(&mine, &txn);
    CHECK(txn.AccDescPtr == NULL); /* it is free */
    mine.HandleId = other.HandleId = CFE_TBL_HANDLEID_C(CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + @{3|4}@));
    CFE_TBL_FindAccessDescHelper(&other, &txn);
    CHECK(txn.AccDescPtr == NULL);
    CFE_TBL_FindAccessDescHelper(&mine, &txn);
    CHECK(txn.AccDescPtr == &mine && CFE_TBL_HandleID_IsEqual(txn.Handle, mine.HandleId));
}
TEST(CFE_TBL_FindAccessDescriptorForSelf__looks_through_those_of_the_table)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), other = shared("UNIT.T");
    table("U", 8, CFE_TBL_OPT_DEFAULT);
    on_none()->RegRecPtr = record(h);
    CHECK_INT(CFE_TBL_FindAccessDescriptorForSelf(&txn), CFE_SUCCESS);
    CHECK(txn.AccDescPtr == access_of(h));
    on_none()->RegRecPtr = record(h);
    txn.AppId = APPID(OTHER_APP);
    CHECK_INT(CFE_TBL_FindAccessDescriptorForSelf(&txn), CFE_SUCCESS);
    CHECK(txn.AccDescPtr == access_of(other));
    on_none()->RegRecPtr = record(h);
    txn.AppId = APPID(@{5|SERVICE}@);
    CHECK_INT(CFE_TBL_FindAccessDescriptorForSelf(&txn), CFE_TBL_ERR_UNREGISTERED);
}
TEST(CFE_TBL_TxnGetNextNotification__tells_of_an_update)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK_INT(CFE_TBL_TxnGetNextNotification(on(h)), CFE_TBL_ERR_NEVER_LOADED);
    load(h, 1);
    CHECK_INT(CFE_TBL_TxnGetNextNotification(on(h)), CFE_TBL_INFO_UPDATED);
    access_of(h)->Updated = false;
    CHECK_INT(CFE_TBL_TxnGetNextNotification(on(h)), CFE_SUCCESS);
}

TEST(CFE_TBL_TxnAppNameCaller__asks_only_when_the_registry_is_free)
{
    tables_up();
    on_none()->RegLockCount = 1;
    CHECK_STR(CFE_TBL_TxnAppNameCaller(&txn), "[!LOCKED!]");
    txn.RegLockCount = 0;
    txn.AppId        = APPID(@{UNIT_APP|OTHER_APP}@);
    CHECK_STR(CFE_TBL_TxnAppNameCaller(&txn), "@{UNIT|OTHER}@");
    txn.RegLockCount = 1;
    CHECK_STR(CFE_TBL_TxnAppNameCaller(&txn), "@{UNIT|OTHER}@"); /* it knows by now */
}

TEST(CFE_TBL_TxnAddEvent__keeps_the_first_eight)
{
    on_none();
    for (int i = 0; i < 10; i++)
        CFE_TBL_TxnAddEvent(&txn, @{20|30}@ + i, -i, @{100|200}@ + i);
    CHECK_INT(txn.NumPendingEvents, 10);
    for (int i = 0; i < 8; i++)
        CHECK(txn.PendingEvents[i].EventId == @{20|30}@ + i && txn.PendingEvents[i].EventData1 == -i && txn.PendingEvents[i].EventData2 == @{100|200}@ + i);
}
TEST(CFE_TBL_TxnGetEventCount__is_their_number)
{
    txn.NumPendingEvents = @{3|9}@;
    CHECK_INT(CFE_TBL_TxnGetEventCount(&txn), @{3|9}@);
}
TEST(CFE_TBL_TxnClearEvents__forgets_them)
{
    txn.NumPendingEvents = @{3|9}@;
    CFE_TBL_TxnClearEvents(&txn);
    CHECK_INT(txn.NumPendingEvents, 0);
}
static int                       seen;
static CFE_TBL_TxnEventContext_t context;
static bool see(const CFE_TBL_TxnEvent_t *e, CFE_TBL_TxnEventContext_t *c)
{
    context = *c;
    seen    = seen * 10 + e->EventId;
    return e->EventId != @{2|3}@;
}
TEST(CFE_TBL_TxnProcessEvents__hands_over_each_in_turn)
{
    CFE_TBL_TxnEventContext_t c = { .Operation = "@{a|b}@" };
    on_none();
    CHECK_INT(CFE_TBL_TxnProcessEvents(&txn, see, &c), 0);
    for (int i = 1; i <= 3; i++)
        CFE_TBL_TxnAddEvent(&txn, i, 0, 0);
    CHECK_INT(CFE_TBL_TxnProcessEvents(&txn, see, &c), 2); /* one was not for it */
    CHECK_INT(seen, 123);
    CHECK_STR(context.Operation, "@{a|b}@");
    for (int i = 4; i <= 9; i++)
        CFE_TBL_TxnAddEvent(&txn, i, 0, 0);
    seen = 0;
    CHECK_INT(CFE_TBL_TxnProcessEvents(&txn, see, &c), 7);
    CHECK_INT(seen, 12345678); /* the ninth was not kept */
}
TEST(CFE_TBL_SendTransactionEvents__tells_what_who_and_which)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CFE_TBL_TxnAddEvent(on(h), @{4|5}@, 0, 0);
    CFE_TBL_SendTransactionEvents(&txn, "@{Eat|Sleep}@", see, &seen);
    CHECK_INT(seen, @{4|5}@);
    CHECK_STR(context.Operation, "@{Eat|Sleep}@");
    CHECK_STR(context.CallerName, "UNIT");
    CHECK_STR(context.TableName, "UNIT.T");
    CHECK(context.OperationDataPtr == &seen && context.RegRecPtr == record(h));
    CHECK_INT(txn.NumPendingEvents, 0);
    CFE_TBL_TxnAddEvent(on_none(), 1, 0, 0);
    CFE_TBL_SendTransactionEvents(&txn, "x", see, NULL);
    CHECK_STR(context.TableName, "[unknown]");
}
