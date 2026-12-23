#include "cfe/modules/es/fsw/src/cfe_es_cds_mempool.c"
#define UNIT_STORE
#include "es.h"
#include "cfe_psp_memory.h"

#define CDS (&CFE_ES_Global.CDSVars)

static unsigned char *store(void) { return CFE_PSP_ReservedMemoryMap.CDSMemory.BlockPtr; }

/* A block of nine bytes. CRC-16/ARC of "123456789" is 0xBB3D, its published check value; the other
   value was computed bit by bit from the polynomial 0xA001. */
static CFE_ES_CDSHandle_t nine(void)
{
    CFE_ES_CDSHandle_t h;
    cds_up();
    CHECK_INT(CFE_ES_RegisterCDSEx(&h, 9, "A.@{nine|data}@", false), CFE_SUCCESS);
    return h;
}
static size_t at(CFE_ES_CDSHandle_t h) { return CFE_ES_LocateCDSBlockRecordByID(h)->BlockOffset; }

TEST(CFE_ES_CDSBlockWrite__stores_the_checksum_and_the_data)
{
    uint32             crc;
    CFE_ES_CDSHandle_t h = nine();
    CHECK_INT(CFE_ES_CDSBlockWrite(h, "@{123456789|cFS flies}@"), CFE_SUCCESS);
    memcpy(&crc, store() + at(h), 4);
    CHECK_INT(crc, @{0xBB3D|0x7CF3}@);
    CHECK(memcmp(store() + at(h) + 4, "@{123456789|cFS flies}@", 9) == 0);
}

TEST(CFE_ES_CDSBlockRead__verifies_the_checksum)
{
    char               got[10] = { 0 };
    CFE_ES_CDSHandle_t h = nine();
    CHECK_INT(CFE_ES_CDSBlockWrite(h, "@{123456789|cFS flies}@"), CFE_SUCCESS);
    CHECK_INT(CFE_ES_CDSBlockRead(got, h), CFE_SUCCESS);
    CHECK_STR(got, "@{123456789|cFS flies}@");
    store()[at(h) + @{4|12}@] ^= 1;
    CHECK_INT(CFE_ES_CDSBlockRead(got, h), CFE_ES_CDS_BLOCK_CRC_ERR);
}

static int32 read_block(CFE_ES_CDSHandle_t h) { char to[16]; return CFE_ES_CDSBlockRead(to, h); }
static int32 write_block(CFE_ES_CDSHandle_t h) { return CFE_ES_CDSBlockWrite(h, "@{123456789|cFS flies}@"); }
static void check_refusals(int32 (*use)(CFE_ES_CDSHandle_t))
{
    CFE_ES_CDSHandle_t   h = nine();
    CFE_ES_CDS_RegRec_t *r = CFE_ES_LocateCDSBlockRecordByID(h);
    CHECK_INT(use(CFE_ES_CDS_BAD_HANDLE), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(use(CFE_ES_CDSHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_CDSBLOCKID_BASE + @{100|200}@))), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    r->BlockSize += @{1|7}@;
    CHECK_INT(use(h), CFE_ES_CDS_INVALID_SIZE);
    r->BlockSize -= @{1|7}@;
    store()[r->BlockOffset - sizeof(CFE_ES_GenPoolBD_t)] ^= 1; /* its descriptor is damaged */
    CHECK_INT(use(h), CFE_ES_POOL_BLOCK_INVALID);
    r->BlockOffset = @{0|1 << 30}@;
    CHECK_INT(use(h), CFE_ES_BUFFER_NOT_IN_POOL);
}
TEST(CFE_ES_CDSBlockRead__refuses_a_block_it_cannot_trust) { check_refusals(read_block); }
TEST(CFE_ES_CDSBlockWrite__refuses_a_block_it_cannot_trust) { check_refusals(write_block); }

TEST(CFE_ES_CDSReqdMinSize__counts_the_smallest_blocks)
{
    int32 CFE_Config_Init(void);
    CFE_Config_Init();
    CHECK_INT(CFE_ES_CDSReqdMinSize(@{1|512}@), @{1|512}@ * (8 + sizeof(CFE_ES_GenPoolBD_t)));
    CHECK_INT(CFE_ES_CDSReqdMinSize(0), 0);
}

TEST(CFE_ES_CreateCDSPool__needs_room_for_one_block)
{
    const size_t smallest = 8 + sizeof(CFE_ES_GenPoolBD_t);
    cds_up();
    CHECK_INT(CFE_ES_CreateCDSPool(smallest - @{1|8}@, @{64|256}@), CFE_ES_CDS_INVALID_SIZE);
    CHECK_INT(CFE_ES_CreateCDSPool(smallest, @{64|256}@), CFE_SUCCESS);
    CHECK_INT(CDS->Pool.TailPosition, @{64|256}@);
    CHECK_INT(CDS->Pool.PoolMaxOffset, @{64|256}@ + smallest);
    CHECK_INT(CDS->Pool.NumBuckets, 17);
}

