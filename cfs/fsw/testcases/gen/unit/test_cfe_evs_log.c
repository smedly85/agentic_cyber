#include "cfe/modules/evs/fsw/src/cfe_evs_log.c"
#include "core.h"

TEST(EVS_ClearLog__empties_the_log_but_keeps_its_mode)
{
    static CFE_EVS_Log_t log;
    es_up();
    CHECK_INT(OS_MutSemCreate(&CFE_EVS_Global.EVS_SharedDataMutexID, "E", 0), OS_SUCCESS);
    memset(&log, 0xFF, sizeof log);
    log.LogMode = CFE_EVS_LogMode_@{DISCARD|OVERWRITE}@;
    CFE_EVS_Global.EVS_LogPtr = &log;
    EVS_ClearLog();
    CHECK_INT(log.Next, 0);
    CHECK_INT(log.LogCount, 0);
    CHECK_INT(log.LogFullFlag, false);
    CHECK_INT(log.LogOverflowCounter, 0);
    CHECK_ZERO(log.LogEntry);
    CHECK_INT(log.LogMode, CFE_EVS_LogMode_@{DISCARD|OVERWRITE}@);
    CHECK_INT(OS_MutSemGive(CFE_EVS_Global.EVS_SharedDataMutexID), OS_SEM_FAILURE); /* not left locked */
}

TEST(EVS_ClearLog__waits_for_the_logs_lock)
{
    static CFE_EVS_Log_t log;
    es_up();
    CHECK_INT(OS_MutSemCreate(&CFE_EVS_Global.EVS_SharedDataMutexID, "E", 0), OS_SUCCESS);
    CFE_EVS_Global.EVS_LogPtr = &log, log.LogCount = @{4|5}@;
    CHECK_WAITS(CFE_EVS_Global.EVS_SharedDataMutexID, EVS_ClearLog());
    CHECK_INT(log.LogCount, 0);
}

static CFE_EVS_Log_t          the_log;
static CFE_EVS_LongEventTlm_t entry;
static CFE_EVS_Log_t *with(int count, int mode)
{
    es_up();
    CHECK_INT(OS_MutSemCreate(&CFE_EVS_Global.EVS_SharedDataMutexID, "E", 0), OS_SUCCESS);
    CFE_EVS_Global.EVS_LogPtr = &the_log;
    the_log.LogMode           = mode;
    for (int i = 0; i < count; i++)
        entry.Payload.PacketID.EventID = i, EVS_AddLog(&entry);
    return &the_log;
}

TEST(EVS_AddLog__appends_an_entry)
{
    CFE_EVS_Log_t *log = with(@{3|7}@, CFE_EVS_LogMode_@{DISCARD|OVERWRITE}@);
    entry.Payload.PacketID.EventID = @{99|88}@;
    strcpy(entry.Payload.Message, "@{one|two}@");
    CHECK_WAITS(CFE_EVS_Global.EVS_SharedDataMutexID, EVS_AddLog(&entry));
    CHECK_INT(log->LogCount, @{4|8}@);
    CHECK_INT(log->Next, @{4|8}@);
    CHECK_INT(memcmp(&log->LogEntry[@{3|7}@], &entry, sizeof entry), 0);
    CHECK_INT(log->LogEntry[1].Payload.PacketID.EventID, 1);
    CHECK_INT(log->LogFullFlag, false);
    CHECK_INT(log->LogOverflowCounter, 0);
}

TEST(EVS_AddLog__knows_when_the_log_is_full)
{
    CFE_EVS_Log_t *log = with(19, CFE_EVS_LogMode_DISCARD); /* of 20 */
    CHECK_INT(log->LogFullFlag, false);
    EVS_AddLog(&entry);
    CHECK_INT(log->LogFullFlag, true);
    CHECK_INT(log->LogCount, 20);
    CHECK_INT(log->Next, 0);
    CHECK_INT(log->LogOverflowCounter, 0);
}

TEST(EVS_AddLog__a_full_log_drops_the_new_or_the_oldest)
{
    CFE_EVS_Log_t *log = with(20 + @{3|5}@, CFE_EVS_LogMode_DISCARD);
    CHECK_INT(log->LogOverflowCounter, @{3|5}@);
    CHECK_INT(log->LogEntry[0].Payload.PacketID.EventID, 0);
    CHECK_INT(log->LogEntry[19].Payload.PacketID.EventID, 19);
    log->LogMode                   = CFE_EVS_LogMode_OVERWRITE;
    entry.Payload.PacketID.EventID = @{77|66}@;
    EVS_AddLog(&entry);
    CHECK_INT(log->LogEntry[0].Payload.PacketID.EventID, @{77|66}@);
    CHECK_INT(log->LogEntry[1].Payload.PacketID.EventID, 1);
    CHECK_INT(log->Next, 1);
    CHECK_INT(log->LogCount, 20);
    CHECK_INT(log->LogOverflowCounter, @{4|6}@);
}

static void ready(void)
{
    core_app("CFE_EVS");
    CHECK_INT(CFE_EVS_TaskInit(), CFE_SUCCESS);
    all_events();
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
}

