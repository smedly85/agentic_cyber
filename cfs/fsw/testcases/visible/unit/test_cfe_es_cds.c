/* The critical data store: a signature at each end, the registry of blocks, and the blocks. */
#include "cfe/modules/es/fsw/src/cfe_es_cds.c"
#define UNIT_STORE
#include "es.h"
#include "cfe_config.h"
#include "cfe_psp_memory.h"

#define CDS (&CFE_ES_Global.CDSVars)
#define ID(n) CFE_ResourceId_FromInteger(CFE_ES_CDSBLOCKID_BASE + (n))

static unsigned char *store(void)
{
    return CFE_PSP_ReservedMemoryMap.CDSMemory.BlockPtr;
}
static size_t store_size(void) { return CFE_PSP_ReservedMemoryMap.CDSMemory.BlockSize; }

/* What a processor reset leaves: the store, but none of the variables. */
static void forget(void)
{
    CHECK_INT(OS_MutSemDelete(CDS->GenMutex), OS_SUCCESS);
    memset(CDS, 0, sizeof *CDS);
    CFE_ES_Global.CDSIsAvailable = false;
}
static CFE_ES_CDSHandle_t block_of(const char *name, size_t size, int32 expected)
{
    CFE_ES_CDSHandle_t h;
    CHECK_INT(CFE_ES_RegisterCDSEx(&h, size, name, false), expected);
    return h;
}

/* ---- cache ---- */

TEST(CFE_ES_CDS_CachePreload__copies_or_clears)
{
    CFE_ES_CDS_AccessCache_t cache;
    memset(&cache, 0xFF, sizeof cache);
    CHECK_INT(CFE_ES_CDS_CachePreload(&cache, "ABCDEFGH", 40, 8), CFE_SUCCESS);
    CHECK(memcmp(cache.Data.Sig, "ABCDEFGH", 8) == 0);
    CHECK_INT(cache.Offset, 40);
    CHECK_INT(cache.Size, 8);
    CHECK_INT(CFE_ES_CDS_CachePreload(&cache, &cache.Data, 4, 4), CFE_SUCCESS); /* its own data stays */
    CHECK(memcmp(cache.Data.Sig, "ABCD", 4) == 0);
    CHECK_INT(CFE_ES_CDS_CachePreload(&cache, NULL, 0, 4), CFE_SUCCESS);
    CHECK_INT(cache.Data.Zero[0], 0);
    CHECK_INT(cache.Data.Sig[4], 'E');
    CHECK_INT(CFE_ES_CDS_CachePreload(&cache, NULL, 9, 0), CFE_ES_CDS_INVALID_SIZE);
    CHECK_INT(CFE_ES_CDS_CachePreload(&cache, NULL, 9, sizeof cache.Data + 1), CFE_ES_CDS_INVALID_SIZE);
    CHECK_INT(cache.Offset, 0);
    CHECK_INT(CFE_ES_CDS_CachePreload(&cache, NULL, 9, sizeof cache.Data), CFE_SUCCESS);
}

TEST(CFE_ES_CDS_CacheFlush__writes_to_the_store)
{
    CFE_ES_CDS_AccessCache_t cache;
    psp_up();
    CFE_ES_CDS_CachePreload(&cache, "ABCDEFGH", 100, 8);
    store()[108] = 0x77;
    CHECK_INT(CFE_ES_CDS_CacheFlush(&cache), CFE_SUCCESS);
    CHECK(memcmp(store() + 100, "ABCDEFGH\x77", 9) == 0);
    cache.Offset = store_size() - 4;
    CHECK_INT(CFE_ES_CDS_CacheFlush(&cache), CFE_ES_CDS_ACCESS_ERROR);
    CHECK_INT(cache.AccessStatus, CFE_PSP_ERROR);
    cache.Offset = 0, cache.Size = sizeof cache.Data; /* the most it holds */
    CHECK_INT(CFE_ES_CDS_CacheFlush(&cache), CFE_SUCCESS);
    cache.Size = 0;
    CHECK_INT(CFE_ES_CDS_CacheFlush(&cache), CFE_ES_CDS_INVALID_SIZE);
}

