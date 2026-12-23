/* Memory that survives a processor reset: CDS, reset area, user reserved area. */
#include "psp/fsw/pc-linux/src/cfe_psp_memory.c"
#define UNIT_PANICS
#include "unit.h"

#define MAP CFE_PSP_ReservedMemoryMap

static void key(const char *file) { close(open(file, O_RDONLY | O_CREAT, S_IRWXU)); }

TEST(CFE_PSP_SetupReservedMemoryMap__maps_every_area)
{
    CFE_PSP_SetupReservedMemoryMap();
    CHECK_INT(MAP.CDSMemory.BlockSize, CFE_PSP_CDS_SIZE);
    CHECK_INT(MAP.ResetMemory.BlockSize, CFE_PSP_RESET_AREA_SIZE);
    CHECK_INT(MAP.UserReservedMemory.BlockSize, CFE_PSP_USER_RESERVED_SIZE);
    memset(MAP.CDSMemory.BlockPtr, @{1|7}@, CFE_PSP_CDS_SIZE);
    memset(MAP.ResetMemory.BlockPtr, 2, CFE_PSP_RESET_AREA_SIZE);
    memset(MAP.UserReservedMemory.BlockPtr, 3, CFE_PSP_USER_RESERVED_SIZE);
    CHECK_INT(*(char *)MAP.CDSMemory.BlockPtr, @{1|7}@); /* the areas do not overlap */
    CHECK_INT(*(char *)MAP.ResetMemory.BlockPtr, 2);
    MAP.BootPtr->NextResetType = 77;
    MAP.ExceptionStoragePtr->NumWritten = 5;
    CHECK_INT(((char *)MAP.ResetMemory.BlockPtr)[CFE_PSP_RESET_AREA_SIZE - 1], 2);
    CHECK_INT(MAP.BootPtr->NextResetType, 77);
}

TEST(CFE_PSP_SetupReservedMemoryMap__leaves_no_file_open)
{
    int before = dup(0);
    close(before);
    CFE_PSP_SetupReservedMemoryMap();
    CHECK_INT(dup(0), before);
    CHECK(access(CFE_PSP_@{CDS|RESET}@_KEY_FILE, F_OK) == 0);
}

TEST(CFE_PSP_SetupReservedMemoryMap__describes_all_memory_as_ram)
{
    uint32  type, attr;
    cpuaddr start;
    size_t  size, word;
    CFE_PSP_SetupReservedMemoryMap();
    CHECK_INT(CFE_PSP_MemRangeGet(0, &type, &start, &size, &word, &attr), CFE_PSP_SUCCESS);
    CHECK_INT(type, CFE_PSP_MEM_RAM);
    CHECK_INT(start, 0);
    CHECK(size == SIZE_MAX);
    CHECK_INT(attr, CFE_PSP_MEM_ATTR_READWRITE);
    CHECK_INT(CFE_PSP_MemValidateRange((cpuaddr)&type, @{4|1}@, CFE_PSP_MEM_ANY), CFE_PSP_SUCCESS);
}

TEST(CFE_PSP_SetupReservedMemoryMap__a_later_start_sees_the_same_memory)
{
    CFE_PSP_SetupReservedMemoryMap();
    strcpy(MAP.CDSMemory.BlockPtr, "@{kept|saved}@ cds");
    strcpy(MAP.ResetMemory.BlockPtr, "@{kept|saved}@ reset");
    strcpy(MAP.UserReservedMemory.BlockPtr, "@{kept|saved}@ user");
    memset(&MAP, 0, sizeof MAP);
    CFE_PSP_SetupReservedMemoryMap();
    CHECK_STR(MAP.CDSMemory.BlockPtr, "@{kept|saved}@ cds");
    CHECK_STR(MAP.ResetMemory.BlockPtr, "@{kept|saved}@ reset");
    CHECK_STR(MAP.UserReservedMemory.BlockPtr, "@{kept|saved}@ user");
}

