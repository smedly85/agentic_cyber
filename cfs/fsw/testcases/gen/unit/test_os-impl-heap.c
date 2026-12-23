#include "osal/src/os/posix/src/os-impl-heap.c"
#include "unit.h"

TEST(OS_HeapGetInfo_Impl__is_not_available_on_the_host)
{
    OS_heap_prop_t heap;
    memset(&heap, @{0|1}@, sizeof heap);
    CHECK_INT(OS_HeapGetInfo_Impl(&heap), OS_ERR_NOT_IMPLEMENTED);
}
