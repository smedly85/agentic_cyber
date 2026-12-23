#include "cfe/modules/es/fsw/src/cfe_es_perf.c"
#define COUNTS CFE_ES_Global.TaskData
#include "core.h"
#include <arpa/inet.h>

#define META (CFE_ES_Global.ResetDataPtr->Perf.MetaData)

static void timers_up(void)
{
    es_up();
    capture();
    CFE_PSP_ModuleInit();
}

TEST(CFE_ES_SetupPerfVariables__power_on_starts_an_empty_log)
{
    uint16 one = 1;
    timers_up();
    memset(&META, @{0x77|0xEE}@, sizeof META);
    CFE_ES_SetupPerfVariables(CFE_PSP_RST_TYPE_POWERON);
    CHECK_INT(META.Version, 1);
    CHECK_INT(META.Endian, *(uint8 *)&one == 0); /* 0 on a little-endian processor */
    CHECK_INT(META.State, CFE_ES_PERF_IDLE);
    CHECK_INT(META.Mode, CFE_ES_PerfTrigger_START);
    CHECK_INT(META.TriggerCount, 0);
    CHECK_INT(META.DataStart, 0);
    CHECK_INT(META.DataEnd, 0);
    CHECK_INT(META.DataCount, 0);
    CHECK_INT(META.InvalidMarkerReported, false);
    CHECK_INT(META.FilterTriggerMaskSize, CFE_ES_PERF_32BIT_WORDS_IN_MASK);
    for (int i = 0; i < CFE_ES_PERF_32BIT_WORDS_IN_MASK; i++)
    {
        CHECK_INT(META.FilterMask[i], (uint32)CFE_PLATFORM_ES_PERF_FILTMASK_INIT);
        CHECK_INT(META.TriggerMask[i], (uint32)CFE_PLATFORM_ES_PERF_TRIGMASK_INIT);
    }
    CHECK_INT(META.TimerTicksPerSecond, CFE_PSP_GetTimerTicksPerSecond());
    CHECK_INT(META.TimerLow32Rollover, CFE_PSP_GetTimerLow32Rollover());
    CHECK(META.TimerTicksPerSecond > 0);
}

TEST(CFE_ES_SetupPerfVariables__processor_reset_keeps_the_log)
{
    timers_up();
    CFE_ES_SetupPerfVariables(CFE_PSP_RST_TYPE_POWERON);
    META.State = CFE_ES_PERF_TRIGGERED;
    META.DataCount = @{55|123}@, META.DataStart = 5, META.DataEnd = @{60|128}@;
    META.FilterMask[1] = @{0xF0|0x0F}@;
    CFE_ES_SetupPerfVariables(CFE_PSP_RST_TYPE_PROCESSOR);
    CHECK_INT(META.State, CFE_ES_PERF_IDLE);
    CHECK_INT(META.DataCount, @{55|123}@);
    CHECK_INT(META.DataStart, 5);
    CHECK_INT(META.DataEnd, @{60|128}@);
    CHECK_INT(META.FilterMask[1], @{0xF0|0x0F}@);
}

#define PERF CFE_ES_Global.ResetDataPtr->Perf
static void logging(uint32 mode)
{
    timers_up();
    CFE_ES_SetupPerfVariables(CFE_PSP_RST_TYPE_POWERON);
    CHECK_INT(OS_MutSemCreate(&CFE_ES_Global.PerfDataMutex, "P", 0), OS_SUCCESS);
    META.State = CFE_ES_PERF_WAITING_FOR_TRIGGER;
    META.Mode  = mode;
}
static int adds_until_idle(void)
{
    int n = 0;
    for (; META.State != CFE_ES_PERF_IDLE && n < 20001; n++)
        CFE_ES_PerfLogAdd(@{3|64}@, n % 2);
    return n;
}