TEST(CFE_EVS_SetLogModeCmd__sets_the_mode)
{
    static CFE_EVS_SetLogModeCmd_t cmd;
    ready();
    for (int i = 0; i < 2; i++)
    {
        cmd.Payload.LogMode = i ? CFE_EVS_LogMode_@{OVERWRITE|DISCARD}@ : CFE_EVS_LogMode_@{DISCARD|OVERWRITE}@;
        CHECK_WAITS(CFE_EVS_Global.EVS_SharedDataMutexID, CHECK_INT(CFE_EVS_SetLogModeCmd(&cmd), CFE_SUCCESS));
        CHECK_INT(CFE_EVS_Global.EVS_LogPtr->LogMode, cmd.Payload.LogMode);
        CHECK_HAS(event(CFE_EVS_LOGMODE_EID), i ? "Log Mode = @{0|1}@" : "Log Mode = @{1|0}@");
    }
    cmd.Payload.LogMode = @{2|255}@;
    CHECK_INT(CFE_EVS_SetLogModeCmd(&cmd), CFE_EVS_INVALID_PARAMETER);
    CHECK_HAS(event(CFE_EVS_ERR_LOGMODE_EID), "Log Mode = @{2|255}@");
    CHECK_INT(CFE_EVS_Global.EVS_LogPtr->LogMode, CFE_EVS_LogMode_@{OVERWRITE|DISCARD}@);
}

static CFE_EVS_LongEventTlm_t entries[30];
static size_t                 log_file(const char *path)
{
    CFE_FS_Header_t header;
    int             fd = open(path, O_RDONLY);
    CHECK(fd >= 0);
    CHECK_INT(read(fd, &header, sizeof header), sizeof header);
    CHECK_INT(header.SubType, __builtin_bswap32(CFE_FS_SubType_EVS_EVENTLOG));
    ssize_t n = read(fd, entries, sizeof entries);
    close(fd);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
    CHECK_INT(n % sizeof *entries, 0);
    return n / sizeof *entries;
}

TEST(CFE_EVS_WriteLogDataFileCmd__writes_the_oldest_event_first)
{
    static CFE_EVS_WriteLogDataFileCmd_t cmd = { .Payload.LogFilename = "/cf/@{evs|e2}@.log" };
    ready();
    CFE_EVS_Global.EVS_LogPtr->LogMode = CFE_EVS_LogMode_OVERWRITE;
    EVS_ClearLog();
    for (int i = 0; i < @{3|5}@; i++)
        CFE_EVS_SendEvent(i, CFE_EVS_EventType_INFORMATION, "event");
    CHECK_WAITS(CFE_EVS_Global.EVS_SharedDataMutexID, CHECK_INT(CFE_EVS_WriteLogDataFileCmd(&cmd), CFE_SUCCESS));
    CHECK_HAS(event(CFE_EVS_WRLOG_EID), "event log entries written to /cf/@{evs|e2}@.log");
    CHECK_INT(log_file("cf/@{evs|e2}@.log"), @{3|5}@);
    CHECK_INT(entries[0].Payload.PacketID.EventID, 0);
    CHECK_STR(entries[1].Payload.Message, "event");
    EVS_ClearLog();
    for (int i = 0; i < 20 + @{3|5}@; i++)
        CFE_EVS_SendEvent(i, CFE_EVS_EventType_INFORMATION, "event");
    CHECK_INT(CFE_EVS_WriteLogDataFileCmd(&cmd), CFE_SUCCESS);
    CHECK_INT(log_file("cf/@{evs|e2}@.log"), 20);
    for (int i = 0; i < 20; i++)
        CHECK_INT(entries[i].Payload.PacketID.EventID, i + @{3|5}@);
}

TEST(CFE_EVS_WriteLogDataFileCmd__reports_a_file_it_cannot_write)
{
    static CFE_EVS_WriteLogDataFileCmd_t cmd;
    ready();
    CHECK_INT(CFE_EVS_WriteLogDataFileCmd(&cmd), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    CHECK_HAS(event(CFE_EVS_ERR_CRLOGFILE_EID), "filename = /ram/cfe_evs.log"); /* the configured one */
    strcpy(cmd.Payload.LogFilename, "/cf/");
    CHECK_INT(CFE_EVS_WriteLogDataFileCmd(&cmd), CFE_FS_INVALID_PATH);
    CHECK_HAS(event(CFE_EVS_ERR_CRLOGFILE_EID), "CFE_FS_ParseInputFileNameEx() = 0x");
    strcpy(cmd.Payload.LogFilename, "/cf/e.log");
    file_limit(@{20|63}@);
    int32 header = CFE_EVS_WriteLogDataFileCmd(&cmd);
    file_limit(64 + @{1|100}@);
    int32 body = CFE_EVS_WriteLogDataFileCmd(&cmd);
    file_limit(0);
    CHECK_INT(header, CFE_EVS_FILE_WRITE_ERROR);
    CHECK_INT(body, CFE_EVS_FILE_WRITE_ERROR);
    CHECK_HAS(event(CFE_EVS_WRITE_HEADER_ERR_EID), "filename = /cf/e.log");
    CHECK_HAS(event(CFE_EVS_ERR_WRLOGFILE_EID), "filename = /cf/e.log");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
}
