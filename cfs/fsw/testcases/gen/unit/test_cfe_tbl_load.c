#include "cfe/modules/tbl/fsw/src/cfe_tbl_load.c"
#include "tbl.h"
#include "cfe_config_set.h"

static osal_id_t opened(void)
{
    osal_id_t fd;
    CHECK_INT(OS_OpenCreate(&fd, "/cf/t.tbl", OS_FILE_FLAG_NONE, OS_READ_ONLY), OS_SUCCESS);
    return fd;
}
TEST(CFE_TBL_ValidateTableHeaderId__looks_in_the_list_if_there_is_one)
{
    static const uint32 ids[] = { 5, @{0x42|66000}@, 9 };
    core_up();
    CHECK(CFE_TBL_ValidateTableHeaderId(CFE_CONFIGID_PLATFORM_TBL_VALID_SCID, @{7|0}@));
    CFE_Config_SetArrayValue(CFE_CONFIGID_PLATFORM_TBL_VALID_SCID, &(CFE_Config_ArrayValue_t) { @{3|2}@, ids });
    CHECK(CFE_TBL_ValidateTableHeaderId(CFE_CONFIGID_PLATFORM_TBL_VALID_SCID, @{0x42|66000}@));
    CHECK(CFE_TBL_ValidateTableHeaderId(CFE_CONFIGID_PLATFORM_TBL_VALID_SCID, @{9|5}@));
    CHECK(!CFE_TBL_ValidateTableHeaderId(CFE_CONFIGID_PLATFORM_TBL_VALID_SCID, @{7|9}@));
}
TEST(CFE_TBL_ReadHeaders__reads_both)
{
    CFE_TBL_CombinedFileHdr_t h;
    tables_up();
    file("UNIT.@{T|U}@", @{4|300}@, @{40|100}@, 8, 1);
    osal_id_t fd = opened();
    CHECK_INT(CFE_TBL_ReadHeaders(on_none(), fd, &h), CFE_SUCCESS);
    OS_close(fd);
    CHECK(h.Std.ContentType == CFE_FS_FILE_CONTENT_ID && h.Std.SubType == CFE_FS_SubType_TBL_IMG && h.Tbl.Offset == @{4|300}@ && h.Tbl.NumBytes == @{40|100}@);
    CHECK_STR(h.Std.Description, "unit test");
    CHECK_STR(h.Tbl.TableName, "UNIT.@{T|U}@");
    CHECK_INT(txn.NumPendingEvents, 0);
}
/* Reading the file's headers fails with this status and event. */
static void check_bad(int status, int event_id, int data1, int data2)
{
    CFE_TBL_CombinedFileHdr_t h;
    osal_id_t                 fd = opened();
    CHECK_INT(CFE_TBL_ReadHeaders(on_none(), fd, &h), status);
    OS_close(fd);
    CHECK_PENDING(event_id, data1, data2);
}
TEST(CFE_TBL_ReadHeaders__refuses_what_is_no_table_file)
{
    static const uint32 id = @{5|6}@;
    tables_up();
    file("UNIT.T", 0, 8, 8, 1);
    spoil(16, @{7|8}@); /* the processor */
    CFE_Config_SetArrayValue(CFE_CONFIGID_PLATFORM_TBL_VALID_PRID, &(CFE_Config_ArrayValue_t) { 1, &id });
    check_bad(CFE_TBL_ERR_BAD_PROCESSOR_ID, CFE_TBL_PROCESSOR_ID_ERR_EID, CFE_TBL_ERR_BAD_PROCESSOR_ID, @{7|8}@);
    spoil(12, @{9|10}@); /* the spacecraft */
    CFE_Config_SetArrayValue(CFE_CONFIGID_PLATFORM_TBL_VALID_SCID, &(CFE_Config_ArrayValue_t) { 1, &id });
    check_bad(CFE_TBL_ERR_BAD_SPACECRAFT_ID, CFE_TBL_SPACECRAFT_ID_ERR_EID, CFE_TBL_ERR_BAD_SPACECRAFT_ID, @{9|10}@);
    spoil(4, @{1|99}@);
    check_bad(CFE_TBL_ERR_BAD_SUBTYPE_ID, CFE_TBL_FILE_SUBTYPE_ERR_EID, CFE_TBL_ERR_BAD_SUBTYPE_ID, @{1|99}@);
    spoil(0, 0x@{1234|63464532}@);
    check_bad(CFE_TBL_ERR_BAD_CONTENT_ID, CFE_TBL_FILE_TYPE_ERR_EID, CFE_TBL_ERR_BAD_CONTENT_ID, 0x@{1234|63464532}@);
    CHECK_INT(truncate("cf/t.tbl", @{63|10}@), 0);
    check_bad(CFE_TBL_ERR_NO_STD_HEADER, CFE_TBL_FILE_STD_HDR_ERR_EID, CFE_STATUS_EXTERNAL_RESOURCE_FAIL, sizeof(CFE_FS_Header_t));
}
TEST(CFE_TBL_TxnOpenTableLoadFile__opens_it_after_its_headers)
{
    CFE_TBL_CombinedFileHdr_t h;
    osal_id_t                 fd;
    char                      name[200], c;
    tables_up();
    file("UNIT.T", 0, 8, 8, @{5|6}@);
    CHECK_INT(CFE_TBL_TxnOpenTableLoadFile(on_none(), "/cf/t.tbl", &fd, &h), CFE_SUCCESS);
    CHECK_INT(OS_read(fd, &c, 1), 1);
    CHECK_INT(c, @{5|6}@);
    CHECK_INT(OS_close(fd), OS_SUCCESS);
    CHECK_INT(CFE_TBL_TxnOpenTableLoadFile(&txn, "/cf/@{none|nil}@", &fd, &h), CFE_TBL_ERR_ACCESS);
    CHECK_PENDING(CFE_TBL_FILE_ACCESS_ERR_EID, OS_ERROR, 0);
    CHECK(!OS_ObjectIdDefined(fd));
    memset(name, 'x', sizeof name), memcpy(name, "/cf/", 4), name[@{150|199}@] = 0;
    CHECK_INT(CFE_TBL_TxnOpenTableLoadFile(&txn, name, &fd, &h), CFE_TBL_ERR_FILENAME_TOO_LONG);
    CHECK_PENDING(CFE_TBL_LOAD_FILENAME_LONG_ERR_EID, OS_FS_ERR_PATH_TOO_LONG, 0);
    spoil(0, 1);
    CHECK_INT(CFE_TBL_TxnOpenTableLoadFile(&txn, "/cf/t.tbl", &fd, &h), CFE_TBL_ERR_BAD_CONTENT_ID);
    CHECK(!OS_ObjectIdDefined(fd));
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
}
TEST(CFE_TBL_ValidateFileIsLoadable__compares_with_the_table)
{
    CFE_TBL_File_Hdr_t f = { .NumBytes = @{40|100}@, .TableName = "UNIT.T" };
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK_INT(CFE_TBL_ValidateFileIsLoadable(on(h), &f), CFE_SUCCESS);
    CHECK_INT(txn.NumPendingEvents, 0);
    f.Offset = 4, f.NumBytes = 8;
    CHECK_INT(CFE_TBL_ValidateFileIsLoadable(on(h), &f), CFE_TBL_ERR_PARTIAL_LOAD);
    CHECK_PENDING(CFE_TBL_PARTIAL_LOAD_ERR_EID, CFE_TBL_ERR_PARTIAL_LOAD, 0);
    load(h, 1);
    CHECK_INT(CFE_TBL_ValidateFileIsLoadable(on(h), &f), CFE_SUCCESS);
    f.NumBytes = @{37|97}@;
    CHECK_INT(CFE_TBL_ValidateFileIsLoadable(on(h), &f), CFE_TBL_ERR_FILE_TOO_LARGE);
    f.NumBytes = 0;
    CHECK_INT(CFE_TBL_ValidateFileIsLoadable(on(h), &f), CFE_TBL_ERR_NO_TBL_HEADER);
    CHECK_PENDING(CFE_TBL_ZERO_LENGTH_LOAD_ERR_EID, CFE_TBL_ERR_NO_TBL_HEADER, 0);
    strcpy(f.TableName, "UNIT.@{U|TT}@");
    CHECK_INT(CFE_TBL_ValidateFileIsLoadable(on(h), &f), CFE_TBL_ERR_FILE_FOR_WRONG_TABLE);
    CHECK_PENDING(CFE_TBL_LOAD_TBLNAME_MISMATCH_ERR_EID, CFE_TBL_ERR_FILE_FOR_WRONG_TABLE, 0);
    CHECK_INT(CFE_TBL_ValidateFileIsLoadable(on_none(), &f), CFE_TBL_ERR_INVALID_HANDLE);
    CHECK_PENDING(CFE_TBL_NO_SUCH_TABLE_ERR_EID, CFE_TBL_ERR_INVALID_HANDLE, 0);
}
/* Read the content of the file into the buffer being loaded. */
static int content(CFE_TBL_Handle_t h, size_t offset, size_t size)
{
    osal_id_t fd = opened();
    CHECK_INT(OS_lseek(fd, sizeof(CFE_TBL_CombinedFileHdr_t), OS_SEEK_SET), sizeof(CFE_TBL_CombinedFileHdr_t));
    int status = CFE_TBL_LoadContentFromFile(on(h), fd, offset, size);
    OS_close(fd);
    return status;
}
TEST(CFE_TBL_LoadContentFromFile__reads_just_what_the_header_says)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    file("UNIT.T", 0, 0, 20, 7);
    CHECK_INT(content(h, 0, 20), CFE_TBL_ERR_NO_BUFFER_AVAIL);
    CHECK_PENDING(CFE_TBL_NO_WORK_BUFFERS_ERR_EID, CFE_TBL_ERR_NO_BUFFER_AVAIL, 0);
    load(h, 1);
    CFE_TBL_LoadBuff_t *b    = loading(h, 1);
    const char         *data = b->BufferPtr;
    CHECK_INT(content(h, @{4|30}@, 20), CFE_SUCCESS);
    CHECK(data[@{3|29}@] == 1 && data[@{4|30}@] == 7 && data[@{23|49}@] == 7 && data[@{24|50}@] == 1);
    CHECK_INT(b->ContentSize, @{24|50}@);
    CHECK_INT(txn.NumPendingEvents, 0);
    CHECK_INT(content(h, 0, @{21|40}@), CFE_TBL_ERR_LOAD_INCOMPLETE);
    CHECK_PENDING(CFE_TBL_FILE_INCOMPLETE_ERR_EID, 20, @{21|40}@);
    CHECK_INT(content(h, 0, @{19|5}@), CFE_TBL_ERR_FILE_TOO_LARGE);
    CHECK_PENDING(CFE_TBL_FILE_TOO_BIG_ERR_EID, 1, 0);
    CHECK_INT(content(h, @{16384|10}@, @{1|16380}@), CFE_TBL_ERR_FILE_TOO_LARGE);
    CHECK_PENDING(CFE_TBL_FILE_TOO_BIG_ERR_EID, @{16385|16390}@, 16384);
    CHECK_INT(CFE_TBL_LoadContentFromFile(on(h), OS_OBJECT_ID_UNDEFINED, 0, 4), CFE_TBL_ERR_LOAD_INCOMPLETE);
}
static int32 anything(void *data) { (void)data; return 0; }
TEST(CFE_TBL_SetMetaDataFromFileHeader__notes_where_it_came_from)
{
    CFE_FS_Header_t f = { .TimeSeconds = @{77|88}@, .TimeSubSeconds = 9 };
    char            name[100];
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CFE_TBL_SetMetaDataFromFileHeader(on(h), "x", &f); /* no load: nothing to note */
    CFE_TBL_LoadBuff_t *b = loading(h, @{1|0}@);
    b->Crc                = 0xFFFFFFFF;
    b->ActivateReq        = true;
    CFE_TBL_SetMetaDataFromFileHeader(on(h), "/cf/@{x|y}@", &f);
    CHECK_STR(b->DataSource, "/cf/@{x|y}@");
    CHECK(b->FileTime.Seconds == @{77|88}@ && b->FileTime.Subseconds == 9 && b->IsValid && !b->ActivateReq);
    CHECK_INT(b->Crc, CFE_ES_CalculateCRC(b->BufferPtr, @{40|100}@, 0, CFE_MISSION_ES_DEFAULT_CRC));
    record(h)->Config.ValidationFuncPtr = anything;
    memset(name, 'x', 99), name[99] = 0;
    CFE_TBL_SetMetaDataFromFileHeader(on(h), name, &f);
    CHECK(!b->IsValid); /* that is for the function to say */
    CHECK_INT(strlen(b->DataSource), OS_MAX_PATH_LEN - 1);
}
TEST(CFE_TBL_TxnLoadFromFile__fills_the_working_buffer)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1);
    CFE_TBL_LoadBuff_t *b = loading(h, 1);
    file("UNIT.T", 0, @{40|100}@, @{40|100}@, 2);
    CHECK_INT(CFE_TBL_TxnLoadFromFile(on(h), "/cf/t.tbl"), CFE_SUCCESS);
    CHECK_INT(value_in(b), 2);
    CHECK_STR(b->DataSource, "/cf/t.tbl");
    file("UNIT.T", 0, @{39|50}@, @{39|50}@, 3);
    CHECK_INT(CFE_TBL_TxnLoadFromFile(on(h), "/cf/t.tbl"), CFE_TBL_WARN_SHORT_FILE);
    CHECK_INT(value_in(b), 3);
    file("UNIT.@{U|V}@", 0, 8, 8, 4);
    CHECK_INT(CFE_TBL_TxnLoadFromFile(on(h), "/cf/t.tbl"), CFE_TBL_ERR_FILE_FOR_WRONG_TABLE);
    CHECK_STR(event(CFE_TBL_LOAD_TBLNAME_MISMATCH_ERR_EID), "LoadFile,app=UNIT,file=/cf/t.tbl,tbl=UNIT.T:File for wrong table 'UNIT.@{U|V}@'");
    file("UNIT.T", 0, 8, @{7|9}@, 4);
    CHECK_INT(CFE_TBL_TxnLoadFromFile(on(h), "/cf/t.tbl"), CFE_TBL_ERR_@{LOAD_INCOMPLETE|FILE_TOO_LARGE}@);
    CHECK_INT(CFE_TBL_TxnLoadFromFile(on(h), "/cf/none"), CFE_TBL_ERR_ACCESS);
    CHECK_HAS(event(CFE_TBL_FILE_ACCESS_ERR_EID), "Unable to open, Status = -1");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
}
TEST(CFE_TBL_TxnLoadFromSourceAddr__copies_or_uses_the_memory)
{
    char mine[@{40|100}@], text[64];
    tables_up();
    CFE_TBL_Handle_t    h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), u = table("U", @{40|100}@, CFE_TBL_OPT_USR_DEF_ADDR);
    CFE_TBL_LoadBuff_t *b = loading(h, 1), *own;
    memset(mine, @{5|6}@, sizeof mine);
    b->FileTime.Seconds = 5, b->ContentSize = 0;
    CHECK_INT(CFE_TBL_TxnLoadFromSourceAddr(on(h), mine), CFE_SUCCESS);
    CHECK(value_in(b) == @{5|6}@ && b->BufferPtr != mine && b->ContentSize == @{40|100}@ && b->FileTime.Seconds == 0);
    CHECK_INT(b->Crc, CFE_ES_CalculateCRC(mine, @{40|100}@, 0, CFE_MISSION_ES_DEFAULT_CRC));
    snprintf(text, sizeof text, "Addr 0x%08lX", (unsigned long)mine);
    CHECK_STR(b->DataSource, text);
    CHECK_INT(CFE_TBL_GetWorkingBuffer(&own, record(u)), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_TxnLoadFromSourceAddr(on(u), mine), CFE_SUCCESS);
    CHECK(own->BufferPtr == mine && own->ContentSize == @{40|100}@);
}

