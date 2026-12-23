#include "cfe/modules/tbl/fsw/src/cfe_tbl_registry.c"
#include "tbl.h"

static int32 fine(void *data) { (void)data; return 0; }
TEST(CFE_TBL_TxnLockRegistry__locks_it_once)
{
    tables_up();
    on_none();
    CHECK_WAITS(REGISTRY, CFE_TBL_TxnLockRegistry(&txn); CFE_TBL_TxnUnlockRegistry(&txn));
    for (int i = 0; i < @{2|4}@; i++)
        CFE_TBL_TxnLockRegistry(&txn);
    CHECK_INT(txn.RegLockCount, @{2|4}@);
    CFE_TBL_UnlockRegistry(); /* one is enough; a mutex still taken fails the test */
}
TEST(CFE_TBL_TxnUnlockRegistry__unlocks_it_at_the_last)
{
    tables_up();
    on_none();
    CFE_TBL_TxnLockRegistry(&txn), CFE_TBL_TxnLockRegistry(&txn);
    CFE_TBL_TxnUnlockRegistry(&txn);
    CHECK_INT(txn.RegLockCount, 1);
    CHECK_INT(OS_MutSemGive(REGISTRY), OS_SUCCESS); /* it was still taken */
    CHECK_INT(OS_MutSemTake(REGISTRY), OS_SUCCESS);
    CFE_TBL_TxnUnlockRegistry(&txn);
    CFE_TBL_TxnUnlockRegistry(&txn);
    CHECK_INT(txn.RegLockCount, 0);
}

TEST(CFE_TBL_TxnAllocateRegistryEntry__takes_a_free_record)
{
    tables_up();
    CFE_TBL_Global.LastRegId = CFE_ResourceId_FromInteger(CFE_TBL_REGID_BASE + @{7|100}@);
    CFE_TBL_RegistryRec_t *r = &CFE_TBL_Global.Registry[@{8|101}@];
    strcpy(r->Config.Name, "old");
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_TxnAllocateRegistryEntry(on_none()), CFE_SUCCESS));
    CHECK(txn.RegRecPtr == r && CFE_TBL_RegRecIsMatch(r, txn.RegId));
    CHECK_INT(CFE_TBL_REGID_INT(txn.RegId), CFE_TBL_REGID_BASE + @{8|101}@);
    CHECK_STR(CFE_TBL_RegRecGetName(r), "");
    for (int i = 1; i < CFE_PLATFORM_TBL_MAX_NUM_TABLES; i++)
        CHECK_INT(CFE_TBL_TxnAllocateRegistryEntry(&txn), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_TxnAllocateRegistryEntry(&txn), CFE_TBL_ERR_REGISTRY_FULL);
    CHECK(txn.RegRecPtr == NULL && !CFE_TBL_REGID_IS_VALID(txn.RegId));
}
TEST(CFE_TBL_TxnFindRegByName__fills_in_the_table)
{
    tables_up();
    CFE_TBL_Handle_t h = table("@{LIMITS|GAINS}@", 40, CFE_TBL_OPT_DEFAULT);
    CHECK_INT(CFE_TBL_TxnFindRegByName(on_none(), "UNIT.@{LIMITS|GAINS}@"), CFE_SUCCESS);
    CHECK(txn.RegRecPtr == record(h) && CFE_TBL_RegRecIsMatch(record(h), txn.RegId));
    CHECK_INT(CFE_TBL_TxnFindRegByName(on_none(), "UNIT.@{GAINS|LIMITS}@"), CFE_TBL_ERR_INVALID_NAME);
    CHECK(txn.RegRecPtr == NULL);
    CHECK_PENDING(CFE_TBL_NO_SUCH_TABLE_ERR_EID, CFE_TBL_ERR_INVALID_NAME, 0);
}
TEST(CFE_TBL_TxnCheckConfig__puts_the_request_into_a_configuration)
{
    CFE_TBL_TableConfig_t c = { "" };
    tables_up();
    CHECK_INT(CFE_TBL_TxnCheckConfig(on_none(), &c, "@{LIMITS|GAINS}@", CFE_TBL_OPT_@{DBL_BUFFER|CRITICAL}@, @{40|16384}@, fine), CFE_SUCCESS);
    CHECK_STR(c.Name, "UNIT.@{LIMITS|GAINS}@");
    CHECK(c.Size == @{40|16384}@ && c.ValidationFuncPtr == fine);
    CHECK(c.DoubleBuffered == @{true|false}@ && c.Critical == @{false|true}@ && !c.DumpOnly && !c.UserDefAddr);
    CHECK_INT(CFE_TBL_TxnCheckConfig(&txn, &c, "", 0, 40, fine), CFE_TBL_ERR_INVALID_NAME);
    CHECK_HAS(syslog_text(), "bad table name: ''");
    CHECK_INT(CFE_TBL_TxnCheckConfig(&txn, &c, "T", @{3|10}@, 40, fine), CFE_TBL_ERR_INVALID_OPTIONS);
    CHECK_HAS(syslog_text(), "bad TblOptionFlags combination for 'T' (0x@{3|a}@)");
    CHECK_INT(CFE_TBL_TxnCheckConfig(&txn, &c, "T", 0, @{0|16385}@, fine), CFE_TBL_ERR_INVALID_SIZE);
    CHECK_HAS(syslog_text(), "Table 'T' has invalid size (@{0|16385}@)");
}
TEST(CFE_TBL_TxnCheckDuplicateRegistration__knows_the_tables_already_there)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK_INT(CFE_TBL_TxnCheckDuplicateRegistration(on_none(), "UNIT.U", 8), CFE_SUCCESS);
    CHECK(txn.RegRecPtr != NULL && txn.RegRecPtr != record(h) && CFE_TBL_RegRecIsUsed(txn.RegRecPtr));
    CHECK_INT(CFE_TBL_TxnCheckDuplicateRegistration(on_none(), "UNIT.T", @{40|100}@), CFE_TBL_WARN_DUPLICATE);
    CHECK(txn.RegRecPtr == record(h) && txn.AccDescPtr == access_of(h));
    CHECK_INT(CFE_TBL_TxnCheckDuplicateRegistration(on_none(), "UNIT.T", @{41|99}@), CFE_TBL_ERR_DUPLICATE_DIFF_SIZE);
    CHECK_HAS(syslog_text(), "existing table ('UNIT.T') with different size(@{41!=40|99!=100}@)");
    on_none()->AppId = APPID(OTHER_APP);
    CHECK_INT(CFE_TBL_TxnCheckDuplicateRegistration(&txn, "UNIT.T", @{40|100}@), CFE_TBL_ERR_DUPLICATE_NOT_OWNED);
    CHECK_HAS(syslog_text(), "Registering Duplicate Table 'UNIT.T' owned by App(");
}

