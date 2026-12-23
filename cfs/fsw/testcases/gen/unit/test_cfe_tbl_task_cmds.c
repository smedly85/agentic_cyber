#include "cfe/modules/tbl/fsw/src/cfe_tbl_task_cmds.c"
#define UNIT_STORE
#define COUNTS CFE_TBL_Global
#include "tbl.h"

#define NAMED(type, name) (&(type) { .Payload.TableName = name })
static int32 fine(void *data) { (void)data; return 0; }
static int32 bad(void *data) { (void)data; return @{-5|-6}@; }

TEST(CFE_TBL_TranslateCmdProcRet__counts)
{
    tables_up();
    CHECK_ANSWER(CHECK_INT(CFE_TBL_TranslateCmdProcRet(CFE_TBL_CmdProcRet_INC_CMD_CTR), CFE_SUCCESS), 1, 0, 0, "");
    CHECK_ANSWER(CHECK_INT(CFE_TBL_TranslateCmdProcRet(CFE_TBL_CmdProcRet_INC_ERR_CTR), CFE_SUCCESS), 0, 1, 0, "");
    CHECK_ANSWER(CHECK_INT(CFE_TBL_TranslateCmdProcRet(CFE_TBL_CmdProcRet_DONT_INC_CTR), CFE_SUCCESS), 0, 0, 0, "");
}
TEST(CFE_TBL_NoopCmd__tells_the_version)
{
    tables_up();
    CHECK_DONE(CFE_TBL_NoopCmd(NULL), CFE_TBL_NOOP_INF_EID, "No-op Cmd Rcvd: CFE_TBL ");
}
TEST(CFE_TBL_ResetCountersCmd__clears_them)
{
    tables_up();
    COUNTS.CommandCounter = COUNTS.CommandErrorCounter = COUNTS.SuccessValCounter = COUNTS.FailedValCounter = COUNTS.NumValRequests = @{5|6}@;
    COUNTS.ValidationCounter = @{7|300}@;
    CHECK_INT(CFE_TBL_ResetCountersCmd(NULL), CFE_SUCCESS);
    CHECK(!COUNTS.CommandCounter && !COUNTS.CommandErrorCounter && !COUNTS.SuccessValCounter && !COUNTS.FailedValCounter && !COUNTS.NumValRequests && !COUNTS.ValidationCounter);
    CHECK_STR(event(CFE_TBL_RESET_INF_EID), "Reset Counters command");
}

