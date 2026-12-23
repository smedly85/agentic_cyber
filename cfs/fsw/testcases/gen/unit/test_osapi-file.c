#include "osal/src/os/shared/src/osapi-file.c"
#include "unit.h"

TEST(OS_FileAPI_Init__empties_the_table)
{
    memset(OS_stream_table, @{0xA5|0x5C}@, sizeof OS_stream_table);
    CHECK_INT(OS_FileAPI_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_stream_table);
}

static void files_up(void)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&id, ".", "/d"), OS_SUCCESS);
}
static void host_file(const char *name, const char *text)
{
    FILE *f = fopen(name, "w");
    CHECK(f && fputs(text, f) >= 0 && fclose(f) == 0);
}

TEST(OS_OpenCreate__opens_as_asked)
{
    osal_id_t   id;
    struct stat s;
    char        text[16] = { 0 };
    files_up();
    host_file("@{old|was}@", "@{12345|abcde}@");
    CHECK_INT(OS_OpenCreate(&id, "/d/@{old|was}@", OS_FILE_FLAG_NONE, OS_READ_ONLY), OS_SUCCESS);
    CHECK_INT(OS_read(id, text, sizeof text), 5);
    CHECK_STR(text, "@{12345|abcde}@");
    CHECK(OS_write(id, "x", 1) < 0);
    CHECK_INT(OS_close(id), OS_SUCCESS);
    CHECK_INT(OS_OpenCreate(&id, "/d/@{old|was}@", OS_FILE_FLAG_TRUNCATE, OS_WRITE_ONLY), OS_SUCCESS);
    CHECK(stat("@{old|was}@", &s) == 0 && s.st_size == 0);
    CHECK_INT(OS_write(id, "xyz", @{3|2}@), @{3|2}@);
    CHECK(OS_read(id, text, 1) < 0);
    CHECK_INT(OS_OpenCreate(&id, "/d/@{new|made}@", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_SUCCESS);
    CHECK_INT(access("@{new|made}@", F_OK), 0);
}

TEST(OS_OpenCreate__refuses_what_it_cannot_open)
{
    osal_id_t id = OS_ObjectIdFromInteger(5);
    files_up();
    CHECK_INT(OS_OpenCreate(NULL, "/d/f", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_INVALID_POINTER);
    CHECK_INT(OS_OpenCreate(&id, "/d/f", OS_FILE_FLAG_CREATE, @{99|-1}@), OS_ERROR);
    CHECK(!OS_ObjectIdDefined(id));
    CHECK_INT(OS_OpenCreate(&id, "/d/@{missing|absent}@", OS_FILE_FLAG_NONE, OS_READ_WRITE), OS_ERROR);
    CHECK_INT(OS_OpenCreate(&id, "/@{x|dd}@/f", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_FS_ERR_PATH_INVALID);
    CHECK_INT(OS_OpenCreate(&id, NULL, OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_INVALID_POINTER);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0); /* a failure uses nothing up */
    for (int i = 0; i < OS_MAX_NUM_OPEN_FILES; i++)
        CHECK_INT(OS_OpenCreate(&id, "/d/same", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_SUCCESS);
    CHECK_INT(OS_OpenCreate(&id, "/d/same", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_ERR_NO_FREE_IDS);
}

static void check_close(int32 (*close_it)(osal_id_t))
{
    osal_id_t id;
    char      c;
    files_up();
    CHECK_INT(OS_OpenCreate(&id, "/d/f", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_SUCCESS);
    CHECK_INT(close_it(id), OS_SUCCESS);
    CHECK_INT(OS_read(id, &c, 1), OS_ERR_INVALID_ID);
    CHECK_INT(close_it(id), OS_ERR_INVALID_ID);
    CHECK_INT(close_it(@{OS_OBJECT_ID_UNDEFINED|OS_ObjectIdFromInteger(0x12345)}@), OS_ERR_INVALID_ID);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
}
static int32 iterator_close(osal_id_t id) { return OS_FileIteratorClose(id, @{NULL|&id}@); }
TEST(OS_close__ends_the_use_of_the_file) { check_close(OS_close); }
TEST(OS_FileIteratorClose__closes_the_file) { check_close(iterator_close); }

static int32 read_plain(osal_id_t id, void *to, size_t n) { return OS_read(id, to, n); }
static int32 read_timed(osal_id_t id, void *to, size_t n) { return OS_TimedRead(id, to, n, @{100|OS_CHECK}@); }
static int32 read_abs(osal_id_t id, void *to, size_t n) { return OS_TimedReadAbs(id, to, n, @{OS_TIME_MAX|OS_TIME_ZERO}@); }
static void check_read(int32 (*read_it)(osal_id_t, void *, size_t))
{
    osal_id_t id;
    char      text[16] = { 0 };
    files_up();
    host_file("f", "@{hello world|good evening}@");
    CHECK_INT(OS_OpenCreate(&id, "/d/f", OS_FILE_FLAG_NONE, OS_READ_ONLY), OS_SUCCESS);
    CHECK_INT(read_it(id, text, @{6|5}@), @{6|5}@);
    CHECK_STR(text, "@{hello |good }@");
    memset(text, 0, sizeof text);
    CHECK_INT(read_it(id, text, 15), @{5|7}@);
    CHECK_STR(text, "@{world|evening}@");
    CHECK_INT(read_it(id, text, 15), 0);
    CHECK_INT(read_it(id, NULL, 1), OS_INVALID_POINTER);
    CHECK_INT(read_it(id, text, 0), OS_ERR_INVALID_SIZE);
    CHECK_INT(read_it(OS_ObjectIdFromInteger(@{77|0x80055}@), text, 1), OS_ERR_INVALID_ID);
}
TEST(OS_read__reads_on_to_the_end) { check_read(read_plain); }
TEST(OS_TimedRead__reads_on_to_the_end) { check_read(read_timed); }
TEST(OS_TimedReadAbs__reads_on_to_the_end) { check_read(read_abs); }

static osal_id_t pipe_id(void)
{
    osal_id_t id;
    files_up();
    CHECK_INT(mkfifo("p", 0600), 0);
    CHECK_INT(OS_OpenCreate(&id, "/d/p", OS_FILE_FLAG_NONE, OS_READ_WRITE), OS_SUCCESS);
    return id;
}

TEST(OS_TimedRead__waits_for_data_only_as_long_as_told)
{
    char      c     = 0;
    osal_id_t id    = pipe_id();
    double    start = unit_seconds();
    CHECK_INT(OS_TimedRead(id, &c, 1, @{120|70}@), OS_ERROR_TIMEOUT);
    CHECK(unit_seconds() - start >= @{0.115|0.065}@ && unit_seconds() - start < 5);
    CHECK_INT(OS_TimedRead(id, &c, 1, OS_CHECK), OS_ERROR_TIMEOUT);
    CHECK_INT(OS_write(id, "@{q|w}@", 1), 1);
    CHECK_INT(OS_TimedRead(id, &c, 1, 1000), 1);
    CHECK_INT(c, '@{q|w}@');
}

TEST(OS_TimedReadAbs__waits_until_the_given_time)
{
    char      c;
    OS_time_t now;
    osal_id_t id    = pipe_id();
    double    start = unit_seconds();
    OS_GetLocalTime(&now);
    CHECK_INT(OS_TimedReadAbs(id, &c, 1, OS_TimeAdd(now, OS_TimeFromTotalMilliseconds(@{90|140}@))), OS_ERROR_TIMEOUT);
    CHECK(unit_seconds() - start >= @{0.085|0.135}@);
    CHECK_INT(OS_TimedReadAbs(id, &c, 1, now), OS_ERROR_TIMEOUT); /* past already */
}

static int32 write_plain(osal_id_t id, const void *from, size_t n) { return OS_write(id, from, n); }
static int32 write_timed(osal_id_t id, const void *from, size_t n) { return OS_TimedWrite(id, from, n, @{100|OS_CHECK}@); }
static int32 write_abs(osal_id_t id, const void *from, size_t n) { return OS_TimedWriteAbs(id, from, n, @{OS_TIME_MAX|OS_TIME_ZERO}@); }
static void check_write(int32 (*write_it)(osal_id_t, const void *, size_t))
{
    osal_id_t id;
    char      text[16] = { 0 };
    files_up();
    CHECK_INT(OS_OpenCreate(&id, "/d/f", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_SUCCESS);
    CHECK_INT(write_it(id, "@{hello |good }@", @{6|5}@), @{6|5}@);
    CHECK_INT(write_it(id, "@{world|evening}@", @{5|7}@), @{5|7}@);
    CHECK_INT(write_it(id, NULL, 1), OS_INVALID_POINTER);
    CHECK_INT(write_it(id, text, 0), OS_ERR_INVALID_SIZE);
    CHECK_INT(write_it(OS_ObjectIdFromInteger(@{77|0x80055}@), text, 1), OS_ERR_INVALID_ID);
    CHECK_INT(OS_lseek(id, 0, OS_SEEK_SET), 0);
    CHECK_INT(OS_read(id, text, 15), @{11|12}@);
    CHECK_STR(text, "@{hello world|good evening}@");
    CHECK_INT(OS_close(id), OS_SUCCESS);
    CHECK_INT(write_it(id, "x", 1), OS_ERR_INVALID_ID);
}
TEST(OS_write__appends_to_what_was_written) { check_write(write_plain); }
TEST(OS_TimedWrite__appends_to_what_was_written) { check_write(write_timed); }
TEST(OS_TimedWriteAbs__appends_to_what_was_written) { check_write(write_abs); }

/* A full pipe that is waited for. */
static osal_id_t full_pipe(void)
{
    osal_id_t         id = pipe_id();
    OS_object_token_t token;
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_NONE, LOCAL_OBJID_TYPE, id, &token), OS_SUCCESS);
    char block[4096] = { 0 };
    for (int i = 0; OS_TimedWrite(id, block, sizeof block, OS_CHECK) > 0; i++)
        CHECK(i < 1000);
    return id;
}

TEST(OS_TimedWrite__waits_for_room_only_as_long_as_told)
{
    osal_id_t id    = full_pipe();
    double    start = unit_seconds();
    CHECK_INT(OS_TimedWrite(id, "x", 1, @{120|70}@), OS_ERROR_TIMEOUT);
    CHECK(unit_seconds() - start >= @{0.115|0.065}@ && unit_seconds() - start < 5);
}

TEST(OS_TimedWriteAbs__waits_until_the_given_time)
{
    OS_time_t now;
    osal_id_t id    = full_pipe();
    double    start = unit_seconds();
    OS_GetLocalTime(&now);
    CHECK_INT(OS_TimedWriteAbs(id, "x", 1, OS_TimeAdd(now, OS_TimeFromTotalMilliseconds(@{90|140}@))), OS_ERROR_TIMEOUT);
    CHECK(unit_seconds() - start >= @{0.085|0.135}@);
    CHECK_INT(OS_TimedWriteAbs(id, "x", 1, now), OS_ERROR_TIMEOUT);
}

TEST(OS_lseek__gives_the_new_place)
{
    osal_id_t id;
    char      c;
    files_up();
    host_file("f", "0123456789");
    CHECK_INT(OS_OpenCreate(&id, "/d/f", OS_FILE_FLAG_NONE, OS_READ_ONLY), OS_SUCCESS);
    CHECK_INT(OS_lseek(id, @{4|7}@, OS_SEEK_SET), @{4|7}@);
    CHECK_INT(OS_read(id, &c, 1), 1);
    CHECK_INT(c, '@{4|7}@');
    CHECK_INT(OS_lseek(id, -2, OS_SEEK_CUR), @{3|6}@);
    CHECK_INT(OS_lseek(id, @{-1|-9}@, OS_SEEK_END), @{9|1}@);
    CHECK_INT(OS_lseek(id, 0, @{9|44}@), OS_ERROR);
    CHECK_INT(OS_lseek(OS_ObjectIdFromInteger(@{0|0x80044}@), 0, OS_SEEK_SET), OS_ERR_INVALID_ID);
}

TEST(OS_stat__describes_a_file_by_its_osal_name)
{
    os_fstat_t s;
    char       path[OS_MAX_PATH_LEN + 8];
    files_up();
    host_file("f", "@{12345|abc}@");
    CHECK_INT(chmod("f", 0600), 0);
    memset(&s, 0xFF, sizeof s);
    CHECK_INT(OS_stat("/d/f", &s), OS_SUCCESS);
    CHECK_INT(OS_FILESTAT_SIZE(s), @{5|3}@);
    CHECK(!OS_FILESTAT_ISDIR(s) && !OS_FILESTAT_EXEC(s));
    CHECK(OS_FILESTAT_READ(s) && OS_FILESTAT_WRITE(s));
    CHECK_INT(mkdir("sub", 0700), 0);
    CHECK_INT(OS_stat("/d/sub", &s), OS_SUCCESS);
    CHECK(OS_FILESTAT_ISDIR(s));
    CHECK_INT(OS_stat("/d/@{none|gone}@", &s), OS_ERROR);
    CHECK_ZERO(s);
    CHECK_INT(OS_stat("/@{x|other}@/f", &s), OS_FS_ERR_PATH_INVALID);
    CHECK_INT(OS_stat(NULL, &s), OS_INVALID_POINTER);
    CHECK_INT(OS_stat("/d/f", NULL), OS_INVALID_POINTER);
    memset(path, '/', sizeof path);
    path[sizeof path - 1] = 0;
    CHECK_INT(OS_stat(path, &s), OS_FS_ERR_PATH_TOO_LONG);
    CHECK_INT(OS_stat("/d/a_name_of_more_than_twenty", &s), OS_FS_ERR_NAME_TOO_LONG);
}
