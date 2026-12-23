#include "psp/fsw/shared/src/cfe_psp_memrange.c"
#include "unit.h"

TEST(CFE_PSP_MemRangeSet__stores_a_range)
{
    uint32  type, attr;
    cpuaddr start;
    size_t  size, word;
    CHECK_INT(CFE_PSP_MemRangeSet(@{1|CFE_PSP_MEM_TABLE_SIZE - 1}@, @{CFE_PSP_MEM_EEPROM|CFE_PSP_MEM_RAM}@, @{0x4000|0x1000}@, @{0x200|0x80}@, @{CFE_PSP_MEM_SIZE_WORD|CFE_PSP_MEM_SIZE_BYTE}@, @{CFE_PSP_MEM_ATTR_READ|CFE_PSP_MEM_ATTR_WRITE}@), CFE_PSP_SUCCESS);
    CHECK_INT(CFE_PSP_MemRangeGet(@{1|CFE_PSP_MEM_TABLE_SIZE - 1}@, &type, &start, &size, &word, &attr), CFE_PSP_SUCCESS);
    CHECK_INT(type, @{CFE_PSP_MEM_EEPROM|CFE_PSP_MEM_RAM}@);
    CHECK_INT(start, @{0x4000|0x1000}@);
    CHECK_INT(size, @{0x200|0x80}@);
    CHECK_INT(word, @{CFE_PSP_MEM_SIZE_WORD|CFE_PSP_MEM_SIZE_BYTE}@);
    CHECK_INT(attr, @{CFE_PSP_MEM_ATTR_READ|CFE_PSP_MEM_ATTR_WRITE}@);
}

TEST(CFE_PSP_MemRangeSet__refuses_each_bad_argument)
{
    const uint32 ram = CFE_PSP_MEM_RAM, dw = CFE_PSP_MEM_SIZE_DWORD, rw = CFE_PSP_MEM_ATTR_READWRITE;
    CHECK_INT(CFE_PSP_MemRangeSet(CFE_PSP_MEM_TABLE_SIZE, ram, 0, 8, dw, rw), CFE_PSP_INVALID_MEM_RANGE);
    CHECK_INT(CFE_PSP_MemRangeSet(CFE_PSP_MEM_TABLE_SIZE + @{1|5}@, ram, 0, 8, dw, rw), CFE_PSP_INVALID_MEM_RANGE);
    CHECK_INT(CFE_PSP_MemRangeSet(0, @{CFE_PSP_MEM_ANY|CFE_PSP_MEM_INVALID}@, 0, 8, dw, rw), CFE_PSP_INVALID_MEM_TYPE);
    CHECK_INT(CFE_PSP_MemRangeSet(0, ram, 0, 8, @{3|8}@, rw), CFE_PSP_INVALID_MEM_WORDSIZE);
    CHECK_INT(CFE_PSP_MemRangeSet(0, ram, 0, 8, dw, @{0|9}@), CFE_PSP_INVALID_MEM_ATTR);
}

TEST(CFE_PSP_MemRangeSet__a_refusal_changes_nothing)
{
    uint32  type, attr;
    cpuaddr start;
    size_t  size, word;
    CHECK_INT(CFE_PSP_MemRangeSet(2, CFE_PSP_MEM_RAM, @{16|48}@, 32, CFE_PSP_MEM_SIZE_DWORD, CFE_PSP_MEM_ATTR_READWRITE), CFE_PSP_SUCCESS);
    CHECK_INT(CFE_PSP_MemRangeSet(2, CFE_PSP_MEM_EEPROM, 0, 1, 5, CFE_PSP_MEM_ATTR_READ), CFE_PSP_INVALID_MEM_WORDSIZE);
    CHECK_INT(CFE_PSP_MemRangeGet(2, &type, &start, &size, &word, &attr), CFE_PSP_SUCCESS);
    CHECK_INT(type, CFE_PSP_MEM_RAM);
    CHECK_INT(start, @{16|48}@);
    CHECK_INT(size, 32);
}

TEST(CFE_PSP_MemRangeSet__takes_every_word_size_and_attribute)
{
    static const uint32 words[] = { CFE_PSP_MEM_SIZE_BYTE, CFE_PSP_MEM_SIZE_WORD, CFE_PSP_MEM_SIZE_DWORD };
    static const uint32 attrs[] = { CFE_PSP_MEM_ATTR_READ, CFE_PSP_MEM_ATTR_WRITE, CFE_PSP_MEM_ATTR_READWRITE };
    for (int i = 0; i < 9; i++)
        CHECK_INT(CFE_PSP_MemRangeSet(@{0|3}@, CFE_PSP_MEM_@{RAM|EEPROM}@, 0, 8, words[i / 3], attrs[i % 3]), CFE_PSP_SUCCESS);
}

