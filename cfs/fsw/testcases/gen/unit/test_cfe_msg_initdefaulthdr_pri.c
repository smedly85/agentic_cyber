#include "cfe/modules/msg/fsw/src/cfe_msg_initdefaulthdr_pri.c"
#include "unit.h"

TEST(CFE_MSG_InitDefaultHdr__is_a_whole_packet_of_version_one)
{
    static const uint8 expected[] = { 0, 0, 0xC0, @{0|9}@ }; /* version bits 0, unsegmented (11), count untouched */
    CFE_MSG_Message_t  m;
    memset(&m, 0, sizeof m);
    m.CCSDS.Pri.Sequence[1] = @{0|9}@;
    CFE_MSG_InitDefaultHdr(&m);
    CHECK(memcmp(&m, expected, sizeof expected) == 0);
}
