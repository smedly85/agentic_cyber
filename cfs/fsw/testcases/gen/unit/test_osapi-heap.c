#include "osal/src/os/shared/src/osapi-heap.c"
#include "unit.h"

TEST(OS_HeapGetInfo__needs_somewhere_to_write)
{
    OS_heap_prop_t heap;
    @{|osal_up();}@
    CHECK_INT(OS_HeapGetInfo(NULL), OS_INVALID_POINTER);
    CHECK_INT(OS_HeapGetInfo(&heap), OS_ERR_NOT_IMPLEMENTED); /* on this host */
}
