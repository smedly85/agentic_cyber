#include "cfe/modules/resourceid/fsw/src/cfe_resourceid_api.c"
#include "unit.h"
#include "cfe_core_resourceid_basevalues.h"
#include "cfe_error.h"

enum { BASE = CFE_ES_@{APPID|LIBID}@_BASE };
#define ID(n) CFE_ResourceId_FromInteger(BASE + (n))
#define IS(id, n) CHECK_INT(CFE_ResourceId_ToInteger(id), BASE + (n))

static uint32 busy; /* one bit for each slot of a table of 8 */
static bool in_use(CFE_ResourceId_t id) { return busy >> CFE_ResourceId_GetSerial(id) % 8 & 1; }

TEST(CFE_ResourceId_FindNext__goes_on_from_the_last_id)
{
    IS(CFE_ResourceId_FindNext(ID(@{2|5}@), 8, in_use), @{3|6}@);
    IS(CFE_ResourceId_FindNext(ID(CFE_RESOURCEID_MAX), @{8|10}@, in_use), @{0|6}@); /* from the last id on to the slot after its own */
    busy = 0x@{18|C0}@; /* slots 3 and 4; 6 and 7 */
    IS(CFE_ResourceId_FindNext(ID(@{2|5}@), 8, in_use), @{5|8}@);
    IS(CFE_ResourceId_FindNext(ID(@{7|15}@), 8, in_use), @{8|16}@); /* ids go on, slots repeat */
    busy = 0xFF & ~(1 << @{2|5}@);
    IS(CFE_ResourceId_FindNext(ID(@{2|5}@), 8, in_use), @{10|13}@);
    busy = 0xFF;
    CHECK(!CFE_ResourceId_IsDefined(CFE_ResourceId_FindNext(ID(@{2|5}@), 8, in_use)));
    CHECK(!CFE_ResourceId_IsDefined(CFE_ResourceId_FindNext(ID(1), 8, NULL)));
}

static CFE_ResourceId_t by_step(CFE_ResourceId_t id, void *step)
{
    return CFE_ResourceId_GetSerial(id) > 50 ? CFE_RESOURCEID_UNDEFINED : CFE_ResourceId_FromInteger(CFE_ResourceId_ToInteger(id) + *(int *)step);
}
TEST(CFE_ResourceId_FindNextEx__uses_the_callers_step)
{
    int step = @{3|5}@;
    busy = 1 << @{4|6}@;
    IS(CFE_ResourceId_FindNextEx(ID(1), by_step, &step, in_use), @{7|11}@); /* 4 is busy; 6 is */
    busy = 0xFF;
    CHECK(!CFE_ResourceId_IsDefined(CFE_ResourceId_FindNextEx(ID(1), by_step, &step, in_use)));
    CHECK(!CFE_ResourceId_IsDefined(CFE_ResourceId_FindNextEx(ID(1), NULL, &step, in_use)));
    CHECK(!CFE_ResourceId_IsDefined(CFE_ResourceId_FindNextEx(ID(1), by_step, &step, NULL)));
}

TEST(CFE_ResourceId_DefaultIncrementSerial__wraps_to_the_same_slot)
{
    CFE_ResourceId_DefaultIncrementState_t s = { .ResourceType = BASE, .TableSize = @{10|8}@, .RemainingCount = 2 };
    IS(CFE_ResourceId_DefaultIncrementSerial(ID(@{4|9}@), &s), @{5|10}@);
    IS(CFE_ResourceId_DefaultIncrementSerial(ID(CFE_RESOURCEID_MAX - 1), &s), @{5|7}@); /* 65535 modulo the size */
    CHECK_INT(s.RemainingCount, 0);
    CHECK(!CFE_ResourceId_IsDefined(CFE_ResourceId_DefaultIncrementSerial(ID(1), &s)));
}

TEST(CFE_ResourceId_GetBase__drops_the_serial_number)
{
    CHECK_INT(CFE_ResourceId_GetBase(ID(@{0|1234}@)), BASE);
    CHECK_INT(CFE_ResourceId_GetBase(ID(CFE_RESOURCEID_MAX)), BASE);
    CHECK_INT(CFE_ResourceId_GetBase(CFE_RESOURCEID_UNDEFINED), 0);
}

TEST(CFE_ResourceId_ToIndex__gives_the_slot)
{
    uint32 index = 99;
    CHECK_INT(CFE_ResourceId_ToIndex(ID(@{7|23}@), BASE, @{8|10}@, &index), CFE_SUCCESS);
    CHECK_INT(index, @{7|3}@);
    CHECK_INT(CFE_ResourceId_ToIndex(ID(CFE_RESOURCEID_MAX), BASE, @{100|1000}@, &index), CFE_SUCCESS);
    CHECK_INT(index, @{35|535}@);
    CHECK_INT(CFE_ResourceId_ToIndex(ID(CFE_RESOURCEID_MAX + @{1|9}@), BASE, 8, &index), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ResourceId_ToIndex(CFE_RESOURCEID_UNDEFINED, BASE, 8, &index), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ResourceId_ToIndex(ID(1), BASE, 0, &index), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ResourceId_ToIndex(ID(1), BASE, 8, NULL), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(index, @{35|535}@);
}

TEST(CFE_ResourceId_GetSerial__is_the_part_without_the_type)
{
    CHECK_INT(CFE_ResourceId_GetSerial(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + @{5|0xFFFE}@)), @{5|0xFFFE}@);
    CHECK_INT(CFE_ResourceId_GetSerial(CFE_ResourceId_FromInteger(CFE_ES_@{LIBID|POOLID}@_BASE)), 0);
    CHECK_INT(CFE_ResourceId_GetSerial(CFE_RESOURCEID_UNDEFINED), 0);
}
