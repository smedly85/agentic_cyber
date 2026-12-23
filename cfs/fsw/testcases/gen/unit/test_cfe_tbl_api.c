#include "cfe/modules/tbl/fsw/src/cfe_tbl_api.c"
#define UNIT_STORE
#include "tbl.h"

static int   verdict, asked;
static int32 judge(void *data) { asked = *(char *)data; return verdict; }

TEST(CFE_TBL_Register__makes_a_table_of_the_application)
{
    CFE_TBL_Handle_t h, again;
    tables_up();
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_Register(&h, "@{LIMITS|GAINS}@", @{40|100}@, CFE_TBL_OPT_DBL_BUFFER, judge), CFE_SUCCESS));
    CFE_TBL_RegistryRec_t *r = record(h);
    CHECK_STR(r->Config.Name, "UNIT.@{LIMITS|GAINS}@");
    CHECK(r->Config.Size == @{40|100}@ && r->Config.DoubleBuffered && !r->Config.Critical && r->Config.ValidationFuncPtr == judge);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(r->OwnerAppId, APPID(UNIT_APP)) && CFE_RESOURCEID_TEST_EQUAL(access_of(h)->AppId, APPID(UNIT_APP)));
    CHECK(!access_of(h)->Updated);
    CHECK_INT(CFE_TBL_Register(&again, "@{LIMITS|GAINS}@", @{40|100}@, CFE_TBL_OPT_DBL_BUFFER, judge), CFE_TBL_WARN_DUPLICATE);
    CHECK_INT(again, h);
    CHECK_STR(event(CFE_TBL_REGISTER_ERR_EID), "");
}
TEST(CFE_TBL_Register__refuses_a_bad_request)
{
    CFE_TBL_Handle_t h = 5;
    tables_up();
    CHECK_INT(CFE_TBL_Register(NULL, "T", 40, 0, NULL), CFE_TBL_BAD_ARGUMENT);
    CHECK_INT(CFE_TBL_Register(&h, NULL, 40, 0, NULL), CFE_TBL_BAD_ARGUMENT);
    CHECK_INT(CFE_TBL_Register(&h, "@{T|U}@", @{0|16385}@, 0, NULL), CFE_TBL_ERR_INVALID_SIZE);
    CHECK_INT(h, CFE_TBL_BAD_TABLE_HANDLE);
    CHECK_STR(event(CFE_TBL_REGISTER_ERR_EID), "UNIT Failed to Register table '@{T|U}@', Status=0xCC000003");
    table("T", 40, 0);
    be(OTHER_APP);
    CHECK_INT(CFE_TBL_Register(&h, "T", 40, 0, NULL), CFE_SUCCESS); /* OTHER.T is another one */
    CFE_ES_TaskRecordSetFree(&CFE_ES_Global.TaskTable[UNIT_TASK]);
    CHECK_INT(CFE_TBL_Register(&h, "T", 40, 0, NULL), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(h, CFE_TBL_BAD_TABLE_HANDLE);
    CHECK_HAS(syslog_text(), "Bad AppId(");
}
TEST(CFE_TBL_Register__needs_a_record_and_a_handle)
{
    char             name[16];
    CFE_TBL_Handle_t h;
    tables_up();
    for (int i = 0; i < CFE_PLATFORM_TBL_MAX_NUM_TABLES; i++)
        snprintf(name, sizeof name, "T%d", i), table(name, 8, @{CFE_TBL_OPT_DEFAULT|CFE_TBL_OPT_USR_DEF_ADDR}@);
    CHECK_INT(CFE_TBL_Register(&h, "MORE", 8, 0, NULL), CFE_TBL_ERR_REGISTRY_FULL);
    while (CFE_ResourceId_IsDefined(CFE_TBL_GetNextTableHandle()))
        shared("UNIT.T@{5|6}@");
    CFE_TBL_RegRecSetFree(record(@{7|8}@));
    CHECK_INT(CFE_TBL_Register(&h, "MORE", 8, 0, NULL), CFE_TBL_ERR_HANDLES_FULL);
}
TEST(CFE_TBL_Register__restores_a_critical_table)
{
    CFE_TBL_Handle_t h;
    tables_up();
    h = table("T", @{40|100}@, CFE_TBL_OPT_CRITICAL);
    CHECK(record(h)->Config.Critical);
    load(h, @{5|6}@);
    CHECK_INT(CFE_TBL_Unregister(h), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_Register(&h, "T", @{40|100}@, CFE_TBL_OPT_CRITICAL, NULL), CFE_TBL_INFO_RECOVERED_TBL);
    CHECK(value_of(h) == @{5|6}@ && record(h)->Config.Critical);
}
TEST(CFE_TBL_Register__goes_on_without_the_critical_data_store)
{
    CFE_TBL_Handle_t h;
    tables_up();
    store_limit = 0;
    CHECK_INT(CFE_TBL_Register(&h, "@{T|U}@", 40, CFE_TBL_OPT_CRITICAL, NULL), CFE_TBL_WARN_NOT_CRITICAL);
    CHECK(record(h)->Config.Size == 40 && !record(h)->Config.Critical);
    CHECK_HAS(syslog_text(), "' as a CDS (ErrCode=0x");
}
static int tables_in_use(void)
{
    int n = 0;
    for (int i = 0; i < CFE_PLATFORM_TBL_MAX_NUM_TABLES; i++)
        n += CFE_TBL_RegRecIsUsed(&CFE_TBL_Global.Registry[i]);
    return n;
}
TEST(CFE_TBL_Register__needs_memory)
{
    CFE_TBL_Handle_t h = 0;
    char             name[16];
    int32            status = CFE_SUCCESS;
    tables_up();
    for (int i = 0; i < 40 && status == CFE_SUCCESS; i++)
        snprintf(name, sizeof name, "T%d", i), status = CFE_TBL_Register(&h, name, @{16384|16000}@, CFE_TBL_OPT_@{DEFAULT|DBL_BUFFER}@, NULL);
    CHECK(status < 0);
    CHECK_INT(h, CFE_TBL_BAD_TABLE_HANDLE);
}
TEST_XFAIL(CFE_TBL_Register__leaves_nothing_behind_when_it_fails, "the registry record and handle taken for a table without memory are never freed")
{
    CFE_TBL_Handle_t h      = 0;
    char             name[16];
    int              i;
    tables_up();
    for (i = 0; i < 40; i++)
        if (snprintf(name, sizeof name, "T%d", i), CFE_TBL_Register(&h, name, @{16384|16000}@, 0, NULL) != CFE_SUCCESS)
            break;
    CHECK_INT(tables_in_use(), i);
}
TEST_XFAIL(CFE_TBL_Register__leaves_a_table_that_was_not_restored_ready_to_load, "a critical table never loaded before a restart is left with a load in progress, so its application cannot load it")
{
    CFE_TBL_Handle_t h;
    tables_up();
    h = table("T", @{40|100}@, CFE_TBL_OPT_CRITICAL);
    CHECK_INT(CFE_TBL_Unregister(h), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_Register(&h, "T", @{40|100}@, CFE_TBL_OPT_CRITICAL, NULL), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_ADDRESS, filled(1)), CFE_SUCCESS);
}

