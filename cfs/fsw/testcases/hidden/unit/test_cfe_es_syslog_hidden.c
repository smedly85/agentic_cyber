#include "cfe/modules/es/fsw/src/cfe_es_syslog.c"
#include "core.h"

TEST(CFE_ES_SysLogWrite_Unsync__logs_and_prints_a_line)
{
    capture();
    es_up();
    CHECK_INT(CFE_ES_SysLogWrite_Unsync("size %u of %s\n\n", 900u, "y"), CFE_SUCCESS);
    CHECK_HAS(syslog_text(), " size 900 of y\n");
    CHECK_LACKS(syslog_text(), "\n\n"); /* one newline per entry, whatever the text ends with */
    CHECK_HAS(captured_with("size 900"), "size 900 of y\n");
}

TEST(CFE_ES_SysLogWrite_Unsync__cuts_a_long_line)
{
    char text[CFE_ES_MAX_SYSLOG_MSG_SIZE + 10];
    es_up();
    memset(text, 'w', sizeof text);
    text[sizeof text - 1] = 0;
    size_t before = CFE_ES_Global.ResetDataPtr->SystemLogEndIdx;
    CHECK_INT(CFE_ES_SysLogWrite_Unsync("%s", text), CFE_SUCCESS);
    CHECK_INT(CFE_ES_Global.ResetDataPtr->SystemLogEndIdx - before, CFE_ES_MAX_SYSLOG_MSG_SIZE - 1);
    CHECK_HAS(syslog_text() + before, "www\n");
}

TEST(CFE_ES_SysLogWrite_Unsync__overwrite_mode_starts_again_when_full)
{
    char last[32];
    es_up();
    CFE_ES_Global.ResetDataPtr->SystemLogMode = CFE_ES_LogMode_OVERWRITE;
    for (int i = 0; i < 350; i++)
        CHECK_INT(CFE_ES_SysLogWrite_Unsync("entry number %d", i), CFE_SUCCESS);
    snprintf(last, sizeof last, "entry number %d\n", 349);
    CHECK_HAS(syslog_text(), last);
    CHECK_LACKS(syslog_text(), "entry number 0\n");
    CHECK(CFE_ES_Global.ResetDataPtr->SystemLogEndIdx <= CFE_PLATFORM_ES_SYSTEM_LOG_SIZE);
}

static CFE_ES_ResetData_t *log_at(uint32 mode, size_t write, size_t end)
{
    es_up();
    CFE_ES_ResetData_t *data = CFE_ES_Global.ResetDataPtr;
    memset(data->SystemLog, '.', sizeof data->SystemLog);
    data->SystemLogMode = mode, data->SystemLogWriteIdx = write, data->SystemLogEndIdx = end, data->SystemLogEntryNum = 50;
    return data;
}

TEST(CFE_ES_SysLogAppend_Unsync__ends_each_entry_with_a_newline)
{
    CFE_ES_ResetData_t *data = log_at(CFE_ES_LogMode_DISCARD, 0, 0);
    CHECK_INT(CFE_ES_SysLogAppend_Unsync("three\n"), CFE_SUCCESS);
    CHECK_INT(CFE_ES_SysLogAppend_Unsync("two!"), CFE_SUCCESS); /* the last character makes room */
    CHECK_INT(CFE_ES_SysLogAppend_Unsync(""), CFE_SUCCESS);
    CHECK_STR(syslog_text(), "three\ntwo\n");
    CHECK_INT(data->SystemLogWriteIdx, 10);
    CHECK_INT(data->SystemLogEntryNum, 52);
}

TEST(CFE_ES_SysLogAppend_Unsync__limits_one_entry_to_half_the_log)
{
    char                text[2000];
    CFE_ES_ResetData_t *data = log_at(CFE_ES_LogMode_OVERWRITE, 0, 0);
    memset(text, 'x', sizeof text);
    text[1537] = 0;
    CHECK_INT(CFE_ES_SysLogAppend_Unsync(text), CFE_ES_ERR_SYS_LOG_TRUNCATED);
    CHECK_INT(data->SystemLogEndIdx, 1536);
    CHECK_INT(data->SystemLog[1535], '\n');
    text[1536] = 0;
    CHECK_INT(CFE_ES_SysLogAppend_Unsync(text), CFE_SUCCESS);
}