static void empty_table(void)
{
    for (int i = 0; i < CFE_PSP_MEM_TABLE_SIZE; i++)
        CFE_PSP_ReservedMemoryMap.SysMemoryTable[i] = (CFE_PSP_MemTable_t) { .MemoryType = CFE_PSP_MEM_INVALID };
}
static void range(uint32 at, uint32 type, cpuaddr start, size_t size)
{
    CHECK_INT(CFE_PSP_MemRangeSet(at, type, start, size, CFE_PSP_MEM_SIZE_DWORD, CFE_PSP_MEM_ATTR_READWRITE), CFE_PSP_SUCCESS);
}

TEST(CFE_PSP_MemValidateRange__wants_the_whole_range_in_one_entry)
{
    empty_table();
    CHECK_INT(CFE_PSP_MemValidateRange(0x1000, 4, CFE_PSP_MEM_ANY), CFE_PSP_INVALID_MEM_ADDR); /* an empty table */
    range(@{1|6}@, CFE_PSP_MEM_RAM, 0x1000, 0x100);
    CHECK_INT(CFE_PSP_MemValidateRange(0x1000, 0x100, CFE_PSP_MEM_RAM), CFE_PSP_SUCCESS);
    CHECK_INT(CFE_PSP_MemValidateRange(@{0x10FF|0x1080}@, 1, CFE_PSP_MEM_ANY), CFE_PSP_SUCCESS);
    CHECK_INT(CFE_PSP_MemValidateRange(0x1000, 0x101, CFE_PSP_MEM_RAM), CFE_PSP_INVALID_MEM_RANGE);
    CHECK_INT(CFE_PSP_MemValidateRange(0x0FFF, 4, CFE_PSP_MEM_RAM), CFE_PSP_INVALID_MEM_ADDR);
    CHECK_INT(CFE_PSP_MemValidateRange(0x1100, 1, CFE_PSP_MEM_RAM), CFE_PSP_INVALID_MEM_ADDR);
    CHECK_INT(CFE_PSP_MemValidateRange(0x1000, 4, CFE_PSP_MEM_EEPROM), CFE_PSP_INVALID_MEM_TYPE);
    CHECK_INT(CFE_PSP_MemValidateRange(0x1000, 4, @{CFE_PSP_MEM_INVALID|77}@), CFE_PSP_INVALID_MEM_TYPE);
    CHECK_INT(CFE_PSP_MemValidateRange(0x1000, SIZE_MAX, CFE_PSP_MEM_RAM), CFE_PSP_INVALID_MEM_RANGE); /* wraps round */
    CHECK_INT(CFE_PSP_MemValidateRange(@{UINTPTR_MAX|UINTPTR_MAX - 7}@, 9, CFE_PSP_MEM_ANY), CFE_PSP_INVALID_MEM_RANGE);
}

TEST(CFE_PSP_MemValidateRange__looks_at_every_entry)
{
    empty_table();
    range(0, CFE_PSP_MEM_RAM, 0x1000, 0x100);
    range(@{2|4}@, CFE_PSP_MEM_EEPROM, 0x2000, 0x100);
    range(CFE_PSP_MEM_TABLE_SIZE - 1, CFE_PSP_MEM_RAM, 0x3000, 0x100);
    CHECK_INT(CFE_PSP_MemValidateRange(0x2010, @{16|32}@, CFE_PSP_MEM_EEPROM), CFE_PSP_SUCCESS);
    CHECK_INT(CFE_PSP_MemValidateRange(0x2010, 16, CFE_PSP_MEM_ANY), CFE_PSP_SUCCESS);
    CHECK_INT(CFE_PSP_MemValidateRange(0x3010, @{16|32}@, CFE_PSP_MEM_RAM), CFE_PSP_SUCCESS);
    CHECK(CFE_PSP_MemValidateRange(0x2010, 16, CFE_PSP_MEM_RAM) != CFE_PSP_SUCCESS);
    CHECK(CFE_PSP_MemValidateRange(0x10F0, 0x1000, CFE_PSP_MEM_ANY) != CFE_PSP_SUCCESS); /* across two entries */
}
