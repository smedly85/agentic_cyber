#include "apps/to_lab/fsw/src/to_lab_passthru_encode.c"
#include "core.h"

TEST(TO_LAB_EncodeOutputMessage__passes_the_message_on)
{
    const void      *got  = NULL;
    size_t           size = 0;
    CFE_SB_Buffer_t *m    = command(0x1801, 0, @{8|300}@);
    CHECK_INT(TO_LAB_EncodeOutputMessage(m, &got, &size), CFE_SUCCESS);
    CHECK(got == m);
    CHECK_INT(size, @{8|300}@);
}
