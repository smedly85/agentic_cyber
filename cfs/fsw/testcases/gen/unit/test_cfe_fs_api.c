#include "cfe/modules/fs/fsw/src/cfe_fs_api.c"
#include "core.h"

TEST(CFE_FS_GetDefaultExtension__depends_on_the_category)
{
    CHECK_STR(CFE_FS_GetDefaultExtension(CFE_FS_FileCategory_SCRIPT), ".scr");
    CHECK_STR(CFE_FS_GetDefaultExtension(CFE_FS_FileCategory_DYNAMIC_MODULE), ".so");
    CHECK_STR(CFE_FS_GetDefaultExtension(CFE_FS_FileCategory_TEMP), ".tmp");
    CHECK_STR(CFE_FS_GetDefaultExtension(CFE_FS_FileCategory_TEXT_LOG), ".log");
    CHECK(CFE_FS_GetDefaultExtension(@{CFE_FS_FileCategory_UNKNOWN|CFE_FS_FileCategory_BINARY_DATA_DUMP}@) == NULL);
    CHECK(CFE_FS_GetDefaultExtension(@{99|CFE_FS_FileCategory_MAX}@) == NULL);
}
TEST(CFE_FS_GetDefaultMountPoint__depends_on_the_category)
{
    CHECK_STR(CFE_FS_GetDefaultMountPoint(CFE_FS_FileCategory_SCRIPT), "/cf");
    CHECK_STR(CFE_FS_GetDefaultMountPoint(CFE_FS_FileCategory_DYNAMIC_MODULE), "/cf");
    CHECK_STR(CFE_FS_GetDefaultMountPoint(CFE_FS_FileCategory_TEMP), "/ram");
    CHECK_STR(CFE_FS_GetDefaultMountPoint(CFE_FS_FileCategory_BINARY_DATA_DUMP), "/ram");
    CHECK_STR(CFE_FS_GetDefaultMountPoint(CFE_FS_FileCategory_TEXT_LOG), "/ram");
    CHECK(CFE_FS_GetDefaultMountPoint(@{CFE_FS_FileCategory_UNKNOWN|99}@) == NULL);
}

static void name(const char *input, CFE_FS_FileCategory_t category, const char *expected)
{
    char got[64];
    CHECK_INT(CFE_FS_ParseInputFileName(got, input, sizeof got, category), CFE_SUCCESS);
    CHECK_STR(got, expected);
}
TEST(CFE_FS_ParseInputFileName__completes_the_name_for_its_category)
{
    name("@{app|lib}@", CFE_FS_FileCategory_DYNAMIC_MODULE, "/cf/@{app|lib}@.so");
    name("@{start|boot}@", CFE_FS_FileCategory_SCRIPT, "/cf/@{start|boot}@.scr");
    name("/@{x|y}@/start", CFE_FS_FileCategory_TEXT_LOG, "/@{x|y}@/start.log");
    name("@{a.b|c.d}@", CFE_FS_FileCategory_TEMP, "/ram/@{a.b|c.d}@");
}
TEST(CFE_FS_ParseInputFileName__refuses_a_missing_or_long_name)
{
    char got[@{10|12}@];
    CHECK_INT(CFE_FS_ParseInputFileName(got, "@{abcdef|abcdefgh}@", sizeof got, CFE_FS_FileCategory_SCRIPT), CFE_FS_FNAME_TOO_LONG);
    CHECK_INT(CFE_FS_ParseInputFileName(got, "", sizeof got, CFE_FS_FileCategory_SCRIPT), CFE_FS_INVALID_PATH);
    CHECK_INT(CFE_FS_ParseInputFileName(got, NULL, sizeof got, CFE_FS_FileCategory_SCRIPT), CFE_FS_INVALID_PATH);
    CHECK_INT(CFE_FS_ParseInputFileName(NULL, "a", 10, CFE_FS_FileCategory_SCRIPT), CFE_FS_BAD_ARGUMENT);
    CHECK_INT(CFE_FS_ParseInputFileName(got, "a", 0, CFE_FS_FileCategory_SCRIPT), CFE_FS_BAD_ARGUMENT);
}

