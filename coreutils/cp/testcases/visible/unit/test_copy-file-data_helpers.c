/* copy-file-data.c: is_CLONENOTSUP, punch_hole, create_hole, write_zeros.  */
#include "copy-file-data.c"
#include "unit.h"
#include "test_copy-file-data_trap.h"

SIGNATURE (is_CLONENOTSUP, bool, int);
SIGNATURE (punch_hole, int, int, off_t, off_t);
SIGNATURE (create_hole, off_t, int, char const *, off_t);
SIGNATURE (write_zeros, bool, int, off_t, char **, idx_t);

/* ---------------- is_CLONENOTSUP ---------------- */

TEST (is_CLONENOTSUP_true_set)
{
  int yes[] = { ENOSYS, ENOTTY, ENOTSUP, EOPNOTSUPP, EINVAL, EBADF, EXDEV,
                ETXTBSY, EPERM, EACCES };
  for (size_t i = 0; i < sizeof yes / sizeof *yes; i++)
    CHECK (is_CLONENOTSUP (yes[i]));
}

TEST (is_CLONENOTSUP_every_other_errno_false)
{
  for (int e = -2; e < 200; e++)
    {
      bool expect = (e == ENOSYS || e == ENOTTY || e == ENOTSUP
                     || e == EOPNOTSUPP || e == EINVAL || e == EBADF
                     || e == EXDEV || e == ETXTBSY || e == EPERM
                     || e == EACCES);
      if (is_CLONENOTSUP (e) != expect)
        UNIT_FAIL ("is_CLONENOTSUP (%d) != %d", e, expect);
    }
  /* errors that must lead to a reported failure or other handling */
  CHECK (!is_CLONENOTSUP (0));
  CHECK (!is_CLONENOTSUP (EIO));
  CHECK (!is_CLONENOTSUP (ENOENT));
  CHECK (!is_CLONENOTSUP (EINTR));
  CHECK (!is_CLONENOTSUP (EFBIG));
  CHECK (!is_CLONENOTSUP (ENOSPC));
}

TEST (is_CLONENOTSUP_leaves_errno)
{
  errno = EIO;
  (void) is_CLONENOTSUP (EPERM);
  CHECK_ERRNO (EIO);
}

/* ---------------- punch_hole ---------------- */

TEST (punch_hole_middle_page)
{
  int fd = make_sized ("f", 0);
  put_bytes (fd, 0, 3 * 4096, 'A');
  struct stat before = fstat_of (fd);
  CHECK_INT (lseek (fd, 77, SEEK_SET), 77);
  errno = 0;
  CHECK_INT (punch_hole (fd, 4096, 4096), 0);
  CHECK_ERRNO (0);
  struct stat after = fstat_of (fd);
  CHECK_INT (after.st_size, 3 * 4096);           /* FALLOC_FL_KEEP_SIZE */
  CHECK_INT (after.st_blocks, before.st_blocks - 8);
  CHECK (region_is ("f", 0, 4096, 'A'));
  CHECK (region_is ("f", 4096, 4096, '\0'));
  CHECK (region_is ("f", 8192, 4096, 'A'));
  CHECK_INT (seek_of ("f", 0, SEEK_HOLE), 4096);
  CHECK_INT (seek_of ("f", 4096, SEEK_DATA), 8192);
  CHECK_INT (fd_pos (fd), 77);                    /* offset untouched */
  close (fd);
}

TEST (punch_hole_partial_block_zeroes_bytes)
{
  int fd = make_sized ("f", 0);
  put_bytes (fd, 0, 4096, 'A');
  struct stat before = fstat_of (fd);
  CHECK_INT (punch_hole (fd, 10, 10), 0);
  CHECK_INT (fstat_of (fd).st_size, 4096);
  CHECK_INT (fstat_of (fd).st_blocks, before.st_blocks); /* page stays */
  CHECK (region_is ("f", 0, 10, 'A'));
  CHECK (region_is ("f", 10, 10, '\0'));
  CHECK (region_is ("f", 20, 4076, 'A'));
  close (fd);
}

