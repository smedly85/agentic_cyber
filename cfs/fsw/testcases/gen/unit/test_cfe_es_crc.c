#include "cfe/modules/es/fsw/src/cfe_es_crc.c"
#include "unit.h"

/* CRC-16/ARC: polynomial 0x8005 reflected (0xA001), no initial value, no final change. */
static uint16 bit_by_bit(const unsigned char *data, size_t n, uint16 crc)
{
    while (n--)
    {
        crc ^= *data++;
        for (int i = 0; i < 8; i++)
            crc = crc & 1 ? crc >> 1 ^ 0xA001 : crc >> 1;
    }
    return crc;
}

TEST(CFE_ES_ComputeCRC_Algo_16_ARC__follows_the_polynomial)
{
    unsigned char all[256];
    CHECK_INT(CFE_ES_ComputeCRC_Algo_16_ARC("123456789", 9, 0), 0xBB3D); /* its published check value */
    for (int i = 0; i < 256; i++)
    {
        all[i] = i * @{1|7}@;
        CHECK_INT(CFE_ES_ComputeCRC_Algo_16_ARC(all + i, 1, @{0|0x1D0F}@), bit_by_bit(all + i, 1, @{0|0x1D0F}@));
    }
    CHECK_INT(CFE_ES_ComputeCRC_Algo_16_ARC(all, 256, @{0xFFFF|1}@), bit_by_bit(all, 256, @{0xFFFF|1}@));
    CHECK_INT(CFE_ES_ComputeCRC_Algo_16_ARC(all, 0, @{0x1234|0x4321}@), @{0x1234|0x4321}@);
}
TEST(CFE_ES_ComputeCRC_Algo_NONE__is_zero)
{
    CHECK_INT(CFE_ES_ComputeCRC_Algo_NONE("@{abc|x}@", @{3|1}@, @{0|99}@), 0);
}
TEST(CFE_ES_ComputeCRC_GetParams__knows_one_algorithm)
{
    CFE_ES_ComputeCRC_Params_t *p = CFE_ES_ComputeCRC_GetParams(CFE_ES_CrcType_16_ARC);
    CHECK(p->Algorithm == CFE_ES_ComputeCRC_Algo_16_ARC);
    CHECK_INT(p->InitialValue, 0);
    CHECK_INT(p->FinalXOR, 0);
    CHECK(CFE_ES_ComputeCRC_GetParams(CFE_ES_CrcType_NONE)->Algorithm == CFE_ES_ComputeCRC_Algo_NONE);
    CHECK(CFE_ES_ComputeCRC_GetParams(CFE_ES_CrcType_MAX + @{0|50}@)->Algorithm == CFE_ES_ComputeCRC_Algo_NONE);
}