static CFE_TBL_LoadCmd_t the_file = { .Payload.LoadFilename = "/cf/t.tbl" };
TEST(CFE_TBL_LoadCmd__puts_the_file_into_the_inactive_buffer)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_@{DEFAULT|DBL_BUFFER}@);
    load(h, 1);
    file("UNIT.T", 0, @{40|100}@, @{40|100}@, 2);
    CHECK_WAITS(REGISTRY, CHECK_DONE(CFE_TBL_LoadCmd(&the_file), CFE_TBL_FILE_LOADED_INF_EID, "file=/cf/t.tbl,tbl=UNIT.T:Successful load into working buffer"));
    CFE_TBL_LoadBuff_t *b = CFE_TBL_GetLoadInProgressBuffer(record(h));
    CHECK(value_of(h) == 1 && value_in(b) == 2 && b->IsValid && !b->ActivateReq);
    CHECK_STR(CFE_TBL_Global.HkPacket.Payload.LastFileLoaded, "/cf/t.tbl");
    CHECK_STR(CFE_TBL_Global.HkPacket.Payload.LastTableLoaded, "UNIT.T");
}
TEST(CFE_TBL_LoadCmd__refuses_a_wrong_file)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), u = table("U", 8, 0), v = table("V", 8, 0);
    CHECK_REFUSED(CFE_TBL_LoadCmd(&the_file), CFE_TBL_FILE_ACCESS_ERR_EID, "file=/cf/t.tbl,tbl=[unknown]:Unable to open");
    file("UNIT.@{X|TT}@", 0, 8, 8, 1);
    CHECK_REFUSED(CFE_TBL_LoadCmd(&the_file), CFE_TBL_NO_SUCH_TABLE_ERR_EID, "Tbl Hdr has invalid name: 'UNIT.@{X|TT}@'");
    file("UNIT.T", 4, 8, 8, 1);
    CHECK_REFUSED(CFE_TBL_LoadCmd(&the_file), CFE_TBL_PARTIAL_LOAD_ERR_EID, "tbl=UNIT.T:partial load for uninitialized table");
    file("UNIT.U", 0, 8, 7, 1);
    CHECK_REFUSED(CFE_TBL_LoadCmd(&the_file), CFE_TBL_FILE_INCOMPLETE_ERR_EID, "tbl=UNIT.U:Incomplete load");
    file("UNIT.V", 0, 8, 8, 1);
    loading(v, 5);
    CHECK_REFUSED(CFE_TBL_LoadCmd(&the_file), CFE_TBL_LOAD_IN_PROGRESS_ERR_EID, "tbl=UNIT.V:Load already in progress");
    CHECK(!CFE_TBL_RegRecIsTableLoaded(record(h)) && !CFE_TBL_RegRecIsTableLoaded(record(u)));
    CHECK_STR(CFE_TBL_Global.HkPacket.Payload.LastFileLoaded, "");
}
TEST_XFAIL(CFE_TBL_LoadCmd__closes_the_file, "it never does, so each load command uses up a file descriptor until none is left")
{
    tables_up();
    table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    file("UNIT.T", 0, @{40|100}@, @{40|99}@, 2);
    CFE_TBL_LoadCmd(&the_file);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
}
TEST_XFAIL(CFE_TBL_LoadCmd__can_be_tried_again, "after a file that was too short the load stays in progress, and the right file is refused")
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1);
    file("UNIT.T", 0, @{40|100}@, @{39|50}@, 2);
    CHECK_REFUSED(CFE_TBL_LoadCmd(&the_file), CFE_TBL_FILE_INCOMPLETE_ERR_EID, "Incomplete load");
    file("UNIT.T", 0, @{40|100}@, @{40|100}@, 2);
    CHECK_DONE(CFE_TBL_LoadCmd(&the_file), CFE_TBL_FILE_LOADED_INF_EID, "Successful load");
}
TEST(CFE_TBL_AbortLoadCmd__drops_a_load)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    table("D", 8, CFE_TBL_OPT_DUMP_ONLY);
    load(h, 1), loading(h, 2);
    CHECK_DONE(CFE_TBL_AbortLoadCmd(NAMED(CFE_TBL_AbortLoadCmd_t, "UNIT.T")), CFE_TBL_LOAD_ABORT_INF_EID, "Table Load Aborted for 'UNIT.T'");
    CHECK_INT(buffers_in_use(), 0);
    CHECK_REFUSED(CFE_TBL_AbortLoadCmd(NAMED(CFE_TBL_AbortLoadCmd_t, "UNIT.@{T|D}@")), CFE_TBL_LOAD_ABORT_ERR_EID, "Cannot abort load of 'UNIT.@{T|D}@'. No load started.");
    CHECK_REFUSED(CFE_TBL_AbortLoadCmd(NAMED(CFE_TBL_AbortLoadCmd_t, "@{T|UNIT.X}@")), CFE_TBL_NO_SUCH_TABLE_ERR_EID, "Unable to locate '@{T|UNIT.X}@' in Table Registry");
}
TEST(CFE_TBL_ActivateCmd__asks_the_owner_to_update)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1);
    CHECK_REFUSED(CFE_TBL_ActivateCmd(NAMED(CFE_TBL_ActivateCmd_t, "UNIT.T")), CFE_TBL_ACTIVATE_ERR_EID, "tbl=UNIT.T:Cannot activate table, No Inactive image available");
    CFE_TBL_LoadBuff_t *b = loading(h, 2);
    b->IsValid            = true;
    CHECK_WAITS(REGISTRY, CHECK_DONE(CFE_TBL_ActivateCmd(NAMED(CFE_TBL_ActivateCmd_t, "UNIT.T")), 0, ""));
    CHECK_STR(event(CFE_TBL_LOAD_PEND_REQ_INF_EID), "");
    CHECK_INT(CFE_TBL_GetStatus(h), CFE_TBL_INFO_UPDATE_PENDING);
    hear(0x1A00);
    record(h)->Notify = (CFE_TBL_TableUpdateNotify_t) { true, @{3|4}@, CFE_SB_ValueToMsgId(0x1A00), 5 };
    CHECK_DONE(CFE_TBL_ActivateCmd(NAMED(CFE_TBL_ActivateCmd_t, "UNIT.T")), CFE_TBL_LOAD_PEND_REQ_INF_EID, "Tbl Services notifying App that 'UNIT.T' has a load pending");
    CHECK(heard(0x1A00) != NULL);
    CHECK_REFUSED(CFE_TBL_ActivateCmd(NAMED(CFE_TBL_ActivateCmd_t, "UNIT.@{X|TT}@")), 0, "");
}
TEST(CFE_TBL_ValidateCmd__asks_the_owner_to_validate)
{
    CFE_TBL_ValidateCmd_t c = { .Payload = { CFE_TBL_BufferSelect_ACTIVE, "UNIT.T" } };
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1);
    CHECK_WAITS(REGISTRY, CHECK_DONE(CFE_TBL_ValidateCmd(&c), CFE_TBL_ASSUMED_VALID_INF_EID, "tbl=UNIT.T:No Validation Function"));
    record(h)->Config.ValidationFuncPtr = fine;
    CHECK_DONE(CFE_TBL_ValidateCmd(&c), 0, "");
    CHECK_STR(event(CFE_TBL_VAL_REQ_MADE_INF_EID), "");
    CHECK_INT(CFE_TBL_GetStatus(h), CFE_TBL_INFO_VALIDATION_PENDING);
    CHECK_INT(CFE_TBL_Global.NumValRequests, 1);
    CFE_TBL_ValidateCmd(&c);
    CHECK_HAS(event(CFE_TBL_VALIDATION_IN_PROGRESS_ERR_EID), "tbl=UNIT.T:Validation already in progress, id=");
    CHECK_INT(CFE_TBL_Global.NumValRequests, 1);
    CHECK_INT(CFE_TBL_Validate(h), CFE_SUCCESS);
    hear(0x1A00);
    record(h)->Notify = (CFE_TBL_TableUpdateNotify_t) { true, @{3|4}@, CFE_SB_ValueToMsgId(0x1A00), 5 };
    CHECK_DONE(CFE_TBL_ValidateCmd(&c), CFE_TBL_VAL_REQ_MADE_INF_EID, "Tbl Services issued validation request for 'UNIT.T'");
    CHECK(heard(0x1A00) != NULL);
    CHECK_INT(CFE_TBL_Validate(h), CFE_SUCCESS);
    c.Payload.ActiveTableFlag = @{CFE_TBL_BufferSelect_INACTIVE|7}@;
    CHECK_REFUSED(CFE_TBL_ValidateCmd(&c), CFE_TBL_ILLEGAL_BUFF_PARAM_ERR_EID, "Request had illegal buffer parameter (0x0000000@{0|7}@)");
    strcpy(c.Payload.TableName, "UNIT.@{X|TT}@");
    CHECK_REFUSED(CFE_TBL_ValidateCmd(&c), 0, "");
}

