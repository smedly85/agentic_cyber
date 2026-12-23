#include "psp/fsw/modules/iodriver/src/iodriver.c"
#include "unit.h"

TEST(iodriver_Init__makes_its_locks)
{
    osal_id_t id;
    osal_up();
    iodriver_Init(@{0|9}@);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), CFE_PSP_IODRIVER_LOCK_TABLE_SIZE);
    CHECK_INT(OS_MutSemGetIdByName(&id, "DriverMutex-0@{1|7}@"), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(id, CFE_PSP_IODriver_Mutex_Table[@{0|6}@]));
}