TEST(CFE_ES_SysLogAppend_Unsync__in_discard_mode_stops_when_full)
{
    char                text[101];
    CFE_ES_ResetData_t *data = log_at(CFE_ES_LogMode_DISCARD, 3072 - 40, 3072 - 40);
    memset(text, 'y', sizeof text);
    text[100] = 0;
    CHECK_INT(CFE_ES_SysLogAppend_Unsync(text), CFE_ES_ERR_SYS_LOG_TRUNCATED); /* what fits */
    CHECK_INT(data->SystemLogEndIdx, 3072);
    CHECK_INT(data->SystemLog[3071], '\n');
    CHECK_INT(CFE_ES_SysLogAppend_Unsync("again"), CFE_ES_ERR_SYS_LOG_FULL);
    data->SystemLogWriteIdx = data->SystemLogEndIdx = 3072 - 20; /* not enough for even a time stamp */
    CHECK_INT(CFE_ES_SysLogAppend_Unsync(text), CFE_ES_ERR_SYS_LOG_FULL);
    CHECK_INT(data->SystemLogEndIdx, 3072 - 20);
}

TEST(CFE_ES_SysLogAppend_Unsync__in_overwrite_mode_goes_back_to_the_start)
{
    CFE_ES_ResetData_t *data = log_at(CFE_ES_LogMode_OVERWRITE, 3072 - 4, 3072);
    CHECK_INT(CFE_ES_SysLogAppend_Unsync("newer!\n"), CFE_SUCCESS);
    CHECK_INT(data->SystemLogWriteIdx, 7);
    CHECK_INT(data->SystemLogEndIdx, 3072 - 4); /* old entries up to where writing stopped */
    CHECK(memcmp(data->SystemLog, "newer!\n.", 8) == 0);
}

static char *print(char *to, size_t size, const char *format, ...)
{
    va_list args;
    memset(to, '#', 100);
    va_start(args, format);
    CFE_ES_SysLog_vsnprintf(to, size, format, args);
    va_end(args);
    return to;
}

TEST(CFE_ES_SysLog_vsnprintf__puts_the_time_before_the_text)
{
    char     text[100];
    unsigned year, day, h, m;
    double   s;
    es_up();
    CHECK_HAS(print(text, sizeof text, "v:%d \n\n", 34), " v:34\n");
    CHECK_INT(sscanf(text, "%4u-%3u-%2u:%2u:%8lf ", &year, &day, &h, &m, &s), 5);
    CHECK(year >= 1980 && day >= 1 && day <= 366 && h < 24 && m < 60 && s < 60);
}

TEST(CFE_ES_SysLog_vsnprintf__keeps_within_the_buffer)
{
    char text[100];
    es_up();
    print(text, 36, "%s", "a text that is far longer than the room there is for it");
    CHECK_INT(strlen(text), 35);
    CHECK_INT(text[34], '\n');
    CHECK_INT(text[36], '#');
    CHECK_STR(print(text, 1, "small"), ""); /* no room for the time */
    CHECK_INT(print(text, 0, "none")[0], '#');
}

TEST(CFE_ES_SysLogClear_Unsync__empties_the_log)
{
    CFE_ES_ResetData_t *data = log_at(CFE_ES_LogMode_OVERWRITE, 7, 200);
    CFE_ES_SysLogClear_Unsync();
    CHECK_STR(syslog_text(), "");
    CHECK_INT(data->SystemLogWriteIdx, 0);
    CHECK_INT(data->SystemLogEntryNum, 0);
    CHECK_INT(data->SystemLogMode, CFE_ES_LogMode_OVERWRITE);
    CFE_ES_SysLogAppend_Unsync("new\n");
    CHECK_STR(syslog_text(), "new\n");
}

TEST(CFE_ES_SysLogSetMode__knows_two_modes)
{
    es_up();
    CHECK_INT(CFE_ES_SysLogSetMode(CFE_ES_LogMode_OVERWRITE), CFE_SUCCESS);
    CHECK_INT(CFE_ES_Global.ResetDataPtr->SystemLogMode, CFE_ES_LogMode_OVERWRITE);
    CHECK_INT(CFE_ES_SysLogSetMode(CFE_ES_LogMode_DISCARD), CFE_SUCCESS);
    CHECK_INT(CFE_ES_Global.ResetDataPtr->SystemLogMode, CFE_ES_LogMode_DISCARD);
    CHECK_INT(CFE_ES_SysLogSetMode(77), CFE_ES_BAD_ARGUMENT);
    CHECK_INT(CFE_ES_Global.ResetDataPtr->SystemLogMode, CFE_ES_LogMode_DISCARD);
}