static CFE_TBL_DumpCmd_t dump = { .Payload = { CFE_TBL_BufferSelect_ACTIVE, "UNIT.T", "/cf/@{d|e}@.tbl" } };
TEST(CFE_TBL_DumpCmd__takes_a_picture_for_later)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1), load(h, 2);
    CHECK_WAITS(REGISTRY, CHECK_DONE(CFE_TBL_DumpCmd(&dump), 0, ""));
    load(h, 3); /* too late */
    CFE_TBL_DumpControl_t *c = NULL;
    for (int i = 0; i < 4; i++)
        if (CFE_TBL_DumpCtrlBlockIsUsed(&CFE_TBL_Global.DumpControlBlocks[i]))
            c = &CFE_TBL_Global.DumpControlBlocks[i];
    CHECK(c != NULL && c->State == CFE_TBL_DUMP_PERFORMED && value_in(c->DumpBufferPtr) == 2);
    CHECK_STR(c->DumpBufferPtr->DataSource, "/cf/@{d|e}@.tbl");
    dump.Payload.ActiveTableFlag = @{5|99}@;
    CHECK_REFUSED(CFE_TBL_DumpCmd(&dump), CFE_TBL_ILLEGAL_BUFF_PARAM_ERR_EID, "file=/cf/@{d|e}@.tbl:Cmd had illegal buffer parameter (0x000000@{05|63}@)");
    strcpy(dump.Payload.TableName, "UNIT.@{X|TT}@");
    CHECK_REFUSED(CFE_TBL_DumpCmd(&dump), CFE_TBL_NO_SUCH_TABLE_ERR_EID, "Unable to locate 'UNIT.@{X|TT}@' in Table Registry");
}
TEST_XFAIL(CFE_TBL_DumpCmd__dumps_a_table_loaded_once, "the first load marks the only buffer of the table as free, and the dump fails without an event")
{
    tables_up();
    load(table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), 1);
    CHECK_DONE(CFE_TBL_DumpCmd(&dump), 0, "");
}
TEST_XFAIL(CFE_TBL_DumpCmd__leaves_nothing_behind_when_it_fails, "without a shared buffer the control block it took stays in use, and after four such failures no table can be dumped")
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1), load(h, 2);
    use_up_buffers();
    CHECK_REFUSED(CFE_TBL_DumpCmd(&dump), CFE_TBL_NO_WORK_BUFFERS_ERR_EID, "No working buffers available");
    for (int i = 0; i < 4; i++)
        CHECK(!CFE_TBL_DumpCtrlBlockIsUsed(&CFE_TBL_Global.DumpControlBlocks[i]));
}
TEST_XFAIL(CFE_TBL_DumpCmd__saves_a_dump_only_table, "the size of its content is never set, so there is nothing in the file")
{
    void *at;
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DUMP_ONLY);
    CHECK_INT(CFE_TBL_GetAddress(&at, h), CFE_SUCCESS);
    memset(at, 7, @{40|100}@);
    CHECK_INT(CFE_TBL_ReleaseAddress(h), CFE_SUCCESS);
    CHECK_DONE(CFE_TBL_DumpCmd(&dump), 0, "");
    CHECK_INT(CFE_TBL_Manage(h), CFE_SUCCESS);
    mkdir("cf", 0700);
    CHECK_INT(CFE_TBL_SendHkCmd(NULL), CFE_SUCCESS);
    CHECK_HAS(event(CFE_TBL_WRITE_DUMP_INF_EID), "Successfully dumped table");
}