static int   verdict;
static int32 judge(void *data) { return *(char *)data == @{5|6}@ ? verdict : -99; }
TEST(CFE_TBL_ValidateLoadInProgress__asks_the_function_of_the_application)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK_INT(CFE_TBL_ValidateLoadInProgress(on(h), CFE_SUCCESS), CFE_TBL_ERR_NEVER_LOADED);
    CFE_TBL_LoadBuff_t *b = loading(h, @{5|6}@);
    CHECK_INT(CFE_TBL_ValidateLoadInProgress(on(h), CFE_TBL_WARN_@{SHORT_FILE|PARTIAL_LOAD}@), CFE_TBL_WARN_@{SHORT_FILE|PARTIAL_LOAD}@);
    CHECK(b->IsValid && b->ActivateReq);
    record(h)->Config.ValidationFuncPtr = judge;
    b->IsValid = b->ActivateReq = false;
    CHECK_INT(CFE_TBL_ValidateLoadInProgress(on(h), CFE_SUCCESS), CFE_SUCCESS);
    CHECK(b->IsValid && b->ActivateReq);
    verdict = @{-5|-77}@;
    CHECK_INT(CFE_TBL_ValidateLoadInProgress(on(h), CFE_SUCCESS), @{-5|-77}@);
    CHECK(!b->IsValid && !b->ActivateReq && b->ContentSize == 0);
    CHECK_PENDING(CFE_TBL_VALIDATION_ERR_EID, @{-5|-77}@, 0);
    memset(b->BufferPtr, @{5|6}@, 8);
    verdict = @{5|77}@;
    CHECK_INT(CFE_TBL_ValidateLoadInProgress(on(h), CFE_SUCCESS), CFE_STATUS_VALIDATION_FAILURE);
    CHECK(txn.NumPendingEvents == 2 && txn.PendingEvents[0].EventId == CFE_TBL_LOAD_VAL_ERR_EID && txn.PendingEvents[0].EventData1 == @{5|77}@);
    CHECK(txn.PendingEvents[1].EventId == CFE_TBL_VALIDATION_ERR_EID && txn.PendingEvents[1].EventData1 == CFE_STATUS_VALIDATION_FAILURE);
}
TEST(CFE_TBL_ValidateLoadRequest__starts_a_load)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), d = table("D", 8, CFE_TBL_OPT_DUMP_ONLY), u = table("U", 8, CFE_TBL_OPT_USR_DEF_ADDR);
    CHECK_INT(CFE_TBL_ValidateLoadRequest(on(h), CFE_TBL_SRC_@{FILE|ADDRESS}@), CFE_SUCCESS);
    CHECK(CFE_TBL_RegRecIsLoadInProgress(record(h)) && txn.NumPendingEvents == 0);
    CHECK_INT(CFE_TBL_ValidateLoadRequest(on(h), CFE_TBL_SRC_FILE), CFE_TBL_ERR_LOAD_IN_PROGRESS);
    CHECK_PENDING(CFE_TBL_LOAD_IN_PROGRESS_ERR_EID, CFE_TBL_ERR_LOAD_IN_PROGRESS, 0);
    CFE_TBL_DiscardWorkingBuffer(record(h));
    CHECK_INT(CFE_TBL_ValidateLoadRequest(on(h), @{9|77}@), CFE_TBL_ERR_ILLEGAL_SRC_TYPE);
    CHECK_PENDING(CFE_TBL_LOAD_TYPE_ERR_EID, CFE_TBL_ERR_ILLEGAL_SRC_TYPE, @{9|77}@);
    CHECK_INT(CFE_TBL_ValidateLoadRequest(on(d), CFE_TBL_SRC_ADDRESS), CFE_TBL_ERR_DUMP_ONLY);
    CHECK_PENDING(CFE_TBL_LOADING_A_DUMP_ONLY_ERR_EID, CFE_TBL_ERR_DUMP_ONLY, 0);
    CHECK_INT(CFE_TBL_ValidateLoadRequest(on(u), CFE_TBL_SRC_FILE), CFE_TBL_ERR_ILLEGAL_SRC_TYPE);
    CHECK_PENDING(CFE_TBL_LOAD_TYPE_ERR_EID, CFE_TBL_ERR_ILLEGAL_SRC_TYPE, CFE_TBL_SRC_FILE);
    CHECK_INT(CFE_TBL_ValidateLoadRequest(on(u), CFE_TBL_SRC_ADDRESS), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_ValidateLoadRequest(on_none(), CFE_TBL_SRC_FILE), CFE_TBL_ERR_INVALID_HANDLE);
    CHECK_PENDING(CFE_TBL_NO_SUCH_TABLE_ERR_EID, CFE_TBL_ERR_INVALID_HANDLE, 0);
    load(h, 1);
    use_up_buffers();
    CHECK_INT(CFE_TBL_ValidateLoadRequest(on(h), CFE_TBL_SRC_FILE), CFE_TBL_ERR_NO_BUFFER_AVAIL);
    CHECK_PENDING(CFE_TBL_NO_WORK_BUFFERS_ERR_EID, CFE_TBL_ERR_NO_BUFFER_AVAIL, 0);
}
TEST(CFE_TBL_LoadFinish__brings_it_in_or_drops_it)
{
    void *at;
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK_INT(CFE_TBL_LoadFinish(on_none(), @{-5|5}@), @{-5|5}@);
    for (int i = 1; i < 3; i++)
    {
        EVS_ClearLog();
        loading(h, i);
        CHECK_INT(CFE_TBL_LoadFinish(on(h), @{CFE_SUCCESS|CFE_TBL_WARN_SHORT_FILE}@), @{CFE_SUCCESS|CFE_TBL_WARN_SHORT_FILE}@);
        CHECK_INT(value_of(h), i);
        CHECK_STR(event(CFE_TBL_LOAD_SUCCESS_INF_EID), "Successfully loaded 'UNIT.T' from 'somewhere'");
        CHECK_INT(CFE_EVS_Global.EVS_LogPtr->LogEntry[0].Payload.PacketID.EventType, i == 1 ? CFE_EVS_EventType_DEBUG : CFE_EVS_EventType_INFORMATION);
        CHECK(CFE_TBL_REGID_EQ(CFE_TBL_Global.LastTblUpdated, access_of(h)->RegIndex));
    }
    loading(h, 3);
    CHECK_INT(CFE_TBL_LoadFinish(on(h), @{-5|-77}@), @{-5|-77}@);
    CHECK(value_of(h) == 2 && !CFE_TBL_RegRecIsLoadInProgress(record(h)));
    CHECK_INT(buffers_in_use(), 0);
    CHECK_INT(CFE_TBL_GetAddress(&at, h), CFE_TBL_INFO_UPDATED);
    loading(h, 3);
    CHECK_INT(CFE_TBL_LoadFinish(on(h), CFE_SUCCESS), CFE_TBL_INFO_TABLE_LOCKED);
    CHECK_HAS(event(CFE_TBL_UPDATE_ERR_EID), "UNIT: Failed to update 'UNIT.T' (Stat=");
}
TEST(CFE_TBL_AbortLoad__drops_the_load_and_says_so)
{
    tables_up();
    CFE_TBL_Handle_t h = table("@{T|U}@", 40, CFE_TBL_OPT_DEFAULT);
    load(h, 1), loading(h, 2);
    CFE_TBL_AbortLoad(record(h));
    CHECK(!CFE_TBL_RegRecIsLoadInProgress(record(h)) && value_of(h) == 1);
    CHECK_INT(buffers_in_use(), 0);
    CHECK_STR(event(CFE_TBL_LOAD_ABORT_INF_EID), "Table Load Aborted for 'UNIT.@{T|U}@'");
}