TEST(CFE_TBL_Load__fills_the_table_from_memory)
{
    tables_up();
    validation         = judge;
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_@{DEFAULT|DBL_BUFFER}@);
    for (int i = 1; i < 4; i++)
    {
        CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_ADDRESS, filled(@{i|10 * i}@)), CFE_SUCCESS));
        CHECK_INT(value_of(h), @{i|10 * i}@);
        CHECK_INT(asked, @{i|10 * i}@);
        CHECK_HAS(event(CFE_TBL_LOAD_SUCCESS_INF_EID), "Successfully loaded 'UNIT.T' from 'Addr 0x");
        CHECK(access_of(h)->Updated && !CFE_TBL_RegRecIsLoadInProgress(record(h)));
        CHECK_INT(buffers_in_use(), 0);
    }
    CHECK(CFE_TBL_REGID_EQ(CFE_TBL_Global.LastTblUpdated, access_of(h)->RegIndex));
}
TEST(CFE_TBL_Load__fills_the_table_from_a_file)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    file("UNIT.T", 0, @{40|100}@, @{40|100}@, 1);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_FILE, "/cf/t.tbl"), CFE_SUCCESS);
    CHECK_INT(value_of(h), 1);
    CHECK_STR(record(h)->Status.LastFileLoaded, "/cf/t.tbl");
    CHECK_STR(event(CFE_TBL_LOAD_SUCCESS_INF_EID), "Successfully loaded 'UNIT.T' from '/cf/t.tbl'");
    file("UNIT.T", @{8|20}@, 4, 4, 2);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_FILE, "/cf/t.tbl"), CFE_TBL_WARN_PARTIAL_LOAD);
    const char *data = CFE_TBL_GetActiveBuffer(record(h))->BufferPtr;
    CHECK(data[@{7|19}@] == 1 && data[@{8|20}@] == 2 && data[@{11|23}@] == 2 && data[@{12|24}@] == 1);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_FILE, "/cf/none.tbl"), CFE_TBL_ERR_ACCESS);
    CHECK_INT(buffers_in_use(), 0);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
}
TEST(CFE_TBL_Load__keeps_the_old_content_if_the_new_is_not_valid)
{
    tables_up();
    validation         = judge;
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_@{DEFAULT|DBL_BUFFER}@);
    load(h, 1);
    verdict = @{-5|-77}@;
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_ADDRESS, filled(2)), @{-5|-77}@);
    CHECK_HAS(event(CFE_TBL_VALIDATION_ERR_EID), "Load,app=UNIT,tbl=UNIT.T:Validation func reports table invalid (Stat=");
    verdict = @{5|77}@;
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_ADDRESS, filled(3)), CFE_STATUS_VALIDATION_FAILURE);
    CHECK_HAS(event(CFE_TBL_LOAD_VAL_ERR_EID), ":Validation func return code invalid (Stat=@{5|4d}@)");
    CHECK_INT(value_of(h), 1);
    CHECK(!CFE_TBL_RegRecIsLoadInProgress(record(h)));
    CHECK_INT(buffers_in_use(), 0);
}
TEST(CFE_TBL_Load__refuses_what_may_not_be_loaded)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), d = table("D", 8, CFE_TBL_OPT_DUMP_ONLY), other = shared("UNIT.T");
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_ADDRESS, NULL), CFE_TBL_BAD_ARGUMENT);
    CHECK_INT(CFE_TBL_Load(h, @{7|99}@, filled(1)), CFE_TBL_ERR_ILLEGAL_SRC_TYPE);
    CHECK_STR(event(CFE_TBL_LOAD_TYPE_ERR_EID), "Load,app=UNIT,tbl=UNIT.T:Attempted to load from illegal source type=@{7|99}@");
    CHECK_INT(CFE_TBL_Load(d, CFE_TBL_SRC_ADDRESS, filled(1)), CFE_TBL_ERR_DUMP_ONLY);
    be(OTHER_APP);
    CHECK_INT(CFE_TBL_Load(other, CFE_TBL_SRC_ADDRESS, filled(1)), CFE_TBL_ERR_NO_ACCESS);
    CHECK_STR(event(CFE_TBL_HANDLE_ACCESS_ERR_EID), "Load,app=OTHER,tbl=UNIT.T:No access to Tbl Handle");
    be(UNIT_APP);
    CHECK_INT(value_of(h), -1);
    loading(h, 2);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_ADDRESS, filled(1)), CFE_TBL_ERR_LOAD_IN_PROGRESS);
    CHECK(CFE_TBL_RegRecIsLoadInProgress(record(h))); /* that one goes on */
}
TEST(CFE_TBL_Load__takes_the_memory_of_the_application)
{
    char  mine[@{40|100}@];
    void *at;
    tables_up();
    CFE_TBL_Handle_t h = table("T", sizeof mine, CFE_TBL_OPT_USR_DEF_ADDR);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_ADDRESS, mine), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_GetAddress(&at, h), CFE_TBL_INFO_UPDATED);
    CHECK(at == mine);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_ADDRESS, mine), CFE_TBL_ERR_DUMP_ONLY);
}
TEST(CFE_TBL_Load__waits_for_a_reader)
{
    void *at;
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), other = shared("UNIT.T");
    load(h, 1), load(h, 2);
    be(OTHER_APP);
    CHECK_INT(CFE_TBL_GetAddress(&at, other), CFE_TBL_INFO_UPDATED);
    be(UNIT_APP);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_ADDRESS, filled(@{3|4}@)), CFE_TBL_INFO_TABLE_LOCKED);
    CHECK_HAS(event(CFE_TBL_UPDATE_ERR_EID), "Failed to update 'UNIT.T'");
    CHECK_INT(*(char *)at, 2);
    be(OTHER_APP);
    CHECK_INT(CFE_TBL_ReleaseAddress(other), CFE_SUCCESS);
    be(UNIT_APP);
    CHECK_INT(CFE_TBL_Update(h), CFE_SUCCESS); /* now it can */
    CHECK_INT(*(char *)at, @{3|4}@);
}