TEST(CFE_ES_CDS_CacheFetch__reads_from_the_store)
{
    CFE_ES_CDS_AccessCache_t cache;
    psp_up();
    memcpy(store() + 100, "ABCDEFGH", 8);
    CHECK_INT(CFE_ES_CDS_CacheFetch(&cache, 100, 8), CFE_SUCCESS);
    CHECK(memcmp(cache.Data.Sig, "ABCDEFGH", 8) == 0);
    CHECK_INT(cache.Offset, 100);
    CHECK_INT(cache.Size, 8);
    CHECK_INT(CFE_ES_CDS_CacheFetch(&cache, store_size() - 4, 8), CFE_ES_CDS_ACCESS_ERROR);
    CHECK_INT(cache.Offset, 100); /* what it holds has not changed */
    CHECK_INT(CFE_ES_CDS_CacheFetch(&cache, 0, sizeof cache.Data), CFE_SUCCESS);
    CHECK_INT(CFE_ES_CDS_CacheFetch(&cache, 0, 0), CFE_ES_CDS_INVALID_SIZE);
}

/* ---- records ---- */

TEST(CFE_ES_LocateCDSBlockRecordByID__finds_the_slot)
{
    CHECK(CFE_ES_LocateCDSBlockRecordByID(CFE_ES_CDSHANDLE_C(ID(6))) == &CDS->Registry[6]); /* 512 slots */
    CHECK(CFE_ES_LocateCDSBlockRecordByID(CFE_ES_CDS_BAD_HANDLE) == NULL);
}
TEST(CFE_ES_LocateCDSBlockRecordByName__skips_unused_records)
{
    strcpy(CDS->Registry[1].Name, "A.x");
    strcpy(CDS->Registry[8].Name, "A.x");
    CFE_ES_CDSBlockRecordSetUsed(&CDS->Registry[8], ID(8));
    CHECK(CFE_ES_LocateCDSBlockRecordByName("A.x") == &CDS->Registry[8]);
    CHECK(CFE_ES_LocateCDSBlockRecordByName("A.") == NULL);
}
TEST(CFE_ES_CheckCDSHandleSlotUsed__is_true_for_used_or_invalid)
{
    CHECK(!CFE_ES_CheckCDSHandleSlotUsed(ID(8)));
    CFE_ES_CDSBlockRecordSetUsed(&CDS->Registry[8], ID(8));
    CHECK(CFE_ES_CheckCDSHandleSlotUsed(ID(8)));
    CHECK(!CFE_ES_CheckCDSHandleSlotUsed(ID(9)));
    CHECK(CFE_ES_CheckCDSHandleSlotUsed(CFE_RESOURCEID_UNDEFINED));
}