TEST(CFE_TBL_SendRegistryCmd__remembers_the_table)
{
    tables_up();
    CFE_TBL_Handle_t h = table("@{T|U}@", 40, CFE_TBL_OPT_DEFAULT);
    CHECK_WAITS(REGISTRY, CHECK_DONE(CFE_TBL_SendRegistryCmd(NAMED(CFE_TBL_SendRegistryCmd_t, "UNIT.@{T|U}@")), CFE_TBL_TLM_REG_CMD_INF_EID, "Table Registry entry for 'UNIT.@{T|U}@' will be telemetered"));
    CHECK(CFE_TBL_REGID_EQ(CFE_TBL_Global.HkTlmTblRegId, access_of(h)->RegIndex));
    CHECK_REFUSED(CFE_TBL_SendRegistryCmd(NAMED(CFE_TBL_SendRegistryCmd_t, "@{T|U}@")), CFE_TBL_NO_SUCH_TABLE_ERR_EID, "Unable to locate '@{T|U}@' in Table Registry");
}
TEST(CFE_TBL_GetTblRegData__describes_the_table)
{
    const CFE_TBL_TblRegPacket_Payload_t *p = &CFE_TBL_Global.TblRegPacket.Payload;
    tables_up();
    validation         = fine;
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DBL_BUFFER | CFE_TBL_OPT_@{CRITICAL|DEFAULT}@);
    file("UNIT.T", 0, @{40|100}@, @{40|100}@, 1);
    load(h, 2);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_FILE, "/cf/t.tbl"), CFE_SUCCESS);
    CFE_TBL_LoadBuff_t *a = CFE_TBL_GetActiveBuffer(record(h)), *b = loading(h, 3);
    b->IsValid = b->ActivateReq = true;
    CFE_TBL_Global.HkTlmTblRegId = access_of(h)->RegIndex;
    CHECK_WAITS(REGISTRY, CFE_TBL_GetTblRegData());
    CHECK_INT(CFE_ES_MEMOFFSET_TO_SIZET(p->Size), @{40|100}@);
    CHECK(p->Crc == a->Crc && p->Crc != 0 && p->FileTime.Seconds == a->FileTime.Seconds && p->TimeOfLastUpdate.Subseconds == record(h)->Status.TimeOfLastUpdate.Subseconds);
    CHECK(memcmp(&p->ActiveBufferAddr, &(CFE_ES_MemAddress_t) { CFE_ES_MEMADDRESS_C(a->BufferPtr) }, sizeof p->ActiveBufferAddr) == 0);
    CHECK(memcmp(&p->InactiveBufferAddr, &(CFE_ES_MemAddress_t) { CFE_ES_MEMADDRESS_C(b->BufferPtr) }, sizeof p->ActiveBufferAddr) == 0);
    CHECK(memcmp(&p->ValidationFuncPtr, &(CFE_ES_MemAddress_t) { CFE_ES_MEMADDRESS_C(fine) }, sizeof p->ActiveBufferAddr) == 0);
    CHECK(p->TableLoadedOnce && p->LoadPending && !p->DumpOnly && p->DoubleBuffered && p->Critical == @{true|false}@);
    CHECK_STR(p->Name, "UNIT.T");
    CHECK_STR(p->LastFileLoaded, "/cf/t.tbl");
    CHECK_STR(p->OwnerAppName, "UNIT");
    CFE_TBL_Global.HkTlmTblRegId = access_of(table("NEW", 8, CFE_TBL_OPT_DEFAULT))->RegIndex;
    CFE_TBL_GetTblRegData();
    CHECK_STR(p->Name, "UNIT.NEW");
    CHECK(!p->TableLoadedOnce && !p->LoadPending && !p->DoubleBuffered);
    CHECK(memcmp(&p->ActiveBufferAddr, &(CFE_ES_MemAddress_t) { 0 }, sizeof p->ActiveBufferAddr) == 0 && memcmp(&p->InactiveBufferAddr, &(CFE_ES_MemAddress_t) { 0 }, sizeof p->ActiveBufferAddr) == 0);
    CFE_TBL_Global.HkTlmTblRegId = CFE_TBL_REGID_UNDEFINED;
    CFE_TBL_GetTblRegData();
    CHECK_STR(p->Name, "UNIT.NEW"); /* as it was */
}
TEST_XFAIL(CFE_TBL_GetTblRegData__clears_what_a_new_table_has_not, "a table never loaded is sent with the checksum and file time of the table sent before")
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), n = table("N", 8, CFE_TBL_OPT_DEFAULT);
    load(h, 1);
    CFE_TBL_Global.HkTlmTblRegId = access_of(h)->RegIndex;
    CFE_TBL_GetTblRegData();
    CFE_TBL_Global.HkTlmTblRegId = access_of(n)->RegIndex;
    CFE_TBL_GetTblRegData();
    CHECK_INT(CFE_TBL_Global.TblRegPacket.Payload.Crc, 0);
}

