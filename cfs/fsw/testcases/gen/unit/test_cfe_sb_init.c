#include "cfe/modules/sb/fsw/src/cfe_sb_init.c"
#include "es.h"

static void check_buffers(void)
{
    CFE_ES_MemPoolBuf_t buffer;
    CHECK(CFE_SB_Global.InTransitList.Next == &CFE_SB_Global.InTransitList && CFE_SB_Global.InTransitList.Prev == &CFE_SB_Global.InTransitList);
    CHECK(CFE_SB_Global.ZeroCopyList.Next == &CFE_SB_Global.ZeroCopyList && CFE_SB_Global.ZeroCopyList.Prev == &CFE_SB_Global.ZeroCopyList);
    CHECK_INT(CFE_ES_GetPoolBuf(&buffer, CFE_SB_Global.Mem.PoolHdl, @{32896|1000}@), @{32896|1000}@); /* the largest message with its header */
    CHECK((char *)buffer > (char *)&CFE_SB_Global && (char *)buffer < (char *)(&CFE_SB_Global + 1));
}

TEST(CFE_SB_InitBuffers__makes_the_pool_for_messages)
{
    cds_up();
    CHECK_INT(CFE_SB_InitBuffers(), CFE_SUCCESS);
    check_buffers();
    CFE_Config_SetValue(CFE_CONFIGID_PLATFORM_SB_MEM_BLOCK_SIZE, @{1|0}@); /* no block sizes; the standard ones serve */
    CHECK_INT(CFE_SB_InitBuffers(), CFE_SUCCESS);
    for (int i = 2; i < CFE_PLATFORM_ES_MAX_MEMORY_POOLS; i++)
        CFE_SB_InitBuffers();
    CHECK_INT(CFE_SB_InitBuffers(), CFE_ES_NO_RESOURCE_IDS_AVAILABLE);
    CHECK_HAS(syslog_text(), "PoolCreate failed for SB Buffers");
}

TEST(CFE_SB_InitPipeTbl__starts_the_pipe_ids)
{
    CFE_SB_Global.LastPipeId = CFE_ResourceId_FromInteger(@{1|77}@);
    CFE_SB_InitPipeTbl();
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_SB_Global.LastPipeId), CFE_SB_PIPEID_BASE);
}

TEST(CFE_SB_EarlyInit__prepares_everything)
{
    CFE_SB_MsgId_t id;
    osal_id_t      lock;
    cds_up();
    memset(&CFE_SB_Global, @{0xFF|0x5A}@, sizeof CFE_SB_Global);
    CFE_SBR_Init();
    CFE_SBR_AddRoute(CFE_SB_ValueToMsgId(@{0x1806|0x0801}@), NULL);
    CHECK_INT(CFE_SB_EarlyInit(), CFE_SUCCESS);
    CHECK_INT(OS_MutSemGetIdByName(&lock, "CFE_SB_DataMutex"), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(lock, CFE_SB_Global.SharedDataMutexId));
    CHECK_INT(CFE_SB_Global.SubscriptionReporting, CFE_SB_DISABLE);
    CHECK_ZERO(CFE_SB_Global.PipeTbl);
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_SB_Global.LastPipeId), CFE_SB_PIPEID_BASE);
    CHECK_INT(CFE_MSG_GetMsgId(CFE_MSG_PTR(CFE_SB_Global.StatTlmMsg.TelemetryHeader), &id), CFE_SUCCESS);
    CHECK_INT(CFE_SB_MsgIdToValue(id), 0x080A);
    CHECK(!CFE_SBR_IsValidRouteId(CFE_SBR_GetRouteId(CFE_SB_ValueToMsgId(@{0x1806|0x0801}@))));
    check_buffers();
    CHECK_INT(CFE_SB_EarlyInit(), CFE_STATUS_EXTERNAL_RESOURCE_FAIL); /* its lock exists */
}

TEST(CFE_SB_EarlyInit__reports_that_there_is_no_pool)
{
    es_up();
    CFE_ES_Global.LastMemPoolId = @{CFE_RESOURCEID_UNDEFINED|CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE)}@;
    CHECK_INT(CFE_SB_EarlyInit(), CFE_ES_NO_RESOURCE_IDS_AVAILABLE);
}