static void parse(const char *input, size_t length, const char *standard, const char *path, const char *extension, const char *expected)
{
    char got[40];
    CHECK_INT(CFE_FS_ParseInputFileNameEx(got, input, sizeof got, length, standard, path, extension), CFE_SUCCESS);
    CHECK_STR(got, expected);
}
TEST(CFE_FS_ParseInputFileNameEx__fills_in_what_is_missing)
{
    parse("@{one|two}@", 3, "std", "/p", ".e", "/p/@{one|two}@.e");
    parse("@{oneMORE|twoMORE}@", 3, "std", "/p", ".e", "/p/@{one|two}@.e"); /* only LENGTH characters count */
    parse("/@{d|dir}@/oneMORE", @{6|8}@, "std", "/p", ".e", "/@{d|dir}@/one.e");
    parse("/d/a.@{bin|dat}@MORE", 8, "std", "/p", ".e", "/d/a.@{bin|dat}@");
    parse("", 3, "std", "/@{p|q}@", ".e", "/@{p|q}@/std.e");
    parse("@{one|two}@", 0, "@{std|dflt}@", "/p", ".e", "/p/@{std|dflt}@.e");
    parse("@{ab\0cd|x\0yzw}@", 5, "std", "/p", ".e", "/p/@{ab|x}@.e"); /* the buffer may be longer than its text */
    parse(NULL, 9, "/d/std.x", "/p", ".@{e|f}@", "/d/std.x");
    parse("@{one|two}@", 3, NULL, NULL, NULL, "/@{one|two}@");
    parse("a.@{b|c}@", 3, NULL, "/p/q", "@{e|f}@", "/p/q/a.@{b|c}@");
    parse("a", 1, NULL, "/p", "@{e|f}@", "/p/a.@{e|f}@"); /* the dot is optional */
}
TEST(CFE_FS_ParseInputFileNameEx__joins_repeated_separators)
{
    parse("//@{x|y}@///z..w", 10, NULL, "/p", ".e", "/@{x|y}@/z.w");
    parse("f", 1, NULL, "/@{p|q}@//", "..e", "/@{p|q}@/f.e");
}
TEST(CFE_FS_ParseInputFileNameEx__refuses_what_does_not_fit)
{
    char got[8];
    CHECK_INT(CFE_FS_ParseInputFileNameEx(got, "/a/@{b.cc|bb.c}@", sizeof got, 7, NULL, NULL, NULL), CFE_SUCCESS); /* exactly full */
    CHECK_INT(CFE_FS_ParseInputFileNameEx(got, "/a/@{b.ccc|bb.cc}@", sizeof got, 8, NULL, NULL, NULL), CFE_FS_FNAME_TOO_LONG);
    CHECK_INT(strlen(got), 7);
    CHECK_INT(CFE_FS_ParseInputFileNameEx(got, "/@{dir|d}@/", sizeof got, 5, NULL, NULL, ".e"), CFE_FS_INVALID_PATH);
}

static struct { int event; int32 status; uint32 record; size_t block, position; int calls; } seen;
static char   chunk[3000];
static size_t chunk_size = @{100|700}@;
static uint32 chunks     = @{3|5}@;
static bool get_data(void *meta, uint32 record, void **buffer, size_t *size)
{
    (void)meta;
    memset(chunk, 'a' + record, sizeof chunk);
    *buffer = chunk;
    *size   = record < chunks ? chunk_size : 0;
    return record + 1 >= chunks;
}
static void on_event(void *meta, CFE_FS_FileWriteEvent_t event_, int32 status, uint32 record, size_t block, size_t position)
{
    (void)meta;
    seen.event = event_, seen.status = status, seen.record = record, seen.block = block, seen.position = position;
    seen.calls++;
}
static CFE_FS_FileWriteMetaData_t meta = { .FileSubType = @{77|88}@, .Description = "@{log|dump}@", .GetData = get_data, .OnEvent = on_event };
static void request(const char *file)
{
    core_app("UNIT");
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
    CHECK(!CFE_FS_RunBackgroundFileDump(@{0|9999}@, NULL)); /* nothing asked */
    strcpy(meta.FileName, file);
    CHECK_INT(CFE_FS_BackgroundFileDumpRequest(&meta), CFE_SUCCESS);
    CFE_FS_Global.FileDump.Current.Credit = 0;
}
#define DONE() CHECK(!meta.IsPending && CFE_FS_Global.FileDump.CompleteCount == 1 && objects(OS_OBJECT_TYPE_OS_STREAM) == 0)