TEST(CFE_TBL_GetHkData__collects_the_state)
{
    const CFE_TBL_HousekeepingTlm_Payload_t *p = &CFE_TBL_Global.HkPacket.Payload;
    tables_up();
    validation         = @{fine|bad}@;
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    validation         = NULL;
    CFE_TBL_Handle_t u = table("U", 8, CFE_TBL_OPT_DEFAULT);
    CHECK_INT(CFE_TBL_Load(u, CFE_TBL_SRC_ADDRESS, filled(1)), CFE_SUCCESS);
    loading(u, 1), loading(h, 3);
    COUNTS.CommandCounter = @{3|4}@, COUNTS.CommandErrorCounter = @{5|6}@;
    CHECK(CFE_TBL_TxnSetupValidationRequest(on(h), CFE_TBL_BufferSelect_INACTIVE) != NULL);
    CFE_TBL_GetHkData();
    CHECK(p->CommandCounter == @{3|4}@ && p->CommandErrorCounter == @{5|6}@ && p->NumTables == 2 && p->NumLoadPending == 2 && p->NumFreeSharedBufs == 3);
    CHECK(p->NumValRequests == 1 && p->ValidationCounter == 0); /* it is still to be done */
    CHECK_STR(p->LastUpdatedTable, "UNIT.U");
    CHECK_INT(p->LastUpdateTime.Subseconds, record(u)->Status.TimeOfLastUpdate.Subseconds);
    CHECK(CFE_RESOURCEID_TEST_EQUAL(p->MemPoolHandle, CFE_TBL_Global.Buf.PoolHdl));
    for (int i = 0; i < 10; i++)
        CFE_TBL_Global.ValidationResults[i].CrcOfTable = 0x@{1234|ABCD}@;
    CHECK_INT(CFE_TBL_Validate(h), CFE_SUCCESS);
    CFE_TBL_GetHkData();
    CHECK(p->LastValCrc == 0x@{1234|ABCD}@ && p->LastValStatus == @{0|-6}@ && !p->ActiveBuffer);
    CHECK(p->ValidationCounter == 1 && p->SuccessValCounter == @{1|0}@ && p->FailedValCounter == @{0|1}@);
    CHECK_STR(p->LastValTableName, "UNIT.T");
    for (int i = 0; i < 10; i++)
        CHECK(!CFE_TBL_ValidationResultIsUsed(&CFE_TBL_Global.ValidationResults[i]));
    CFE_TBL_GetHkData();
    CHECK_INT(p->ValidationCounter, 1); /* told once */
    record(h)->Config.ValidationFuncPtr = @{bad|fine}@;
    CHECK(CFE_TBL_TxnSetupValidationRequest(on(h), CFE_TBL_BufferSelect_INACTIVE) != NULL);
    CHECK_INT(CFE_TBL_Validate(h), CFE_SUCCESS);
    CFE_TBL_GetHkData();
    CHECK(p->ValidationCounter == 2 && p->SuccessValCounter == 1 && p->FailedValCounter == 1 && p->LastValStatus == @{-5|0}@);
}
TEST(CFE_TBL_SendHkCmd__sends_its_state_and_writes_the_dumps)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), d = dump_only("D", 8, 1);
    load(h, 1), load(h, 2);
    dumping(d);
    CFE_TBL_DumpControl_t *c = dumping(h);
    hear(CFE_TBL_HK_TLM_MID);
    COUNTS.CommandCounter        = @{3|4}@;
    CFE_TBL_Global.HkTlmTblRegId = CFE_TBL_REGID_UNDEFINED;
    CHECK_INT(CFE_TBL_SendHkCmd(NULL), CFE_SUCCESS);
    const CFE_TBL_HousekeepingTlm_t *hk = heard(CFE_TBL_HK_TLM_MID);
    CHECK(hk != NULL && hk->Payload.CommandCounter == @{3|4}@ && hk->Payload.NumTables == 2);
    CHECK_HAS(event(CFE_TBL_WRITE_DUMP_INF_EID), "file=/cf/d.tbl:Successfully dumped table");
    CHECK(!CFE_TBL_DumpCtrlBlockIsUsed(c));
    CHECK_INT(buffers_in_use(), 1); /* the other dump waits for its owner */
    hear(CFE_TBL_REG_TLM_MID);
    CFE_TBL_Global.HkTlmTblRegId = access_of(h)->RegIndex;
    CHECK_INT(CFE_TBL_SendHkCmd(NULL), CFE_SUCCESS);
    CHECK(heard(CFE_TBL_HK_TLM_MID) != NULL);
    const CFE_TBL_TableRegistryTlm_t *t = heard(CFE_TBL_REG_TLM_MID);
    CHECK(t != NULL);
    CHECK_STR(t->Payload.Name, "UNIT.T");
    CHECK(!CFE_TBL_REGID_IS_VALID(CFE_TBL_Global.HkTlmTblRegId));
    CHECK_INT(CFE_MSG_SetSize(CFE_MSG_PTR(CFE_TBL_Global.HkPacket.TelemetryHeader), @{50000|65000}@), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_SendHkCmd(NULL), CFE_SUCCESS);
    CHECK_HAS(event(CFE_TBL_FAIL_HK_SEND_ERR_EID), "Unable to send Hk Packet (Status=0x");
}

