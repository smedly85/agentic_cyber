#include "cfe/modules/tbl/fsw/src/cfe_tbl_dump.c"
#include "tbl.h"

static int blocks_in_use(void)
{
    int n = 0;
    for (int i = 0; i < CFE_PLATFORM_TBL_MAX_SIMULTANEOUS_LOADS; i++)
        n += CFE_TBL_DumpCtrlBlockIsUsed(&CFE_TBL_Global.DumpControlBlocks[i]);
    return n;
}
TEST(CFE_TBL_AllocateDumpCtrlBlock__takes_a_block_for_the_buffer)
{
    CFE_TBL_DumpCtrlId_t id;
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1);
    CHECK_INT(CFE_TBL_AllocateDumpCtrlBlock(on(h), &id, CFE_TBL_BufferSelect_ACTIVE), CFE_SUCCESS);
    CFE_TBL_DumpControl_t *c = CFE_TBL_LocateDumpCtrlByID(id);
    CHECK(CFE_TBL_DumpCtrlBlockIsMatch(c, id));
    CHECK_STR(c->TableName, "UNIT.T");
    CHECK(c->DumpBufferPtr == NULL && txn.NumPendingEvents == 0);
    CHECK_INT(CFE_TBL_AllocateDumpCtrlBlock(on(h), &id, @{CFE_TBL_BufferSelect_INACTIVE|9}@), CFE_TBL_BAD_ARGUMENT);
    CHECK_PENDING(CFE_TBL_ILLEGAL_BUFF_PARAM_ERR_EID, CFE_TBL_BAD_ARGUMENT, @{CFE_TBL_BufferSelect_INACTIVE|9}@);
    CHECK(!CFE_TBL_DUMPCTRLID_IS_VALID(id));
    CHECK_INT(CFE_TBL_AllocateDumpCtrlBlock(on_none(), &id, 1), CFE_TBL_ERR_INVALID_HANDLE);
    CHECK_PENDING(CFE_TBL_NO_SUCH_TABLE_ERR_EID, CFE_TBL_ERR_INVALID_HANDLE, 0);
    record(h)->DumpControlId = CFE_TBL_DumpCtrlBlockGetId(c);
    CHECK_INT(CFE_TBL_AllocateDumpCtrlBlock(on(h), &id, CFE_TBL_BufferSelect_ACTIVE), CFE_TBL_INFO_DUMP_PENDING);
    CHECK_PENDING(CFE_TBL_DUMP_PENDING_ERR_EID, CFE_TBL_INFO_DUMP_PENDING, 0);
    record(h)->DumpControlId = CFE_TBL_DUMPCTRLID_UNDEFINED;
    while (blocks_in_use() < 4)
        CHECK_INT(CFE_TBL_AllocateDumpCtrlBlock(on(h), &id, CFE_TBL_BufferSelect_ACTIVE), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_AllocateDumpCtrlBlock(on(h), &id, CFE_TBL_BufferSelect_ACTIVE), CFE_TBL_ERR_NO_BUFFER_AVAIL);
    CHECK_PENDING(CFE_TBL_TOO_MANY_DUMPS_ERR_EID, CFE_TBL_ERR_NO_BUFFER_AVAIL, 0);
    CHECK(!CFE_TBL_DUMPCTRLID_IS_VALID(id));
}
TEST(CFE_TBL_PrepareDumpSnapshotBuffer__takes_the_picture_or_leaves_it_to_the_owner)
{
    CFE_TBL_DumpCtrlId_t id;
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), d = table("D", 8, CFE_TBL_OPT_DUMP_ONLY);
    load(h, 1), load(h, @{2|3}@);
    CFE_TBL_DumpControl_t *c = dumping(h);
    CHECK(c->State == CFE_TBL_DUMP_PERFORMED && value_in(c->DumpBufferPtr) == @{2|3}@);
    CHECK_STR(c->DumpBufferPtr->DataSource, "/cf/d.tbl");
    CHECK(!CFE_TBL_DUMPCTRLID_IS_VALID(record(h)->DumpControlId));
    hear(0x1A00);
    record(d)->Notify = (CFE_TBL_TableUpdateNotify_t) { true, @{3|4}@, CFE_SB_ValueToMsgId(0x1A00), 5 };
    c = dumping(d);
    CHECK(c->State == CFE_TBL_DUMP_PENDING && CFE_TBL_DumpCtrlBlockIsMatch(c, record(d)->DumpControlId));
    CHECK(heard(0x1A00) != NULL);
    CHECK_INT(buffers_in_use(), 2);
    CHECK_INT(CFE_TBL_AllocateDumpCtrlBlock(on(h), &id, CFE_TBL_BufferSelect_ACTIVE), CFE_SUCCESS);
    CFE_TBL_DumpCtrlBlockSetFree(CFE_TBL_LocateDumpCtrlByID(id));
    CHECK_INT(CFE_TBL_PrepareDumpSnapshotBuffer(&txn, id, "x"), CFE_TBL_ERR_INVALID_HANDLE);
    CHECK_INT(buffers_in_use(), 2);
    use_up_buffers();
    CHECK_INT(CFE_TBL_AllocateDumpCtrlBlock(on(h), &id, CFE_TBL_BufferSelect_ACTIVE), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_PrepareDumpSnapshotBuffer(&txn, id, "x"), CFE_TBL_ERR_NO_BUFFER_AVAIL);
    CHECK_PENDING(CFE_TBL_NO_WORK_BUFFERS_ERR_EID, CFE_TBL_ERR_NO_BUFFER_AVAIL, 0);
}
TEST(CFE_TBL_ExecuteDumpSnapshot__copies_the_table)
{
    CFE_TIME_SysTime_t before;
    tables_up();
    CFE_TBL_Handle_t       h = dump_only("T", @{40|100}@, @{5|6}@);
    CFE_TBL_DumpControl_t *c = dumping(h);
    CHECK(CFE_TBL_LOADBUFFID_EQ(c->SourceBuffId, record(h)->Status.ActiveBufferId));
    before = CFE_TIME_GetTime();
    CHECK_INT(CFE_TBL_ExecuteDumpSnapshot(c), CFE_SUCCESS);
    CHECK(c->State == CFE_TBL_DUMP_PERFORMED && !CFE_TBL_LOADBUFFID_IS_VALID(c->SourceBuffId));
    CHECK(value_in(c->DumpBufferPtr) == @{5|6}@ && c->DumpBufferPtr->ContentSize == @{40|100}@);
    CHECK(CFE_TIME_Compare(c->DumpBufferPtr->FileTime, before) != CFE_TIME_A_LT_B);
    c->State = CFE_TBL_DUMP_PENDING;
    CHECK_INT(CFE_TBL_ExecuteDumpSnapshot(c), CFE_TBL_ERR_INVALID_HANDLE); /* the buffer is no more */
    CHECK_INT(c->State, CFE_TBL_DUMP_PENDING);
}

