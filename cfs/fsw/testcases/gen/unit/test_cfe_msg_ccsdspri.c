/* CCSDS 133.0-B: the length field of the primary header holds the packet's size minus seven. */
#include "cfe/modules/msg/fsw/src/cfe_msg_ccsdspri.c"
#include "unit.h"

TEST(CFE_MSG_SetSize__stores_the_ccsds_length)
{
    CFE_MSG_Message_t m;
    memset(&m, 0xFF, sizeof m);
    CHECK_INT(CFE_MSG_SetSize(&m, @{300|1031}@), CFE_SUCCESS);
    CHECK_INT(m.CCSDS.Pri.Length[0], @{1|4}@); /* 293 is 0x0125, 1024 is 0x0400 */
    CHECK_INT(m.CCSDS.Pri.Length[1], @{0x25|0}@);
    CHECK_INT(m.CCSDS.Pri.Sequence[1], 0xFF);
    CHECK_INT(CFE_MSG_SetSize(&m, @{7|8}@), CFE_SUCCESS);
    CHECK_INT(m.CCSDS.Pri.Length[1], @{0|1}@);
    CHECK_INT(CFE_MSG_SetSize(&m, 65542), CFE_SUCCESS);
    CHECK_INT(m.CCSDS.Pri.Length[0], 0xFF);
    CHECK_INT(CFE_MSG_SetSize(&m, @{65543|100000}@), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_SetSize(&m, @{6|0}@), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_SetSize(NULL, 10), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(m.CCSDS.Pri.Length[0], 0xFF);
}

static void pri(const CFE_MSG_Message_t *m, int b0, int b1, int b2, int b3)
{
    CHECK_INT(m->CCSDS.Pri.StreamId[0], b0);
    CHECK_INT(m->CCSDS.Pri.StreamId[1], b1);
    CHECK_INT(m->CCSDS.Pri.Sequence[0], b2);
    CHECK_INT(m->CCSDS.Pri.Sequence[1], b3);
}

TEST(CFE_MSG_SetDefaultCCSDSPri__version_application_and_unsegmented)
{
    CFE_MSG_Message_t m;
    memset(&m, @{0|0xFF}@, sizeof m);
    CFE_MSG_SetDefaultCCSDSPri(&m);
    pri(&m, @{0|0x18}@, 0, @{0xC0|0xFF}@, @{0|0xFF}@); /* the type and secondary header bits stay */
}
TEST(CFE_MSG_SetApId__changes_eleven_bits)
{
    CFE_MSG_Message_t m;
    memset(&m, 0xFF, sizeof m);
    CHECK_INT(CFE_MSG_SetApId(&m, @{0x123|0x4A5}@), CFE_SUCCESS);
    pri(&m, @{0xF9|0xFC}@, @{0x23|0xA5}@, 0xFF, 0xFF);
    CHECK_INT(CFE_MSG_SetApId(&m, 0x7FF), CFE_SUCCESS);
    CHECK_INT(CFE_MSG_SetApId(&m, @{0x800|0xFFFF}@), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_SetApId(NULL, 1), CFE_MSG_BAD_ARGUMENT);
    pri(&m, 0xFF, 0xFF, 0xFF, 0xFF);
}
TEST(CFE_MSG_SetHeaderVersion__changes_three_bits)
{
    CFE_MSG_Message_t m;
    memset(&m, 0, sizeof m);
    CHECK_INT(CFE_MSG_SetHeaderVersion(&m, @{5|3}@), CFE_SUCCESS);
    pri(&m, @{0xA0|0x60}@, 0, 0, 0);
    CHECK_INT(CFE_MSG_SetHeaderVersion(&m, 7), CFE_SUCCESS);
    CHECK_INT(CFE_MSG_SetHeaderVersion(&m, @{8|255}@), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_SetHeaderVersion(NULL, 1), CFE_MSG_BAD_ARGUMENT);
    pri(&m, 0xE0, 0, 0, 0);
}
TEST(CFE_MSG_SetSegmentationFlag__uses_the_ccsds_codes)
{
    CFE_MSG_Message_t m;
    memset(&m, @{0|0xFF}@, sizeof m);
    CHECK_INT(CFE_MSG_SetSegmentationFlag(&m, CFE_MSG_SegFlag_First), CFE_SUCCESS);
    CHECK_INT(m.CCSDS.Pri.Sequence[0], @{0x40|0x7F}@); /* 01: first, 00: continues, 10: last, 11: whole */
    CHECK_INT(CFE_MSG_SetSegmentationFlag(&m, CFE_MSG_SegFlag_Continue), CFE_SUCCESS);
    CHECK_INT(m.CCSDS.Pri.Sequence[0], @{0|0x3F}@);
    CHECK_INT(CFE_MSG_SetSegmentationFlag(&m, CFE_MSG_SegFlag_Unsegmented), CFE_SUCCESS);
    CHECK_INT(m.CCSDS.Pri.Sequence[0], @{0xC0|0xFF}@);
    CHECK_INT(CFE_MSG_SetSegmentationFlag(&m, CFE_MSG_SegFlag_Last), CFE_SUCCESS);
    CHECK_INT(CFE_MSG_SetSegmentationFlag(&m, @{CFE_MSG_SegFlag_Invalid|77}@), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_SetSegmentationFlag(NULL, CFE_MSG_SegFlag_Last), CFE_MSG_BAD_ARGUMENT);
    pri(&m, @{0|0xFF}@, @{0|0xFF}@, @{0x80|0xBF}@, @{0|0xFF}@);
}

static CFE_MSG_Message_t *header(int b0, int b1, int b2, int b3, int b4, int b5)
{
    static union { CFE_MSG_Message_t msg; unsigned char byte[16]; } p;
    unsigned char b[] = { b0, b1, b2, b3, b4, b5 };
    memcpy(p.byte, b, sizeof b);
    return &p.msg;
}

TEST(CFE_MSG_GetSize__is_the_ccsds_length_plus_seven)
{
    CFE_MSG_Size_t size = 5;
    CHECK_INT(CFE_MSG_GetSize(header(0, 0, 0, 0, @{0x01, 0x02|0x12, 0x00}@), &size), CFE_SUCCESS);
    CHECK_INT(size, @{0x102 + 7|0x1200 + 7}@);
    CHECK_INT(CFE_MSG_GetSize(header(0xFF, 0xFF, 0xFF, 0xFF, 0, 0), &size), CFE_SUCCESS);
    CHECK_INT(size, 7);
    CHECK_INT(CFE_MSG_GetSize(header(0, 0, 0, 0, 0xFF, 0xFF), &size), CFE_SUCCESS);
    CHECK_INT(size, 65542);
    CHECK_INT(CFE_MSG_GetSize(NULL, &size), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_GetSize(header(0, 0, 0, 0, 0, 0), NULL), CFE_MSG_BAD_ARGUMENT);
}

/* Byte 0 is the version (three bits), the type, the secondary header flag and three bits of the application. */
TEST(CFE_MSG_GetType__is_bit_four)
{
    CFE_MSG_Type_t type = CFE_MSG_Type_Invalid;
    CHECK_INT(CFE_MSG_GetType(header(0x10, 0, 0, 0, 0, 0), &type), CFE_SUCCESS);
    CHECK_INT(type, CFE_MSG_Type_Cmd);
    CHECK_INT(CFE_MSG_GetType(header(@{0xEF|0x08}@, 0xFF, 0xFF, 0xFF, 0, 0), &type), CFE_SUCCESS);
    CHECK_INT(type, CFE_MSG_Type_Tlm);
    CHECK_INT(CFE_MSG_GetType(NULL, &type), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_GetType(header(0, 0, 0, 0, 0, 0), NULL), CFE_MSG_BAD_ARGUMENT);
}

TEST(CFE_MSG_GetHasSecondaryHeader__is_bit_five)
{
    bool has = false;
    CHECK_INT(CFE_MSG_GetHasSecondaryHeader(header(@{0x08|0x18}@, 0, 0, 0, 0, 0), &has), CFE_SUCCESS);
    CHECK(has);
    CHECK_INT(CFE_MSG_GetHasSecondaryHeader(header(@{0xF7|0x10}@, 0xFF, 0xFF, 0xFF, 0, 0), &has), CFE_SUCCESS);
    CHECK(!has);
    CHECK_INT(CFE_MSG_GetHasSecondaryHeader(NULL, &has), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_GetHasSecondaryHeader(header(0, 0, 0, 0, 0, 0), NULL), CFE_MSG_BAD_ARGUMENT);
}

TEST(CFE_MSG_GetHeaderVersion__is_the_first_three_bits)
{
    CFE_MSG_HeaderVersion_t v = 9;
    CHECK_INT(CFE_MSG_GetHeaderVersion(header(@{0xA0|0xDF}@, 0, 0, 0, 0, 0), &v), CFE_SUCCESS);
    CHECK_INT(v, @{5|6}@);
    CHECK_INT(CFE_MSG_GetHeaderVersion(header(0x1F, 0xFF, 0xFF, 0xFF, 0, 0), &v), CFE_SUCCESS);
    CHECK_INT(v, 0);
    CHECK_INT(CFE_MSG_GetHeaderVersion(NULL, &v), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_GetHeaderVersion(header(0, 0, 0, 0, 0, 0), NULL), CFE_MSG_BAD_ARGUMENT);
}

TEST(CFE_MSG_SetSequenceCount__changes_fourteen_bits)
{
    CFE_MSG_Message_t *m = header(0x18, 0x06, 0xC0, 0, 0, 1);
    CHECK_INT(CFE_MSG_SetSequenceCount(m, @{0x1234|0x3FFF}@), CFE_SUCCESS);
    pri(m, 0x18, 0x06, @{0xD2, 0x34|0xFF, 0xFF}@);
    CHECK_INT(CFE_MSG_SetSequenceCount(header(0x18, 0x06, 0x7F, 0xFF, 0, 1), @{0|1}@), CFE_SUCCESS);
    pri(m, 0x18, 0x06, 0x40, @{0|1}@); /* the segmentation flags stay */
    CHECK_INT(CFE_MSG_SetSequenceCount(m, @{0x4000|0xFFFF}@), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_SetSequenceCount(NULL, 0), CFE_MSG_BAD_ARGUMENT);
    pri(m, 0x18, 0x06, 0x40, @{0|1}@);
}

TEST(CFE_MSG_GetNextSequenceCount__starts_again_after_fourteen_bits)
{
    CHECK_INT(CFE_MSG_GetNextSequenceCount(@{0|41}@), @{1|42}@);
    CHECK_INT(CFE_MSG_GetNextSequenceCount(0x3FFE), 0x3FFF);
    CHECK_INT(CFE_MSG_GetNextSequenceCount(0x3FFF), 0);
    CHECK_INT(CFE_MSG_GetNextSequenceCount(@{0x4000|0xFFFF}@), 0);
}
