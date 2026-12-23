/* core.h plus tables. The test is application 20, UNIT; 21 is another one, OTHER; and 9 is the table
   service, which sends the events. */
#ifndef FSW_UNIT_TBL_H
#define FSW_UNIT_TBL_H

#include "core.h"
#include "cfe/modules/tbl/fsw/src/cfe_tbl_module_all.h"

#define APPID(n) CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + (n)))
#define REGISTRY CFE_TBL_Global.RegistryMutex
enum { OTHER_APP = UNIT_APP + 1, SERVICE = 9 };

static void be(int app) { CFE_ES_Global.TaskTable[UNIT_TASK].AppId = APPID(app); }
static void tables_up(void)
{
    core_app("UNIT");
    all_events();
    strcpy(app_in(SERVICE, CFE_ES_AppState_RUNNING)->AppName, "CFE_TBL");
    strcpy(app_in(OTHER_APP, CFE_ES_AppState_RUNNING)->AppName, "OTHER");
    CFE_EVS_Global.AppData[SERVICE]       = CFE_EVS_Global.AppData[UNIT_APP];
    CFE_EVS_Global.AppData[SERVICE].AppID = CFE_TBL_Global.TableTaskAppId = APPID(SERVICE);
    CFE_EVS_Global.AppData[OTHER_APP]     = CFE_EVS_Global.AppData[UNIT_APP];
    CFE_EVS_Global.AppData[OTHER_APP].AppID = APPID(OTHER_APP);
}

/* A table of SIZE bytes, called UNIT.NAME, with this validation function. */
static CFE_TBL_CallbackFuncPtr_t validation;
static CFE_TBL_Handle_t table(const char *name, size_t size, int options)
{
    CFE_TBL_Handle_t handle;
    CHECK_INT(CFE_TBL_Register(&handle, name, size, options, validation), CFE_SUCCESS);
    return handle;
}
static CFE_TBL_AccessDescriptor_t *access_of(CFE_TBL_Handle_t h) { return CFE_TBL_LocateAccDescByHandle(CFE_TBL_HANDLE_IMPORT(h)); }
static CFE_TBL_RegistryRec_t      *record(CFE_TBL_Handle_t h) { return CFE_TBL_LocateRegRecByID(access_of(h)->RegIndex); }

/* A dump-only table full of VALUE. cFS does not note that it has content; see the known bugs. */
static CFE_TBL_Handle_t dump_only(const char *name, size_t size, int value)
{
    CFE_TBL_Handle_t    h = table(name, size, CFE_TBL_OPT_DUMP_ONLY);
    CFE_TBL_LoadBuff_t *b = CFE_TBL_GetActiveBuffer(record(h));
    memset(b->BufferPtr, value, size);
    b->ContentSize = size;
    return h;
}

/* OTHER shares the table. */
static CFE_TBL_Handle_t shared(const char *full_name)
{
    CFE_TBL_Handle_t handle;
    be(OTHER_APP);
    CHECK_INT(CFE_TBL_Share(&handle, full_name), CFE_SUCCESS);
    be(UNIT_APP);
    return handle;
}

/* Every byte of a table's data is VALUE; the first byte in a buffer, or -1. */
static char *filled(int value)
{
    static char image[16384];
    return memset(image, value, sizeof image);
}
static void load(CFE_TBL_Handle_t h, int value) { CHECK_INT(CFE_TBL_Load(h, CFE_TBL_SRC_ADDRESS, filled(value)), CFE_SUCCESS); }
static int  value_in(const CFE_TBL_LoadBuff_t *b) { return b && b->BufferPtr ? *(char *)b->BufferPtr : -1; }
static int  value_of(CFE_TBL_Handle_t h) { return value_in(CFE_TBL_GetActiveBuffer(record(h))); }

/* Begin to load the table, as the load command does, and leave it so. */
static CFE_TBL_LoadBuff_t *loading(CFE_TBL_Handle_t h, int value)
{
    CFE_TBL_LoadBuff_t *b;
    CHECK_INT(CFE_TBL_GetWorkingBuffer(&b, record(h)), CFE_SUCCESS);
    memset(b->BufferPtr, value, b->AllocationSize);
    b->ContentSize = record(h)->Config.Size;
    strcpy(b->DataSource, "somewhere");
    return b;
}