TEST(CFE_TBL_Update__brings_in_what_was_loaded)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_@{DEFAULT|DBL_BUFFER}@), other = shared("UNIT.T");
    load(h, 1);
    CHECK_INT(CFE_TBL_Update(h), CFE_TBL_INFO_NO_UPDATE_PENDING);
    CHECK_STR(event(CFE_TBL_UPDATE_SUCCESS_INF_EID), "");
    CHECK_STR(event(CFE_TBL_UPDATE_ERR_EID), "");
    loading(h, @{2|3}@);
    CFE_TBL_Global.LastTblUpdated = CFE_TBL_REGID_UNDEFINED;
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_Update(h), CFE_SUCCESS));
    CHECK_INT(value_of(h), @{2|3}@);
    CHECK_STR(event(CFE_TBL_UPDATE_SUCCESS_INF_EID), "UNIT Successfully Updated 'UNIT.T'");
    CHECK(CFE_TBL_REGID_EQ(CFE_TBL_Global.LastTblUpdated, access_of(h)->RegIndex) && access_of(other)->Updated);
    be(OTHER_APP);
    CHECK_INT(CFE_TBL_Update(other), CFE_TBL_ERR_NO_ACCESS);
    CHECK_STR(event(CFE_TBL_UPDATE_ERR_EID), "OTHER Failed to update table, Status=0xCC000008");
    CHECK_HAS(syslog_text(), "does not have access to Tbl Handle=");
}

