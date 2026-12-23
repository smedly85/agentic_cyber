#include "osal/src/os/portable/os-impl-posix-files.c"
#include "unit.h"

static OS_object_token_t token = { .obj_type = OS_OBJECT_TYPE_OS_STREAM, .obj_idx = @{0|OS_MAX_NUM_OPEN_FILES - 1}@ };
static int open_as(const char *path, int32 flags, int32 mode, int32 expected)
{
    CHECK_INT(OS_FileOpen_Impl(&token, path, flags, mode), expected);
    return OS_OBJECT_TABLE_GET(OS_impl_filehandle_table, token)->fd;
}

TEST(OS_FileOpen_Impl__sets_the_access_mode)
{
    close(open("f", O_CREAT | O_WRONLY, 0600));
    CHECK_INT(fcntl(open_as("f", 0, OS_READ_ONLY, OS_SUCCESS), F_GETFL) & O_ACCMODE, O_RDONLY);
    CHECK_INT(fcntl(open_as("f", 0, OS_WRITE_ONLY, OS_SUCCESS), F_GETFL) & O_ACCMODE, O_WRONLY);
    CHECK_INT(fcntl(open_as("f", 0, OS_READ_WRITE, OS_SUCCESS), F_GETFL) & O_ACCMODE, O_RDWR);
    CHECK(fcntl(open_as("f", 0, OS_READ_@{ONLY|WRITE}@, OS_SUCCESS), F_GETFL) & O_NONBLOCK); /* so that reads can have a time limit */
    CHECK(OS_OBJECT_TABLE_GET(OS_impl_filehandle_table, token)->selectable);
    CHECK_INT(OS_FileOpen_Impl(&token, "f", 0, @{77|-3}@), OS_ERROR);
}

TEST(OS_FileOpen_Impl__creates_and_truncates_only_when_asked)
{
    struct stat s;
    CHECK(open_as("@{n|m}@", OS_FILE_FLAG_TRUNCATE, OS_READ_WRITE, OS_ERROR) < 0);
    umask(@{022|027}@);
    int fd = open_as("@{n|m}@", OS_FILE_FLAG_CREATE, OS_READ_WRITE, OS_SUCCESS);
    CHECK(fstat(fd, &s) == 0);
    CHECK_INT(s.st_mode & 0777, @{0644|0640}@);
    CHECK_INT(write(fd, "text", 4), 4);
    CHECK(fstat(open_as("@{n|m}@", OS_FILE_FLAG_CREATE, OS_READ_WRITE, OS_SUCCESS), &s) == 0);
    CHECK_INT(s.st_size, 4);
    CHECK(fstat(open_as("@{n|m}@", OS_FILE_FLAG_TRUNCATE, OS_WRITE_ONLY, OS_SUCCESS), &s) == 0);
    CHECK_INT(s.st_size, 0);
}

static uint32 mode_of(const char *path, mode_t mode, bool owner)
{
    os_fstat_t s;
    memset(&s, 0, sizeof s);
    CHECK_INT(chmod(path, mode), 0);
    OS_IMPL_SELF_EUID = geteuid() + (owner ? 0 : 1);
    OS_IMPL_SELF_EGID = getegid() + (owner ? 0 : 1);
    CHECK_INT(OS_FileStat_Impl(path, &s), OS_SUCCESS);
    return s.FileModeBits;
}

TEST(OS_FileStat_Impl__says_what_this_process_may_do)
{
    close(open("f", O_CREAT, 0600));
    CHECK_INT(mode_of("f", 0400, true), OS_FILESTAT_MODE_READ);
    CHECK_INT(mode_of("f", 0200, true), OS_FILESTAT_MODE_WRITE);
    CHECK_INT(mode_of("f", 0100, true), OS_FILESTAT_MODE_EXEC);
    CHECK_INT(mode_of("f", 0040, true), OS_FILESTAT_MODE_READ);
    CHECK_INT(mode_of("f", 0020, true), OS_FILESTAT_MODE_WRITE);
    CHECK_INT(mode_of("f", 0010, true), OS_FILESTAT_MODE_EXEC);
    CHECK_INT(mode_of("f", 0004, false), OS_FILESTAT_MODE_READ);
    CHECK_INT(mode_of("f", 0002, false), OS_FILESTAT_MODE_WRITE);
    CHECK_INT(mode_of("f", 0001, false), OS_FILESTAT_MODE_EXEC);
    CHECK_INT(mode_of("f", 0770, false), 0); /* for others only */
    CHECK_INT(mkdir("d", 0700), 0);
    CHECK_INT(mode_of("d", @{0700|0777}@, true), OS_FILESTAT_MODE_DIR + OS_FILESTAT_MODE_READ + OS_FILESTAT_MODE_WRITE + OS_FILESTAT_MODE_EXEC);
}

TEST(OS_FileStat_Impl__gives_size_and_time)
{
    os_fstat_t      s;
    struct timespec t[2] = { { 5, 0 }, { @{1500000000|1234567890}@, 0 } };
    memset(&s, 0, sizeof s);
    int fd = open("f", O_CREAT | O_WRONLY, 0600);
    CHECK_INT(write(fd, "0123456789", @{10|7}@), @{10|7}@);
    CHECK_INT(futimens(fd, t), 0);
    CHECK_INT(OS_FileStat_Impl("f", &s), OS_SUCCESS);
    CHECK_INT(s.FileSize, @{10|7}@);
    CHECK_INT(OS_TimeGetTotalSeconds(s.FileTime), @{1500000000|1234567890}@);
    CHECK_INT(OS_FileStat_Impl("@{missing|absent}@", &s), OS_ERROR);
}