static const struct { int id; const char *text; } texts[] = {
    { CFE_TBL_NO_WORK_BUFFERS_ERR_EID, "No working buffers available" },
    { CFE_TBL_TOO_MANY_DUMPS_ERR_EID, "Too many table dumps have been requested" },
    { CFE_TBL_ILLEGAL_BUFF_PARAM_ERR_EID, "Cmd had illegal buffer parameter (0x000000@{1F|2A}@)" },
    { CFE_TBL_DUMP_PENDING_ERR_EID, "A dump is already pending" },
    { CFE_TBL_WRITE_CFE_HDR_ERR_EID, "Error writing cFE File Header, Status=0x@{FFFFFFFB|00000007}@" },
    { CFE_TBL_WRITE_TBL_HDR_ERR_EID, "Error writing cFE TBL Header, Status=@{-5|7}@" },
    { CFE_TBL_CREATING_DUMP_FILE_ERR_EID, "Error creating dump file, Status=@{-5|7}@" },
    { CFE_TBL_WRITE_TBL_IMG_ERR_EID, "Error writing Tbl image, Status=@{-5|7}@" },
    { CFE_TBL_OVERWRITE_DUMP_INF_EID, "Successfully overwrote table dump" },
    { CFE_TBL_WRITE_DUMP_INF_EID, "Successfully dumped table" } };