/* Ask for the active or inactive table to be validated. */
static CFE_TBL_ValidationResult_t *ask(CFE_TBL_Handle_t h, int which)
{
    CFE_TBL_ValidationResult_t *v = CFE_TBL_TxnSetupValidationRequest(on(h), which);
    CHECK(v != NULL);
    return v;
}
TEST(CFE_TBL_Validate__asks_the_function_of_the_application)
{
    tables_up();
    validation         = judge;
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_@{DEFAULT|DBL_BUFFER}@);
    load(h, 1);
    CHECK_INT(CFE_TBL_Validate(h), CFE_TBL_INFO_NO_VALIDATION_PENDING);
    CFE_TBL_ValidationResult_t *v = ask(h, CFE_TBL_BufferSelect_ACTIVE);
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_Validate(h), CFE_SUCCESS));
    CHECK(asked == 1 && v->State == CFE_TBL_VALIDATION_PERFORMED && v->Result == 0);
    CHECK_STR(event(CFE_TBL_VALIDATION_INF_EID), "UNIT validation successful for active 'UNIT.T'");
    CFE_TBL_LoadBuff_t *b = loading(h, @{2|3}@);
    v = ask(h, CFE_TBL_BufferSelect_INACTIVE);
    CHECK_INT(CFE_TBL_Validate(h), CFE_SUCCESS);
    CHECK(asked == @{2|3}@ && b->IsValid && v->State == CFE_TBL_VALIDATION_PERFORMED);
    CHECK_STR(event(CFE_TBL_VALIDATION_INF_EID), "UNIT validation successful for inactive 'UNIT.T'");
    CHECK_INT(CFE_TBL_Validate(h), CFE_TBL_INFO_NO_VALIDATION_PENDING);
}
TEST(CFE_TBL_Validate__tells_of_a_bad_table)
{
    tables_up();
    validation         = judge;
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1);
    CFE_TBL_LoadBuff_t *b = loading(h, 2);
    for (int i = 0; i < 2; i++)
    {
        verdict                       = i ? @{5|77}@ : @{-1|-2}@;
        b->IsValid                    = true;
        CFE_TBL_ValidationResult_t *v = ask(h, CFE_TBL_BufferSelect_INACTIVE);
        CHECK_INT(CFE_TBL_Validate(h), CFE_SUCCESS);
        CHECK(v->Result == verdict && v->State == CFE_TBL_VALIDATION_PERFORMED && !b->IsValid);
        CHECK_HAS(event(CFE_TBL_VALIDATION_ERR_EID), "UNIT validation failed for ");
        CHECK_HAS(event(CFE_TBL_VALIDATION_ERR_EID), i ? "Status=0x000000@{05|4D}@" : "Status=0xFFFFFFF@{F|E}@");
        CHECK_INT(occurrences(syslog_text(), "Validation func return code invalid"), i);
    }
    CFE_TBL_ValidationResult_t *v = ask(h, CFE_TBL_BufferSelect_INACTIVE);
    CFE_TBL_DiscardWorkingBuffer(record(h)); /* the load is aborted */
    asked = 0;
    CHECK_INT(CFE_TBL_Validate(h), CFE_SUCCESS);
    CHECK(asked == 0 && v->Result == -1);
    record(h)->Config.ValidationFuncPtr = judge;
    v                                   = ask(h, CFE_TBL_BufferSelect_ACTIVE);
    record(h)->Config.ValidationFuncPtr = NULL;
    CHECK_INT(CFE_TBL_Validate(h), CFE_SUCCESS);
    CHECK(asked == 0 && v->Result == 0);
    be(OTHER_APP);
    CHECK_INT(CFE_TBL_Validate(h), CFE_TBL_ERR_NO_ACCESS);
    CHECK_HAS(syslog_text(), "does not have access to Tbl Handle=");
}
TEST_XFAIL(CFE_TBL_Validate__names_the_bad_table, "the event has the table's name and the buffer's in each other's place")
{
    tables_up();
    validation         = judge;
    CFE_TBL_Handle_t h = table("@{T|U}@", 40, CFE_TBL_OPT_DEFAULT);
    load(h, 1);
    verdict = -1;
    ask(h, CFE_TBL_BufferSelect_ACTIVE);
    CHECK_INT(CFE_TBL_Validate(h), CFE_SUCCESS);
    CHECK_STR(event(CFE_TBL_VALIDATION_ERR_EID), "UNIT validation failed for active 'UNIT.@{T|U}@', Status=0xFFFFFFFF");
}