TEST(CFE_TBL_DeleteCDSCmd__removes_a_critical_table_that_is_gone)
{
    CFE_ES_CDSHandle_t cds;
    tables_up();
    CFE_TBL_Handle_t      h = table("T", @{40|100}@, CFE_TBL_OPT_CRITICAL);
    CFE_TBL_CritRegRec_t *c = &CFE_TBL_Global.CritReg[0];
#define DELETE(name) CFE_TBL_DeleteCDSCmd(NAMED(CFE_TBL_DeleteCDSCmd_t, name))
    CHECK_REFUSED(DELETE("UNIT.T"), CFE_TBL_IN_REGISTRY_ERR_EID, "'UNIT.T' found in Table Registry. CDS cannot be deleted until table is unregistered");
    CHECK_INT(CFE_TBL_Unregister(h), CFE_SUCCESS);
    CHECK_REFUSED(DELETE("UNIT.T"), CFE_TBL_CDS_OWNER_ACTIVE_ERR_EID, "CDS 'UNIT.T' owning app is still active");
    CHECK_REFUSED(DELETE("@{T|GONE.T}@"), CFE_TBL_NOT_IN_CRIT_REG_ERR_EID, "Table '@{T|GONE.T}@' is not found in Critical Table Registry");
    strcpy(CFE_TBL_Global.CritReg[5].Name, "GONE.@{X|Y}@");
    CHECK_REFUSED(DELETE("GONE.@{X|Y}@"), CFE_TBL_CDS_NOT_FOUND_ERR_EID, "Unable to locate 'GONE.@{X|Y}@' in CDS Registry");
    CHECK_INT(CFE_ES_RegisterCDSEx(&cds, 8, "GONE.@{X|Y}@", false), CFE_SUCCESS);
    CHECK_REFUSED(DELETE("GONE.@{X|Y}@"), CFE_TBL_NOT_CRITICAL_TBL_ERR_EID, "Table 'GONE.@{X|Y}@' is in Critical Table Registry but CDS is not tagged as a table");
    be(SERVICE);
    strcpy(CFE_ES_Global.AppTable[UNIT_APP].AppName, "NEW"); /* UNIT is no more */
    store_limit = 0;
    CHECK_REFUSED(DELETE("UNIT.T"), CFE_TBL_CDS_DELETE_ERR_EID, "Error while deleting 'UNIT.T' from CDS, See SysLog.(Err=0x");
    store_limit = UINT32_MAX;
    CHECK_INT(CFE_ES_RegisterCDSEx(&cds, 8, "GONE.Z", true), CFE_SUCCESS);
    strcpy(CFE_TBL_Global.CritReg[6].Name, "GONE.Z");
    CFE_TBL_Global.CritReg[6].CDSHandle = cds;
    CHECK_DONE(DELETE("GONE.Z"), CFE_TBL_CDS_DELETED_INFO_EID, "Successfully removed 'GONE.Z' from CDS");
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(CFE_TBL_Global.CritReg[6].CDSHandle) && c != NULL);
}

