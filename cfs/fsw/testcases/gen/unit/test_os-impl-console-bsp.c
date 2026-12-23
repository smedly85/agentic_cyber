#include "osal/src/os/portable/os-impl-console-bsp.c"
#include "unit.h"

void OS_BSP_Initialize(void);

static void output(char *buffer, size_t size, size_t from, size_t to)
{
    OS_object_token_t token = { .obj_type = OS_OBJECT_TYPE_OS_CONSOLE };
    capture();
    OS_console_table[0].BufBase = buffer, OS_console_table[0].BufSize = size;
    OS_console_table[0].ReadPos = from, OS_console_table[0].WritePos = to;
    OS_ConsoleOutput_Impl(&token);
    CHECK_INT(OS_console_table[0].ReadPos, to);
    CHECK_INT(OS_console_table[0].WritePos, to);
}

TEST(OS_ConsoleOutput_Impl__writes_from_read_to_write_position)
{
    char ring[] = "0123456789";
    OS_BSP_Initialize();
    output(ring, 10, @{2|1}@, @{6|9}@);
    CHECK_STR(captured(), "@{2345|12345678}@");
}

TEST(OS_ConsoleOutput_Impl__goes_around_the_end_of_the_buffer)
{
    char ring[] = "0123456789";
    OS_BSP_Initialize();
    output(ring, 10, @{7|9}@, @{3|1}@);
    CHECK_STR(captured(), "@{789012|90}@");
    output(ring, 10, @{8|5}@, 0);
    CHECK_STR(captured(), "@{89|56789}@");
}

TEST(OS_ConsoleOutput_Impl__writes_nothing_from_an_empty_buffer)
{
    char ring[] = "0123456789";
    OS_BSP_Initialize();
    output(ring, 10, @{4|0}@, @{4|0}@);
    CHECK_STR(captured(), "");
}

TEST(OS_ConsoleOutput_Impl__takes_turns_with_other_output)
{
    char ring[] = "0123456789";
    OS_BSP_Initialize();
    CHECK_WAITS_FOR(UNIT_LOCK(OS_BSP_Lock_Impl, OS_BSP_Unlock_Impl), output(ring, 10, @{2|1}@, @{6|9}@));
}