TEST(CFE_ES_RebuildCDSPool__finds_the_blocks_in_the_store)
{
    CFE_ES_CDSHandle_t h[3];
    size_t             size, block;
    cds_up();
    for (int i = 0; i < 3; i++)
        CHECK_INT(CFE_ES_RegisterCDSEx(&h[i], @{100|200}@ + i, (const char *[]) { "A.0", "A.1", "A.2" }[i], false), CFE_SUCCESS);
    CHECK_INT(CFE_ES_GenPoolPutBlock(&CDS->Pool, &size, at(h[1])), CFE_SUCCESS);
    size_t tail = CDS->Pool.TailPosition;
    memset(&CDS->Pool, 0, sizeof CDS->Pool);
    CHECK_INT(CFE_ES_RebuildCDSPool(CDS->DataSize, CDS_POOL_OFFSET), CFE_SUCCESS);
    CHECK_INT(CDS->Pool.TailPosition, tail);
    CHECK_INT(CDS->Pool.AllocationCount, 3);
    CHECK_INT(CFE_ES_GenPoolGetBlock(&CDS->Pool, &block, @{100|200}@), CFE_SUCCESS); /* the free one is used first */
    CHECK_INT(block, at(h[1]));
    CHECK_INT(CFE_ES_RebuildCDSPool(@{8|16}@, CDS_POOL_OFFSET), CFE_ES_CDS_INVALID_SIZE);
}

TEST(CFE_ES_CDSBlockWrite__reports_a_failing_store)
{
    CFE_ES_CDSHandle_t h = nine();
    store_limit = at(h) + @{4|12}@; /* the header fits, the data does not */
    CHECK_INT(CFE_ES_CDSBlockWrite(h, "123456789"), CFE_ES_CDS_ACCESS_ERROR);
    CHECK_HAS(syslog_text(), "Err writing user data to CDS");
    store_limit = at(h) + @{0|3}@;
    CHECK_INT(CFE_ES_CDSBlockWrite(h, "123456789"), CFE_ES_CDS_ACCESS_ERROR);
    CHECK_HAS(syslog_text(), "Err writing header data to CDS");
}
TEST(CFE_ES_CDSBlockRead__reports_a_failing_store)
{
    char               got[9];
    CFE_ES_CDSHandle_t h = nine();
    store_limit = at(h) + @{4|12}@;
    CHECK_INT(CFE_ES_CDSBlockRead(got, h), CFE_ES_CDS_ACCESS_ERROR);
    store_limit = at(h) + @{0|3}@;
    CHECK_INT(CFE_ES_CDSBlockRead(got, h), CFE_ES_CDS_ACCESS_ERROR);
}
TEST(CFE_ES_RebuildCDSPool__reports_a_failing_store)
{
    cds_up();
    store_limit = CDS_POOL_OFFSET + @{0|10}@;
    CHECK_INT(CFE_ES_RebuildCDSPool(CDS->DataSize, CDS_POOL_OFFSET), CFE_ES_CDS_ACCESS_ERROR);
    CHECK_HAS(syslog_text(), "Err rebuilding CDS");
}

TEST(CFE_ES_CDSBlockWrite__waits_for_the_stores_lock)
{
    CFE_ES_CDSHandle_t h = nine();
    CHECK_WAITS(CDS->GenMutex, CFE_ES_CDSBlockWrite(h, "@{123456789|987654321}@"));
}
TEST(CFE_ES_CDSBlockRead__waits_for_the_stores_lock)
{
    char               got[9];
    CFE_ES_CDSHandle_t h = nine();
    CHECK_INT(CFE_ES_CDSBlockWrite(h, "@{123456789|987654321}@"), CFE_SUCCESS);
    CHECK_WAITS(CDS->GenMutex, CFE_ES_CDSBlockRead(got, h));
    CHECK(memcmp(got, "@{123456789|987654321}@", 9) == 0);
}

TEST(CFE_ES_CDS_PoolCommit__writes_the_descriptor_to_the_store)
{
    CFE_ES_GenPoolBD_t bd = { .CheckBits = @{0x5A5A|0x1234}@, .Allocated = @{0xAAAA|7}@, .ActualSize = @{99|1000}@, .NextOffset = @{5|0}@ };
    cds_up();
    CHECK_INT(CFE_ES_CDS_PoolCommit(&CDS->Pool, @{4096|40000}@, &bd), CFE_SUCCESS);
    CHECK(memcmp(store() + @{4096|40000}@, &bd, sizeof bd) == 0);
    store_limit = @{4096|40000}@ + sizeof bd - 1;
    CHECK_INT(CFE_ES_CDS_PoolCommit(&CDS->Pool, @{4096|40000}@, &bd), CFE_ES_CDS_ACCESS_ERROR);
}
TEST(CFE_ES_CDS_PoolRetrieve__reads_the_descriptor_from_the_store)
{
    CFE_ES_GenPoolBD_t  bd = { .CheckBits = @{0x5A5A|0x1234}@, .Allocated = @{0xAAAA|7}@, .ActualSize = @{99|1000}@, .NextOffset = @{5|0}@ };
    CFE_ES_GenPoolBD_t *got = NULL;
    cds_up();
    memcpy(store() + @{4096|40000}@, &bd, sizeof bd);
    CHECK_INT(CFE_ES_CDS_PoolRetrieve(&CDS->Pool, @{4096|40000}@, &got), CFE_SUCCESS);
    CHECK(memcmp(got, &bd, sizeof bd) == 0);
    store_limit = @{4096|40000}@ + sizeof bd - 1;
    CHECK_INT(CFE_ES_CDS_PoolRetrieve(&CDS->Pool, @{4096|40000}@, &got), CFE_ES_CDS_ACCESS_ERROR);
}