static void *record_of(int n, size_t *size, bool *last)
{
    void *at = &at;
    *last    = CFE_TBL_DumpRegistryGetter(&CFE_TBL_Global.RegDumpState, n, &at, size);
    return at;
}
TEST(CFE_TBL_DumpRegistryGetter__describes_each_table)
{
    size_t size;
    bool   last;
    tables_up();
    validation         = fine;
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_CRITICAL);
    validation         = NULL;
    CFE_TBL_Handle_t d = table("D", 8, CFE_TBL_OPT_DUMP_ONLY);
    shared("UNIT.T");
    file("UNIT.T", 0, @{40|100}@, @{40|100}@, 1);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_FILE, "/cf/t.tbl"), CFE_SUCCESS);
    int                         at = record(h) - CFE_TBL_Global.Registry;
    const CFE_TBL_RegDumpRec_t *r;
    CHECK_WAITS(REGISTRY, r = record_of(at, &size, &last));
    CHECK(r != NULL && size == sizeof *r && !last);
    CHECK(CFE_ES_MEMOFFSET_TO_SIZET(r->Size) == @{40|100}@ && r->NumUsers == 2 && r->ValidationFunc && r->TableLoadedOnce && !r->LoadPending && !r->DumpOnly && !r->DoubleBuffered && r->CriticalTable);
    CHECK(r->Crc == CFE_TBL_GetActiveBuffer(record(h))->Crc && r->Crc != 0 && r->FileTime.Seconds == CFE_TBL_GetActiveBuffer(record(h))->FileTime.Seconds);
    CHECK_INT(r->LoadInProgress, -1);
    CHECK_INT(r->TimeOfLastUpdate.Subseconds, record(h)->Status.TimeOfLastUpdate.Subseconds);
    CHECK_STR(r->Name, "UNIT.T");
    CHECK_STR(r->LastFileLoaded, "/cf/t.tbl");
    CHECK_STR(r->OwnerAppName, "UNIT");
    record(d)->OwnerAppId = CFE_ES_APPID_UNDEFINED;
    r                     = record_of(record(d) - CFE_TBL_Global.Registry, &size, &last);
    CHECK_STR(r->OwnerAppName, "--UNOWNED--");
    CHECK(r->DumpOnly && !r->CriticalTable && !r->ValidationFunc && r->NumUsers == 1);
    record(d)->Status.ActiveBufferId = CFE_TBL_LOADBUFFID_UNDEFINED;
    r                                = record_of(record(d) - CFE_TBL_Global.Registry, &size, &last);
    CHECK(r->Crc == 0 && r->FileTime.Seconds == 0 && !r->TableLoadedOnce);
    CHECK(record_of(@{99|50}@, &size, &last) == NULL && size == 0 && !last);
    CHECK(record_of(127, &size, &last) == NULL && size == 0 && last);
    CHECK(record_of(@{128|5000}@, &size, &last) == NULL && size == 0 && last);
}
TEST(CFE_TBL_DumpRegistryEventHandler__tells_how_it_went)
{
    CFE_TBL_RegDumpStateInfo_t *s = &CFE_TBL_Global.RegDumpState;
    tables_up();
    strcpy(s->FileWrite.FileName, "/cf/@{r|s}@");
    CFE_TBL_DumpRegistryEventHandler(s, CFE_FS_FileWriteEvent_COMPLETE, 0, @{3|4}@, 0, @{500|600}@);
    CHECK_STR(event(CFE_TBL_WRITE_REG_DUMP_INF_EID), "Successfully dumped Table Registry to '/cf/@{r|s}@':Size=@{500,Entries=3|600,Entries=4}@");
    s->FileExisted = true;
    CFE_TBL_DumpRegistryEventHandler(s, CFE_FS_FileWriteEvent_COMPLETE, 0, @{3|4}@, 0, @{500|600}@);
    CHECK_STR(event(CFE_TBL_OVERWRITE_REG_DUMP_INF_EID), "Successfully overwrote '/cf/@{r|s}@' with Table Registry:Size=@{500,Entries=3|600,Entries=4}@");
    CFE_TBL_DumpRegistryEventHandler(s, CFE_FS_FileWriteEvent_RECORD_WRITE_ERROR, @{-1|5}@, 3, 0, 500);
    CHECK_STR(event(CFE_TBL_WRITE_TBL_REG_ERR_EID), "Error writing Registry to '/cf/@{r|s}@', Status=0x@{FFFFFFFF|00000005}@");
    CFE_TBL_DumpRegistryEventHandler(s, CFE_FS_FileWriteEvent_HEADER_WRITE_ERROR, @{-1|5}@, 3, 0, 500);
    CHECK_STR(event(CFE_TBL_WRITE_CFE_HDR_ERR_EID), "Error writing cFE File Header to '/cf/@{r|s}@', Status=0x@{FFFFFFFF|00000005}@");
    CFE_TBL_DumpRegistryEventHandler(s, CFE_FS_FileWriteEvent_CREATE_ERROR, @{-1|5}@, 3, 0, 500);
    CHECK_STR(event(CFE_TBL_CREATING_DUMP_FILE_ERR_EID), "Error creating dump file '/cf/@{r|s}@', Status=0x@{FFFFFFFF|00000005}@");
    int events = CFE_EVS_Global.EVS_LogPtr->Next;
    CFE_TBL_DumpRegistryEventHandler(s, CFE_FS_FileWriteEvent_UNDEFINED, 0, 0, 0, 0);
    CHECK_INT(CFE_EVS_Global.EVS_LogPtr->Next, events);
}
static void run_dump(void)
{
    for (int i = 0; i < 1000 && CFE_FS_BackgroundFileDumpIsPending(&CFE_TBL_Global.RegDumpState.FileWrite); i++)
        CFE_FS_RunBackgroundFileDump(1000, NULL);
}
TEST(CFE_TBL_DumpRegistryCmd__has_it_written_in_the_background)
{
    CFE_TBL_DumpRegistryCmd_t c = { .Payload.DumpFilename = "/cf/@{reg.log|other.dat}@" };
    tables_up();
    mkdir("cf", 0700);
    table("T", 40, CFE_TBL_OPT_DEFAULT), table("U", 8, CFE_TBL_OPT_DEFAULT);
    CHECK_DONE(CFE_TBL_DumpRegistryCmd(&c), 0, "");
    CHECK_REFUSED(CFE_TBL_DumpRegistryCmd(&c), 0, ""); /* one at a time */
    run_dump();
    CHECK_HAS(event(CFE_TBL_WRITE_REG_DUMP_INF_EID), "Successfully dumped Table Registry to '/cf/@{reg.log|other.dat}@':Size=");
    struct stat st;
    CHECK_INT(stat("cf/@{reg.log|other.dat}@", &st), 0);
    CHECK_INT(st.st_size, sizeof(CFE_FS_Header_t) + 2 * sizeof(CFE_TBL_RegDumpRec_t));
    CHECK_DONE(CFE_TBL_DumpRegistryCmd(&c), 0, "");
    run_dump();
    CHECK_HAS(event(CFE_TBL_OVERWRITE_REG_DUMP_INF_EID), "Successfully overwrote '/cf/@{reg.log|other.dat}@'");
    CHECK_INT(CFE_TBL_Global.RegDumpState.FileWrite.FileSubType, CFE_FS_SubType_TBL_REG);
    c.Payload.DumpFilename[0] = 0;
    CHECK_DONE(CFE_TBL_DumpRegistryCmd(&c), 0, "");
    CHECK_STR(CFE_TBL_Global.RegDumpState.FileWrite.FileName, "/ram/cfe_tbl_reg.log");
    run_dump();
    strcpy(c.Payload.DumpFilename, "/cf/@{x|y}@/");
    CHECK_REFUSED(CFE_TBL_DumpRegistryCmd(&c), 0, "");
}