TEST(CFE_TBL_SendDumpEventHelper__has_a_text_for_each)
{
    CFE_TBL_DumpContext_t     d = { "@{f.x|g.y}@", "@{A.B|C.D}@" };
    CFE_TBL_TxnEventContext_t c = { .Operation = "@{Do|Try}@", .CallerName = "@{ME|YOU}@", .OperationDataPtr = &d };
    char                      expected[122];
    tables_up();
    for (int i = 0; i < 10; i++)
    {
        CHECK(CFE_TBL_SendDumpEventHelper(&(CFE_TBL_TxnEvent_t) { .EventId = texts[i].id, .EventData1 = @{-5|7}@, .EventData2 = @{31|42}@ }, &c));
        snprintf(expected, sizeof expected, "@{Do,table=A.B,app=ME,file=f.x|Try,table=C.D,app=YOU,file=g.y}@:%s", texts[i].text);
        CHECK_STR(event(texts[i].id), expected);
        CHECK_INT(CFE_EVS_Global.EVS_LogPtr->LogEntry[i].Payload.PacketID.EventType, i < 8 ? CFE_EVS_EventType_ERROR : CFE_EVS_EventType_INFORMATION);
    }
    CHECK(!CFE_TBL_SendDumpEventHelper(&(CFE_TBL_TxnEvent_t) { .EventId = @{1|99}@ }, &c));
}
TEST(CFE_TBL_SendTableDumpEvents__names_file_and_table)
{
    tables_up();
    CFE_TBL_TxnAddEvent(on_none(), CFE_TBL_WRITE_DUMP_INF_EID, 0, 0);
    CFE_TBL_SendTableDumpEvents(&txn, "/cf/@{a|b}@", "UNIT.@{T|U}@");
    CHECK_STR(event(CFE_TBL_WRITE_DUMP_INF_EID), "Dump,table=UNIT.@{T|U}@,app=UNIT,file=/cf/@{a|b}@:Successfully dumped table");
    CHECK_INT(txn.NumPendingEvents, 0);
    CFE_TBL_TxnAddEvent(&txn, CFE_TBL_WRITE_DUMP_INF_EID, 0, 0);
    CFE_TBL_SendTableDumpEvents(&txn, NULL, NULL);
    CHECK_STR(event(CFE_TBL_WRITE_DUMP_INF_EID), "Dump,table=[unknown],app=UNIT,file=[none]:Successfully dumped table");
}

