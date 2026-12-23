#include "osal/src/bsp/generic-linux/src/bsp_console.c"
#include "unit.h"

TEST(OS_BSP_ConsoleOutput_Impl__writes_exactly_the_given_bytes)
{
    capture();
    OS_BSP_ConsoleOutput_Impl("@{hello world|good morning}@", @{5|4}@);
    OS_BSP_ConsoleOutput_Impl("nothing", 0);
    CHECK_STR(captured(), "@{hello|good}@");
}

static int    ends[2];
static size_t total;
static void *read_slowly(void *arg)
{
    static char part[5000];
    ssize_t n;
    while ((n = read(ends[0], part, sizeof part)) > 0)
        total += n, usleep(200);
    return arg;
}

TEST(OS_BSP_ConsoleOutput_Impl__writes_all_of_a_large_text)
{
    static char text[@{300000|250001}@];
    pthread_t   t;
    CHECK(pipe(ends) == 0 && dup2(ends[1], 1) == 1);
    memset(text, 'z', sizeof text);
    pthread_create(&t, NULL, read_slowly, NULL);
    OS_BSP_ConsoleOutput_Impl(text, sizeof text);
    close(1), close(ends[1]);
    pthread_join(t, NULL);
    CHECK_INT(total, sizeof text);
}

TEST(OS_BSP_ConsoleOutput_Impl__gives_up_when_it_cannot_write)
{
    close(1);
    OS_BSP_ConsoleOutput_Impl("@{lost|gone}@", 4); /* it must return */
}
