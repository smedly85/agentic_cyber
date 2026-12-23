#include "osal/src/os/posix/src/os-impl-files.c"
#include "unit.h"

TEST(OS_Posix_StreamAPI_Impl_Init__marks_every_file_closed)
{
    memset(OS_impl_filehandle_table, @{0|1}@, sizeof OS_impl_filehandle_table);
    OS_IMPL_SELF_EUID = @{77|1}@, OS_IMPL_SELF_EGID = @{88|1}@;
    CHECK_INT(OS_Posix_StreamAPI_Impl_Init(), OS_SUCCESS);
    for (int i = 0; i < OS_MAX_NUM_OPEN_FILES; i++)
        CHECK_INT(OS_impl_filehandle_table[i].fd, -1);
    CHECK_INT(OS_IMPL_SELF_EUID, geteuid());
    CHECK_INT(OS_IMPL_SELF_EGID, getegid());
}
