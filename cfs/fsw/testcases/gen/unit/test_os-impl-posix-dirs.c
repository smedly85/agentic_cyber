#include "osal/src/os/portable/os-impl-posix-dirs.c"
#include "unit.h"

TEST(OS_DirClose_Impl__closes_the_directory)
{
    OS_object_token_t              token = { .obj_type = OS_OBJECT_TYPE_OS_DIR, .obj_idx = @{1|3}@ };
    OS_impl_dir_internal_record_t *dir   = OS_OBJECT_TABLE_GET(OS_impl_dir_table, token);
    dir->dp = opendir("@{.|/}@");
    CHECK(dir->dp != NULL);
    int fd = dirfd(dir->dp);
    CHECK_INT(OS_DirClose_Impl(&token), OS_SUCCESS);
    CHECK(dir->dp == NULL);
    CHECK_INT(fcntl(fd, F_GETFD), -1);
}