TEST(CFE_FS_RunBackgroundFileDump__writes_the_header_and_every_record)
{
    CFE_FS_Header_t h;
    char            got[4000];
    request("/cf/f.dat");
    CHECK(!CFE_FS_RunBackgroundFileDump(1000, NULL)); /* finished */
    int fd = open("cf/f.dat", O_RDONLY);
    CHECK_INT(read(fd, &h, sizeof h), sizeof h);
    CHECK_INT(__builtin_bswap32(h.SubType), @{77|88}@);
    CHECK_STR(h.Description, "@{log|dump}@");
    CHECK_INT(read(fd, got, sizeof got), chunks * chunk_size);
    for (int i = 0; i < chunks * chunk_size; i++)
        CHECK_INT(got[i], 'a' + i / chunk_size);
    CHECK_INT(seen.event, CFE_FS_FileWriteEvent_COMPLETE);
    CHECK_INT(seen.record, chunks);
    CHECK_INT(seen.position, sizeof h + chunks * chunk_size);
    CHECK_INT(seen.calls, 1);
    DONE();
    CHECK(!CFE_FS_RunBackgroundFileDump(1000, NULL));
    CHECK_INT(seen.calls, 1);
}
TEST(CFE_FS_RunBackgroundFileDump__writes_ten_thousand_bytes_a_second)
{
    struct stat s;
    chunk_size = @{2000|2500}@, chunks = 20;
    request("/cf/f.dat");
    CHECK(CFE_FS_RunBackgroundFileDump(5000, NULL)); /* saves up no more than one second's worth */
    CHECK(stat("cf/f.dat", &s) == 0 && s.st_size >= 10000 && s.st_size < 10000 + chunk_size);
    long before = s.st_size;
    CHECK(CFE_FS_RunBackgroundFileDump(@{500|400}@, NULL));
    CHECK(stat("cf/f.dat", &s) == 0 && s.st_size - before > @{5000|4000}@ - 2 * (long)chunk_size && s.st_size - before < @{5000|4000}@ + 2 * chunk_size);
    CHECK_INT(seen.calls, 0);
    CHECK(meta.IsPending);
    int n = 0;
    while (CFE_FS_RunBackgroundFileDump(1000, NULL))
        CHECK(++n < 10);
    CHECK_INT(seen.position, sizeof(CFE_FS_Header_t) + 20 * chunk_size);
    DONE();
}
TEST(CFE_FS_RunBackgroundFileDump__reports_a_file_it_cannot_make)
{
    request("/cf/@{no|none}@/f.dat");
    CFE_FS_RunBackgroundFileDump(1000, NULL);
    CHECK_INT(seen.event, CFE_FS_FileWriteEvent_CREATE_ERROR);
    CHECK(seen.status < 0);
    CHECK_INT(seen.calls, 1);
    DONE();
}
static void with_room_for(size_t bytes)
{
    struct rlimit limit = { bytes, RLIM_INFINITY };
    request("/cf/f.dat");
    signal(SIGXFSZ, SIG_IGN);
    CHECK_INT(setrlimit(RLIMIT_FSIZE, &limit), 0);
    CFE_FS_RunBackgroundFileDump(1000, NULL);
    limit.rlim_cur = RLIM_INFINITY;
    CHECK_INT(setrlimit(RLIMIT_FSIZE, &limit), 0);
    CHECK_INT(seen.calls, 1);
    DONE();
}
TEST(CFE_FS_RunBackgroundFileDump__reports_a_header_that_does_not_fit)
{
    with_room_for(@{0|20}@);
    CHECK_INT(seen.event, CFE_FS_FileWriteEvent_HEADER_WRITE_ERROR);
    CHECK_INT(seen.block, sizeof(CFE_FS_Header_t));
}
TEST(CFE_FS_RunBackgroundFileDump__reports_a_record_that_does_not_fit)
{
    with_room_for(sizeof(CFE_FS_Header_t) + chunk_size + @{0|9}@);
    CHECK_INT(seen.event, CFE_FS_FileWriteEvent_RECORD_WRITE_ERROR);
    CHECK_INT(seen.record, 1);
    CHECK_INT(seen.block, chunk_size);
    CHECK_INT(seen.position, sizeof(CFE_FS_Header_t) + chunk_size);
}

TEST_XFAIL(CFE_FS_ParseInputFileNameEx__ignores_what_follows_the_end_of_the_string, "it searches the whole buffer for separators")
{
    parse("@{name|f}@\0/old.@{x|yy}@", 12, NULL, "/@{ram|d}@", ".e", "/@{ram/name|d/f}@.e"); /* a shorter name over a longer one */
}

