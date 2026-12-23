/* The platform's start-up: command line, reset type, and hand-over to cFE. */
#include "psp/fsw/pc-linux/src/cfe_psp_start.c"
#include "bsp-impl.h"
#include "cfe_psp_config.h"
#define UNIT_PANICS
#include "os-shared-common.h"
#include "unit.h"

/* cFE's entry point and its one notification, which the PSP calls. */
static uint32 got_type, got_subtype, got_mode;
static char   got_path[OS_MAX_PATH_LEN];
static int    main_calls;
static volatile int notified;
void CFE_ES_Main(uint32 type, uint32 subtype, uint32 mode, const char *path)
{
    main_calls++;
    got_type = type, got_subtype = subtype, got_mode = mode;
    snprintf(got_path, sizeof got_path, "%s", path);
}
void CFE_ES_ProcessAsyncEvent(void) { notified++; }

static void start(int argc, char **argv)
{
    void OS_BSP_Initialize(void);
    OS_BSP_Initialize();
    OS_BSP_Global.ArgC = argc;
    OS_BSP_Global.ArgV = argv;
    optind = 1;
    OS_Application_Startup();
}
static void start_with(char **argv)
{
    int argc = 0;
    while (argv[argc])
        argc++;
    start(argc, argv);
}
#define START(...) start_with((char *[]) { "core-cpu1", __VA_ARGS__, NULL })

TEST(OS_Application_Startup__defaults_to_a_power_on_reset)
{
    char *argv[] = { "core-cpu1", NULL };
    capture();
    start(1, argv);
    CHECK_INT(main_calls, 1);
    CHECK_INT(got_type, CFE_PSP_RST_TYPE_POWERON);
    CHECK_INT(got_subtype, 1);
    CHECK_STR(got_path, "/cf/cfe_es_startup.scr");
    CHECK_INT(CFE_PSP_GetProcessorId(), 1);
    CHECK_INT(CFE_PSP_GetSpacecraftId(), 0x42);
    CHECK_STR(CFE_PSP_GetProcessorName(), "cpu1");
    CHECK_INT(access("cf", F_OK), 0);
}

TEST(OS_Application_Startup__prepares_the_layers_below_cfe)
{
    uint32 id;
    capture();
    START("-S", "@{1|5}@"); /* the limits */
    CHECK_INT(got_subtype, @{1|5}@);
    CHECK_LACKS(captured(), "failure");
    CHECK_INT(CFE_PSP_Module_FindByName("@{soft_timebase|timebase_posix_clock}@", &id), CFE_PSP_SUCCESS);
    CHECK(OS_SharedGlobalVars.EventHandler == CFE_PSP_OS_EventHandler);
}

