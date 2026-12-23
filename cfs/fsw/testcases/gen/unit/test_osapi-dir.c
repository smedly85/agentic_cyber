#include "osal/src/os/shared/src/osapi-dir.c"
#include "unit.h"

TEST(OS_DirAPI_Init__empties_the_table)
{
    memset(OS_dir_table, @{0xA5|0x5C}@, sizeof OS_dir_table);
    CHECK_INT(OS_DirAPI_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_dir_table);
}

TEST(OS_DirectoryClose__closes_once)
{
    osal_id_t map, id, other;
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&map, ".", "/@{d|dir}@"), OS_SUCCESS);
    int free_before = dup(0);
    close(free_before);
    CHECK_INT(OS_DirectoryOpen(&id, "/@{d|dir}@"), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_DIR), 1);
    CHECK_INT(OS_DirectoryClose(id), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_DIR), 0);
    CHECK_INT(dup(0), free_before); /* closed on the host too */
    CHECK_INT(OS_DirectoryClose(id), OS_ERR_INVALID_ID);
    CHECK_INT(OS_MutSemCreate(&other, "m", 0), OS_SUCCESS);
    CHECK_INT(OS_DirectoryClose(@{other|OS_OBJECT_ID_UNDEFINED}@), OS_ERR_INVALID_ID);
}