struct text { int id; const char *text; };
static const struct text basic[] = {
    { CFE_TBL_NO_SUCH_TABLE_ERR_EID, "Unable to locate in Table Registry" },
    { CFE_TBL_HANDLE_ACCESS_ERR_EID, "No access to Tbl Handle" },
    { CFE_TBL_NO_WORK_BUFFERS_ERR_EID, "No working buffers available, stat=0x@{1f|2a}@" },
    { CFE_TBL_LOADING_A_DUMP_ONLY_ERR_EID, "Attempted to load DUMP-ONLY table" },
    { CFE_TBL_LOAD_IN_PROGRESS_ERR_EID, "Load already in progress" },
    { CFE_TBL_LOAD_TYPE_ERR_EID, "Attempted to load from illegal source type=@{8|9}@" },
    { CFE_TBL_LOAD_VAL_ERR_EID, "Validation func return code invalid (Stat=@{1f|2a}@)" },
    { CFE_TBL_VALIDATION_ERR_EID, "Validation func reports table invalid (Stat=@{1f|2a}@)" } };
TEST(CFE_TBL_SendLoadBasicEventHelper__has_a_text_for_each)
{
    CFE_TBL_TxnEventContext_t c = { .Operation = "@{Do|Try}@", .CallerName = "@{ME|YOU}@", .TableName = "@{A.B|C.D}@" };
    char                      expected[122];
    tables_up();
    for (int i = 0; i < 8; i++)
    {
        CHECK(CFE_TBL_SendLoadBasicEventHelper(&(CFE_TBL_TxnEvent_t) { .EventId = basic[i].id, .EventData1 = @{31|42}@, .EventData2 = @{8|9}@ }, &c));
        snprintf(expected, sizeof expected, "@{Do,app=ME,tbl=A.B|Try,app=YOU,tbl=C.D}@:%s", basic[i].text);
        CHECK_STR(event(basic[i].id), expected);
    }
    CHECK(!CFE_TBL_SendLoadBasicEventHelper(&(CFE_TBL_TxnEvent_t) { .EventId = @{1|99}@ }, &c));
}
static const struct text files[] = {
    { CFE_TBL_NO_SUCH_TABLE_ERR_EID, "Tbl Hdr has invalid name: '@{X.Y|Z}@'" },
    { CFE_TBL_FILE_TOO_BIG_ERR_EID, "File has more data than Tbl Hdr indicates (@{40|100}@)" },
    { CFE_TBL_FILE_INCOMPLETE_ERR_EID, "Incomplete load into working buffer" },
    { CFE_TBL_LOAD_TBLNAME_MISMATCH_ERR_EID, "File for wrong table '@{X.Y|Z}@'" },
    { CFE_TBL_LOAD_EXCEEDS_SIZE_ERR_EID, "Cannot load @{40|100}@ at off @{4|5}@" },
    { CFE_TBL_ZERO_LENGTH_LOAD_ERR_EID, "Table header indicates no data in file" },
    { CFE_TBL_PARTIAL_LOAD_ERR_EID, "partial load for uninitialized table" },
    { CFE_TBL_FILE_STD_HDR_ERR_EID, "Unable to read std header, Status = 0x000000@{1f|2a}@" },
    { CFE_TBL_FILE_TBL_HDR_ERR_EID, "Unable to read tbl header, Status = 0x000000@{1f|2a}@" },
    { CFE_TBL_FILE_TYPE_ERR_EID, "not a cFE file type, ContentType = 0x0000000@{a|b}@" },
    { CFE_TBL_FILE_SUBTYPE_ERR_EID, "File subtype is wrong. Subtype = 0x0000000@{b|c}@" },
    { CFE_TBL_SPACECRAFT_ID_ERR_EID, "Invalid Spacecraft ID (0x0000000@{C|D}@)" },
    { CFE_TBL_PROCESSOR_ID_ERR_EID, "Invalid Processor ID (0x0000000@{D|E}@)" },
    { CFE_TBL_FILE_ACCESS_ERR_EID, "Unable to open, Status = @{31|42}@" },
    { CFE_TBL_FILE_LOADED_INF_EID, "Successful load into working buffer" },
    { CFE_TBL_LOAD_FILENAME_LONG_ERR_EID, "Filename invalid" } };