TEST(CFE_FS_BackgroundFileDumpIsPending__until_the_file_is_written)
{
    CHECK(!CFE_FS_BackgroundFileDumpIsPending(&meta));
    request("/cf/f.dat");
    CHECK(CFE_FS_BackgroundFileDumpIsPending(&meta));
    CFE_FS_RunBackgroundFileDump(1000, NULL);
    CHECK(!CFE_FS_BackgroundFileDumpIsPending(&meta));
    CHECK(!CFE_FS_BackgroundFileDumpIsPending(NULL));
}
TEST(CFE_FS_BackgroundFileDumpRequest__queues_up_to_three)
{
    CFE_FS_FileWriteMetaData_t more[4];
    OS_bin_sem_prop_t          p;
    core_up();
    CHECK_INT(OS_BinSemCreate(&CFE_ES_Global.BackgroundTask.WorkSem, "W", 0, 0), OS_SUCCESS);
    for (int i = 0; i < 4; i++)
        more[i] = meta, strcpy(more[i].FileName, "/cf/f");
    CHECK_WAITS(CFE_FS_Global.SharedDataMutexId, CHECK_INT(CFE_FS_BackgroundFileDumpRequest(&more[0]), CFE_SUCCESS));
    CHECK_INT(OS_BinSemGetInfo(CFE_ES_Global.BackgroundTask.WorkSem, &p), OS_SUCCESS);
    CHECK_INT(p.value, 1); /* wakes the background task */
    CHECK_INT(CFE_FS_BackgroundFileDumpRequest(&more[0]), CFE_STATUS_REQUEST_ALREADY_PENDING);
    CHECK_INT(CFE_FS_BackgroundFileDumpRequest(&more[1]), CFE_SUCCESS);
    CHECK_INT(CFE_FS_BackgroundFileDumpRequest(&more[2]), CFE_SUCCESS);
    CHECK_INT(CFE_FS_BackgroundFileDumpRequest(&more[3]), CFE_STATUS_REQUEST_ALREADY_PENDING);
    CHECK(more[2].IsPending && !more[3].IsPending);
    CHECK_INT(CFE_FS_Global.FileDump.RequestCount, 3);
    CHECK(CFE_FS_Global.FileDump.Entries[1].Meta == &more[1]);
}
TEST(CFE_FS_BackgroundFileDumpRequest__refuses_an_incomplete_request)
{
    core_up();
    strcpy(meta.FileName, "");
    CHECK_INT(CFE_FS_BackgroundFileDumpRequest(&meta), CFE_FS_INVALID_PATH);
    strcpy(meta.FileName, "/cf/f");
    meta.@{GetData|OnEvent}@ = NULL;
    CHECK_INT(CFE_FS_BackgroundFileDumpRequest(&meta), CFE_FS_BAD_ARGUMENT);
    CHECK_INT(CFE_FS_BackgroundFileDumpRequest(NULL), CFE_FS_BAD_ARGUMENT);
    CHECK_INT(CFE_FS_Global.FileDump.RequestCount, 0);
}

TEST(CFE_FS_ByteSwapUint32__reverses_the_bytes)
{
    uint32 n[2] = { 0x@{01020304|A1B2C3D4}@, 0x11223344 };
    CFE_FS_ByteSwapUint32(&n[0]);
    CHECK_INT(n[0], 0x@{04030201|D4C3B2A1}@);
    CHECK_INT(n[1], 0x11223344);
}
TEST(CFE_FS_ByteSwapCFEHeader__swaps_the_numbers_only)
{
    CFE_FS_Header_t h = { 1, 2, 3, 4, 5, 6, 7, 0x@{08|80}@, "@{abcd|wxyz}@" };
    CFE_FS_ByteSwapCFEHeader(&h);
    CHECK(h.ContentType == 1 << 24 && h.SubType == 2 << 24 && h.Length == 3 << 24 && h.SpacecraftID == 4 << 24);
    CHECK(h.ProcessorID == 5 << 24 && h.ApplicationID == 6 << 24 && h.TimeSeconds == 7 << 24 && h.TimeSubSeconds == 0x@{08|80}@000000u);
    CHECK_STR(h.Description, "@{abcd|wxyz}@");
}

TEST(CFE_FS_InitHeader__clears_all_but_the_two_fields)
{
    CFE_FS_Header_t h;
    es_up();
    memset(&h, 0xFF, sizeof h);
    CFE_FS_InitHeader(&h, "@{event log|a file}@", @{17|230}@);
    CHECK_INT(h.SubType, @{17|230}@);
    CHECK_STR(h.Description, "@{event log|a file}@");
    CHECK(h.ContentType == 0 && h.Length == 0 && h.TimeSubSeconds == 0 && h.Description[31] == 0);
    CFE_FS_InitHeader(&h, "0123456789012345678901234567890@{1|123}@", 1); /* 31 characters fit */
    CHECK_STR(h.Description, "0123456789012345678901234567890");
    CHECK_LACKS(syslog_text(), "InitHeader");
    CFE_FS_InitHeader(@{NULL, "x"|&h, NULL}@, 1);
    CHECK_HAS(syslog_text(), "CFE_FS_InitHeader: Failed invalid arguments");
}

