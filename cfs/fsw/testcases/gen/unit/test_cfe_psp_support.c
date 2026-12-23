#include "psp/fsw/pc-linux/src/cfe_psp_support.c"
#include "unit.h"

TEST(CFE_PSP_Panic__aborts_the_process)
{
    CHECK_ABORTS((osal_up(), CFE_PSP_Panic(@{CFE_PSP_PANIC_STARTUP|CFE_PSP_PANIC_MEMORY_ALLOC}@)));
}

TEST(CFE_PSP_Panic__aborts_even_before_osal_is_up)
{
    CHECK_ABORTS(CFE_PSP_Panic(@{0|CFE_PSP_PANIC_CORE_APP}@));
}

/* CFE_PSP_Restart waits ten seconds before it aborts. This wait only notes what it left behind. */
struct left { bool shutdown, woken; uint32 waited; };
static struct left *left;
int32 OS_TaskDelay(uint32 milliseconds)
{
    sigset_t pending;
    sigpending(&pending);
    if (left)
        *left = (struct left) { CFE_PSP_IdleTaskState.ShutdownReq, sigismember(&pending, CFE_PSP_EXCEPTION_EVENT_SIGNAL), milliseconds };
    return OS_SUCCESS;
}
static void restart(uint32 type)
{
    osal_up();
    CFE_PSP_IdleTaskState.ThreadID = pthread_self();
    CFE_PSP_Restart(type);
}
static void check_restart(uint32 type, bool removed)
{
    void CFE_PSP_SetupReservedMemoryMap(void);
    extern int      ResetAreaShmId;
    struct shmid_ds s;
    CFE_PSP_SetupReservedMemoryMap(); /* shared with the process that restarts */
    left = mmap(NULL, sizeof *left, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    CFE_PSP_ReservedMemoryMap.BootPtr->ValidityFlag = CFE_PSP_BOOTRECORD_INVALID;
    CHECK_ABORTS(restart(type));
    CHECK_INT(CFE_PSP_ReservedMemoryMap.BootPtr->NextResetType, type);
    CHECK_INT(CFE_PSP_ReservedMemoryMap.BootPtr->ValidityFlag, CFE_PSP_BOOTRECORD_VALID);
    CHECK(left->shutdown && left->woken);
    CHECK_INT(shmctl(ResetAreaShmId, IPC_STAT, &s), 0);
    CHECK_INT(!!(s.shm_perm.mode & SHM_DEST), removed);
}
TEST(CFE_PSP_Restart__a_power_on_reset_gives_up_the_reserved_memory) { check_restart(CFE_PSP_RST_TYPE_POWERON, @{true|1}@); }
TEST(CFE_PSP_Restart__a_processor_reset_keeps_the_reserved_memory) { check_restart(CFE_PSP_RST_TYPE_PROCESSOR, @{false|0}@); }

TEST(CFE_PSP_GetProcessorId__is_the_one_given_at_the_start)
{
    CFE_PSP_CpuId        = @{3|0xFFFFFFFF}@;
    CFE_PSP_SpacecraftId = 66;
    CHECK_INT(CFE_PSP_GetProcessorId(), @{3|0xFFFFFFFF}@);
}

TEST(CFE_PSP_GetSpacecraftId__is_the_one_given_at_the_start)
{
    CFE_PSP_CpuId        = 1;
    CFE_PSP_SpacecraftId = @{66|0x80000001}@;
    CHECK_INT(CFE_PSP_GetSpacecraftId(), @{66|0x80000001}@);
}