static const CFE_TBL_CombinedFileHdr_t from = { { @{10, 11, 0, 12, 13|11, 12, 0, 13, 14}@ }, { 0, @{4, 40, "X.Y"|5, 100, "Z"}@ } };
TEST(CFE_TBL_SendLoadFileEventHelper__has_a_text_for_each)
{
    CFE_TBL_LoadFileContext_t f = { "@{f.x|g.y}@", &from };
    CFE_TBL_TxnEventContext_t c = { .Operation = "@{Do|Try}@", .CallerName = "@{ME|YOU}@", .TableName = "@{A.B|C.D}@", .OperationDataPtr = &f };
    char                      expected[122];
    tables_up();
    for (int i = 0; i < 16; i++)
    {
        EVS_ClearLog();
        CHECK(CFE_TBL_SendLoadFileEventHelper(&(CFE_TBL_TxnEvent_t) { .EventId = files[i].id, .EventData1 = @{31|42}@ }, &c));
        snprintf(expected, sizeof expected, "@{Do,app=ME,file=f.x,tbl=A.B|Try,app=YOU,file=g.y,tbl=C.D}@:%s", files[i].text);
        CHECK_STR(event(files[i].id), expected);
        CHECK_INT(CFE_EVS_Global.EVS_LogPtr->LogEntry[0].Payload.PacketID.EventType, i == 14 ? CFE_EVS_EventType_INFORMATION : CFE_EVS_EventType_ERROR);
    }
    CHECK(CFE_TBL_SendLoadFileEventHelper(&(CFE_TBL_TxnEvent_t) { .EventId = basic[@{3|4}@].id }, &c)); /* what is not about files */
    CHECK_HAS(event(basic[@{3|4}@].id), basic[@{3|4}@].text);
    CHECK(!CFE_TBL_SendLoadFileEventHelper(&(CFE_TBL_TxnEvent_t) { .EventId = @{1|99}@ }, &c));
}
TEST(CFE_TBL_SendTableLoadEvents__is_about_loading)
{
    tables_up();
    CFE_TBL_TxnAddEvent(on(table("T", 40, CFE_TBL_OPT_DEFAULT)), basic[@{3|4}@].id, 0, 0);
    CFE_TBL_SendTableLoadEvents(&txn);
    CHECK_HAS(event(basic[@{3|4}@].id), "Load,app=UNIT,tbl=UNIT.T:");
    CHECK_INT(txn.NumPendingEvents, 0);
}
TEST(CFE_TBL_SendTableLoadFileEvents__names_the_file)
{
    tables_up();
    CFE_TBL_TxnAddEvent(on_none(), files[@{0|3}@].id, 0, 0);
    CFE_TBL_SendTableLoadFileEvents(&txn, "/cf/@{a|b}@", &from);
    CHECK_HAS(event(files[@{0|3}@].id), "LoadFile,app=UNIT,file=/cf/@{a|b}@,tbl=[unknown]:");
    CHECK_HAS(event(files[@{0|3}@].id), files[@{0|3}@].text);
    CHECK_INT(txn.NumPendingEvents, 0);
    CFE_TBL_TxnAddEvent(&txn, CFE_TBL_PARTIAL_LOAD_ERR_EID, 0, 0);
    CFE_TBL_SendTableLoadFileEvents(&txn, NULL, &from);
    CHECK_HAS(event(CFE_TBL_PARTIAL_LOAD_ERR_EID), "file=[none],");
}