TEST(OS_Application_Startup__reads_the_command_line)
{
    capture();
    START("-R", "PR", "-S", "@{3|4}@", "-C", "@{12|7}@", "-N", "@{alpha|node-b}@", "-I", "@{99|0x51}@");
    CHECK_INT(got_type, CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_INT(got_subtype, @{3|4}@);
    CHECK_INT(CFE_PSP_GetProcessorId(), @{12|7}@);
    CHECK_STR(CFE_PSP_GetProcessorName(), "@{alpha|node-b}@");
    CHECK_INT(CFE_PSP_GetSpacecraftId(), @{99|0x51}@);
}

TEST(OS_Application_Startup__reads_long_options)
{
    capture();
    START("--reset", "PO", "--subtype", "@{2|5}@", "--cpuid", "@{3|21}@", "--cpuname", "@{n1|n2}@");
    CHECK_INT(got_type, CFE_PSP_RST_TYPE_POWERON);
    CHECK_INT(got_subtype, @{2|5}@);
    CHECK_INT(CFE_PSP_GetProcessorId(), @{3|21}@);
    CHECK_STR(CFE_PSP_GetProcessorName(), "@{n1|n2}@");
}

TEST(OS_Application_Startup__a_bad_value_shows_the_usage_and_exits)
{
    capture();
    CHECK_EXITS(START("-S", "@{6|0}@"), EXIT_FAILURE);
    CHECK_HAS(captured(), "@{6|0}@");
    CHECK_EXITS(START("-S", "@{0|6}@"), EXIT_FAILURE);
    CHECK_EXITS(START("--subtype", "@{-1|99}@"), EXIT_FAILURE);
    CHECK_EXITS(START("-R", "@{XX|POWER}@"), EXIT_FAILURE);
    CHECK_HAS(captured(), "@{XX|POWER}@");
    CHECK_INT(main_calls, 0);
    CHECK_HAS(captured(), "usage : core-cpu1");
}

TEST(OS_Application_Startup__an_unknown_or_incomplete_option_shows_the_usage_and_exits)
{
    capture();
    CHECK_EXITS(START("@{-x|-Z}@"), EXIT_FAILURE);
    CHECK_HAS(captured(), "usage : core-cpu1");
    CHECK_EXITS(START("--@{bogus|speed}@"), EXIT_FAILURE);
    CHECK_EXITS(START("-@{C|N}@"), EXIT_FAILURE);
    CHECK_EXITS(START("-h"), EXIT_FAILURE);
    CHECK_INT(main_calls, 0);
}

TEST(OS_Application_Startup__takes_the_reset_type_from_the_boot_record)
{
    capture();
    START("-R", "PO");
    CHECK_INT(got_type, CFE_PSP_RST_TYPE_POWERON);
    CFE_PSP_ReservedMemoryMap.BootPtr->ValidityFlag  = @{CFE_PSP_BOOTRECORD_VALID|CFE_PSP_BOOTRECORD_INVALID}@;
    CFE_PSP_ReservedMemoryMap.BootPtr->NextResetType = CFE_PSP_RST_TYPE_PROCESSOR;
    char *argv[] = { "core-cpu1", NULL };
    start(1, argv);
    CHECK_INT(got_type, CFE_PSP_RST_TYPE_PROCESSOR);
}

TEST(OS_Application_Run__deletes_every_object_and_returns_on_shutdown)
{
    osal_id_t id;
    capture();
    osal_up();
    CHECK_INT(OS_@{MutSemCreate(&id, "m", 0)|BinSemCreate(&id, "b", 0, 0)}@, OS_SUCCESS);
    CFE_PSP_IdleTaskState.ShutdownReq = true;
    OS_Application_Run();
    sigset_t blocked;
    pthread_sigmask(SIG_BLOCK, NULL, &blocked);
    CHECK(!sigismember(&blocked, SIGTERM) && !sigismember(&blocked, SIGQUIT) && sigismember(&blocked, @{SIGALRM|SIGUSR2}@)); /* it can be stopped */
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_@{MUTEX|BINSEM}@), 0);
}

static pthread_t main_thread;
static void *signals(void *arg)
{
    for (int i = 0; i < @{3|2}@; i++)
    {
        pthread_kill(main_thread, CFE_PSP_EXCEPTION_EVENT_SIGNAL);
        for (int k = 0; k < 1000 && notified <= i; k++)
            usleep(2000);
    }
    CFE_PSP_IdleTaskState.ShutdownReq = true;
    pthread_kill(main_thread, CFE_PSP_EXCEPTION_EVENT_SIGNAL);
    return arg;
}

TEST(OS_Application_Run__tells_cfe_about_each_exception_event)
{
    sigset_t  set;
    pthread_t t;
    capture();
    osal_up();
    sigemptyset(&set);
    sigaddset(&set, CFE_PSP_EXCEPTION_EVENT_SIGNAL);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    main_thread = pthread_self();
    pthread_create(&t, NULL, signals, NULL);
    OS_Application_Run();
    pthread_join(t, NULL);
    CHECK_INT(notified, @{3|2}@);
}