TEST (punch_hole_past_eof_keeps_size)
{
  int fd = make_sized ("f", 0);
  put_bytes (fd, 0, 100, 'A');
  CHECK_INT (punch_hole (fd, 1 << 20, 4096), 0);
  CHECK_INT (fstat_of (fd).st_size, 100);
  CHECK (region_is ("f", 0, 100, 'A'));
  close (fd);
}

TEST (punch_hole_whole_file)
{
  int fd = make_sized ("f", 0);
  put_bytes (fd, 0, 8192, 'A');
  CHECK_INT (punch_hole (fd, 0, 8192), 0);
  CHECK_INT (fstat_of (fd).st_size, 8192);
  CHECK_INT (fstat_of (fd).st_blocks, 0);
  CHECK (region_is ("f", 0, 8192, '\0'));
  errno = 0;
  CHECK_INT (seek_of ("f", 0, SEEK_DATA), -1);
  close (fd);
}

TEST (punch_hole_zero_length_einval)
{
  int fd = make_sized ("f", 0);
  put_bytes (fd, 0, 100, 'A');
  errno = 0;
  CHECK_INT (punch_hole (fd, 0, 0), -1);
  CHECK_ERRNO (EINVAL);
  CHECK (region_is ("f", 0, 100, 'A'));
  close (fd);
}

TEST (punch_hole_negative_offset_einval)
{
  int fd = make_sized ("f", 0);
  put_bytes (fd, 0, 100, 'A');
  errno = 0;
  CHECK_INT (punch_hole (fd, -1, 10), -1);
  CHECK_ERRNO (EINVAL);
  CHECK (region_is ("f", 0, 100, 'A'));
  close (fd);
}

TEST (punch_hole_readonly_fd_ebadf)
{
  write_file ("f", "hello", 0644);
  int fd = open ("f", O_RDONLY);
  errno = 0;
  CHECK_INT (punch_hole (fd, 0, 5), -1);
  CHECK_ERRNO (EBADF);
  CHECK_STR (read_file ("f"), "hello");
  close (fd);
}

TEST (punch_hole_bad_fd_ebadf)
{
  errno = 0;
  CHECK_INT (punch_hole (-1, 0, 5), -1);
  CHECK_ERRNO (EBADF);
}

TEST (punch_hole_pipe_espipe)
{
  int p[2];
  CHECK (pipe (p) == 0);
  errno = 0;
  CHECK_INT (punch_hole (p[1], 0, 5), -1);
  CHECK_ERRNO (ESPIPE);
}

TEST (punch_hole_fifo_espipe)
{
  CHECK (mkfifo ("fifo", 0600) == 0);
  int fd = open ("fifo", O_RDWR);
  CHECK (fd >= 0);
  errno = 0;
  CHECK_INT (punch_hole (fd, 0, 5), -1);
  CHECK_ERRNO (ESPIPE);
}

/* A regular file whose file system has no fallocate (procfs): EOPNOTSUPP is
   deliberately ignored.  */
TEST (punch_hole_eopnotsupp_ignored_procfs)
{
  int fd = open ("/proc/self/comm", O_WRONLY);
  if (fd < 0)
    SKIP ("/proc/self/comm not writable: %s", strerror (errno));
  char before[64] = "";
  int r = open ("/proc/self/comm", O_RDONLY);
  CHECK (read (r, before, sizeof before - 1) > 0);
  close (r);
  errno = 0;
  CHECK_INT (punch_hole (fd, 0, 4), 0);
  CHECK_ERRNO (EOPNOTSUPP);   /* errno is left as fallocate set it */
  char *after = read_file ("/proc/self/comm");
  CHECK_STR (after, before);
  close (fd);
}

static int hook_errno;
static bool
fail_fallocate (struct trap_call *c)
{
  if (c->nr == SYS_fallocate)
    {
      c->ret = -hook_errno;
      return true;
    }
  return false;
}