/* A transaction of the test's application on a table, or on none; it has not locked the registry. */
static CFE_TBL_TxnState_t txn;
static CFE_TBL_TxnState_t *on(CFE_TBL_Handle_t h)
{
    txn = (CFE_TBL_TxnState_t) { .AppId = APPID(UNIT_APP), .Handle = CFE_TBL_HANDLE_IMPORT(h), .AccDescPtr = access_of(h), .RegId = access_of(h)->RegIndex, .RegRecPtr = record(h) };
    return &txn;
}
static CFE_TBL_TxnState_t *on_none(void)
{
    txn = (CFE_TBL_TxnState_t) { .AppId = APPID(UNIT_APP) };
    return &txn;
}
/* The transaction has just this event to send. */
#define CHECK_PENDING(id, data1, data2)                                      \
    do { CHECK_INT(txn.NumPendingEvents, 1); CHECK_INT(txn.PendingEvents[0].EventId, id); \
         CHECK_INT(txn.PendingEvents[0].EventData1, data1); CHECK_INT(txn.PendingEvents[0].EventData2, data2); \
         txn.NumPendingEvents = 0; } while (0)

/* A table file, /cf/t.tbl: ACTUAL bytes of VALUE, but the header says BYTES at OFFSET. */
static void file(const char *table, uint32 offset, uint32 bytes, size_t actual, int value)
{
    osal_id_t          fd;
    CFE_TBL_File_Hdr_t header;
    table_file("/cf/t.tbl", table, filled(value), actual);
    CHECK_INT(OS_OpenCreate(&fd, "/cf/t.tbl", OS_FILE_FLAG_NONE, OS_READ_WRITE), OS_SUCCESS);
    CHECK_INT(OS_lseek(fd, sizeof(CFE_FS_Header_t), OS_SEEK_SET), sizeof(CFE_FS_Header_t));
    CHECK_INT(OS_read(fd, &header, sizeof header), sizeof header);
    header.Offset   = __builtin_bswap32(offset);
    header.NumBytes = __builtin_bswap32(bytes);
    CHECK_INT(OS_lseek(fd, sizeof(CFE_FS_Header_t), OS_SEEK_SET), sizeof(CFE_FS_Header_t));
    CHECK_INT(OS_write(fd, &header, sizeof header), sizeof header);
    CHECK_INT(OS_close(fd), OS_SUCCESS);
}
/* Change a word (big-endian) of that file's standard header. */
static void spoil(size_t at, uint32 value)
{
    int fd = open("cf/t.tbl", O_WRONLY);
    value  = __builtin_bswap32(value);
    CHECK_INT(pwrite(fd, &value, sizeof value, at), sizeof value);
    close(fd);
}

/* A request to dump the table to /cf/d.tbl. */
static CFE_TBL_DumpControl_t *dumping(CFE_TBL_Handle_t h)
{
    CFE_TBL_DumpCtrlId_t id;
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
    CHECK_INT(CFE_TBL_AllocateDumpCtrlBlock(on(h), &id, CFE_TBL_BufferSelect_ACTIVE), CFE_SUCCESS);
    CHECK_INT(CFE_TBL_PrepareDumpSnapshotBuffer(on(h), id, "/cf/d.tbl"), CFE_SUCCESS);
    return CFE_TBL_LocateDumpCtrlByID(id);
}

static int buffers_in_use(void)
{
    int n = 0;
    for (int i = 0; i < CFE_PLATFORM_TBL_MAX_SIMULTANEOUS_LOADS; i++)
        n += CFE_TBL_LoadBuffIsUsed(&CFE_TBL_Global.LoadBuffs[i]);
    return n;
}
static void use_up_buffers(void)
{
    for (int i = 0; i < CFE_PLATFORM_TBL_MAX_SIMULTANEOUS_LOADS; i++)
        CFE_TBL_AcquireGlobalLoadBuff(CFE_TBL_REGID_UNDEFINED);
}

__attribute__((constructor)) static void unit_use_tbl(void)
{
    (void)tables_up; (void)table; (void)dump_only; (void)shared; (void)load; (void)value_of; (void)loading; (void)on; (void)on_none; (void)file; (void)spoil;
    (void)dumping; (void)buffers_in_use; (void)use_up_buffers;
}

#endif