TEST(CFE_PSP_DisplayUsage__names_the_program_and_every_option)
{
    static const char *const options[] = { "-R [ --reset ]", "-S [ --subtype ]", "-C [ --cpuid ]", "-N [ --cpuname ]", "-I [ --scid ]", "-h [ --help ]" };
    capture();
    CHECK_EXITS(CFE_PSP_DisplayUsage("@{./core|fsw.exe}@"), EXIT_FAILURE);
    CHECK_HAS(captured(), "usage : @{./core|fsw.exe}@ ");
    for (size_t i = 0; i < sizeof options / sizeof *options; i++)
        CHECK_HAS(captured(), options[i]);
}

TEST(CFE_PSP_ProcessArgumentDefaults__fills_what_was_not_given)
{
    CFE_PSP_CommandData_t d;
    capture();
    memset(&d, 0, sizeof d);
    @{|d.SubType = 4;}@
    CFE_PSP_ProcessArgumentDefaults(&d);
    CHECK_INT(d.SubType, 1);
    CHECK_INT(d.CpuId, 1);
    CHECK_INT(d.SpacecraftId, 0x42);
    CHECK_STR(d.CpuName, "cpu1");
    CHECK(d.GotSubType && d.GotCpuId && d.GotSpacecraftId && d.GotCpuName);
    CHECK_INT(d.GotResetType, 0);
}

TEST(CFE_PSP_ProcessArgumentDefaults__keeps_what_was_given)
{
    CFE_PSP_CommandData_t d;
    capture();
    memset(&d, 0, sizeof d);
    d.SubType = @{3|5}@, d.GotSubType = 1;
    d.CpuId = @{17|0}@, d.GotCpuId = 1;
    d.SpacecraftId = @{8|1000}@, d.GotSpacecraftId = 1;
    strcpy(d.CpuName, "@{x|flight}@"), d.GotCpuName = 1;
    CFE_PSP_ProcessArgumentDefaults(&d);
    CHECK_INT(d.SubType, @{3|5}@);
    CHECK_INT(d.CpuId, @{17|0}@);
    CHECK_INT(d.SpacecraftId, @{8|1000}@);
    CHECK_STR(d.CpuName, "@{x|flight}@");
}

static void start_after(uint32 flag, uint32 next)
{
    void CFE_PSP_SetupReservedMemoryMap(void);
    CFE_PSP_SetupReservedMemoryMap();
    CFE_PSP_ReservedMemoryMap.BootPtr->ValidityFlag  = flag;
    CFE_PSP_ReservedMemoryMap.BootPtr->NextResetType = next;
    char *argv[] = { "core-cpu1", NULL };
    start(1, argv);
}

TEST(OS_Application_Startup__reports_how_the_previous_run_ended)
{
    capture();
    start_after(CFE_PSP_BOOTRECORD_INVALID, CFE_PSP_RST_TYPE_@{POWERON|PROCESSOR}@);
    CHECK_HAS(captured_with("Abnormal exit"), "Abnormal exit from previous cFE instance");
    CHECK_INT(got_type, CFE_PSP_RST_TYPE_@{POWERON|PROCESSOR}@);
}

TEST(OS_Application_Startup__continues_after_a_clean_end)
{
    capture();
    start_after(CFE_PSP_BOOTRECORD_VALID, CFE_PSP_RST_TYPE_@{PROCESSOR|POWERON}@);
    CHECK_HAS(captured_with("Normal exit"), "Normal exit from previous cFE instance");
    CHECK_INT(got_type, CFE_PSP_RST_TYPE_@{PROCESSOR|POWERON}@);
}