TEST(CFE_TBL_GetAddress__gives_the_present_content)
{
    void *at = &at;
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK_INT(CFE_TBL_GetAddress(NULL, h), CFE_TBL_BAD_ARGUMENT);
    CHECK_INT(CFE_TBL_GetAddress(&at, h), CFE_TBL_ERR_NEVER_LOADED);
    CHECK(at == NULL);
    load(h, @{5|6}@);
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_GetAddress(&at, h), CFE_TBL_INFO_UPDATED));
    CHECK(at != NULL && *(char *)at == @{5|6}@ && access_of(h)->LockFlag);
    CHECK_INT(CFE_TBL_GetAddress(&at, h), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_GetAddress(&at, h + 1), CFE_TBL_ERR_INVALID_HANDLE);
    CHECK(at == NULL);
    CHECK_HAS(syslog_text(), "CFE_TBL_GetAddress: Bad AppId=");
}
TEST(CFE_TBL_ReleaseAddress__lets_others_change_it)
{
    void *at;
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK_INT(CFE_TBL_ReleaseAddress(h), CFE_TBL_ERR_NEVER_LOADED);
    load(h, 1);
    CHECK_INT(CFE_TBL_GetAddress(&at, h), CFE_TBL_INFO_UPDATED);
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_ReleaseAddress(h), CFE_SUCCESS));
    CHECK(!access_of(h)->LockFlag);
    access_of(h)->Updated = true;
    CHECK_INT(CFE_TBL_ReleaseAddress(h), CFE_TBL_INFO_UPDATED);
    be(OTHER_APP);
    CHECK_INT(CFE_TBL_ReleaseAddress(h), CFE_TBL_ERR_NO_ACCESS);
    CHECK_HAS(syslog_text(), "does not have access to Tbl Handle=");
}
TEST(CFE_TBL_GetStatus__tells_what_is_to_be_done)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_GetStatus(h), CFE_SUCCESS));
    load(h, 1);
    CFE_TBL_LoadBuff_t *b = loading(h, 2);
    CHECK_INT(CFE_TBL_GetStatus(h), CFE_SUCCESS);
    b->IsValid = b->ActivateReq = true;
    CHECK_INT(CFE_TBL_GetStatus(h), CFE_TBL_INFO_UPDATE_PENDING);
    CHECK_INT(CFE_TBL_GetStatus(h + @{1|7}@), CFE_TBL_ERR_INVALID_HANDLE);
    CHECK_HAS(syslog_text(), "does not have access to Tbl Handle=");
}
TEST(CFE_TBL_Manage__does_what_is_to_be_done)
{
    tables_up();
    validation         = judge;
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), d = table("D", @{8|9}@, CFE_TBL_OPT_DUMP_ONLY);
    CHECK_INT(CFE_TBL_Manage(h), CFE_SUCCESS);
    load(h, 1);
    CFE_TBL_LoadBuff_t         *b = loading(h, 2);
    CFE_TBL_ValidationResult_t *v = ask(h, CFE_TBL_BufferSelect_INACTIVE);
    CHECK_INT(CFE_TBL_Manage(h), CFE_SUCCESS);
    CHECK(asked == 2 && v->State == CFE_TBL_VALIDATION_PERFORMED && b->IsValid);
    CHECK_INT(value_of(h), 1);
    ask(h, CFE_TBL_BufferSelect_INACTIVE);
    b->ActivateReq = true;
    CHECK_INT(CFE_TBL_Manage(h), CFE_TBL_INFO_UPDATED); /* first the one, then the other */
    CHECK_INT(value_of(h), 2);
    CFE_TBL_DumpControl_t *c = dumping(d);
    CHECK_INT(CFE_TBL_Manage(d), CFE_SUCCESS);
    CHECK_INT(c->State, CFE_TBL_DUMP_PERFORMED);
    CHECK_INT(CFE_TBL_Manage(h + 9), CFE_TBL_ERR_INVALID_HANDLE);
    CFE_TBL_Handle_t other = shared("UNIT.T");
    ask(h, CFE_TBL_BufferSelect_ACTIVE);
    be(OTHER_APP);
    CHECK_INT(CFE_TBL_Manage(other), CFE_TBL_ERR_NO_ACCESS); /* that is for the owner */
}

