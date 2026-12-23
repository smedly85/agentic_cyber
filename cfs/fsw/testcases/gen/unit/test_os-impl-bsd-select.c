#include "osal/src/os/portable/os-impl-bsd-select.c"
#include "unit.h"
#include <sys/socket.h>
#include <sys/time.h>
#include "os-impl-io.h"
#include "os-shared-file.h"

static OS_object_token_t               token = { .obj_type = OS_OBJECT_TYPE_OS_STREAM, .obj_idx = @{2|9}@ };
static OS_impl_file_internal_record_t *file;
static int                             ends[2];
static void make_pipe(int end)
{
    file = OS_OBJECT_TABLE_GET(OS_impl_filehandle_table, token);
    CHECK_INT(pipe(ends), 0);
    file->fd         = ends[end];
    file->selectable = true;
}
static OS_time_t in(int ms)
{
    OS_time_t now;
    CHECK_INT(OS_GetLocalTime_Impl(&now), OS_SUCCESS);
    return OS_TimeAdd(now, OS_TimeFromTotalMilliseconds(ms));
}
static void *write_later(void *arg)
{
    usleep(@{40000|60000}@);
    CHECK_INT(write(ends[1], "x", 1), 1);
    return arg;
}

TEST(OS_SelectSingle_Impl__says_what_the_file_is_ready_for)
{
    uint32 flags = OS_STREAM_STATE_READABLE;
    make_pipe(0);
    CHECK_INT(OS_SelectSingle_Impl(&token, &flags, in(@{30|15}@)), OS_ERROR_TIMEOUT);
    CHECK_INT(flags, 0);
    CHECK_INT(write(ends[1], "@{x|yz}@", @{1|2}@), @{1|2}@);
    flags = OS_STREAM_STATE_READABLE;
    CHECK_INT(OS_SelectSingle_Impl(&token, &flags, in(5000)), OS_SUCCESS);
    CHECK_INT(flags, OS_STREAM_STATE_READABLE);
    flags = 0;
    CHECK_INT(OS_SelectSingle_Impl(&token, &flags, in(5000)), OS_SUCCESS); /* nothing asked */
    CHECK_INT(flags, 0);
}

TEST(OS_SelectSingle_Impl__clears_only_what_is_not_ready)
{
    int    pair[2];
    uint32 flags = OS_STREAM_STATE_READABLE | OS_STREAM_STATE_WRITABLE;
    make_pipe(1);
    CHECK_INT(socketpair(AF_UNIX, SOCK_STREAM, 0, pair), 0);
    file->fd = pair[0];
    CHECK_INT(OS_SelectSingle_Impl(&token, &flags, in(5000)), OS_SUCCESS);
    CHECK_INT(flags, OS_STREAM_STATE_WRITABLE);
    CHECK_INT(write(pair[1], "x", 1), 1);
    flags = OS_STREAM_STATE_READABLE@{ + OS_STREAM_STATE_WRITABLE|}@;
    CHECK_INT(OS_SelectSingle_Impl(&token, &flags, in(5000)), OS_SUCCESS);
    CHECK_INT(flags, OS_STREAM_STATE_READABLE@{ + OS_STREAM_STATE_WRITABLE|}@);
}

TEST(OS_SelectSingle_Impl__refuses_files_that_cannot_be_waited_for)
{
    uint32 flags = OS_STREAM_STATE_READABLE;
    make_pipe(0);
    file->selectable = false;
    CHECK_INT(OS_SelectSingle_Impl(&token, &flags, in(10)), OS_ERR_OPERATION_NOT_SUPPORTED);
    file->selectable = true;
    file->fd         = FD_SETSIZE + @{0|3}@;
    CHECK_INT(OS_SelectSingle_Impl(&token, &flags, in(10)), OS_ERR_OPERATION_NOT_SUPPORTED);
    file->fd = ends[@{0|1}@];
    close(file->fd);
    CHECK_INT(OS_SelectSingle_Impl(&token, &flags, in(10)), OS_ERROR);
    CHECK_INT(flags, 0);
}

static int32 wait_readable(OS_time_t until, double *spent)
{
    fd_set r, w;
    FD_ZERO(&r);
    FD_ZERO(&w);
    FD_SET(ends[0], &r);
    double start  = unit_seconds();
    int32  status = OS_DoSelect(ends[0], &r, &w, until);
    *spent        = unit_seconds() - start;
    return status;
}

TEST(OS_DoSelect__waits_until_the_time_given)
{
    double    spent;
    pthread_t t;
    make_pipe(0);
    CHECK_INT(wait_readable(in(@{100|150}@), &spent), OS_ERROR_TIMEOUT);
    CHECK(spent > @{0.095|0.145}@ && spent < 5);
    CHECK_INT(wait_readable(in(@{-1000|-5}@), &spent), OS_ERROR_TIMEOUT); /* already past */
    CHECK(spent < 0.05);
    CHECK_INT(wait_readable(OS_TIME_ZERO, &spent), OS_ERROR_TIMEOUT); /* only a look */
    CHECK(spent < 0.05);
    pthread_create(&t, NULL, write_later, NULL);
    CHECK_INT(wait_readable(OS_TIME_MAX, &spent), OS_SUCCESS); /* without end */
    CHECK(spent > @{0.02|0.03}@);
    pthread_join(t, NULL);
}

static void nothing(int s) { (void)s; }

TEST(OS_DoSelect__a_signal_does_not_shorten_the_wait)
{
    double           spent;
    struct itimerval every = { { 0, 10000 }, { 0, 10000 } };
    make_pipe(0);
    sigaction(SIGALRM, &(struct sigaction) { .sa_handler = nothing }, NULL);
    setitimer(ITIMER_REAL, &every, NULL);
    CHECK_INT(wait_readable(in(@{120|80}@), &spent), OS_ERROR_TIMEOUT);
    CHECK(spent > @{0.115|0.075}@);
}
