/* The OSAL console. */
#include "osal/src/os/shared/src/osapi-printf.c"
#include "unit.h"

TEST(OS_printf__formats_to_the_console)
{
    capture();
    osal_up();
    OS_printf("%s=%d %c %04X\n", "@{speed|depth}@", @{-12|77}@, '@{x|y}@', @{0x2F|0xBEE}@);
    CHECK_HAS(captured_with("@{speed|depth}@="), "@{speed=-12 x 002F|depth=77 y 0BEE}@\n");
}

TEST(OS_printf__prints_nothing_before_start_up)
{
    capture();
    OS_printf("@{early|too soon}@\n");
    osal_up();
    OS_printf("later\n");
    CHECK_LACKS(captured_with("later"), "\n@{early|too soon}@");
}

TEST(OS_printf__can_be_disabled_and_enabled)
{
    capture();
    osal_up();
    OS_printf_disable();
    OS_printf("@{hidden|silent}@\n");
    OS_printf_enable();
    OS_printf("@{shown|heard}@\n");
    CHECK_LACKS(captured_with("@{shown|heard}@"), "@{hidden|silent}@");
}

TEST(OS_printf__cuts_a_line_at_the_buffer_size)
{
    char line[OS_BUFFER_SIZE + @{50|9}@];
    capture();
    osal_up();
    memset(line, '@{a|b}@', sizeof line);
    line[sizeof line - 1] = 0;
    OS_printf("%s", line);
    OS_printf("|end\n");
    char *text = strstr(captured_with("|end"), "@{aaaa|bbbb}@");
    CHECK(text != NULL);
    CHECK_INT(strspn(text, "@{a|b}@"), OS_BUFFER_SIZE - 1);
}

TEST(OS_ConsoleAPI_Init__creates_the_printf_console)
{
    void OS_BSP_Initialize(void);
    capture();
    OS_BSP_Initialize();
    OS_SharedGlobalVars.GlobalState = OS_INIT_MAGIC_NUMBER;
    CHECK_INT(OS_ObjectIdInit(), OS_SUCCESS);
    for (osal_objtype_t type = 0; type < OS_OBJECT_TYPE_USER; type++)
        CHECK_INT(OS_API_Impl_Init(type), OS_SUCCESS);
    CHECK_INT(OS_ConsoleAPI_Init(), OS_SUCCESS);
    CHECK(OS_ObjectIdDefined(OS_SharedGlobalVars.PrintfConsoleId));
    CHECK(OS_SharedGlobalVars.PrintfEnabled);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_CONSOLE), 1);
    CHECK_INT(OS_ConsoleWrite(OS_SharedGlobalVars.PrintfConsoleId, "@{up|ready}@\n"), OS_SUCCESS);
    CHECK_HAS(captured_with("@{up|ready}@"), "@{up|ready}@\n");
}

TEST(OS_ConsoleWrite__writes_text_in_order)
{
    capture();
    osal_up();
    for (int i = 0; i < @{4|6}@; i++)
    {
        char text[16];
        snprintf(text, sizeof text, "<%d>", i);
        CHECK_INT(OS_ConsoleWrite(OS_SharedGlobalVars.PrintfConsoleId, text), OS_SUCCESS);
    }
    /* OSAL's own debug lines may come between two writes */
    const char *at = captured_with("<@{3|5}@>");
    for (int i = 0; i < @{4|6}@; i++)
    {
        at = strstr(at, (char[]) { '<', '0' + i, '>', 0 });
        CHECK(at != NULL);
    }
}

TEST(OS_ConsoleWrite__refuses_an_unknown_console)
{
    osal_up();
    CHECK_INT(OS_ConsoleWrite(OS_OBJECT_ID_UNDEFINED, "x"), OS_ERR_INVALID_ID);
    CHECK_INT(OS_ConsoleWrite(OS_ObjectIdFromInteger(@{0x12345|0x54321}@), "x"), OS_ERR_INVALID_ID);
}

TEST(OS_printf__ignores_no_format)
{
    capture();
    osal_up();
    OS_printf(NULL);
    OS_printf("@{still|yet}@ here\n");
    CHECK_HAS(captured_with("here"), "@{still|yet}@ here");
}

TEST(OS_ConsoleWrite__refuses_text_when_its_buffer_is_full)
{
    int   pipe_[2], status = OS_SUCCESS, n;
    char  text[@{100|61}@ + 1], out[4096];
    bool  marked = false;
    osal_up();
    CHECK(pipe(pipe_) == 0 && dup2(pipe_[1], 1) == 1);
    memset(text, '@{f|g}@', sizeof text);
    text[sizeof text - 1] = 0;
    for (n = 0; n < 5000 && status == OS_SUCCESS; n++) /* nobody reads, so the pipe and then the buffer fill */
        status = OS_ConsoleWrite(OS_SharedGlobalVars.PrintfConsoleId, text);
    CHECK_INT(status, OS_QUEUE_FULL);
    CHECK_INT(OS_console_table[0].OverflowEvents, 1);
    fcntl(pipe_[0], F_SETFL, O_NONBLOCK);
    for (int i = 0; i < 2000 && !marked; i++, usleep(2000)) /* after reading, it works again */
    {
        ssize_t got;
        while ((got = read(pipe_[0], out, sizeof out - 1)) > 0)
            out[got] = 0, marked |= strchr(out, '#') != NULL;
        if (i == 20)
            CHECK_INT(OS_ConsoleWrite(OS_SharedGlobalVars.PrintfConsoleId, "#"), OS_SUCCESS);
    }
    CHECK(marked);
}

TEST(OS_Console_CopyOut__fills_the_ring_and_reports_overflow)
{
    char                         ring[8] = "........";
    OS_console_internal_record_t c = { .BufBase = ring, .BufSize = sizeof ring, .ReadPos = @{5|6}@ };
    size_t                       at = @{6|7}@;
    CHECK_INT(OS_Console_CopyOut(&c, "", &at), OS_SUCCESS);
    CHECK_INT(at, @{6|7}@);
    CHECK_INT(OS_Console_CopyOut(&c, "@{abcd|wxyz}@", &at), OS_SUCCESS);
    CHECK_INT(at, @{2|3}@);
    CHECK(memcmp(ring, "@{cd....ab|xyz....w}@", 8) == 0);
    CHECK_INT(OS_Console_CopyOut(&c, "123", &at), OS_QUEUE_FULL); /* one place always stays free */
    CHECK_INT(at, @{2|3}@);
    CHECK_INT(OS_Console_CopyOut(&c, "12", &at), OS_SUCCESS);
    CHECK_INT(at, @{4|5}@);
}
