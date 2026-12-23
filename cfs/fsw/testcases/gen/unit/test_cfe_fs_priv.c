#include "cfe/modules/fs/fsw/src/cfe_fs_priv.c"
#include "es.h"

TEST(CFE_FS_EarlyInit__clears_its_data_and_makes_its_lock)
{
    osal_id_t id;
    es_up();
    memset(&CFE_FS_Global, @{0xFF|0x5A}@, sizeof CFE_FS_Global);
    CHECK_INT(CFE_FS_EarlyInit(), CFE_SUCCESS);
    CHECK_INT(OS_MutSemGetIdByName(&id, "CFE_FS_SharedMutex"), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(id, CFE_FS_Global.SharedDataMutexId));
    CFE_FS_Global.SharedDataMutexId = OS_OBJECT_ID_UNDEFINED;
    CHECK_ZERO(CFE_FS_Global);
    CHECK_INT(CFE_FS_EarlyInit(), CFE_STATUS_EXTERNAL_RESOURCE_FAIL); /* the name is taken */
    CHECK_HAS(syslog_text(), "Shared Data Mutex creation failed");
}

TEST(CFE_FS_LockSharedData__waits_for_the_others)
{
    es_up();
    CHECK_INT(CFE_FS_EarlyInit(), CFE_SUCCESS);
    CHECK_WAITS(CFE_FS_Global.SharedDataMutexId, CFE_FS_LockSharedData("f"), CFE_FS_UnlockSharedData("f"));
    CHECK_LACKS(syslog_text(), "Mutex");
    CFE_FS_Global.SharedDataMutexId = OS_OBJECT_ID_UNDEFINED;
    CFE_FS_LockSharedData("@{fetch|store}@");
    CFE_FS_UnlockSharedData("x");
    CHECK_HAS(syslog_text(), "SharedData Mutex Take Err Stat=-");
    CHECK_HAS(syslog_text(), "Function=@{fetch|store}@");
}
TEST(CFE_FS_UnlockSharedData__lets_the_others_in)
{
    es_up();
    CHECK_INT(CFE_FS_EarlyInit(), CFE_SUCCESS);
    CFE_FS_LockSharedData("f");
    CFE_FS_UnlockSharedData("f"); /* a mutex still taken fails the test */
    CHECK_LACKS(syslog_text(), "Mutex");
    CFE_FS_Global.SharedDataMutexId = OS_OBJECT_ID_UNDEFINED;
    CFE_FS_LockSharedData("x");
    CFE_FS_UnlockSharedData("@{fetch|store}@");
    CHECK_HAS(syslog_text(), "SharedData Mutex Give Err Stat=-");
    CHECK_HAS(syslog_text(), "Function=@{fetch|store}@");
}
