#include "osal/src/os/portable/os-impl-posix-io.c"
#include "unit.h"

TEST(OS_GenericClose_Impl__closes_the_descriptor)
{
    OS_object_token_t               token = { .obj_type = OS_OBJECT_TYPE_OS_STREAM, .obj_idx = @{3|8}@ };
    OS_impl_file_internal_record_t *file  = OS_OBJECT_TABLE_GET(OS_impl_filehandle_table, token);
    int                             fd    = open("@{/dev/null|/dev/zero}@", O_RDONLY);
    file->fd = fd;
    CHECK_INT(OS_GenericClose_Impl(&token), OS_SUCCESS);
    CHECK_INT(file->fd, -1);
    CHECK_INT(fcntl(fd, F_GETFD), -1);
    file->fd = @{-1|900}@; /* a failing close() still leaves the file closed */
    CHECK_INT(OS_GenericClose_Impl(&token), OS_SUCCESS);
    CHECK_INT(file->fd, -1);
}

TEST(OS_GenericRead_Impl__reads_what_is_there)
{
    OS_object_token_t               token = { .obj_type = OS_OBJECT_TYPE_OS_STREAM, .obj_idx = @{3|8}@ };
    OS_impl_file_internal_record_t *file  = OS_OBJECT_TABLE_GET(OS_impl_filehandle_table, token);
    int                             ends[2];
    char                            got[10] = "zzzzzzzzz";
    CHECK_INT(pipe(ends), 0);
    file->fd = ends[0], file->selectable = true;
    CHECK_INT(write(ends[1], "@{hello|goodbye}@", @{5|7}@), @{5|7}@);
    CHECK_INT(OS_GenericRead_Impl(&token, got, 3, OS_TIME_MAX), 3);
    CHECK_STR(got, "@{hel|goo}@zzzzzz");
    CHECK_INT(OS_GenericRead_Impl(&token, got, sizeof got, OS_TIME_MAX), @{2|4}@);
    CHECK_INT(memcmp(got, "@{lo|dbye}@", @{2|4}@), 0);
    double start = unit_seconds();
    CHECK_INT(OS_GenericRead_Impl(&token, got, 4, OS_TIME_ZERO), OS_ERROR_TIMEOUT); /* empty: do not block */
    CHECK(unit_seconds() - start < 1);
    CHECK_INT(OS_GenericRead_Impl(&token, got, 0, OS_TIME_MAX), 0); /* nothing asked */
    close(ends[1]);
    CHECK_INT(OS_GenericRead_Impl(&token, got, 4, OS_TIME_MAX), 0); /* the end */
}

TEST(OS_GenericRead_Impl__reads_plain_files_and_reports_errors)
{
    OS_object_token_t               token = { .obj_type = OS_OBJECT_TYPE_OS_STREAM, .obj_idx = @{4|0}@ };
    OS_impl_file_internal_record_t *file  = OS_OBJECT_TABLE_GET(OS_impl_filehandle_table, token);
    char                            got[4];
    file->fd = open("/dev/zero", O_RDONLY), file->selectable = false;
    memset(got, 1, sizeof got);
    CHECK_INT(OS_GenericRead_Impl(&token, got, @{2|3}@, OS_TIME_ZERO), @{2|3}@);
    CHECK(got[@{1|2}@] == 0 && got[3] == 1);
    file->fd = open(".", O_RDONLY);
    CHECK_INT(OS_GenericRead_Impl(&token, got, 2, OS_TIME_MAX), OS_ERROR);
}

TEST(OS_GenericSeek_Impl__moves_from_the_place_named)
{
    OS_object_token_t               token = { .obj_type = OS_OBJECT_TYPE_OS_STREAM, .obj_idx = @{3|8}@ };
    OS_impl_file_internal_record_t *file  = OS_OBJECT_TABLE_GET(OS_impl_filehandle_table, token);
    int                             ends[2];
    file->fd = open("f", O_CREAT | O_RDWR, 0600);
    CHECK_INT(write(file->fd, "0123456789", 10), 10);
    CHECK_INT(OS_GenericSeek_Impl(&token, @{4|7}@, OS_SEEK_SET), @{4|7}@);
    CHECK_INT(OS_GenericSeek_Impl(&token, @{2|-3}@, OS_SEEK_CUR), @{6|4}@);
    CHECK_INT(OS_GenericSeek_Impl(&token, @{-1|-8}@, OS_SEEK_END), @{9|2}@);
    CHECK_INT(lseek(file->fd, 0, SEEK_CUR), @{9|2}@);
    CHECK_INT(OS_GenericSeek_Impl(&token, 0, @{77|3}@), OS_ERROR);
    CHECK_INT(OS_GenericSeek_Impl(&token, -1, OS_SEEK_SET), OS_ERROR);
    CHECK_INT(pipe(ends), 0);
    file->fd = ends[0];
    CHECK_INT(OS_GenericSeek_Impl(&token, 0, OS_SEEK_CUR), OS_ERR_OPERATION_NOT_SUPPORTED);
}

TEST(OS_GenericWrite_Impl__writes_when_there_is_room)
{
    OS_object_token_t               token = { .obj_type = OS_OBJECT_TYPE_OS_STREAM, .obj_idx = @{3|8}@ };
    OS_impl_file_internal_record_t *file  = OS_OBJECT_TABLE_GET(OS_impl_filehandle_table, token);
    int                             ends[2];
    char                            got[8] = "";
    CHECK_INT(pipe2(ends, O_NONBLOCK), 0);
    file->fd = ends[1], file->selectable = true;
    CHECK_INT(OS_GenericWrite_Impl(&token, "@{hello|abc}@", @{5|3}@, OS_TIME_MAX), @{5|3}@);
    CHECK_INT(read(ends[0], got, sizeof got), @{5|3}@);
    CHECK_STR(got, "@{hello|abc}@");
    CHECK_INT(OS_GenericWrite_Impl(&token, "x", 0, OS_TIME_MAX), 0);
    CHECK_INT(read(ends[0], got, 1), -1);
    while (write(ends[1], "x", 1) == 1)
        ;
    CHECK_INT(OS_GenericWrite_Impl(&token, "y", 1, OS_TIME_ZERO), OS_ERROR_TIMEOUT); /* full: do not block */
    file->selectable = false;
    CHECK_INT(OS_GenericWrite_Impl(&token, "y", 1, OS_TIME_MAX), OS_ERROR);
    file->fd = open("f", O_CREAT | O_WRONLY, 0600);
    CHECK_INT(OS_GenericWrite_Impl(&token, "@{hello|abc}@", @{5|3}@, OS_TIME_ZERO), @{5|3}@); /* a file is always ready */
}
