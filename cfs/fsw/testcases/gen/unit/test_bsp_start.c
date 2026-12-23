/* The program's main() and the BSP start-up helpers (osal/src/bsp/generic-linux). */
#define main bsp_main
#include "osal/src/bsp/generic-linux/src/bsp_start.c"
#undef main
#include "unit.h"

/* The two functions main() hands over to (a documented BSP interface; the PSP provides them). */
static int  order, startup_at, run_at, status_to_leave;
static char seen_arg[64];
static uint32 seen_argc;
void OS_Application_Startup(void)
{
    startup_at = ++order;
    seen_argc  = OS_BSP_GetArgC();
    snprintf(seen_arg, sizeof seen_arg, "%s", OS_BSP_GetArgV()[seen_argc - 1]);
    if (status_to_leave)
        OS_BSP_SetExitCode(status_to_leave);
}
void OS_Application_Run(void) { run_at = ++order; }

TEST(main__starts_then_runs_the_application)
{
    char *argv[] = { "core-cpu1", "-R", "@{PO|PR}@", NULL };
    CHECK_INT(bsp_main(3, argv), 0);
    CHECK_INT(startup_at, 1);
    CHECK_INT(run_at, 2);
    CHECK_INT(seen_argc, 3);
    CHECK_STR(seen_arg, "@{PO|PR}@");
}

TEST(main__returns_the_application_status)
{
    char *argv[] = { "core-cpu1", NULL };
    status_to_leave = OS_ERROR;
    CHECK_INT(bsp_main(1, argv), 1);
    status_to_leave = @{42|17}@;
    CHECK_INT(bsp_main(1, argv), @{42|17}@);
}

TEST(main__forgets_the_state_of_an_earlier_start)
{
    char *argv[] = { "core-cpu1", NULL };
    OS_BSP_Global.AppStatus = @{9|33}@;
    CHECK_INT(bsp_main(1, argv), 0);
}

TEST(OS_BSP_GetReturnStatus__maps_osal_codes_to_exit_codes)
{
    OS_BSP_Global.AppStatus = OS_SUCCESS;
    CHECK_INT(OS_BSP_GetReturnStatus(), 0);
    OS_BSP_Global.AppStatus = OS_ERROR;
    CHECK_INT(OS_BSP_GetReturnStatus(), 1);
}

TEST(OS_BSP_GetReturnStatus__passes_seven_bits_of_other_values)
{
    OS_BSP_Global.AppStatus = @{5|99}@;
    CHECK_INT(OS_BSP_GetReturnStatus(), @{5|99}@);
    OS_BSP_Global.AppStatus = @{0x1A5|0x2F3}@;
    CHECK_INT(OS_BSP_GetReturnStatus(), @{0x25|0x73}@);
    OS_BSP_Global.AppStatus = @{-3|-10}@;
    CHECK_INT(OS_BSP_GetReturnStatus(), @{125|118}@);
}

TEST(OS_BSP_Initialize__limits_queues_to_what_the_user_may_create)
{
    long limit = 0;
    FILE *f = fopen("/proc/sys/fs/mqueue/msg_max", "r");
    CHECK(f && fscanf(f, "%ld", &limit) == 1);
    OS_BSP_Initialize();
    CHECK_INT(OS_BSP_Global.MaxQueueDepth, geteuid() ? limit : 0);
}

static void *take_and_mark(void *arg)
{
    OS_BSP_Lock_Impl();
    *(volatile int *)arg = 1;
    OS_BSP_Unlock_Impl();
    return NULL;
}

TEST(OS_BSP_Initialize__makes_the_access_lock_usable)
{
    volatile int got = 0;
    pthread_t t;
    OS_BSP_Initialize();
    OS_BSP_Lock_Impl();
    pthread_create(&t, NULL, take_and_mark, (void *)&got);
    usleep(@{30000|40000}@);
    CHECK_INT(got, 0);
    OS_BSP_Unlock_Impl();
    pthread_join(t, NULL);
    CHECK_INT(got, 1);
}

TEST(main__controls_the_terminal_only_when_there_is_one)
{
    char *argv[] = { "core-cpu1", NULL };
    capture();
    for (int i = 0; i < 2; i++) /* standard output is a file */
    {
        i ? unsetenv("TERM") : setenv("TERM", "@{xterm|vt100}@", 1);
        CHECK_INT(bsp_main(1, argv), 0);
        CHECK_INT(OS_BSP_GenericLinuxGlobal.EnableTermControl, false);
    }
}

static int state_inside(void)
{
    int state;
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &state);
    pthread_setcancelstate(state, NULL);
    return state;
}

TEST(OS_BSP_Lock_Impl__keeps_the_thread_from_being_cancelled)
{
    OS_BSP_Initialize();
    pthread_setcancelstate(PTHREAD_CANCEL_@{ENABLE|DISABLE}@, NULL);
    OS_BSP_Lock_Impl();
    CHECK_INT(state_inside(), PTHREAD_CANCEL_DISABLE);
    CHECK(pthread_mutex_trylock(&OS_BSP_GenericLinuxGlobal.AccessMutex) != 0);
    OS_BSP_Unlock_Impl();
}

TEST(OS_BSP_Unlock_Impl__restores_the_cancel_state_and_the_lock)
{
    OS_BSP_Initialize();
    pthread_setcancelstate(PTHREAD_CANCEL_@{ENABLE|DISABLE}@, NULL);
    OS_BSP_Lock_Impl();
    OS_BSP_Unlock_Impl();
    CHECK_INT(state_inside(), PTHREAD_CANCEL_@{ENABLE|DISABLE}@);
    CHECK_INT(pthread_mutex_trylock(&OS_BSP_GenericLinuxGlobal.AccessMutex), 0);
}