static volatile int inside;
static void *enter(void *arg)
{
    CFE_ES_LockCDS();
    inside = 1;
    CFE_ES_UnlockCDS();
    return arg;
}
static void check_lock(void)
{
    pthread_t t;
    cds_up();
    CHECK_INT(CFE_ES_LockCDS(), CFE_SUCCESS);
    pthread_create(&t, NULL, enter, NULL);
    usleep(30000);
    CHECK_INT(inside, 0);
    CHECK_INT(CFE_ES_UnlockCDS(), CFE_SUCCESS);
    pthread_join(t, NULL);
    CHECK_INT(inside, 1);
    CHECK_INT(CFE_ES_UnlockCDS(), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    CDS->GenMutex = OS_OBJECT_ID_UNDEFINED;
    CHECK_INT(CFE_ES_LockCDS(), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
}
TEST(CFE_ES_LockCDS__excludes_other_threads) { check_lock(); }
TEST(CFE_ES_UnlockCDS__lets_the_next_thread_in) { check_lock(); }

/* ---- the store ---- */

TEST(CFE_ES_ClearCDS__zeroes_all_of_it)
{
    es_up();
    memset(store(), 0xFF, store_size());
    CDS->TotalSize = store_size() - 100; /* no multiple of what it writes at a time */
    CHECK_INT(CFE_ES_ClearCDS(), CFE_SUCCESS);
    for (size_t i = 0; i < CDS->TotalSize; i++)
        CHECK_INT(store()[i], 0);
    CHECK_INT(store()[CDS->TotalSize], 0xFF);
    CHECK_LACKS(syslog_text(), "Clear CDS failed");
    CDS->TotalSize = store_size() + 64;
    CHECK_INT(CFE_ES_ClearCDS(), CFE_ES_CDS_ACCESS_ERROR);
    CHECK_HAS(syslog_text(), "Clear CDS failed");
}

TEST(CFE_ES_InitCDSSignatures__marks_both_ends)
{
    es_up();
    CDS->TotalSize = store_size() - 0;
    CHECK_INT(CFE_ES_InitCDSSignatures(), CFE_SUCCESS);
    CHECK(memcmp(store(), "_CDSBeg_", 8) == 0);
    CHECK(memcmp(store() + CDS->TotalSize - 8, "_CDSEnd_", 8) == 0);
    CHECK_LACKS(syslog_text(), "write failed");
    CDS->TotalSize = store_size() + 4;
    CHECK_INT(CFE_ES_InitCDSSignatures(), CFE_ES_CDS_ACCESS_ERROR);
    CHECK_HAS(syslog_text(), "'_CDSEnd_' write failed");
}

TEST(CFE_ES_ValidateCDS__wants_both_signatures)
{
    es_up();
    CDS->TotalSize = store_size();
    CHECK_INT(CFE_ES_ValidateCDS(), CFE_ES_CDS_INVALID);
    memcpy(store(), "_CDSBeg_", 8);
    CHECK_INT(CFE_ES_ValidateCDS(), CFE_ES_CDS_INVALID);
    memcpy(store() + store_size() - 8, "_CDSEnd_", 8);
    CHECK_INT(CFE_ES_ValidateCDS(), CFE_SUCCESS);
    store()[7] ^= 1;
    CHECK_INT(CFE_ES_ValidateCDS(), CFE_ES_CDS_INVALID);
    store()[7] ^= 1;
    CDS->TotalSize = store_size() + 4;
    CHECK_INT(CFE_ES_ValidateCDS(), CFE_ES_CDS_ACCESS_ERROR);
}

TEST(CFE_ES_UpdateCDSRegistry__copies_the_registry_to_the_store)
{
    es_up();
    strcpy(CDS->Registry[0].Name, "first");
    CDS->Registry[0].BlockSize = 1234;
    CHECK_INT(CFE_ES_UpdateCDSRegistry(), CFE_SUCCESS);
    CHECK(memcmp(store() + CDS_REG_OFFSET, CDS->Registry, sizeof CDS->Registry) == 0);
}

TEST(CFE_ES_InitCDSRegistry__empties_the_registry_and_notes_its_size)
{
    uint32 n;
    es_up();
    memset(CDS->Registry, 0x5A, sizeof CDS->Registry);
    memset(store() + CDS_REG_OFFSET, 0x5A, sizeof CDS->Registry);
    CHECK_INT(CFE_ES_InitCDSRegistry(), CFE_SUCCESS);
    CHECK_ZERO(CDS->Registry);
    CHECK_INT(store()[CDS_REG_OFFSET + 0], 0);
    memcpy(&n, store() + CDS_REG_SIZE_OFFSET, sizeof n);
    CHECK_INT(n, 512);
}

TEST(CFE_ES_RebuildCDS__recovers_the_registry)
{
    cds_up();
    CFE_ES_CDSHandle_t h = block_of("A.x", 100, CFE_SUCCESS);
    CFE_ES_CDS_RegRec_t was = *CFE_ES_LocateCDSBlockRecordByID(h);
    size_t              tail = CDS->Pool.TailPosition;
    memset(CDS->Registry, 0, sizeof CDS->Registry);
    memset(&CDS->Pool, 0, sizeof CDS->Pool);
    CHECK_INT(CFE_ES_RebuildCDS(), CFE_SUCCESS);
    CHECK(memcmp(CFE_ES_LocateCDSBlockRecordByID(h), &was, sizeof was) == 0);
    CHECK_INT(CDS->Pool.TailPosition, tail);
    store()[CDS_REG_SIZE_OFFSET] ^= 1; /* another number of entries: another version's */
    CHECK_INT(CFE_ES_RebuildCDS(), CFE_ES_CDS_INVALID);
    CHECK_HAS(syslog_text(), "Registry in CDS incorrect size");
}

TEST(CFE_ES_CDS_EarlyInit__makes_a_new_store)
{
    cds_up();
    CHECK(CFE_ES_Global.CDSIsAvailable);
    CHECK_INT(CDS->TotalSize, store_size());
    CHECK_INT(CDS->DataSize, store_size() - (CDS_RESERVED_MIN_SIZE));
    CHECK_INT(CDS->Pool.PoolTotalSize, CDS->DataSize);
    CHECK(memcmp(store(), "_CDSBeg_", 8) == 0);
    CHECK_INT(CFE_ES_ValidateCDS(), CFE_SUCCESS);
    CHECK_ZERO(CDS->Registry);
    block_of("A.x", 10, CFE_SUCCESS);
    CHECK_INT(CFE_ES_CDS_EarlyInit(), CFE_STATUS_EXTERNAL_RESOURCE_FAIL); /* its lock exists */
    CHECK(!CFE_ES_Global.CDSIsAvailable);
}

TEST(CFE_ES_CDS_EarlyInit__keeps_a_valid_store)
{
    char got[20] = { 0 };
    cds_up();
    CHECK_INT(CFE_ES_CopyToCDS(block_of("A.x", sizeof got, CFE_SUCCESS), "survives a reset.."), CFE_SUCCESS);
    forget();
    CHECK_INT(CFE_ES_CDS_EarlyInit(), CFE_SUCCESS);
    CHECK(CFE_ES_Global.CDSIsAvailable);
    CHECK_INT(CFE_ES_RestoreFromCDS(got, block_of("A.x", sizeof got, CFE_ES_CDS_ALREADY_EXISTS)), CFE_SUCCESS);
    CHECK_STR(got, "survives a reset..");
}

TEST(CFE_ES_CDS_EarlyInit__starts_again_when_the_store_is_damaged)
{
    cds_up();
    block_of("A.x", 20, CFE_SUCCESS);
    store()[3] ^= 0x10;
    forget();
    CHECK_INT(CFE_ES_CDS_EarlyInit(), CFE_SUCCESS);
    CHECK(CFE_ES_Global.CDSIsAvailable);
    block_of("A.x", 20, CFE_SUCCESS); /* new, not "already exists" */
}

TEST(CFE_ES_CDS_EarlyInit__goes_on_without_a_store_that_is_too_small)
{
    static const size_t                  sizes[] = { 4096 }; /* times 512 blocks */
    static const CFE_Config_ArrayValue_t big     = { 1, sizes };
    cds_up();
    forget();
    CFE_Config_SetArrayValue(CFE_CONFIGID_PLATFORM_ES_CDS_MEM_BLOCK_SIZE, &big);
    CHECK_INT(CFE_ES_CDS_EarlyInit(), CFE_SUCCESS);
    CHECK(!CFE_ES_Global.CDSIsAvailable);
    CHECK_HAS(syslog_text(), "less than required");
}

/* ---- registering blocks ---- */

TEST(CFE_ES_RegisterCDSEx__registers_a_block_once)
{
    cds_up();
    CFE_ES_CDSHandle_t   a = block_of("A.one", 100, CFE_SUCCESS), b = block_of("A.two", 100, CFE_SUCCESS);
    CFE_ES_CDS_RegRec_t *r = CFE_ES_LocateCDSBlockRecordByID(a);
    CHECK(!CFE_RESOURCEID_TEST_EQUAL(a, b));
    CHECK(CFE_RESOURCEID_TEST_EQUAL(CDS->LastCDSBlockId, b));
    CHECK_STR(r->Name, "A.one");
    CHECK_INT(r->Table, false);
    CHECK_INT(CFE_ES_RegisterCDSEx(&b, 8, "A.t", true), CFE_SUCCESS);
    CHECK_INT(CFE_ES_LocateCDSBlockRecordByID(b)->Table, true);
    CHECK_INT(CFE_ES_CDSBlockRecordGetUserSize(r), 100);
    CHECK(r->BlockOffset != CFE_ES_LocateCDSBlockRecordByID(b)->BlockOffset);
    CHECK(memcmp(store() + CDS_REG_OFFSET, CDS->Registry, sizeof CDS->Registry) == 0); /* saved at once */
    CHECK(CFE_RESOURCEID_TEST_EQUAL(block_of("A.one", 100, CFE_ES_CDS_ALREADY_EXISTS), a));
}

TEST(CFE_ES_RegisterCDSEx__a_new_size_gives_a_new_block)
{
    cds_up();
    CFE_ES_CDSHandle_t   a      = block_of("A.one", 100, CFE_SUCCESS);
    CFE_ES_CDS_RegRec_t *r      = CFE_ES_LocateCDSBlockRecordByID(a);
    size_t               offset = r->BlockOffset;
    CHECK(CFE_RESOURCEID_TEST_EQUAL(block_of("A.one", 500, CFE_SUCCESS), a));
    CHECK_INT(CFE_ES_CDSBlockRecordGetUserSize(r), 500);
    CHECK(r->BlockOffset != offset);
    block_of("A.next", 100, CFE_SUCCESS); /* gets the space that was given up */
    CHECK_INT(CFE_ES_LocateCDSBlockRecordByName("A.next")->BlockOffset, offset);
}

TEST(CFE_ES_RegisterCDSEx__waits_for_the_registry_and_cuts_the_name)
{
    CFE_ES_CDSHandle_t h;
    cds_up();
    CHECK_WAITS(CDS->GenMutex, CFE_ES_RegisterCDSEx(&h, 8, "ABCDEFGHIJKLMNOPQRS.abcdefghijklmnopqrstuvwxyz0123456789", false));
    CHECK_INT(strlen(CFE_ES_LocateCDSBlockRecordByID(h)->Name), CFE_MISSION_ES_CDS_MAX_FULL_NAME_LEN - 1);
}

TEST(CFE_ES_RegisterCDSEx__refuses_what_does_not_fit)
{
    char name[32];
    cds_up();
    block_of("A.z", 0, CFE_ES_CDS_INVALID_SIZE);
    block_of("A.z", (size_t)1 << 30, CFE_ES_CDS_INVALID_SIZE);
    block_of("A.z", 80000, CFE_ES_ERR_MEM_BLOCK_SIZE); /* with its header, more than the largest block */
    CHECK(CFE_ES_LocateCDSBlockRecordByName("A.z") == NULL);
    for (int i = 0; i < 512; i++)
    {
        snprintf(name, sizeof name, "A.%d", i);
        block_of(name, 4, CFE_SUCCESS);
    }
    CHECK(!CFE_RESOURCEID_TEST_DEFINED(block_of("A.more", 4, CFE_ES_NO_RESOURCE_IDS_AVAILABLE)));
}

/* ---- a store that stops working ---- */

TEST(CFE_ES_CDS_EarlyInit__reports_a_store_it_cannot_use)
{
    es_up();
    store_limit = 0;
    CHECK_INT(CFE_ES_CDS_EarlyInit(), CFE_ES_CDS_ACCESS_ERROR);
    CHECK(!CFE_ES_Global.CDSIsAvailable);
    CHECK_HAS(syslog_text(), "Error validating/initializing CDS");
}
TEST(CFE_ES_ValidateCDS__reports_a_failing_store)
{
    cds_up();
    store_limit = 0;
    CHECK_INT(CFE_ES_ValidateCDS(), CFE_ES_CDS_ACCESS_ERROR);
}
TEST(CFE_ES_InitCDSSignatures__reports_a_failing_store)
{
    cds_up();
    store_limit = 0;
    CHECK_INT(CFE_ES_InitCDSSignatures(), CFE_ES_CDS_ACCESS_ERROR);
    CHECK_HAS(syslog_text(), "'_CDSBeg_' write failed");
}
TEST(CFE_ES_InitCDSRegistry__reports_a_failing_store)
{
    cds_up();
    store_limit = 8;
    CHECK_INT(CFE_ES_InitCDSRegistry(), CFE_ES_CDS_ACCESS_ERROR);
    CHECK_HAS(syslog_text(), "Failed to write Reg Size");
}
TEST(CFE_ES_UpdateCDSRegistry__reports_a_failing_store)
{
    cds_up();
    store_limit = CDS_REG_OFFSET + sizeof CDS->Registry - 1;
    CHECK_INT(CFE_ES_UpdateCDSRegistry(), CFE_ES_CDS_ACCESS_ERROR);
    CHECK_HAS(syslog_text(), "Failed to write CDS Registry");
}
TEST(CFE_ES_RebuildCDS__treats_an_unreadable_store_as_invalid)
{
    cds_up();
    store_limit = CDS_REG_OFFSET + 1;
    CHECK_INT(CFE_ES_RebuildCDS(), CFE_ES_CDS_INVALID);
    CHECK_HAS(syslog_text(), "Registry in CDS is unreadable");
    store_limit = 8;
    CHECK_INT(CFE_ES_RebuildCDS(), CFE_ES_CDS_INVALID);
    CHECK_HAS(syslog_text(), "PSP Error reading Registry size");
}
TEST(CFE_ES_RegisterCDSEx__reports_a_failing_store_or_a_damaged_block)
{
    cds_up();
    block_of("A.x", 20, CFE_SUCCESS);
    store()[CFE_ES_LocateCDSBlockRecordByName("A.x")->BlockOffset - sizeof(CFE_ES_GenPoolBD_t)] ^= 1;
    block_of("A.x", 90, CFE_ES_POOL_BLOCK_INVALID); /* cannot give the old one up */
    store_limit = 0;
    block_of("A.z", 20, CFE_ES_CDS_ACCESS_ERROR);
    CHECK(CFE_ES_LocateCDSBlockRecordByName("A.z") == NULL);
}

TEST(CFE_ES_CDSHandle_ToIndex__wraps_at_the_table_size)
{
    uint32 at = 99;
    CHECK_INT(CFE_ES_CDSHandle_ToIndex(CFE_ES_CDSHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_CDSBLOCKID_BASE + 17)), &at), CFE_SUCCESS);
    CHECK_INT(at, 17);
    CHECK_INT(CFE_ES_CDSHandle_ToIndex(CFE_ES_CDSHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_CDSBLOCKID_BASE + 512 + 511)), &at), CFE_SUCCESS);
    CHECK_INT(at, 511);
    CHECK_INT(CFE_ES_CDSHandle_ToIndex(CFE_ES_CDSHANDLE_C(CFE_RESOURCEID_UNDEFINED), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_ES_CDSHandle_ToIndex(CFE_ES_CDSHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + 1)), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* another kind */
    CHECK_INT(CFE_ES_CDSHandle_ToIndex(CFE_ES_CDSHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_CDSBLOCKID_BASE + 1)), NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_ES_DeleteCDS__frees_a_block_nobody_uses)
{
    cds_up();
    CFE_ES_CDSHandle_t h = block_of("NAV.state", 100, CFE_SUCCESS);
    block_of("OTHER.state", 50, CFE_SUCCESS);
    CFE_ES_CDS_RegRec_t *r    = CFE_ES_LocateCDSBlockRecordByID(h);
    size_t               at   = r->BlockOffset;
    CHECK_WAITS(CDS->GenMutex, CHECK_INT(CFE_ES_DeleteCDS("NAV.state", false), CFE_SUCCESS));
    CHECK(!CFE_ES_CDSBlockRecordIsUsed(r));
    CHECK(CFE_ES_LocateCDSBlockRecordByName("OTHER.state") != NULL);
    CHECK_INT(memcmp(store() + CDS_REG_OFFSET, CDS->Registry, sizeof CDS->Registry), 0); /* the store knows it too */
    CHECK_INT(CFE_ES_DeleteCDS("NAV.state", false), CFE_ES_ERR_NAME_NOT_FOUND);
    h = block_of("NEW.state", 100, CFE_SUCCESS);
    CHECK_INT(CFE_ES_LocateCDSBlockRecordByID(h)->BlockOffset, at); /* its place is used again */
}