TEST(CFE_ES_PerfLogAdd__records_marker_direction_and_time)
{
    uint32 high, low;
    logging(CFE_ES_PerfTrigger_START);
    META.State = CFE_ES_PERF_IDLE;
    CFE_ES_PerfLogAdd(3, 0); /* not logging */
    CHECK_INT(META.DataCount, 0);
    META.State = CFE_ES_PERF_WAITING_FOR_TRIGGER;
    CFE_PSP_Get_Timebase(&high, &low);
    CFE_ES_PerfLogAdd(@{3|127}@, 0);
    CFE_ES_PerfLogAdd(@{3|127}@, 1);
    CHECK_INT(META.DataCount, 2);
    CHECK_INT(META.DataEnd, 2);
    CHECK_INT(META.DataStart, 0);
    CHECK_INT(PERF.DataBuffer[0].Data, @{3|127}@);
    CHECK_INT(PERF.DataBuffer[1].Data, 0x80000000 + @{3|127}@);
    CHECK((uint64)PERF.DataBuffer[0].TimerUpper32 * 1000000000 + PERF.DataBuffer[0].TimerLower32 >= (uint64)high * 1000000000 + low);
    CHECK_INT(META.State, CFE_ES_PERF_WAITING_FOR_TRIGGER); /* no marker is a trigger by default */
    META.FilterMask[@{0|2}@] = ~(1u << @{9|5}@);
    CFE_ES_PerfLogAdd(@{9|69}@, 0);
    CHECK_INT(META.DataCount, 2);
    CFE_ES_PerfLogAdd(@{10|70}@, 0);
    CHECK_INT(META.DataCount, 3);
}

TEST(CFE_ES_PerfLogAdd__reports_a_bad_marker_once)
{
    logging(CFE_ES_PerfTrigger_START);
    CFE_ES_PerfLogAdd(@{128|5000}@, 0);
    CFE_ES_PerfLogAdd(@{129|128}@, 0);
    CHECK_INT(META.DataCount, 0);
    CHECK_INT(occurrences(syslog_text(), "Invalid performance marker"), 1);
    CHECK_HAS(syslog_text(), "marker @{128|5000}@,max is 127");
}

TEST(CFE_ES_PerfLogAdd__overwrites_the_oldest_until_the_trigger)
{
    logging(CFE_ES_PerfTrigger_START);
    META.TriggerMask[@{0|2}@] = 1u << @{3|0}@;
    for (int i = 0; i < 10000 + @{5|50}@; i++)
        CFE_ES_PerfLogAdd(1, 0);
    CHECK_INT(META.DataCount, 10000);
    CHECK_INT(META.DataEnd, @{5|50}@);
    CHECK_INT(META.DataStart, @{5|50}@);
    CHECK_INT(META.TriggerCount, 0);
    CHECK_INT(adds_until_idle(), 10000); /* a full buffer from the trigger on */
}
TEST(CFE_ES_PerfLogAdd__stops_half_a_buffer_after_the_trigger)
{
    logging(CFE_ES_PerfTrigger_CENTER);
    META.TriggerMask[@{0|2}@] = 1u << @{3|0}@;
    CHECK_INT(adds_until_idle(), 5000);
}
TEST(CFE_ES_PerfLogAdd__stops_at_the_trigger)
{
    logging(CFE_ES_PerfTrigger_END);
    META.TriggerMask[@{0|2}@] = 1u << @{3|0}@;
    CFE_ES_PerfLogAdd(1, 0);
    CHECK_INT(META.State, CFE_ES_PERF_WAITING_FOR_TRIGGER);
    CHECK_INT(adds_until_idle(), 1);
}
TEST(CFE_ES_PerfLogAdd__waits_for_the_lock)
{
    logging(CFE_ES_PerfTrigger_START);
    CHECK_WAITS(CFE_ES_Global.PerfDataMutex, CFE_ES_PerfLogAdd(@{4|5}@, 0));
}

