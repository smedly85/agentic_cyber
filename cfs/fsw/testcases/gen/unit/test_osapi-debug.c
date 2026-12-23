#include "osal/src/os/shared/src/osapi-debug.c"
#include "unit.h"

TEST(OS_DebugPrintf__prints_function_line_and_message)
{
    void OS_BSP_Initialize(void);
    OS_BSP_Initialize();
    capture();
    OS_SharedGlobalVars.DebugLevel = 1;
    OS_DebugPrintf(1, "@{some_function|caller}@", @{321|8}@, "value %d of %s\n", @{7|-4}@, "@{abc|z}@");
    CHECK_STR(captured(), "@{some_function():321:value 7 of abc|caller():8:value -4 of z}@\n");
}

TEST(OS_DebugPrintf__obeys_the_debug_level)
{
    void OS_BSP_Initialize(void);
    OS_BSP_Initialize();
    capture();
    OS_SharedGlobalVars.DebugLevel = @{1|2}@;
    OS_DebugPrintf(@{2|3}@, "f", 1, "quiet\n");
    CHECK_STR(captured(), "");
    OS_SharedGlobalVars.DebugLevel = 3;
    OS_DebugPrintf(@{2|3}@, "f", 1, "loud\n");
    CHECK_HAS(captured(), "loud\n");
}

TEST(OS_DebugPrintf__takes_turns_with_other_output)
{
    void OS_BSP_Initialize(void), OS_BSP_Lock_Impl(void), OS_BSP_Unlock_Impl(void);
    OS_BSP_Initialize();
    capture();
    OS_SharedGlobalVars.DebugLevel = @{1|2}@;
    CHECK_WAITS_FOR(UNIT_LOCK(OS_BSP_Lock_Impl, OS_BSP_Unlock_Impl), OS_DebugPrintf(1, "f", 1, "text\n"));
}
