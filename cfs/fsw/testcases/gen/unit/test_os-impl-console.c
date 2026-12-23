/* The thread that writes the OSAL console. */
#include "osal/src/os/posix/src/os-impl-console.c"
#include "unit.h"

static OS_object_token_t token;
static void console(void)
{
    osal_up();
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_CONSOLE, OS_SharedGlobalVars.PrintfConsoleId, &token), OS_SUCCESS);
}
static int threads(void)
{
    DIR *d = opendir("/proc/self/task");
    int  n = 0;
    for (struct dirent *e; (e = readdir(d));)
        n += e->d_name[0] != '.';
    closedir(d);
    return n;
}

TEST(OS_ConsoleCreate_Impl__starts_a_thread_only_for_an_asynchronous_console)
{
    console();
    int before = threads();
    OS_console_table[0].IsAsync = false;
    CHECK_INT(OS_ConsoleCreate_Impl(&token), OS_SUCCESS);
    CHECK_INT(threads(), before);
    OS_console_table[0].IsAsync = true;
    CHECK_INT(OS_ConsoleCreate_Impl(&token), OS_SUCCESS);
    CHECK_INT(threads(), before + 1);
}

TEST(OS_ConsoleCreate_Impl__supports_one_console)
{
    OS_object_token_t other = { .obj_type = OS_OBJECT_TYPE_OS_CONSOLE, .obj_idx = @{1|3}@ };
    CHECK_INT(OS_ConsoleCreate_Impl(&other), OS_ERR_NOT_IMPLEMENTED);
}

TEST(OS_ConsoleCreate_Impl__fails_without_memory_for_the_thread)
{
    console();
    no_more_memory();
    CHECK_INT(OS_ConsoleCreate_Impl(&token), @{OS_ERROR|-1}@);
}

TEST(OS_ConsoleWakeup_Impl__counts_each_wakeup)
{
    OS_object_token_t first = { .obj_type = OS_OBJECT_TYPE_OS_CONSOLE };
    int               value;
    sem_init(&OS_impl_console_table[0].data_sem, 0, @{0|2}@);
    for (int i = 0; i < @{3|1}@; i++)
        OS_ConsoleWakeup_Impl(&first);
    sem_getvalue(&OS_impl_console_table[0].data_sem, &value);
    CHECK_INT(value, 3);
}

TEST(OS_ConsoleTask_Entry__writes_what_is_waiting_after_a_wakeup)
{
    capture();
    console();
    OS_console_internal_record_t *c = &OS_console_table[0];
    memcpy(c->BufBase + c->WritePos, "@{waiting|pending}@", 7);
    c->WritePos += 7;
    OS_ConsoleWakeup_Impl(&token);
    CHECK_HAS(captured_with("@{waiting|pending}@"), "@{waiting|pending}@");
}

TEST(OS_ConsoleTask_Entry__ends_at_shutdown_or_without_a_console)
{
    OS_VoidPtrValueWrapper_t arg = { 0 };
    console();
    arg.id = OS_ObjectIdFromInteger(@{0x12|0xD0077}@);
    CHECK(OS_ConsoleTask_Entry(arg.opaque_arg) == NULL);
    int before = threads();
    OS_SharedGlobalVars.GlobalState = OS_SHUTDOWN_MAGIC_NUMBER;
    OS_ConsoleWakeup_Impl(&token);
    for (int i = 0; i < 1000 && threads() == before; i++)
        usleep(2000);
    CHECK_INT(threads(), before - 1);
}