TEST(CFE_TBL_TxnConnectAccessDescriptor__joins_the_list_of_the_table)
{
    CFE_TBL_AccessDescriptor_t *a = &CFE_TBL_Global.Handles[@{99|200}@];
    tables_up();
    for (int i = 0; i < 3; i++)
    {
        CFE_TBL_Handle_t h = table(i ? i == 1 ? "B" : "C" : "A", 40, i == 2 ? CFE_TBL_OPT_DUMP_ONLY : CFE_TBL_OPT_DEFAULT);
        if (i == 1)
            load(h, 1);
        CFE_TBL_AccDescSetUsed(a, CFE_ResourceId_FromInteger(CFE_TBL_HANDLE_BASE + @{99|200}@));
        a->LockFlag = true, a->Updated = i != 1;
        on(h)->AccDescPtr = a;
        txn.AppId         = APPID(OTHER_APP);
        CHECK_WAITS(REGISTRY, CFE_TBL_TxnConnectAccessDescriptor(&txn));
        CHECK(CFE_RESOURCEID_TEST_EQUAL(a->AppId, APPID(OTHER_APP)) && CFE_TBL_REGID_EQ(a->RegIndex, txn.RegId) && !a->LockFlag);
        CHECK_INT(a->Updated, i == 1); /* there is something in it, which is news */
        CHECK(CFE_TBL_HandleID_IsEqual(record(h)->AccessList.Next, a->HandleId));
        CHECK(CFE_TBL_HandleID_IsEqual(a->Link.Next, access_of(h)->HandleId));
        CFE_TBL_HandleListRemoveLink(record(h), a);
    }
    a->Updated = true;
    txn.RegId  = CFE_TBL_REGID_UNDEFINED; /* the table went away */
    CFE_TBL_TxnConnectAccessDescriptor(&txn);
    CHECK(!a->Updated && !CFE_TBL_HandleLinkIsAttached(&a->Link));
}
TEST(CFE_TBL_TxnRemoveAccessLink__frees_a_table_that_nobody_needs)
{
    tables_up();
    CFE_TBL_Handle_t       h = table("T", @{40|100}@, CFE_TBL_OPT_@{DEFAULT|DBL_BUFFER}@), other = shared("UNIT.T");
    CFE_TBL_RegistryRec_t *r = record(h);
    load(h, 1), loading(h, 2);
    CHECK_INT(buffers_in_use(), @{1|0}@);
    CHECK_INT(CFE_TBL_TxnRemoveAccessLink(on(other)), CFE_SUCCESS);
    CHECK(CFE_TBL_RegRecIsUsed(r) && r->Buffers[0].BufferPtr != NULL);
    on(h);
    r->OwnerAppId = CFE_ES_APPID_UNDEFINED;
    CHECK_INT(CFE_TBL_TxnRemoveAccessLink(&txn), CFE_SUCCESS);
    CHECK(!CFE_TBL_RegRecIsUsed(r) && r->Buffers[0].BufferPtr == NULL && r->Buffers[1].BufferPtr == NULL);
    CHECK_INT(buffers_in_use(), 0);
}
TEST(CFE_TBL_TxnRemoveAccessLink__leaves_the_application_its_memory)
{
    char mine[@{40|100}@];
    tables_up();
    CFE_TBL_Handle_t h = table("T", sizeof mine, CFE_TBL_OPT_USR_DEF_ADDR);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_ADDRESS, mine), CFE_SUCCESS);
    CFE_TBL_RegistryRec_t *r = record(h);
    on(h);
    r->OwnerAppId = CFE_ES_APPID_UNDEFINED;
    CHECK_INT(CFE_TBL_TxnRemoveAccessLink(&txn), CFE_SUCCESS);
    CHECK(!CFE_TBL_RegRecIsUsed(r));
    CHECK_LACKS(syslog_text(), "PutPoolBuf");
}
TEST(CFE_TBL_TxnGetTableAddress__locks_the_active_buffer)
{
    void *at = &at;
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK_INT(CFE_TBL_TxnGetTableAddress(on(h), &at), CFE_TBL_ERR_NEVER_LOADED);
    CHECK(at == NULL && !access_of(h)->LockFlag);
    load(h, 1), load(h, @{5|6}@);
    CHECK_INT(CFE_TBL_TxnGetTableAddress(on(h), &at), CFE_TBL_INFO_UPDATED);
    CHECK(at != NULL && *(char *)at == @{5|6}@);
    CHECK(access_of(h)->LockFlag && CFE_TBL_LOADBUFFID_EQ(access_of(h)->BufferIndex, record(h)->Status.ActiveBufferId));
    CHECK_INT(CFE_TBL_TxnGetTableAddress(on(h), &at), CFE_SUCCESS); /* no longer news */
    record(h)->OwnerAppId = CFE_ES_APPID_UNDEFINED;
    CHECK_INT(CFE_TBL_TxnGetTableAddress(on(h), &at), CFE_TBL_ERR_UNREGISTERED);
    CHECK(at == NULL);
    CHECK_HAS(syslog_text(), "attempt to access unowned Tbl Handle=");
}
TEST(CFE_TBL_TxnGetTableStatus__tells_what_is_to_be_done)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK_INT(CFE_TBL_TxnGetTableStatus(on(h)), CFE_SUCCESS);
    record(h)->DumpControlId = CFE_TBL_DUMPCTRLID_C(CFE_ResourceId_FromInteger(CFE_TBL_DUMPCTRLID_BASE + @{1|2}@));
    CHECK_INT(CFE_TBL_TxnGetTableStatus(on(h)), CFE_TBL_INFO_DUMP_PENDING);
    CFE_TBL_LoadBuff_t *b = loading(h, 1);
    CHECK_INT(CFE_TBL_TxnGetTableStatus(on(h)), CFE_TBL_INFO_DUMP_PENDING);
    b->IsValid = b->ActivateReq = true;
    CHECK_INT(CFE_TBL_TxnGetTableStatus(on(h)), CFE_TBL_INFO_UPDATE_PENDING);
    record(h)->PendingValId = CFE_TBL_VALRESULTID_C(CFE_ResourceId_FromInteger(CFE_TBL_VALRESULTID_BASE + @{1|2}@));
    CHECK_INT(CFE_TBL_TxnGetTableStatus(on(h)), CFE_TBL_INFO_VALIDATION_PENDING);
}