TEST(CFE_TBL_DumpToBuffer__takes_the_picture_asked_for)
{
    tables_up();
    CFE_TBL_Handle_t h = dump_only("T", @{40|100}@, 1);
    CHECK_INT(CFE_TBL_DumpToBuffer(h), CFE_TBL_INFO_NO_DUMP_PENDING);
    CHECK_LACKS(syslog_text(), "stale");
    CFE_TBL_DumpControl_t *c = dumping(h);
    memset(CFE_TBL_GetActiveBuffer(record(h))->BufferPtr, @{5|6}@, @{40|100}@);
    CHECK_INT(c->State, CFE_TBL_DUMP_PENDING);
    CFE_TBL_DumpCtrlId_t id = record(h)->DumpControlId;
    CHECK_WAITS(REGISTRY, CHECK_INT(CFE_TBL_DumpToBuffer(h), CFE_SUCCESS));
    CHECK_INT(c->State, CFE_TBL_DUMP_PERFORMED);
    CHECK_INT(value_in(c->DumpBufferPtr), @{5|6}@);
    CFE_TBL_DumpCtrlBlockSetFree(c); /* it is written */
    record(h)->DumpControlId = id;
    CHECK_INT(CFE_TBL_DumpToBuffer(h), CFE_TBL_INFO_NO_DUMP_PENDING);
    CHECK_HAS(syslog_text(), "had stale dump request pending on 0x");
    CHECK(!CFE_TBL_DUMPCTRLID_IS_VALID(record(h)->DumpControlId));
    CHECK_INT(CFE_TBL_DumpToBuffer(h + 1), CFE_TBL_ERR_INVALID_HANDLE);
    CHECK_HAS(syslog_text(), "does not have access to Tbl Handle=0x");
}
TEST_XFAIL(CFE_TBL_DumpToBuffer__takes_it_once, "until the picture is written to its file the dump still counts as pending, and taking it again fails")
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DUMP_ONLY);
    dumping(h);
    CHECK_INT(CFE_TBL_DumpToBuffer(h), CFE_SUCCESS);
    CHECK(CFE_TBL_@{DumpToBuffer|Manage}@(h) >= CFE_SUCCESS);
}
TEST(CFE_TBL_NotifyOtherAppHelper__spares_the_caller)
{
    CFE_TBL_AccessDescriptor_t a = { .AppId = APPID(UNIT_APP) };
    CFE_TBL_NotifyOtherAppHelper(&a, on_none());
    CHECK(!a.Updated);
    a.AppId = APPID(@{3|OTHER_APP}@);
    CFE_TBL_NotifyOtherAppHelper(&a, &txn);
    CHECK(a.Updated);
}