static CFE_ES_PerfDumpGlobal_t *job;
static void dump_of(int entries, const char *file)
{
    core_app("UNIT");
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
    CFE_ES_Global.ResetDataPtr->Perf.MetaData.State = CFE_ES_PERF_IDLE;
    META.DataStart = 10000 - @{20|7}@, META.DataCount = entries, META.DataEnd = (META.DataStart + entries) % 10000;
    for (int i = 0; i < entries; i++)
        PERF.DataBuffer[(META.DataStart + i) % 10000].Data = 1000 + i;
    memset(CFE_EVS_Global.AppData[UNIT_APP].EventTypesActive, 1, sizeof CFE_EVS_Global.AppData[UNIT_APP].EventTypesActive);
    job               = &CFE_ES_Global.BackgroundPerfDumpState;
    job->PendingState = CFE_ES_PerfDumpState_INIT;
    strcpy(job->DataFileName, file);
}

TEST(CFE_ES_RunPerfLogDump__writes_the_log_oldest_first_and_not_too_fast)
{
    CFE_FS_Header_t        header;
    CFE_ES_PerfMetaData_t  meta;
    CFE_ES_PerfDataEntry_t e;
    struct stat            s;
    int                    calls = 0;
    dump_of(@{230|120}@, "/cf/p.dat");
    while (CFE_ES_RunPerfLogDump(20, job)) /* 20 ms: 50 steps */
        CHECK(++calls < 50);
    CHECK(calls >= @{4|2}@ && calls <= @{7|5}@);
    int fd = open("cf/p.dat", O_RDONLY);
    CHECK_INT(read(fd, &header, sizeof header), sizeof header);
    CHECK_INT(ntohl(header.SubType), CFE_FS_SubType_ES_PERFDATA);
    CHECK_INT(read(fd, &meta, sizeof meta), sizeof meta);
    CHECK_INT(meta.DataCount, @{230|120}@);
    for (int i = 0; i < @{230|120}@; i++)
    {
        CHECK_INT(read(fd, &e, sizeof e), sizeof e);
        CHECK_INT(e.Data, 1000 + i);
    }
    CHECK_INT(read(fd, &e, 1), 0);
    fstat(fd, &s);
    char expected[100];
    snprintf(expected, sizeof expected, "/cf/p.dat written:Size=%ld,EntryCount=@{230|120}@", (long)s.st_size);
    CHECK_STR(event(CFE_ES_PERF_DATAWRITTEN_EID), expected);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
    CHECK_INT(OS_MutSemGive(CFE_ES_Global.PerfDataMutex), OS_SEM_FAILURE); /* given back */
}
TEST(CFE_ES_RunPerfLogDump__does_not_catch_up_after_a_pause)
{
    struct stat s;
    dump_of(@{230|150}@, "/cf/p.dat");
    CHECK(CFE_ES_RunPerfLogDump(@{2000|60000}@, job));
    CHECK(stat("cf/p.dat", &s) == 0 && s.st_size <= (long)(sizeof(CFE_FS_Header_t) + sizeof(CFE_ES_PerfMetaData_t) + 50 * sizeof(CFE_ES_PerfDataEntry_t)));
}
TEST(CFE_ES_RunPerfLogDump__does_nothing_when_idle)
{
    dump_of(1, "/cf/p.dat");
    job->PendingState = CFE_ES_PerfDumpState_IDLE;
    CHECK(!CFE_ES_RunPerfLogDump(@{20|5000}@, job));
    CHECK(access("cf/p.dat", F_OK) != 0);
}
TEST(CFE_ES_RunPerfLogDump__reports_a_file_it_cannot_make)
{
    dump_of(@{5|6}@, "/cf/no/p.dat");
    for (int i = 0; i < 20 && CFE_ES_RunPerfLogDump(20, job); i++)
        ;
    CHECK_INT(job->CurrentState, CFE_ES_PerfDumpState_IDLE);
    CHECK_HAS(event(CFE_ES_PERF_LOG_ERR_EID), "Error creating file /cf/no/p.dat");
}
TEST(CFE_ES_RunPerfLogDump__stops_when_the_file_cannot_grow)
{
    struct rlimit limit = { sizeof(CFE_FS_Header_t) + sizeof(CFE_ES_PerfMetaData_t) * @{0|1}@ + @{0|12}@, RLIM_INFINITY };
    dump_of(@{50|60}@, "/cf/p.dat");
    signal(SIGXFSZ, SIG_IGN);
    CHECK_INT(setrlimit(RLIMIT_FSIZE, &limit), 0);
    for (int i = 0; i < 20 && CFE_ES_RunPerfLogDump(20, job); i++)
        ;
    limit.rlim_cur = RLIM_INFINITY;
    CHECK_INT(setrlimit(RLIMIT_FSIZE, &limit), 0);
    CHECK_INT(job->CurrentState, CFE_ES_PerfDumpState_IDLE);
    CHECK_HAS(event(CFE_ES_FILEWRITE_ERR_EID), "/cf/p.dat");
    CHECK_STR(event(CFE_ES_PERF_DATAWRITTEN_EID), "");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
    CHECK_INT(OS_MutSemGive(CFE_ES_Global.PerfDataMutex), OS_SEM_FAILURE);
}

