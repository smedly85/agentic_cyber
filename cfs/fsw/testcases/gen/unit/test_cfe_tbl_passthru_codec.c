#include "cfe/modules/tbl/fsw/src/cfe_tbl_passthru_codec.c"
#include "tbl.h"

TEST(CFE_TBL_ByteSwapUint32__turns_the_bytes_round)
{
    uint32 v = 0x@{01020304|89ABCDEF}@;
    CFE_TBL_ByteSwapUint32(&v);
    CHECK_INT(v, 0x@{04030201|EFCDAB89}@);
}
TEST(CFE_TBL_ByteSwapTblHeader__turns_its_numbers)
{
    CFE_TBL_File_Hdr_t h = { 0x@{01020304|0A}@, 0x@{A0B|0C0D0000}@, 0x@{100|28}@, "@{ABCD|WXYZ}@" };
    CFE_TBL_ByteSwapTblHeader(&h);
    CHECK(h.Reserved == 0x@{04030201|0A000000}@ && h.Offset == 0x@{0B0A0000|0D0C}@ && h.NumBytes == 0x@{10000|28000000}@);
    CHECK_STR(h.TableName, "@{ABCD|WXYZ}@");
}
TEST(CFE_TBL_ValidateCodecConfig__has_no_objections)
{
    CFE_TBL_TableConfig_t c = { .Size = @{4|9}@ };
    CHECK_INT(CFE_TBL_ValidateCodecConfig(&c), CFE_SUCCESS);
    CHECK_INT(c.Size, @{4|9}@);
}
TEST(CFE_TBL_ValidateCodecLoadSize__compares_with_the_table)
{
    CFE_TBL_File_Hdr_t h = { .Offset = @{10|60}@, .NumBytes = @{30|40}@ };
    tables_up();
    on(table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT));
    CHECK_INT(CFE_TBL_ValidateCodecLoadSize(&txn, &h), CFE_SUCCESS);
    CHECK_INT(txn.NumPendingEvents, 0);
    h.Offset++;
    CHECK_INT(CFE_TBL_ValidateCodecLoadSize(&txn, &h), CFE_TBL_ERR_FILE_TOO_LARGE);
    CHECK_PENDING(CFE_TBL_LOAD_EXCEEDS_SIZE_ERR_EID, @{41|101}@, @{40|100}@);
    h.Offset = 0xFFFFFFF@{0|8}@; /* the sum is small again */
    CHECK_INT(CFE_TBL_ValidateCodecLoadSize(&txn, &h), CFE_TBL_ERR_FILE_TOO_LARGE);
}
TEST(CFE_TBL_CodecGetFinalStatus__warns_of_a_part)
{
    CFE_TBL_File_Hdr_t h = { .NumBytes = @{40|100}@ };
    tables_up();
    on(table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT));
    CHECK_INT(CFE_TBL_CodecGetFinalStatus(&txn, &h), CFE_SUCCESS);
    h.NumBytes--;
    CHECK_INT(CFE_TBL_CodecGetFinalStatus(&txn, &h), CFE_TBL_WARN_SHORT_FILE);
    h.Offset = 1;
    CHECK_INT(CFE_TBL_CodecGetFinalStatus(&txn, &h), CFE_TBL_WARN_PARTIAL_LOAD);
}
TEST(CFE_TBL_EncodeHeadersToFile__writes_what_the_other_reads)
{
    CFE_TBL_File_Hdr_t h = { 0, @{5|600}@, @{40|100}@, "UNIT.@{T|U}@" }, back;
    unsigned char      b[12];
    osal_id_t          fd;
    tables_up();
    mkdir("cf", 0700);
    CHECK_INT(OS_OpenCreate(&fd, "/cf/h", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_SUCCESS);
    CHECK_INT(CFE_TBL_EncodeHeadersToFile(on_none(), fd, &h), CFE_SUCCESS);
    CHECK_INT(OS_lseek(fd, 0, OS_SEEK_SET), 0);
    CHECK_INT(OS_read(fd, b, 12), 12);
    CHECK(b[7] == @{5|600 % 256}@ && b[6] == @{0|2}@ && b[11] == @{40|100}@);
    CHECK_INT(h.NumBytes, @{40|100}@);
    CHECK_INT(OS_lseek(fd, 0, OS_SEEK_SET), 0);
    CHECK_INT(CFE_TBL_DecodeHeadersFromFile(&txn, fd, &back), CFE_SUCCESS);
    CHECK(memcmp(&back, &h, sizeof h) == 0 && txn.NumPendingEvents == 0);
    file_limit(sizeof h + @{10|20}@);
    CHECK_INT(CFE_TBL_EncodeHeadersToFile(&txn, fd, &h), CFE_TBL_ERR_ACCESS);
    file_limit(0);
    CHECK_PENDING(CFE_TBL_WRITE_TBL_HDR_ERR_EID, @{10|20}@, sizeof h);
    OS_close(fd);
}
TEST(CFE_TBL_DecodeHeadersFromFile__ends_the_name_and_needs_all_of_it)
{
    CFE_TBL_File_Hdr_t h, back = { .NumBytes = 77 };
    osal_id_t          fd;
    tables_up();
    mkdir("cf", 0700);
    memset(&h, '@{x|y}@', sizeof h);
    CHECK_INT(OS_OpenCreate(&fd, "/cf/h", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_SUCCESS);
    CHECK_INT(OS_write(fd, &h, sizeof h), sizeof h);
    CHECK_INT(OS_write(fd, &h, @{10|20}@), @{10|20}@);
    CHECK_INT(OS_lseek(fd, sizeof h, OS_SEEK_SET), sizeof h);
    CHECK_INT(CFE_TBL_DecodeHeadersFromFile(on_none(), fd, &back), CFE_TBL_ERR_NO_TBL_HEADER);
    CHECK_PENDING(CFE_TBL_FILE_TBL_HDR_ERR_EID, @{10|20}@, sizeof h);
    CHECK_INT(back.NumBytes, 77);
    CHECK_INT(OS_lseek(fd, 0, OS_SEEK_SET), 0);
    CHECK_INT(CFE_TBL_DecodeHeadersFromFile(&txn, fd, &back), CFE_SUCCESS);
    CHECK_INT(strlen(back.TableName), sizeof back.TableName - 1);
    OS_close(fd);
}
TEST(CFE_TBL_DecodeInputData__copies_between_buffers)
{
    char               one[8] = "@{abc|xyz}@", two[8] = "";
    CFE_TBL_LoadBuff_t a = { .BufferPtr = one, .AllocationSize = 8, .ContentSize = 4 }, b = { .BufferPtr = two, .AllocationSize = 8, .Crc = 5 };
    CHECK_INT(CFE_TBL_DecodeInputData(on_none(), &a, &b), CFE_SUCCESS);
    CHECK_STR(two, "@{abc|xyz}@");
    CHECK_INT(b.ContentSize, 4);
    a.Crc = 5;
    CHECK_INT(CFE_TBL_DecodeInputData(&txn, &a, &a), CFE_SUCCESS); /* nothing to do */
    CHECK_INT(a.Crc, 5);
}
TEST(CFE_TBL_EncodeOutputData__copies_between_buffers)
{
    char               one[8] = "@{abc|xyz}@", two[8] = "";
    CFE_TBL_LoadBuff_t a = { .BufferPtr = one, .AllocationSize = 8, .ContentSize = 4 }, b = { .BufferPtr = two, .AllocationSize = 8, .Crc = 5 };
    CHECK_INT(CFE_TBL_EncodeOutputData(on_none(), &a, &b), CFE_SUCCESS);
    CHECK_STR(two, "@{abc|xyz}@");
    CHECK_INT(b.ContentSize, 4);
    a.Crc = 5;
    CHECK_INT(CFE_TBL_EncodeOutputData(&txn, &a, &a), CFE_SUCCESS);
    CHECK_INT(a.Crc, 5);
}
TEST(CFE_TBL_AcquireCodecBuffer__is_the_one_being_loaded)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CHECK(CFE_TBL_AcquireCodecBuffer(record(h)) == NULL);
    CFE_TBL_LoadBuff_t *b = loading(h, 1);
    CHECK(CFE_TBL_AcquireCodecBuffer(record(h)) == b);
}
TEST(CFE_TBL_ReleaseCodecBuffer__leaves_the_load_in_progress)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    CFE_TBL_ReleaseCodecBuffer(NULL);
    CFE_TBL_LoadBuff_t *b = loading(h, 1);
    CFE_TBL_ReleaseCodecBuffer(CFE_TBL_AcquireCodecBuffer(record(h)));
    CHECK(CFE_TBL_GetLoadInProgressBuffer(record(h)) == b && value_in(b) == 1);
}
