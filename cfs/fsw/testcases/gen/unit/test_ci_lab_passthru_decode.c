#include "apps/ci_lab/fsw/src/ci_lab_passthru_decode.c"
#include "core.h"
#include "cfe/modules/sb/fsw/src/cfe_sb_module_all.h"

TEST(CI_LAB_DecodeInputMessage__passes_a_whole_packet_on)
{
    CFE_SB_Buffer_t *got = NULL, *sent;
    core_app("CI_LAB");
    sent = command(0x1801, 0, @{8|40}@);
    CHECK_INT(CI_LAB_DecodeInputMessage(sent, @{8|40}@, &got), CFE_SUCCESS);
    CHECK(got == sent);
    CHECK_INT(CI_LAB_DecodeInputMessage(sent, @{9|100}@, &got), CFE_SUCCESS); /* more than the header says */
    CHECK_STR(event(CI_LAB_INGEST_LEN_ERR_EID), "");
}
TEST(CI_LAB_DecodeInputMessage__refuses_a_part_of_one)
{
    CFE_SB_Buffer_t *got, *sent;
    core_app("CI_LAB");
    sent = command(0x1801, 0, @{20|40}@);
    CHECK_INT(CI_LAB_DecodeInputMessage(sent, @{19|8}@, &got), CFE_STATUS_WRONG_MSG_LENGTH);
    CHECK_HAS(event(CI_LAB_INGEST_LEN_ERR_EID), "length mismatch, @{20|40}@ (hdr) / @{19|8}@ (packet)");
    got = sent;
    CHECK_INT(CI_LAB_DecodeInputMessage(sent, @{7|0}@, &got), CFE_STATUS_WRONG_MSG_LENGTH);
    CHECK_HAS(event(CI_LAB_INGEST_LEN_ERR_EID), "bad packet length=@{7|0}@");
    CHECK(got == NULL);
}
TEST(CI_LAB_GetInputBuffer__takes_a_buffer_of_the_bus)
{
    void               *got  = NULL;
    size_t              size = 0;
    CFE_ES_MemPoolBuf_t b;
    core_app("CI_LAB");
    CHECK_INT(CI_LAB_GetInputBuffer(&got, &size), CFE_SUCCESS);
    CHECK_INT(size, 768);
    CHECK(got != NULL);
    memset(got, '@{x|y}@', size);
    CHECK_INT(CFE_SB_ReleaseMessageBuffer(got), CFE_SUCCESS);
    for (size_t n = 32768; n >= 8; n /= 2)
        while (CFE_ES_GetPoolBuf(&b, CFE_SB_Global.Mem.PoolHdl, n) > 0)
            ;
    CHECK_INT(CI_LAB_GetInputBuffer(&got, &size), CFE_SB_BUF_ALOC_ERR);
    CHECK(got == NULL && size == 0);
    CHECK_HAS(event(CI_LAB_INGEST_ALLOC_ERR_EID), "buffer allocation failed");
}