TEST (punch_hole_enosys_ignored)
{
  int fd = make_sized ("f", 0);
  put_bytes (fd, 0, 8192, 'A');
  trap_fds (-1, fd);
  hook_errno = ENOSYS;
  trap_hook = fail_fallocate;
  trap_install ();
  CHECK_INT (punch_hole (TRAP_DST, 0, 4096), 0);
  CHECK_INT (trap_count (SYS_fallocate, TRAP_DST), 1);
  CHECK (region_is ("f", 0, 8192, 'A'));   /* nothing punched */
}

TEST (punch_hole_eopnotsupp_ignored_injected)
{
  int fd = make_sized ("f", 0);
  trap_fds (-1, fd);
  hook_errno = EOPNOTSUPP;
  trap_hook = fail_fallocate;
  trap_install ();
  CHECK_INT (punch_hole (TRAP_DST, 0, 4096), 0);
}

TEST (punch_hole_eio_reported)
{
  int fd = make_sized ("f", 0);
  trap_fds (-1, fd);
  hook_errno = EIO;
  trap_hook = fail_fallocate;
  trap_install ();
  errno = 0;
  CHECK_INT (punch_hole (TRAP_DST, 0, 4096), -1);
  CHECK_ERRNO (EIO);
}

TEST (punch_hole_passes_punch_keep_size_mode)
{
  int fd = make_sized ("f", 0);
  put_bytes (fd, 0, 3 * 4096, 'A');
  trap_fds (-1, fd);
  trap_install ();
  CHECK_INT (punch_hole (TRAP_DST, 4096, 8192), 0);
  struct trap_call const *c = trap_nth (SYS_fallocate, TRAP_DST, 0);
  CHECK (c);
  CHECK_INT (c->a[1], FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE);
  CHECK_INT (c->a[2], 4096);
  CHECK_INT (c->a[3], 8192);
  CHECK (region_is ("f", 4096, 8192, '\0'));
  CHECK_INT (stat_of ("f").st_size, 3 * 4096);
}

/* ---------------- create_hole ---------------- */

TEST (create_hole_extends_position_not_size)
{
  int fd = make_sized ("f", 0);
  CHECK_INT (write (fd, "abc", 3), 3);
  capture (stderr, "err");
  CHECK_INT (create_hole (fd, "f", 8192), 8195);
  CHECK_INT (fd_pos (fd), 8195);
  CHECK_INT (fstat_of (fd).st_size, 3);       /* only a seek so far */
  CHECK_INT (write (fd, "z", 1), 1);
  struct stat st = fstat_of (fd);
  CHECK_INT (st.st_size, 8196);
  CHECK_INT (st.st_blocks, 16);               /* pages 0 and 2; page 1 a hole */
  char *s = read_file ("f");
  CHECK (memcmp (s, "abc", 3) == 0);
  CHECK (region_is ("f", 3, 8192, '\0'));
  CHECK (region_is ("f", 8195, 1, 'z'));
  CHECK_INT (seek_of ("f", 0, SEEK_HOLE), 4096);
  CHECK_INT (seek_of ("f", 4096, SEEK_DATA), 8192);
  CHECK_STR (read_file ("err"), "");
  close (fd);
}

TEST (create_hole_punches_exact_range)
{
  int fd = make_sized ("f", 0);
  put_bytes (fd, 0, 3 * 4096, 'A');           /* preexisting data past offset */
  CHECK_INT (lseek (fd, 4096, SEEK_SET), 4096);
  trap_fds (-1, fd);
  trap_install ();
  CHECK_INT (create_hole (TRAP_DST, "f", 4096), 8192);
  CHECK_INT (fd_pos (fd), 8192);
  struct trap_call const *c = trap_nth (SYS_fallocate, TRAP_DST, 0);
  CHECK (c);
  CHECK_INT (c->a[1], FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE);
  CHECK_INT (c->a[2], 4096);
  CHECK_INT (c->a[3], 4096);
  /* the speculative data in the hole range is deallocated */
  CHECK (region_is ("f", 0, 4096, 'A'));
  CHECK (region_is ("f", 4096, 4096, '\0'));
  CHECK (region_is ("f", 8192, 4096, 'A'));
  CHECK_INT (stat_of ("f").st_size, 3 * 4096);
}