#define DUMPING CFE_ES_Global.BackgroundPerfDumpState

TEST(CFE_ES_GetPerfLogDumpRemaining__is_what_is_still_to_be_written)
{
    es_up();
    META.DataCount       = @{300|77}@;
    DUMPING.StateCounter = @{40|50}@;
    CHECK_INT(CFE_ES_GetPerfLogDumpRemaining(), 0);
    DUMPING.CurrentState = CFE_ES_PerfDumpState_@{INIT|WRITE_PERF_METADATA}@;
    CHECK_INT(CFE_ES_GetPerfLogDumpRemaining(), @{300|77}@);
    DUMPING.CurrentState = CFE_ES_PerfDumpState_WRITE_PERF_ENTRIES;
    CHECK_INT(CFE_ES_GetPerfLogDumpRemaining(), @{40|50}@);
    DUMPING.CurrentState = CFE_ES_PerfDumpState_@{CLEANUP|CLOSE_FILE}@;
    CHECK_INT(CFE_ES_GetPerfLogDumpRemaining(), 0);
}

TEST(CFE_ES_SetPerfFilterMaskCmd__sets_one_word)
{
    CFE_ES_SetPerfFilterMaskCmd_t cmd = { .Payload = { .FilterMaskNum = @{2|0}@, .FilterMask = @{0x12345678|0xF0}@ } };
    core_app("UNIT");
    all_events();
    memset(META.FilterMask, 0, sizeof META.FilterMask);
    CHECK_DONE(CFE_ES_SetPerfFilterMaskCmd(&cmd), CFE_ES_PERF_FILTMSKCMD_EID, "num @{2|0}@, val 0x@{12345678|000000F0}@");
    for (int i = 0; i < 4; i++)
        CHECK_INT(META.FilterMask[i], i == @{2|0}@ ? @{0x12345678|0xF0}@ : 0);
    cmd.Payload.FilterMaskNum = @{4|400}@;
    CHECK_REFUSED(CFE_ES_SetPerfFilterMaskCmd(&cmd), CFE_ES_PERF_FILTMSKERR_EID, "Index(@{4|400}@)out of range(4)");
}

TEST(CFE_ES_SetPerfTriggerMaskCmd__sets_one_word)
{
    CFE_ES_SetPerfTriggerMaskCmd_t cmd = { .Payload = { .TriggerMaskNum = @{3|1}@, .TriggerMask = @{0x12345678|0xF0}@ } };
    core_app("UNIT");
    all_events();
    memset(META.TriggerMask, 0, sizeof META.TriggerMask);
    CHECK_DONE(CFE_ES_SetPerfTriggerMaskCmd(&cmd), CFE_ES_PERF_TRIGMSKCMD_EID, "num @{3|1}@, val 0x@{12345678|000000F0}@");
    for (int i = 0; i < 4; i++)
        CHECK_INT(META.TriggerMask[i], i == @{3|1}@ ? @{0x12345678|0xF0}@ : 0);
    cmd.Payload.TriggerMaskNum = @{4|400}@;
    CHECK_REFUSED(CFE_ES_SetPerfTriggerMaskCmd(&cmd), CFE_ES_PERF_TRIGMSKERR_EID, "Index(@{4|400}@)out of range(4)");
}

