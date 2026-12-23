/* EEPROM simulated in a file. */
#include "psp/fsw/modules/eeprom_mmap_file/cfe_psp_eeprom_mmap_file.c"
#include "unit.h"

TEST(CFE_PSP_SetupEEPROM__maps_a_file_of_that_size)
{
    cpuaddr     at = 0, again = 0;
    struct stat s;
    CHECK_INT(CFE_PSP_SetupEEPROM(@{0x4000|0x9000}@, &at), CFE_PSP_SUCCESS);
    CHECK(at != 0);
    CHECK(stat(EEPROM_FILE, &s) == 0);
    CHECK_INT(s.st_size, @{0x4000|0x9000}@);
    strcpy((char *)at + @{100|0x8F00}@, "@{burn|note}@"); /* it keeps what is written */
    CHECK_INT(CFE_PSP_SetupEEPROM(@{0x4000|0x9000}@, &again), CFE_PSP_SUCCESS);
    CHECK_STR((char *)again + @{100|0x8F00}@, "@{burn|note}@");
}

TEST(CFE_PSP_SetupEEPROM__fails_without_a_usable_file)
{
    cpuaddr at = 99;
    capture();
    CHECK_INT(mkdir(EEPROM_FILE, 0700), 0);
    CHECK_INT(CFE_PSP_SetupEEPROM(@{4096|8192}@, &at), CFE_PSP_ERROR);
    CHECK_INT(at, 0);
    rmdir(EEPROM_FILE);
    struct rlimit small = { @{1000|2000}@, RLIM_INFINITY }; /* the file may not grow */
    signal(SIGXFSZ, SIG_IGN);
    setrlimit(RLIMIT_FSIZE, &small);
    at = 99;
    int32 status = CFE_PSP_SetupEEPROM(@{4096|8192}@, &at);
    small.rlim_cur = RLIM_INFINITY;
    setrlimit(RLIMIT_FSIZE, &small);
    CHECK_INT(status, CFE_PSP_ERROR);
    CHECK_INT(at, 0);
}

static void no_mapping(void)
{
    cpuaddr at = 99;
    no_more_memory();
    CHECK_INT(CFE_PSP_SetupEEPROM(@{0x4000000|0x8000000}@, &at), CFE_PSP_ERROR);
    CHECK_INT(at, 0);
}
TEST(CFE_PSP_SetupEEPROM__fails_when_it_cannot_be_mapped) { capture(); no_mapping(); }

TEST(eeprom_mmap_file_Init__describes_the_eeprom_range)
{
    uint32  type, attr;
    cpuaddr start;
    size_t  size, word;
    capture();
    psp_up();
    eeprom_mmap_file_Init(@{1|0x1100001}@);
    CHECK_INT(CFE_PSP_MemRangeGet(1, &type, &start, &size, &word, &attr), CFE_PSP_SUCCESS);
    CHECK_INT(type, CFE_PSP_MEM_EEPROM);
    CHECK_INT(size, 0x80000);
    CHECK_INT(word, CFE_PSP_MEM_SIZE_DWORD);
    CHECK_INT(attr, CFE_PSP_MEM_ATTR_READWRITE);
    ((char *)start)[@{0|0x7FFFF}@] = 1; /* it is there */
}

TEST(eeprom_mmap_file_Init__leaves_the_range_alone_on_failure)
{
    uint32  type, attr;
    cpuaddr start;
    size_t  size, word;
    capture();
    psp_up();
    mkdir(EEPROM_FILE, 0700);
    eeprom_mmap_file_Init(@{1|2}@);
    CFE_PSP_MemRangeGet(1, &type, &start, &size, &word, &attr);
    CHECK(type != CFE_PSP_MEM_EEPROM);
    CHECK_HAS(captured_with("Cannot create EEPROM"), "Cannot create EEPROM Range");
}
