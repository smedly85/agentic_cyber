/* The command checksum of the cFS secondary header. */
#include "cfe/modules/msg/fsw/src/cfe_msg_sechdr_checksum.c"
#include "unit.h"

/* A no-op style command, 8 bytes: ID, sequence, length 1 (total - 7), function code, checksum. */
union packet { CFE_MSG_Message_t msg; unsigned char byte[16]; };

TEST(CFE_MSG_GenerateChecksum__makes_all_bytes_xor_to_ff)
{
    union packet p = { .byte = { @{0x18, 0x06|0x19, 0x43}@, 0xC0, 0x00, 0x00, @{0x01, 0x00|0x03, 0x05}@, 0x77, @{0, 0|0x12, 0x34}@ } };
    CHECK_INT(CFE_MSG_GenerateChecksum(&p.msg), CFE_SUCCESS);
    /* by hand: FF^@{18^06^C0^01^00 = 20|19^43^C0^03^05^12^34 = 45}@ */
    CHECK_INT(p.byte[7], @{0x20|0x45}@);
}

TEST(CFE_MSG_ValidateChecksum__accepts_only_the_right_value)
{
    bool         ok = false;
    union packet p = { .byte = { @{0x18, 0x06|0x19, 0x43}@, 0xC0, 0x00, 0x00, @{0x01, 0x00, 0x20|0x03, 0x05, 0x45, 0x12, 0x34}@ } };
    CHECK_INT(CFE_MSG_ValidateChecksum(&p.msg, &ok), CFE_SUCCESS);
    CHECK(ok);
    p.byte[7] ^= @{0x01|0x80}@;
    CHECK_INT(CFE_MSG_ValidateChecksum(&p.msg, &ok), CFE_SUCCESS);
    CHECK(!ok);
}

TEST(CFE_MSG_GenerateChecksum__refuses_telemetry_and_null)
{
    bool         ok;
    union packet p = { .byte = { @{0x08, 0x00|0x09, 0x20}@, 0xC0, 0x00, 0x00, 0x09 } };
    CHECK_INT(CFE_MSG_GenerateChecksum(NULL), CFE_MSG_BAD_ARGUMENT);
    CHECK_INT(CFE_MSG_GenerateChecksum(&p.msg), CFE_MSG_WRONG_MSG_TYPE);
    CHECK_INT(CFE_MSG_ValidateChecksum(&p.msg, &ok), CFE_MSG_WRONG_MSG_TYPE);
}

TEST(CFE_MSG_ComputeCheckSum__covers_the_packet_and_no_more)
{
    union packet p = { .byte = { @{0x18, 0x06|0x19, 0x43}@, 0xC0, 0x00, 0x00, @{0x01, 0x00, 0x20|0x03, 0x05, 0x45, 0x12, 0x34}@ } };
    CHECK_INT(CFE_MSG_ComputeCheckSum(&p.msg), 0); /* with the right checksum, everything cancels out */
    p.byte[@{8|10}@] = 0x7E;                            /* after its end */
    CHECK_INT(CFE_MSG_ComputeCheckSum(&p.msg), 0);
    p.byte[@{7|9}@] ^= 0x7E;
    CHECK_INT(CFE_MSG_ComputeCheckSum(&p.msg), 0x7E);
}