TEST(CFE_ES_StartPerfDataCmd__empties_the_log_and_waits_for_the_trigger)
{
    CFE_ES_StartPerfDataCmd_t cmd = { .Payload = { .TriggerMode = CFE_ES_PerfTrigger_@{CENTER|END}@ } };
    core_app("UNIT");
    all_events();
    META.State = CFE_ES_PERF_IDLE, META.TriggerCount = 5, META.DataStart = 6, META.DataEnd = 7, META.DataCount = 8, META.InvalidMarkerReported = true;
    CHECK_WAITS(CFE_ES_Global.PerfDataMutex, CHECK_DONE(CFE_ES_StartPerfDataCmd(&cmd), CFE_ES_PERF_STARTCMD_EID, "trigger mode = @{1|2}@"));
    CHECK_INT(META.State, CFE_ES_PERF_WAITING_FOR_TRIGGER);
    CHECK_INT(META.Mode, CFE_ES_PerfTrigger_@{CENTER|END}@);
    CHECK(META.TriggerCount == 0 && META.DataStart == 0 && META.DataEnd == 0 && META.DataCount == 0 && !META.InvalidMarkerReported);
    META.DataCount = 9, META.State = CFE_ES_PERF_IDLE;
    cmd.Payload.TriggerMode = @{3|99}@;
    CHECK_REFUSED(CFE_ES_StartPerfDataCmd(&cmd), CFE_ES_PERF_STARTCMD_TRIG_ERR_EID, "trigger mode (@{3|99}@) out of range (0 to 2)");
    cmd.Payload.TriggerMode = 0;
    DUMPING.@{Current|Pending}@State = CFE_ES_PerfDumpState_INIT;
    CHECK_REFUSED(CFE_ES_StartPerfDataCmd(&cmd), CFE_ES_PERF_STARTCMD_ERR_EID, "write in progress");
    CHECK_INT(META.DataCount, 9);
    CHECK_INT(META.State, CFE_ES_PERF_IDLE);
}

TEST(CFE_ES_StopPerfDataCmd__has_the_log_written)
{
    CFE_ES_StopPerfDataCmd_t cmd = { .Payload = { .DataFileName = "/cf/@{perf|p2}@.dat" } };
    core_app("UNIT");
    all_events();
    CHECK_INT(OS_BinSemCreate(&CFE_ES_Global.BackgroundTask.WorkSem, "BG", 0, 0), OS_SUCCESS);
    META.State = CFE_ES_PERF_TRIGGERED, META.DataCount = @{321|54}@;
    CHECK_DONE(CFE_ES_StopPerfDataCmd(&cmd), CFE_ES_PERF_STOPCMD_EID, "will write @{321|54}@ entries.20mS dly every 50 entries");
    CHECK_INT(META.State, CFE_ES_PERF_IDLE);
    CHECK_INT(DUMPING.PendingState, CFE_ES_PerfDumpState_INIT);
    CHECK_STR(DUMPING.DataFileName, "/cf/@{perf|p2}@.dat");
    CHECK_INT(OS_BinSemTimedWait(CFE_ES_Global.BackgroundTask.WorkSem, 100), OS_SUCCESS); /* the background task was told */
    CHECK_REFUSED(CFE_ES_StopPerfDataCmd(&cmd), CFE_ES_PERF_STOPCMD_ERR2_EID, "write in progress");
    DUMPING.PendingState = CFE_ES_PerfDumpState_IDLE;
    strcpy(cmd.Payload.DataFileName, "/cf/");
    CHECK_REFUSED(CFE_ES_StopPerfDataCmd(&cmd), CFE_ES_PERF_LOG_ERR_EID, "Error parsing filename");
    CHECK_INT(DUMPING.PendingState, CFE_ES_PerfDumpState_IDLE);
}