TEST (create_hole_size_zero)
{
  int fd = make_sized ("f", 0);
  CHECK_INT (write (fd, "abc", 3), 3);
  capture (stderr, "err");
  /* fallocate with length 0 is EINVAL, which punch_hole reports */
  off_t r = create_hole (fd, "f", 0);
  fflush (stderr);
  CHECK_INT (fd_pos (fd), 3);
  CHECK_INT (fstat_of (fd).st_size, 3);
  CHECK_INT (r, -1);
  CHECK_STR (read_file ("err"),
             "cp: error deallocating 'f': Invalid argument\n");
}

TEST (create_hole_lseek_fails_on_pipe)
{
  int p[2];
  CHECK (pipe (p) == 0);
  capture (stderr, "err");
  errno = 0;
  CHECK_INT (create_hole (p[1], "out", 512), -1);
  CHECK_ERRNO (ESPIPE);
  CHECK_STR (read_file ("err"), "cp: cannot lseek 'out': Illegal seek\n");
}

TEST (create_hole_negative_size_before_start)
{
  int fd = make_sized ("f", 0);
  CHECK_INT (write (fd, "abc", 3), 3);
  capture (stderr, "err");
  CHECK_INT (create_hole (fd, "a b", -10), -1);
  CHECK_INT (fd_pos (fd), 3);
  CHECK_STR (read_file ("err"), "cp: cannot lseek 'a b': Invalid argument\n");
}

TEST (create_hole_punch_failure_reported)
{
  int fd = make_sized ("f", 0);
  trap_fds (-1, fd);
  hook_errno = EIO;
  trap_hook = fail_fallocate;
  trap_install ();
  capture (stderr, "err");
  errno = 0;
  CHECK_INT (create_hole (TRAP_DST, "f", 4096), -1);
  CHECK_ERRNO (EIO);
  CHECK_INT (fd_pos (fd), 4096);    /* the seek already happened */
  CHECK_STR (read_file ("err"),
             "cp: error deallocating 'f': Input/output error\n");
}

TEST (create_hole_unsupported_punch_is_silent)
{
  int fd = make_sized ("f", 0);
  trap_fds (-1, fd);
  hook_errno = EOPNOTSUPP;
  trap_hook = fail_fallocate;
  trap_install ();
  capture (stderr, "err");
  CHECK_INT (create_hole (TRAP_DST, "f", 4096), 4096);
  CHECK_INT (fd_pos (fd), 4096);
  CHECK_STR (read_file ("err"), "");
}

/* ---------------- write_zeros ---------------- */

TEST (write_zeros_zero_bytes_allocates_nothing)
{
  int fd = make_sized ("f", 0);
  char *buf = NULL;
  CHECK (write_zeros (fd, 0, &buf, 4096));
  CHECK (buf == NULL);
  CHECK_INT (fstat_of (fd).st_size, 0);
  CHECK_INT (fd_pos (fd), 0);
}

TEST (write_zeros_small_allocates_aligned_buffer)
{
  int fd = make_sized ("f", 0);
  CHECK_INT (write (fd, "xy", 2), 2);
  char *buf = NULL;
  CHECK (write_zeros (fd, 100, &buf, 4096));
  CHECK (buf != NULL);
  CHECK_INT ((uintptr_t) buf % getpagesize (), 0);
  CHECK_INT (fstat_of (fd).st_size, 102);
  CHECK_INT (fd_pos (fd), 102);
  CHECK (region_is ("f", 2, 100, '\0'));
  char *s = read_file ("f");
  CHECK (s[0] == 'x' && s[1] == 'y');
  for (int i = 0; i < 100; i++)
    CHECK (buf[i] == 0);
  alignfree (buf);
}