TEST(CFE_ES_DeleteCDS__keeps_a_block_of_a_running_application_or_of_tables)
{
    cds_up();
    CFE_ES_CDSHandle_t h = block_of("NAV.state", 100, CFE_SUCCESS);
    strcpy(app_in(3, CFE_ES_AppState_RUNNING)->AppName, "NAV");
    CHECK_INT(CFE_ES_DeleteCDS("NAV.state", false), CFE_ES_CDS_OWNER_ACTIVE_ERR);
    CHECK_INT(CFE_ES_DeleteCDS("NAV.state", true), CFE_ES_CDS_WRONG_TYPE_ERR);
    CHECK(CFE_ES_CDSBlockRecordIsMatch(CFE_ES_LocateCDSBlockRecordByID(h), h));
}

TEST(CFE_ES_DeleteCDS__reports_a_damaged_block)
{
    cds_up();
    CFE_ES_CDSHandle_t   h = block_of("NAV.state", 100, CFE_SUCCESS);
    CFE_ES_CDS_RegRec_t *r = CFE_ES_LocateCDSBlockRecordByID(h);
    memset(store() + r->BlockOffset - 24, 0xA5, 24);
    CHECK_INT(CFE_ES_DeleteCDS("NAV.state", false), CFE_ES_POOL_BLOCK_INVALID);
    CHECK_HAS(syslog_text(), "Failed to free CDS Mem Block");
    CHECK(CFE_ES_CDSBlockRecordIsUsed(r));
}