static osal_id_t open_file(const void *data, size_t size)
{
    osal_id_t id;
    CHECK(mkdir("cf", 0700) == 0 || errno == EEXIST);
    CHECK_INT(OS_OpenCreate(&id, "/cf/h", OS_FILE_FLAG_CREATE | OS_FILE_FLAG_TRUNCATE, OS_READ_WRITE), OS_SUCCESS);
    CHECK_INT(OS_write(id, data, size), size); /* and is now at its end */
    return id;
}
TEST(CFE_FS_WriteHeader__writes_big_endian_numbers_at_the_start)
{
    CFE_FS_Header_t h;
    uint32          got[16];
    char            old[100];
    memset(old, '@{x|y}@', sizeof old);
    core_app("UNIT");
    osal_id_t id = open_file(old, sizeof old);
    CFE_FS_InitHeader(&h, "@{event log|a file}@", @{17|230}@);
    CHECK_INT(CFE_FS_WriteHeader(id, &h), 64);
    CHECK_INT(OS_lseek(id, 0, OS_SEEK_CUR), 64);
    CHECK_INT(OS_close(id), OS_SUCCESS);
    int fd = open("cf/h", O_RDONLY);
    CHECK_INT(read(fd, got, 64), 64);
    CHECK_INT(memcmp(got, "cFE1", 4), 0);
    CHECK_INT(__builtin_bswap32(got[1]), @{17|230}@);
    CHECK_INT(__builtin_bswap32(got[2]), 64);
    CHECK_INT(__builtin_bswap32(got[3]), CFE_PSP_GetSpacecraftId());
    CHECK_INT(__builtin_bswap32(got[4]), CFE_PSP_GetProcessorId());
    CHECK_INT(__builtin_bswap32(got[5]), CFE_ES_APPID_BASE + UNIT_APP);
    CHECK_STR((char *)&got[8], "@{event log|a file}@");
    CHECK_INT(read(fd, old, 1), 1);
    CHECK_INT(old[0], '@{x|y}@');
    CHECK_INT(h.Length, 64); /* the caller's copy is in the machine's order */
    CHECK_INT(h.TimeSeconds, __builtin_bswap32(got[6]));
    CHECK(CFE_TIME_GetTime().Seconds - h.TimeSeconds <= 5);
}
TEST(CFE_FS_WriteHeader__reports_what_it_cannot_do)
{
    CFE_FS_Header_t h;
    osal_id_t       id;
    core_app("UNIT");
    CHECK_INT(CFE_FS_WriteHeader(OS_OBJECT_ID_UNDEFINED, &h), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    CHECK_INT(OS_close(open_file("x", 1)), OS_SUCCESS);
    CHECK_INT(OS_OpenCreate(&id, "/cf/h", 0, OS_READ_ONLY), OS_SUCCESS);
    CHECK_INT(CFE_FS_WriteHeader(id, NULL), CFE_FS_BAD_ARGUMENT);
    CHECK_INT(CFE_FS_WriteHeader(id, &h), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
}

TEST(CFE_FS_ReadHeader__reads_from_the_start)
{
    CFE_FS_Header_t h;
    uint32          raw[17] = { 0 };
    core_app("UNIT");
    for (int i = 0; i < 8; i++)
        raw[i] = __builtin_bswap32(@{100|70000}@ + i);
    strcpy((char *)&raw[8], "@{abcd|wxyz}@");
    osal_id_t id = open_file(raw, sizeof raw);
    CHECK_INT(CFE_FS_ReadHeader(&h, id), 64);
    CHECK_INT(OS_lseek(id, 0, OS_SEEK_CUR), 64);
    CHECK_INT(h.ContentType, @{100|70000}@);
    CHECK_INT(h.SubType, @{101|70001}@);
    CHECK_INT(h.TimeSubSeconds, @{107|70007}@);
    CHECK_STR(h.Description, "@{abcd|wxyz}@");
}
TEST(CFE_FS_ReadHeader__reports_a_short_or_closed_file)
{
    CFE_FS_Header_t h;
    core_app("UNIT");
    osal_id_t id = open_file("0123456789012345678901234567890123456789012345678901234567890123", @{63|1}@);
    CHECK_INT(CFE_FS_ReadHeader(NULL, id), CFE_FS_BAD_ARGUMENT);
    CHECK_INT(CFE_FS_ReadHeader(&h, id), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    CHECK_INT(OS_close(id), OS_SUCCESS);
    CHECK_INT(CFE_FS_ReadHeader(&h, id), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
}