TEST (write_zeros_reuses_buffer_and_only_clears_needed_prefix)
{
  int fd = make_sized ("f", 0);
  char *buf = xalignalloc (getpagesize (), 4096);
  char *orig = buf;
  memset (buf, 'G', 4096);
  CHECK (write_zeros (fd, 10, &buf, 4096));
  CHECK (buf == orig);
  for (int i = 0; i < 10; i++)
    CHECK (buf[i] == 0);
  CHECK (buf[10] == 'G');
  CHECK (buf[4095] == 'G');
  CHECK (region_is ("f", 0, 10, '\0'));
  CHECK_INT (fstat_of (fd).st_size, 10);
  alignfree (buf);
}

TEST (write_zeros_multiple_chunks_sizes)
{
  int fd = make_sized ("f", 0);
  trap_fds (-1, fd);
  trap_install ();
  char *buf = NULL;
  CHECK (write_zeros (TRAP_DST, 10000, &buf, 4096));
  CHECK_INT (trap_count (SYS_write, TRAP_DST), 3);
  CHECK_INT (trap_nth (SYS_write, TRAP_DST, 0)->a[2], 4096);
  CHECK_INT (trap_nth (SYS_write, TRAP_DST, 1)->a[2], 4096);
  CHECK_INT (trap_nth (SYS_write, TRAP_DST, 2)->a[2], 1808);
  /* the same zeroed buffer is used for every chunk */
  CHECK (trap_nth (SYS_write, TRAP_DST, 0)->a[1] == (long) buf);
  CHECK (trap_nth (SYS_write, TRAP_DST, 2)->a[1] == (long) buf);
  CHECK_INT (stat_of ("f").st_size, 10000);
  CHECK (region_is ("f", 0, 10000, '\0'));
  CHECK_INT (stat_of ("f").st_blocks, 24);   /* real zeros, not holes */
}

TEST (write_zeros_exact_buffer_size_and_one_byte_buffer)
{
  int fd = make_sized ("f", 0);
  char *buf = NULL;
  CHECK (write_zeros (fd, 4096, &buf, 4096));
  CHECK_INT (fstat_of (fd).st_size, 4096);
  char *b1 = NULL;
  CHECK (write_zeros (fd, 5, &b1, 1));
  CHECK (b1 != NULL);
  CHECK_INT (fstat_of (fd).st_size, 4101);
  CHECK (region_is ("f", 0, 4101, '\0'));
  CHECK (write_zeros (fd, 4097, &buf, 4096));
  CHECK_INT (fstat_of (fd).st_size, 8198);
}

TEST (write_zeros_enospc_dev_full)
{
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full unavailable");
  char *buf = NULL;
  errno = 0;
  CHECK (!write_zeros (fd, 10, &buf, 4096));
  CHECK_ERRNO (ENOSPC);
}

TEST (write_zeros_readonly_fd_ebadf)
{
  write_file ("f", "", 0644);
  int fd = open ("f", O_RDONLY);
  char *buf = NULL;
  errno = 0;
  CHECK (!write_zeros (fd, 10, &buf, 4096));
  CHECK_ERRNO (EBADF);
  CHECK_INT (stat_of ("f").st_size, 0);
}

static int writes_seen;
static bool
fail_second_write (struct trap_call *c)
{
  if (c->nr == SYS_write && ++writes_seen == 2)
    {
      c->ret = -ENOSPC;
      return true;
    }
  return false;
}

TEST (write_zeros_failure_midway_stops)
{
  int fd = make_sized ("f", 0);
  trap_fds (-1, fd);
  trap_hook = fail_second_write;
  trap_install ();
  char *buf = NULL;
  errno = 0;
  CHECK (!write_zeros (TRAP_DST, 3 * 4096, &buf, 4096));
  CHECK_ERRNO (ENOSPC);
  CHECK_INT (trap_count (SYS_write, TRAP_DST), 2);   /* no third attempt */
  CHECK_INT (stat_of ("f").st_size, 4096);
}