TEST(CFE_PSP_InitProcessorReservedMemory__power_on_clears_everything)
{
    osal_up();
    CFE_PSP_SetupReservedMemoryMap();
    memset(MAP.CDSMemory.BlockPtr, @{0xAA|0x11}@, CFE_PSP_CDS_SIZE);
    memset(MAP.ResetMemory.BlockPtr, @{0xBB|0x22}@, CFE_PSP_RESET_AREA_SIZE);
    memset(MAP.UserReservedMemory.BlockPtr, @{0xCC|0x33}@, CFE_PSP_USER_RESERVED_SIZE);
    MAP.ExceptionStoragePtr->NumWritten = 3;
    memset(MAP.BootPtr, 0xFF, sizeof *MAP.BootPtr);
    CHECK_INT(CFE_PSP_InitProcessorReservedMemory(CFE_PSP_RST_TYPE_POWERON), CFE_PSP_SUCCESS);
    CHECK_ZERO(*(char(*)[CFE_PSP_CDS_SIZE])MAP.CDSMemory.BlockPtr);
    CHECK_ZERO(*(char(*)[CFE_PSP_RESET_AREA_SIZE])MAP.ResetMemory.BlockPtr);
    CHECK_ZERO(*(char(*)[CFE_PSP_USER_RESERVED_SIZE])MAP.UserReservedMemory.BlockPtr);
    CHECK_INT(MAP.ExceptionStoragePtr->NumWritten, 0);
    CHECK_INT(MAP.BootPtr->NextResetType, CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_INT(MAP.BootPtr->ValidityFlag, CFE_PSP_BOOTRECORD_INVALID);
}

TEST(CFE_PSP_InitProcessorReservedMemory__processor_reset_keeps_everything)
{
    osal_up();
    CFE_PSP_SetupReservedMemoryMap();
    ((char *)MAP.CDSMemory.BlockPtr)[@{100|CFE_PSP_CDS_SIZE - 1}@]            = 1;
    ((char *)MAP.ResetMemory.BlockPtr)[@{200|CFE_PSP_RESET_AREA_SIZE - 1}@]     = 2;
    ((char *)MAP.UserReservedMemory.BlockPtr)[@{300|0}@] = 3;
    CHECK_INT(CFE_PSP_InitProcessorReservedMemory(CFE_PSP_RST_TYPE_PROCESSOR), CFE_PSP_SUCCESS);
    CHECK_INT(((char *)MAP.CDSMemory.BlockPtr)[@{100|CFE_PSP_CDS_SIZE - 1}@], 1);
    CHECK_INT(((char *)MAP.ResetMemory.BlockPtr)[@{200|CFE_PSP_RESET_AREA_SIZE - 1}@], 2);
    CHECK_INT(((char *)MAP.UserReservedMemory.BlockPtr)[@{300|0}@], 3);
    CHECK_INT(MAP.BootPtr->NextResetType, CFE_PSP_RST_TYPE_POWERON); /* if this start does not end cleanly */
    CHECK_INT(MAP.BootPtr->ValidityFlag, CFE_PSP_BOOTRECORD_INVALID);
}

TEST(CFE_PSP_InitCDS__attaches_shared_memory)
{
    key(CFE_PSP_CDS_KEY_FILE);
    CFE_PSP_InitCDS();
    char *first = MAP.CDSMemory.BlockPtr;
    CHECK_INT(MAP.CDSMemory.BlockSize, CFE_PSP_CDS_SIZE);
    first[@{10|CFE_PSP_CDS_SIZE - 1}@] = @{42|24}@;
    CFE_PSP_InitCDS();
    CHECK_INT(((char *)MAP.CDSMemory.BlockPtr)[@{10|CFE_PSP_CDS_SIZE - 1}@], @{42|24}@);
}

TEST(CFE_PSP_InitCDS__panics_without_its_key_file)
{
    @{|key(CFE_PSP_RESET_KEY_FILE);}@
    CHECK_PANICS(CFE_PSP_InitCDS(), CFE_PSP_ERROR);
}

TEST(CFE_PSP_InitResetArea__attaches_shared_memory)
{
    key(CFE_PSP_RESET_KEY_FILE);
    CFE_PSP_InitResetArea();
    CHECK_INT(MAP.ResetMemory.BlockSize, CFE_PSP_RESET_AREA_SIZE);
    CHECK_INT((cpuaddr)MAP.ResetMemory.BlockPtr % sysconf(_SC_PAGESIZE), 0);
    ((char *)MAP.ResetMemory.BlockPtr)[@{0|CFE_PSP_RESET_AREA_SIZE - 1}@] = 9;
    MAP.BootPtr->NextResetType = @{1234|4321}@;
    CFE_PSP_InitResetArea();
    CHECK_INT(((char *)MAP.ResetMemory.BlockPtr)[@{0|CFE_PSP_RESET_AREA_SIZE - 1}@], 9);
    CHECK_INT(MAP.BootPtr->NextResetType, @{1234|4321}@);
}

TEST(CFE_PSP_InitResetArea__panics_without_its_key_file)
{
    @{|key(CFE_PSP_CDS_KEY_FILE);}@
    CHECK_PANICS(CFE_PSP_InitResetArea(), CFE_PSP_ERROR);
}

TEST(CFE_PSP_InitUserReservedArea__attaches_shared_memory)
{
    key(CFE_PSP_RESERVED_KEY_FILE);
    CFE_PSP_InitUserReservedArea();
    CHECK_INT(MAP.UserReservedMemory.BlockSize, CFE_PSP_USER_RESERVED_SIZE);
    ((char *)MAP.UserReservedMemory.BlockPtr)[@{5|CFE_PSP_USER_RESERVED_SIZE - 1}@] = @{6|3}@;
    CFE_PSP_InitUserReservedArea();
    CHECK_INT(((char *)MAP.UserReservedMemory.BlockPtr)[@{5|CFE_PSP_USER_RESERVED_SIZE - 1}@], @{6|3}@);
}

TEST(CFE_PSP_InitUserReservedArea__panics_without_its_key_file)
{
    @{|key(CFE_PSP_CDS_KEY_FILE);}@
    CHECK_PANICS(CFE_PSP_InitUserReservedArea(), CFE_PSP_ERROR);
}

TEST(CFE_PSP_InitVolatileDiskMem__leaves_the_other_areas_alone)
{
    CFE_PSP_SetupReservedMemoryMap();
    strcpy(MAP.UserReservedMemory.BlockPtr, "@{abc|xyz}@");
    CFE_PSP_InitVolatileDiskMem();
    CHECK_STR(MAP.UserReservedMemory.BlockPtr, "@{abc|xyz}@");
    CHECK_INT(MAP.UserReservedMemory.BlockSize, CFE_PSP_USER_RESERVED_SIZE);
}

/* A segment of that key exists but is too small, so the area cannot be had. */
static void too_small(const char *file, void (*init)(void))
{
    key(file);
    CHECK(shmget(ftok(file, 'R'), @{64|4096}@, 0644 | IPC_CREAT) != -1);
    init();
}
static void no_room(const char *file, void (*init)(void))
{
    key(file);
    no_more_memory();
    init();
}

TEST(CFE_PSP_InitCDS__panics_when_the_memory_cannot_be_had)
{
    CHECK_PANICS(too_small(CFE_PSP_CDS_KEY_FILE, CFE_PSP_InitCDS), CFE_PSP_ERROR);
    CHECK_PANICS(no_room(CFE_PSP_CDS_KEY_FILE, CFE_PSP_InitCDS), CFE_PSP_ERROR);
}

TEST(CFE_PSP_InitResetArea__panics_when_the_memory_cannot_be_had)
{
    CHECK_PANICS(too_small(CFE_PSP_RESET_KEY_FILE, CFE_PSP_InitResetArea), CFE_PSP_ERROR);
    CHECK_PANICS(no_room(CFE_PSP_RESET_KEY_FILE, CFE_PSP_InitResetArea), CFE_PSP_ERROR);
}

TEST(CFE_PSP_InitUserReservedArea__panics_when_the_memory_cannot_be_had)
{
    CHECK_PANICS(too_small(CFE_PSP_RESERVED_KEY_FILE, CFE_PSP_InitUserReservedArea), CFE_PSP_ERROR);
    CHECK_PANICS(no_room(CFE_PSP_RESERVED_KEY_FILE, CFE_PSP_InitUserReservedArea), CFE_PSP_ERROR);
}

TEST(CFE_PSP_GetResetArea__gives_the_area)
{
    cpuaddr at;
    uint32  size;
    CFE_PSP_SetupReservedMemoryMap();
    CHECK_INT(CFE_PSP_GetResetArea(&at, &size), CFE_PSP_SUCCESS);
    CHECK(at == (cpuaddr)MAP.ResetMemory.BlockPtr);
    CHECK_INT(size, CFE_PSP_RESET_AREA_SIZE);
    CHECK_INT(CFE_PSP_GetResetArea(&at, @{NULL|(uint32 *)0}@), CFE_PSP_ERROR);
}

TEST(CFE_PSP_GetVolatileDiskMem__gives_the_area)
{
    cpuaddr at;
    uint32  size;
    MAP.VolatileDiskMemory.BlockPtr = &at, MAP.VolatileDiskMemory.BlockSize = @{777|888}@;
    CHECK_INT(CFE_PSP_GetVolatileDiskMem(&at, &size), CFE_PSP_SUCCESS);
    CHECK(at == (cpuaddr)&at);
    CHECK_INT(size, @{777|888}@);
    CHECK_INT(CFE_PSP_GetVolatileDiskMem(&at, NULL), CFE_PSP_ERROR);
}

TEST(CFE_PSP_GetCDSSize__is_the_configured_size)
{
    uint32 size = @{0|5}@;
    CHECK_INT(CFE_PSP_GetCDSSize(&size), CFE_PSP_SUCCESS);
    CHECK_INT(size, CFE_PSP_CDS_SIZE);
    CHECK_INT(CFE_PSP_GetCDSSize(NULL), CFE_PSP_ERROR);
}

TEST(CFE_PSP_ReadFromCDS__copies_within_the_store_only)
{
    char got[16] = { 0 };
    CFE_PSP_SetupReservedMemoryMap();
    strcpy((char *)MAP.CDSMemory.BlockPtr + @{40|CFE_PSP_CDS_SIZE - 8}@, "@{ephemer|state 9}@");
    CHECK_INT(CFE_PSP_ReadFromCDS(got, @{40|CFE_PSP_CDS_SIZE - 8}@, 8), CFE_PSP_SUCCESS); /* up to the very end */
    CHECK_STR(got, "@{ephemer|state 9}@");
    CHECK_INT(CFE_PSP_ReadFromCDS(got, CFE_PSP_CDS_SIZE - @{4|7}@, 8), CFE_PSP_ERROR);
    CHECK_INT(CFE_PSP_ReadFromCDS(got, CFE_PSP_CDS_SIZE@{| + 9}@, 0), CFE_PSP_ERROR);
    CHECK_INT(CFE_PSP_ReadFromCDS(NULL, 0, 4), CFE_PSP_ERROR);
    CHECK_STR(got, "@{ephemer|state 9}@");
}

/* The function means to refuse a range that ends outside the CDS, but adds offset and size in 32
   bits, so a very large size passes its check and it copies far beyond the store. */
TEST_XFAIL(CFE_PSP_ReadFromCDS__refuses_a_size_that_wraps_around, "the end of the range overflows")
{
    char got[16];
    CFE_PSP_SetupReservedMemoryMap();
    CHECK_INT(CFE_PSP_ReadFromCDS(got, @{8|100}@, UINT32_MAX - @{4|50}@), CFE_PSP_ERROR);
}

static bool marked(int id)
{
    struct shmid_ds s;
    return shmctl(id, IPC_STAT, &s) != 0 || (s.shm_perm.mode & SHM_DEST);
}
static void check_delete(void (*delete)(void), bool cds, bool reset, bool user)
{
    capture();
    osal_up();
    CFE_PSP_SetupReservedMemoryMap();
    delete();
    CHECK_INT(marked(CDSShmId), cds);
    CHECK_INT(marked(ResetAreaShmId), reset);
    CHECK_INT(marked(UserShmId), user);
    CHECK_HAS(captured_with("removed"), "hared memory segment removed");
    CHECK_LACKS(captured(), "Error Removing");
}
static void check_nothing_to_delete(void (*delete)(void), int *id)
{
    capture();
    osal_up();
    *id = @{-1|1 << 30}@;
    delete();
    CHECK_HAS(captured_with("ipcrm"), "Error Removing");
}
TEST(CFE_PSP_DeleteCDS__removes_only_the_cds) { check_delete(CFE_PSP_DeleteCDS, true, false, false); }
TEST(CFE_PSP_DeleteResetArea__removes_only_the_reset_area) { check_delete(CFE_PSP_DeleteResetArea, false, true, false); }
TEST(CFE_PSP_DeleteUserReservedArea__removes_only_the_user_area) { check_delete(CFE_PSP_DeleteUserReservedArea, false, false, true); }
TEST(CFE_PSP_DeleteProcessorReservedMemory__removes_all_three) { check_delete(CFE_PSP_DeleteProcessorReservedMemory, true, true, true); }
TEST(CFE_PSP_DeleteCDS__reports_a_failure) { check_nothing_to_delete(CFE_PSP_DeleteCDS, &CDSShmId); }
TEST(CFE_PSP_DeleteResetArea__reports_a_failure) { check_nothing_to_delete(CFE_PSP_DeleteResetArea, &ResetAreaShmId); }
TEST(CFE_PSP_DeleteUserReservedArea__reports_a_failure) { check_nothing_to_delete(CFE_PSP_DeleteUserReservedArea, &UserShmId); }

TEST(CFE_PSP_WriteToCDS__writes_within_the_store_only)
{
    char *store;
    CFE_PSP_SetupReservedMemoryMap();
    store = MAP.CDSMemory.BlockPtr;
    memset(store, 0, CFE_PSP_CDS_SIZE);
    CHECK_INT(CFE_PSP_WriteToCDS("@{abc|xyz}@", @{5|100}@, 3), CFE_PSP_SUCCESS);
    CHECK_STR(store + @{5|100}@, "@{abc|xyz}@");
    CHECK_INT(store[@{4|99}@], 0);
    CHECK_INT(CFE_PSP_WriteToCDS("@{no|on}@", CFE_PSP_CDS_SIZE - 2, 2), CFE_PSP_SUCCESS); /* up to the end */
    CHECK_INT(store[CFE_PSP_CDS_SIZE - 1], '@{o|n}@');
    CHECK_INT(CFE_PSP_WriteToCDS("abc", CFE_PSP_CDS_SIZE - @{2|1}@, 3), CFE_PSP_ERROR);
    CHECK_INT(store[CFE_PSP_CDS_SIZE - 1], '@{o|n}@');
    CHECK_INT(CFE_PSP_WriteToCDS("abc", CFE_PSP_CDS_SIZE, @{0|1}@), CFE_PSP_ERROR);
    CHECK_INT(CFE_PSP_WriteToCDS(NULL, 0, 1), CFE_PSP_ERROR);
}
TEST_XFAIL(CFE_PSP_WriteToCDS__refuses_a_size_that_wraps_around, "the end of the range overflows")
{
    static char from[16];
    CFE_PSP_SetupReservedMemoryMap();
    CHECK_INT(CFE_PSP_WriteToCDS(from, @{8|100}@, UINT32_MAX - @{4|50}@), CFE_PSP_ERROR);
}

TEST(CFE_PSP_GetCFETextSegmentInfo__is_the_programs_code)
{
    cpuaddr start = 0;
    uint32  size  = 0;
    CHECK_INT(CFE_PSP_GetCFETextSegmentInfo(&start, NULL), CFE_PSP_ERROR);
    CHECK_INT(CFE_PSP_GetCFETextSegmentInfo(&start, &size), CFE_PSP_SUCCESS);
    CHECK(start <= (cpuaddr)@{CFE_PSP_GetCFETextSegmentInfo|OS_API_Init}@);
    CHECK(start + size > (cpuaddr)@{CFE_PSP_GetCFETextSegmentInfo|OS_API_Init}@);
    CHECK(start > (cpuaddr)&size || start + size <= (cpuaddr)&size); /* not the stack */
}