static CFE_TBL_CombinedFileHdr_t header(void)
{
    CFE_TBL_CombinedFileHdr_t h = { .Tbl = { .Offset = 0x@{1020304|A0B}@, .NumBytes = @{40|100}@, .TableName = "UNIT.@{T|U}@" } };
    CFE_FS_InitHeader(&h.Std, "@{one|two}@", CFE_FS_SubType_TBL_IMG);
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
    return h;
}
/* The file starts with both headers, in big-endian order. */
static void check_headers(void)
{
    unsigned char b[sizeof(CFE_FS_Header_t) + sizeof(CFE_TBL_File_Hdr_t)];
    int           fd = open("cf/d.tbl", O_RDONLY);
    CHECK_INT(read(fd, b, sizeof b), sizeof b);
    close(fd);
    CHECK(memcmp(b, "cFE1\0\0\0\x08\0\0\0\x40", 12) == 0);
    CHECK_STR((char *)b + 32, "@{one|two}@");
    CHECK(memcmp(b + 64, "\0\0\0\0@{\1\2\3\4|\0\0\x0A\x0B}@\0\0\0@{\x28|\x64}@UNIT.@{T|U}@", 19) == 0);
}
TEST(CFE_TBL_WriteHeaders__writes_both)
{
    osal_id_t fd;
    tables_up();
    CFE_TBL_CombinedFileHdr_t h = header();
    CHECK_INT(OS_OpenCreate(&fd, "/cf/d.tbl", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_SUCCESS);
    CHECK_INT(CFE_TBL_WriteHeaders(on_none(), fd, &h), CFE_SUCCESS);
    CHECK_INT(txn.NumPendingEvents, 0);
    check_headers();
    file_limit(@{30|63}@); /* it starts at the beginning again */
    CHECK_INT(CFE_TBL_WriteHeaders(&txn, fd, &h), CFE_TBL_ERR_ACCESS);
    CHECK_INT(txn.PendingEvents[0].EventId, CFE_TBL_WRITE_CFE_HDR_ERR_EID);
    CHECK_INT(txn.PendingEvents[0].EventData2, sizeof(CFE_FS_Header_t));
    file_limit(0);
    OS_close(fd);
}
TEST(CFE_TBL_TxnOpenTableDumpFile__starts_the_file)
{
    osal_id_t fd;
    tables_up();
    CFE_TBL_CombinedFileHdr_t h = header();
    CHECK_INT(CFE_TBL_TxnOpenTableDumpFile(on_none(), "/cf/d.tbl", &fd, &h), CFE_SUCCESS);
    CHECK_INT(OS_write(fd, "x", 1), 1);
    CHECK_INT(OS_close(fd), OS_SUCCESS);
    check_headers();
    CHECK_INT(CFE_TBL_TxnOpenTableDumpFile(&txn, "/@{none|nope}@/d.tbl", &fd, &h), CFE_TBL_ERR_ACCESS);
    CHECK_PENDING(CFE_TBL_CREATING_DUMP_FILE_ERR_EID, OS_FS_ERR_PATH_INVALID, 0);
    CHECK(!OS_ObjectIdDefined(fd));
    file_limit(@{30|80}@);
    CHECK_INT(CFE_TBL_TxnOpenTableDumpFile(&txn, "/cf/d.tbl", &fd, &h), CFE_TBL_ERR_ACCESS);
    file_limit(0);
    CHECK_INT(txn.PendingEvents[0].EventId, CFE_TBL_WRITE_@{CFE|TBL}@_HDR_ERR_EID);
    CHECK(!OS_ObjectIdDefined(fd));
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
}
TEST(CFE_TBL_WriteSnapshotToFile__writes_a_table_file)
{
    tables_up();
    unsigned char    b[300] = "";
    CFE_TBL_Handle_t h      = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1), load(h, @{2|3}@);
    CFE_TBL_DumpControl_t *c = dumping(h);
    CHECK_INT(CFE_TBL_WriteSnapshotToFile(c), CFE_SUCCESS);
    CHECK_HAS(event(CFE_TBL_WRITE_DUMP_INF_EID), "file=/cf/d.tbl:Successfully dumped table");
    CHECK_STR(CFE_TBL_Global.HkPacket.Payload.LastFileDumped, "/cf/d.tbl");
    CHECK_INT(CFE_TBL_WriteSnapshotToFile(c), CFE_SUCCESS);
    CHECK_HAS(event(CFE_TBL_OVERWRITE_DUMP_INF_EID), "file=/cf/d.tbl:Successfully overwrote table dump");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
    int fd = open("cf/d.tbl", O_RDONLY);
    CHECK_INT(read(fd, b, sizeof b), 64 + 12 + 40 + @{40|100}@);
    close(fd);
    CHECK_STR((char *)b, "cFE1");
    CHECK_STR((char *)b + 32, "Table Dump Image");
    CHECK_INT(b[27], c->DumpBufferPtr->FileTime.Seconds & 0xFF);
    CHECK_INT(b[64 + 11], @{40|100}@);
    CHECK_STR((char *)b + 64 + 12, "UNIT.T");
    CHECK(b[64 + 52] == @{2|3}@ && b[64 + 51 + @{40|100}@] == @{2|3}@);
}
/* Leave the stack full of ones, as other calls might. */
static __attribute__((noinline)) void use_stack(void)
{
    volatile char junk[8192];
    for (size_t i = 0; i < sizeof junk; i++)
        junk[i] = 1;
}
TEST_XFAIL(CFE_TBL_WriteSnapshotToFile__makes_a_file_that_can_be_loaded, "the offset in the table header is never set, so the file has whatever was on the stack")
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1), load(h, 2);
    CFE_TBL_DumpControl_t *c = dumping(h);
    load(h, 9);
    use_stack();
    CHECK_INT(CFE_TBL_WriteSnapshotToFile(c), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_FILE, "/cf/d.tbl"), CFE_SUCCESS);
    CHECK_INT(value_of(h), 2);
}
TEST(CFE_TBL_WriteSnapshotToFile__tells_of_a_full_disk)
{
    tables_up();
    CFE_TBL_DumpControl_t *c = dumping(dump_only("T", @{40|200}@, 1));
    CHECK_INT(CFE_TBL_ExecuteDumpSnapshot(c), CFE_SUCCESS);
    file_limit(sizeof(CFE_FS_Header_t) + sizeof(CFE_TBL_File_Hdr_t) + @{10|99}@);
    CHECK_INT(CFE_TBL_WriteSnapshotToFile(c), CFE_TBL_ERR_ACCESS);
    CHECK_HAS(event(CFE_TBL_WRITE_TBL_IMG_ERR_EID), "Error writing Tbl image, Status=@{10|99}@");
    file_limit(10);
    CHECK_INT(CFE_TBL_WriteSnapshotToFile(c), CFE_TBL_ERR_ACCESS);
    file_limit(0);
    CHECK_HAS(event(CFE_TBL_WRITE_CFE_HDR_ERR_EID), "Error writing cFE File Header");
    CHECK_STR(CFE_TBL_Global.HkPacket.Payload.LastFileDumped, "");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
}