TEST(OS_Application_Startup__ignores_a_boot_record_that_was_never_written)
{
    capture();
    start_after(@{0|12345}@, CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_INT(got_type, CFE_PSP_RST_TYPE_POWERON);
    CHECK_LACKS(captured(), "Abnormal exit");
}

static void start_without_memory(void)
{
    char *argv[] = { "core-cpu1", NULL };
    no_more_memory();
    start(1, argv);
}

TEST(OS_Application_Startup__panics_when_osal_cannot_start)
{
    CHECK_PANICS(start_without_memory(), OS_ERROR);
    CHECK_INT(main_calls, 0);
}

static void *unwanted(void *arg)
{
    pthread_kill(main_thread, CFE_PSP_EXCEPTION_EVENT_SIGNAL);
    usleep(@{40000|60000}@);
    CFE_PSP_IdleTaskState.ShutdownReq = true;
    pthread_kill(main_thread, CFE_PSP_EXCEPTION_EVENT_SIGNAL);
    return arg;
}

TEST(OS_Application_Run__ignores_events_when_nobody_wants_them)
{
    capture();
    osal_up();
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, CFE_PSP_EXCEPTION_EVENT_SIGNAL);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    *(System_NotifyFunc_t *)writable(&GLOBAL_CFE_CONFIGDATA.SystemNotify) = NULL;
    main_thread = pthread_self();
    pthread_t t;
    pthread_create(&t, NULL, unwanted, NULL);
    OS_Application_Run();
    pthread_join(t, NULL);
    CHECK_INT(notified, 0);
}

static volatile int done, cpus;
static char         thread_name[32];
static void named_task(void)
{
    cpu_set_t set;
    pthread_getname_np(pthread_self(), thread_name, sizeof thread_name);
    pthread_getaffinity_np(pthread_self(), sizeof set, &set);
    cpus = CPU_COUNT(&set);
    done = 1;
}
static void run_named(const char *name)
{
    osal_id_t id;
    done = 0;
    CHECK_INT(OS_TaskCreate(&id, name, named_task, OSAL_TASK_STACK_ALLOCATE, 32768, 50, 0), OS_SUCCESS);
    for (int i = 0; i < 2500 && !done; i++)
        usleep(2000);
    CHECK_INT(done, 1);
}

TEST(CFE_PSP_OS_EventHandler__names_threads_and_keeps_core_tasks_on_one_cpu)
{
    cpu_set_t all;
    osal_up();
    CHECK_INT(sched_getaffinity(0, sizeof all, &all), 0);
    CHECK_INT(OS_RegisterEventHandler(CFE_PSP_OS_EventHandler), OS_SUCCESS);
    run_named("@{SAMPLE|CFEAPP}@");
    CHECK_STR(thread_name, "@{SAMPLE|CFEAPP}@");
    CHECK_INT(cpus, CPU_COUNT(&all));
    run_named("CFE_@{ES|TIME}@");
    CHECK_STR(thread_name, "CFE_@{ES|TIME}@");
    if (CPU_ISSET(0, &all))
        CHECK_INT(cpus, 1);
    run_named("@{A_NAME_OF_NINETEEN|LONGER_THAN_LINUX_T}@"); /* Linux takes 15 characters */
    CHECK_STR(thread_name, "@{A_NAME_OF_NINET|LONGER_THAN_LIN}@");
}

TEST(CFE_PSP_OS_EventHandler__accepts_every_event)
{
    osal_id_t none = OS_ObjectIdFromInteger(@{0x10033|1}@);
    osal_up();
    CHECK_INT(CFE_PSP_OS_EventHandler(OS_EVENT_RESOURCE_ALLOCATED, none, NULL), OS_SUCCESS);
    CHECK_INT(CFE_PSP_OS_EventHandler(OS_EVENT_RESOURCE_CREATED, none, NULL), OS_SUCCESS);
    CHECK_INT(CFE_PSP_OS_EventHandler(OS_EVENT_RESOURCE_DELETED, none, NULL), OS_SUCCESS);
    CHECK_INT(CFE_PSP_OS_EventHandler(OS_EVENT_TASK_STARTUP, none, NULL), OS_SUCCESS); /* no such task */
    CHECK_INT(CFE_PSP_OS_EventHandler(@{OS_EVENT_MAX|99}@, none, NULL), OS_SUCCESS);
}