TEST(CFE_ES_SysLogReadStart_Unsync__starts_at_the_oldest_whole_line)
{
    CFE_ES_SysLogReadBuffer_t r;
    CFE_ES_ResetData_t       *data = log_at(CFE_ES_LogMode_OVERWRITE, 50, 200);
    memset(&r, 0xFF, sizeof r);
    data->SystemLog[89] = data->SystemLog[99] = '\n'; /* the write position is inside a line that was partly overwritten */
    CFE_ES_SysLogReadStart_Unsync(&r);
    CHECK_INT(r.LastOffset, 90);
    CHECK_INT(r.SizeLeft, 160);
    CHECK_INT(r.EndIdx, 200);
    CHECK_INT(r.BlockSize, 0);
    data->SystemLogWriteIdx = 200; /* not wrapped: all of it */
    CFE_ES_SysLogReadStart_Unsync(&r);
    CHECK_INT(r.SizeLeft, 200);
    data->SystemLogWriteIdx = data->SystemLogEndIdx = 0;
    CFE_ES_SysLogReadStart_Unsync(&r);
    CHECK_INT(r.SizeLeft, 0);
}

TEST(CFE_ES_SysLogReadData__reads_on_from_the_end_to_the_start)
{
    CFE_ES_SysLogReadBuffer_t r;
    CFE_ES_ResetData_t       *data = log_at(CFE_ES_LogMode_OVERWRITE, 0, 0);
    size_t                    n    = sizeof r.Data, left = n + 77;
    for (size_t i = 0; i < sizeof data->SystemLog; i++)
        data->SystemLog[i] = 'a' + i % 23;
    r = (CFE_ES_SysLogReadBuffer_t) { .SizeLeft = left, .EndIdx = left + 40, .LastOffset = left - 20 };
    for (size_t at = r.LastOffset, end = left + 40; left > 0;)
    {
        CFE_ES_SysLogReadData(&r);
        CHECK_INT(r.BlockSize, left < n ? left : n);
        for (size_t i = 0; i < r.BlockSize; i++, at = (at + 1) % end)
            CHECK_INT(r.Data[i], 'a' + at % 23);
        left -= r.BlockSize;
        CHECK_INT(r.SizeLeft, left);
    }
    CFE_ES_SysLogReadData(&r);
    CHECK_INT(r.BlockSize, 0);
}

static size_t file_text(const char *path, char *to, size_t size)
{
    int fd = open(path, O_RDONLY);
    CHECK(fd >= 0);
    ssize_t n = read(fd, to, size);
    close(fd);
    return n;
}

TEST(CFE_ES_SysLogDump__writes_the_log_oldest_first)
{
    static char got[4096];
    core_app("UNIT");
    all_events();
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
    CFE_ES_ResetData_t *data = CFE_ES_Global.ResetDataPtr;
    memset(data->SystemLog, '.', sizeof data->SystemLog);
    memcpy(data->SystemLog, "latest\nold\nolder line\n", 22);
    data->SystemLogWriteIdx = 7, data->SystemLogEndIdx = 22;
    CHECK_WAITS(CFE_ES_Global.SharedDataMutex, CHECK_INT(CFE_ES_SysLogDump("/cf/s2.log"), CFE_SUCCESS));
    CHECK_INT(file_text("cf/s2.log", got, sizeof got), 64 + 11 + 7);
    CHECK_INT(memcmp(got, "cFE1", 4), 0);
    CHECK_INT(((CFE_FS_Header_t *)got)->SubType, __builtin_bswap32(CFE_FS_SubType_ES_SYSLOG));
    CHECK_INT(memcmp(got + 64, "older line\nlatest\n", 18), 0); /* the line at the write position is left out */
    CHECK_HAS(event(CFE_ES_SYSLOG2_EID), "/cf/s2.log written:Size=82");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
}

TEST(CFE_ES_SysLogDump__reports_a_file_it_cannot_write)
{
    core_app("UNIT");
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
    CFE_ES_WriteToSysLog("a line\n");
    CHECK_INT(CFE_ES_SysLogDump("/x/sys.log"), CFE_ES_FILE_IO_ERR);
    CHECK_HAS(event(CFE_ES_SYSLOG2_ERR_EID), "Error creating file /x/sys.log");
    file_limit(1);
    int32 status = CFE_ES_SysLogDump("/cf/sys.log");
    file_limit(0);
    CHECK_INT(status, CFE_ES_FILE_IO_ERR);
    CHECK_HAS(event(CFE_ES_FILEWRITE_ERR_EID), "/cf/sys.log");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
}
