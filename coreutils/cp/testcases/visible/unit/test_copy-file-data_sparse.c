/* copy-file-data.c: sparse_copy.  */
#include "copy-file-data.c"
#include "unit.h"
#include "test_copy-file-data_trap.h"

SIGNATURE (sparse_copy, intmax_t, int, int, char **, idx_t, bool,
           char const *, char const *, count_t, off_t *, struct copy_debug *);

#include "sys-limits.h"

/* sparse_copy asks for COPY_MAX bytes per copy_file_range call; gnulib's
   copy_file_range wrapper then caps the system call at SYS_BUFSIZE_MAX.  */
#define COPY_MAX ((ssize_t) (MIN (SSIZE_MAX, SIZE_MAX) >> 30 << 30))
#define CFR_SYSCALL_MAX MIN (COPY_MAX, (ssize_t) SYS_BUFSIZE_MAX)

static int
open_src (char const *path)
{
  int fd = open (path, O_RDONLY);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", path, strerror (errno));
  return fd;
}

static int
open_dst (char const *path)
{
  int fd = open (path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", path, strerror (errno));
  return fd;
}

/* Byte-for-byte compare of two files.  */
static bool
same_content (char const *a, char const *b)
{
  struct stat sa = stat_of (a), sb = stat_of (b);
  if (sa.st_size != sb.st_size)
    return false;
  int fa = open (a, O_RDONLY), fb = open (b, O_RDONLY);
  char ba[4096], bb[4096];
  bool ok = true;
  for (;;)
    {
      ssize_t na = read (fa, ba, sizeof ba), nb = read (fb, bb, sizeof bb);
      if (na != nb || na < 0 || memcmp (ba, bb, na) != 0)
        { ok = false; break; }
      if (na == 0)
        break;
    }
  close (fa);
  close (fb);
  return ok;
}

static void
make_pattern (char const *path, off_t size)
{
  int fd = make_sized (path, 0);
  char blk[4096];
  for (off_t off = 0; off < size; off += sizeof blk)
    {
      for (size_t i = 0; i < sizeof blk; i++)
        blk[i] = 'a' + (off + i) % 23;
      size_t n = size - off < (off_t) sizeof blk ? size - off : sizeof blk;
      CHECK (pwrite (fd, blk, n, off) == (ssize_t) n);
    }
  close (fd);
}

/* ---------------- plain reads ---------------- */

TEST (sparse_copy_read_write_no_holes)
{
  make_pattern ("a", 10000);
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          NULL, &dbg), 10000);
  CHECK (buf != NULL);
  CHECK_INT ((uintptr_t) buf % getpagesize (), 0);
  CHECK_INT (dbg.offload, COPY_DEBUG_AVOIDED);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_NO);
  CHECK_INT (dbg.reflink, COPY_DEBUG_UNKNOWN);
  CHECK (same_content ("a", "b"));
  CHECK_INT (fd_pos (s), 10000);
  CHECK_INT (fd_pos (d), 10000);
  CHECK_STR (read_file ("err"), "");
}

TEST (sparse_copy_zero_blocks_written_without_hole_detection)
{
  int fd = make_sized ("a", 3 * 4096);
  put_bytes (fd, 4096, 4096, 'A');      /* pages 0 and 2: hole in source */
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          NULL, &dbg), 3 * 4096);
  CHECK (same_content ("a", "b"));
  CHECK_INT (stat_of ("b").st_blocks, 24);   /* zeros written as data */
}

TEST (sparse_copy_read_sizes_until_eof)
{
  make_pattern ("a", 5000);
  int fd = open_src ("a");
  trap_fds (fd, -1);
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (TRAP_SRC, d, &buf, 4096, false, "a", "b",
                          COUNT_MAX, NULL, &dbg), 5000);
  CHECK_INT (trap_count (SYS_read, TRAP_SRC), 3);
  CHECK_INT (trap_nth (SYS_read, TRAP_SRC, 0)->a[2], 4096);
  CHECK_INT (trap_nth (SYS_read, TRAP_SRC, 0)->ret, 4096);
  CHECK_INT (trap_nth (SYS_read, TRAP_SRC, 1)->ret, 904);
  CHECK_INT (trap_nth (SYS_read, TRAP_SRC, 2)->ret, 0);
  CHECK (trap_nth (SYS_read, TRAP_SRC, 0)->a[1] == (long) buf);
  CHECK_INT (trap_count (SYS_copy_file_range, TRAP_SRC), 0);
  CHECK (same_content ("a", "b"));
}

TEST (sparse_copy_max_n_read_limits_reads)
{
  make_pattern ("a", 10000);
  int fd = open_src ("a");
  trap_fds (fd, -1);
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (TRAP_SRC, d, &buf, 4096, false, "a", "b",
                          9000, NULL, &dbg), 9000);
  CHECK_INT (trap_count (SYS_read, TRAP_SRC), 3);   /* no EOF probe */
  CHECK_INT (trap_nth (SYS_read, TRAP_SRC, 2)->a[2], 808);
  CHECK_INT (stat_of ("b").st_size, 9000);
  CHECK_INT (fd_pos (fd), 9000);
  char *a = read_file ("a"), *b = read_file ("b");
  CHECK (memcmp (a, b, 9000) == 0);
}

TEST (sparse_copy_starts_at_current_offsets)
{
  write_file ("a", "0123456789", 0644);
  write_file ("b", "XYZ", 0644);
  int s = open_src ("a");
  int d = open ("b", O_WRONLY);
  CHECK_INT (lseek (s, 4, SEEK_SET), 4);
  CHECK_INT (lseek (d, 1, SEEK_SET), 1);
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", 3, NULL, &dbg), 3);
  CHECK_STR (read_file ("b"), "X456");
  CHECK_INT (fd_pos (s), 7);
}

TEST (sparse_copy_zero_max_does_nothing)
{
  write_file ("a", "data", 0644);
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, true, "a", "b", 0, NULL, &dbg), 0);
  CHECK (buf == NULL);
  CHECK_INT (dbg.offload, COPY_DEBUG_UNKNOWN);   /* loop never ran */
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_NO);
  CHECK_INT (stat_of ("b").st_size, 0);
  CHECK_INT (fd_pos (s), 0);
}

TEST (sparse_copy_reuses_given_buffer)
{
  write_file ("a", "hello world", 0644);
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = xalignalloc (getpagesize (), 64);
  char *orig = buf;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 64, false, "a", "b", COUNT_MAX,
                          NULL, &dbg), 11);
  CHECK (buf == orig);
  CHECK (memcmp (buf, "hello world", 11) == 0);
  CHECK_STR (read_file ("b"), "hello world");
}

TEST (sparse_copy_one_byte_buffer)
{
  write_file ("a", "abc", 0644);
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 1, false, "a", "b", COUNT_MAX,
                          NULL, &dbg), 3);
  CHECK_STR (read_file ("b"), "abc");
}

TEST (sparse_copy_empty_source)
{
  write_file ("a", "", 0644);
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          NULL, &dbg), 0);
  CHECK_INT (stat_of ("b").st_size, 0);
  off_t hs = 0;
  struct copy_debug dbg2 = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          &hs, &dbg2), 0);
  CHECK_INT (hs, 0);
  CHECK_INT (dbg2.sparse_detection, COPY_DEBUG_YES);
}

TEST (sparse_copy_pipe_source)
{
  int p[2];
  CHECK (pipe (p) == 0);
  CHECK_INT (write (p[1], "piped data", 10), 10);
  close (p[1]);
  int d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (p[0], d, &buf, 4096, true, "-", "b", COUNT_MAX,
                          NULL, &dbg), 10);
  CHECK_STR (read_file ("b"), "piped data");
  /* copy_file_range rejects pipes (EINVAL): fallback, marked unsupported */
  CHECK_INT (dbg.offload, COPY_DEBUG_UNSUPPORTED);
}

TEST (sparse_copy_read_error_directory)
{
  int s = open (".", O_RDONLY | O_DIRECTORY);
  int d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  errno = 0;
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "dir", "b", COUNT_MAX,
                          NULL, &dbg), -1);
  CHECK_ERRNO (EISDIR);
  CHECK_STR (read_file ("err"), "cp: error reading 'dir': Is a directory\n");
  CHECK_INT (stat_of ("b").st_size, 0);
}

static int nreads;
static bool
read_eintr_once (struct trap_call *c)
{
  if (c->nr == SYS_read && nreads++ == 0)
    {
      c->ret = -EINTR;
      return true;
    }
  return false;
}

TEST (sparse_copy_read_eintr_retried)
{
  write_file ("a", "retry me", 0644);
  int s = open_src ("a");
  trap_fds (s, -1);
  trap_hook = read_eintr_once;
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (sparse_copy (TRAP_SRC, d, &buf, 4096, false, "a", "b",
                          COUNT_MAX, NULL, &dbg), 8);
  CHECK_INT (trap_count (SYS_read, TRAP_SRC), 3);   /* EINTR, data, EOF */
  CHECK_STR (read_file ("b"), "retry me");
  CHECK_STR (read_file ("err"), "");
}

static bool
read_eio_second (struct trap_call *c)
{
  if (c->nr == SYS_read && nreads++ == 1)
    {
      c->ret = -EIO;
      return true;
    }
  if (c->nr == SYS_read)
    c->a[2] = 3;   /* short reads so a second read is needed */
  return false;
}

TEST (sparse_copy_read_eio_after_partial)
{
  write_file ("a", "abcdef", 0644);
  int s = open_src ("a");
  trap_fds (s, -1);
  trap_hook = read_eio_second;
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (sparse_copy (TRAP_SRC, d, &buf, 4096, false, "a", "b",
                          COUNT_MAX, NULL, &dbg), -1);
  CHECK_STR (read_file ("b"), "abc");   /* what was read got written */
  CHECK_STR (read_file ("err"), "cp: error reading 'a': Input/output error\n");
}

TEST (sparse_copy_write_error_dev_full)
{
  write_file ("a", "x", 0644);
  int s = open_src ("a");
  int d = open ("/dev/full", O_WRONLY);
  if (d < 0)
    SKIP ("/dev/full unavailable");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "/dev/full",
                          COUNT_MAX, NULL, &dbg), -1);
  CHECK_STR (read_file ("err"),
             "cp: error writing '/dev/full': No space left on device\n");
  CHECK_INT (fd_pos (s), 1);
}

TEST (sparse_copy_write_error_with_hole_detection)
{
  write_file ("a", "x", 0644);
  int s = open_src ("a");
  int d = open ("/dev/full", O_WRONLY);
  if (d < 0)
    SKIP ("/dev/full unavailable");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "/dev/full",
                          COUNT_MAX, &hs, &dbg), -1);
  CHECK_STR (read_file ("err"),
             "cp: error writing '/dev/full': No space left on device\n");
}

/* ---------------- copy_file_range offload ---------------- */

TEST (sparse_copy_offload_copies_everything)
{
  make_pattern ("a", 300000);
  int s = open_src ("a");
  trap_fds (s, -1);
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (TRAP_SRC, d, &buf, 4096, true, "a", "b",
                          COUNT_MAX, NULL, &dbg), 300000);
  CHECK_INT (dbg.offload, COPY_DEBUG_YES);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_NO);
  CHECK (buf == NULL);                         /* never needed a buffer */
  CHECK_INT (trap_count (SYS_read, TRAP_SRC), 0);
  int n = trap_count (SYS_copy_file_range, TRAP_SRC);
  CHECK (n >= 2);
  struct trap_call const *c = trap_nth (SYS_copy_file_range, TRAP_SRC, 0);
  CHECK_INT (c->a[1], 0);                      /* NULL offsets */
  CHECK_INT (c->a[2], d);
  CHECK_INT (c->a[3], 0);
  CHECK_INT (c->a[4], CFR_SYSCALL_MAX);
  CHECK_INT (c->a[5], 0);
  CHECK_INT (trap_nth (SYS_copy_file_range, TRAP_SRC, n - 1)->ret, 0);
  CHECK (same_content ("a", "b"));
  CHECK_INT (fd_pos (s), 300000);
  CHECK_INT (fd_pos (d), 300000);
}

TEST (sparse_copy_offload_limited_length)
{
  make_pattern ("a", 10000);
  int s = open_src ("a");
  trap_fds (s, -1);
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (TRAP_SRC, d, &buf, 4096, true, "a", "b",
                          3000, NULL, &dbg), 3000);
  CHECK_INT (trap_count (SYS_copy_file_range, TRAP_SRC), 1);
  CHECK_INT (trap_nth (SYS_copy_file_range, TRAP_SRC, 0)->a[4], 3000);
  CHECK_INT (trap_count (SYS_read, TRAP_SRC), 0);
  CHECK (buf == NULL);
  CHECK_INT (dbg.offload, COPY_DEBUG_YES);
  CHECK_INT (stat_of ("b").st_size, 3000);
  CHECK_INT (fd_pos (s), 3000);
}

TEST (sparse_copy_offload_empty_falls_back_to_read)
{
  write_file ("a", "", 0644);
  int s = open_src ("a");
  trap_fds (s, -1);
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (TRAP_SRC, d, &buf, 4096, true, "a", "b",
                          COUNT_MAX, NULL, &dbg), 0);
  CHECK_INT (trap_count (SYS_copy_file_range, TRAP_SRC), 1);
  CHECK_INT (trap_count (SYS_read, TRAP_SRC), 1);   /* /proc workaround */
  CHECK (buf != NULL);
  CHECK_INT (dbg.offload, COPY_DEBUG_UNKNOWN);
}

/* copy_file_range returning 0 for a non-empty file (as /proc files do):
   the read fallback copies the data.  */
static bool
cfr_zero (struct trap_call *c)
{
  if (c->nr == SYS_copy_file_range)
    {
      c->ret = 0;
      return true;
    }
  return false;
}

TEST (sparse_copy_offload_zero_like_proc_falls_back)
{
  write_file ("a", "procfs-like", 0644);
  int s = open_src ("a");
  trap_fds (s, -1);
  trap_hook = cfr_zero;
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (TRAP_SRC, d, &buf, 4096, true, "a", "b",
                          COUNT_MAX, NULL, &dbg), 11);
  CHECK_STR (read_file ("b"), "procfs-like");
  CHECK_INT (dbg.offload, COPY_DEBUG_UNKNOWN);
}

static int cfr_calls, cfr_err, cfr_err_at, cfr_chunk;
/* Copy_file_range calls: forward (at most cfr_chunk bytes if set) except
   call number cfr_err_at, which fails with cfr_err.  */
static bool
cfr_script (struct trap_call *c)
{
  if (c->nr != SYS_copy_file_range)
    return false;
  if (cfr_calls++ == cfr_err_at)
    {
      c->ret = -cfr_err;
      return true;
    }
  if (cfr_chunk && c->a[4] > cfr_chunk)
    c->a[4] = cfr_chunk;
  c->ret = trap_forward (c);
  return true;
}

static intmax_t
run_cfr (int err, int at, int chunk, struct copy_debug *dbg, char **buf)
{
  make_pattern ("a", 1000);
  int s = open_src ("a");
  trap_fds (s, -1);
  cfr_err = err;
  cfr_err_at = at;
  cfr_chunk = chunk;
  trap_hook = cfr_script;
  trap_install ();
  int d = open_dst ("b");
  *buf = NULL;
  capture (stderr, "err");
  return sparse_copy (TRAP_SRC, d, buf, 4096, true, "a", "b", COUNT_MAX,
                      NULL, dbg);
}

TEST (sparse_copy_offload_unsupported_first_falls_back)
{
  int errs[] = { EPERM, EXDEV, EOPNOTSUPP, ENOSYS, EINVAL, EBADF, ETXTBSY,
                 EACCES, ENOTTY };
  for (size_t i = 0; i < sizeof errs / sizeof *errs; i++)
    {
      pid_t p = fork ();
      if (p == 0)
        {
          struct copy_debug dbg = { 0 };
          char *buf;
          CHECK_INT (run_cfr (errs[i], 0, 0, &dbg, &buf), 1000);
          CHECK_INT (dbg.offload, COPY_DEBUG_UNSUPPORTED);
          CHECK (buf != NULL);
          CHECK (same_content ("a", "b"));
          CHECK_STR (read_file ("err"), "");
          CHECK_INT (trap_count (SYS_copy_file_range, TRAP_SRC), 1);
          UNIT_EXIT (0);
        }
      int w;
      waitpid (p, &w, 0);
      if (!WIFEXITED (w) || WEXITSTATUS (w) != 0)
        UNIT_FAIL ("errno %d (%s) not handled as unsupported", errs[i],
                   strerror (errs[i]));
    }
}

TEST (sparse_copy_offload_enoent_first_falls_back)
{
  struct copy_debug dbg = { 0 };
  char *buf;
  CHECK_INT (run_cfr (ENOENT, 0, 0, &dbg, &buf), 1000);
  CHECK_INT (dbg.offload, COPY_DEBUG_UNSUPPORTED);
  CHECK (same_content ("a", "b"));
  CHECK_STR (read_file ("err"), "");
}

TEST (sparse_copy_offload_efbig_falls_back_silently)
{
  struct copy_debug dbg = { 0 };
  char *buf;
  CHECK_INT (run_cfr (EFBIG, 0, 0, &dbg, &buf), 1000);
  CHECK_INT (dbg.offload, COPY_DEBUG_UNKNOWN);   /* not marked unsupported */
  CHECK (same_content ("a", "b"));
  CHECK_STR (read_file ("err"), "");
}

TEST (sparse_copy_offload_efbig_after_partial_falls_back)
{
  struct copy_debug dbg = { 0 };
  char *buf;
  CHECK_INT (run_cfr (EFBIG, 1, 300, &dbg, &buf), 1000);
  CHECK_INT (dbg.offload, COPY_DEBUG_YES);
  CHECK (same_content ("a", "b"));
}

TEST (sparse_copy_offload_eio_first_is_error)
{
  struct copy_debug dbg = { 0 };
  char *buf;
  errno = 0;
  CHECK_INT (run_cfr (EIO, 0, 0, &dbg, &buf), -1);
  CHECK_ERRNO (EIO);
  CHECK_INT (dbg.offload, COPY_DEBUG_UNSUPPORTED);
  CHECK (buf == NULL);
  CHECK_INT (stat_of ("b").st_size, 0);
  CHECK_STR (read_file ("err"),
             "cp: error copying 'a' to 'b': Input/output error\n");
}

TEST (sparse_copy_offload_eperm_after_partial_is_error)
{
  struct copy_debug dbg = { 0 };
  char *buf;
  CHECK_INT (run_cfr (EPERM, 1, 300, &dbg, &buf), -1);
  CHECK_INT (dbg.offload, COPY_DEBUG_UNSUPPORTED);
  CHECK_INT (stat_of ("b").st_size, 300);
  CHECK_STR (read_file ("err"),
             "cp: error copying 'a' to 'b': Operation not permitted\n");
}

TEST (sparse_copy_offload_enoent_after_partial_is_error)
{
  struct copy_debug dbg = { 0 };
  char *buf;
  CHECK_INT (run_cfr (ENOENT, 2, 300, &dbg, &buf), -1);
  CHECK_INT (stat_of ("b").st_size, 600);
  CHECK_STR (read_file ("err"),
             "cp: error copying 'a' to 'b': No such file or directory\n");
}

TEST (sparse_copy_offload_eintr_retried)
{
  struct copy_debug dbg = { 0 };
  char *buf;
  CHECK_INT (run_cfr (EINTR, 0, 0, &dbg, &buf), 1000);
  CHECK_INT (dbg.offload, COPY_DEBUG_YES);
  CHECK (buf == NULL);                      /* no read fallback */
  CHECK_INT (trap_count (SYS_read, TRAP_SRC), 0);
  /* EINTR, full copy, then 0 at EOF */
  CHECK_INT (trap_count (SYS_copy_file_range, TRAP_SRC), 3);
  CHECK_INT (trap_nth (SYS_copy_file_range, TRAP_SRC, 1)->a[4], CFR_SYSCALL_MAX);
  CHECK (same_content ("a", "b"));
  CHECK_STR (read_file ("err"), "");
}

TEST (sparse_copy_offload_in_chunks_then_eof)
{
  struct copy_debug dbg = { 0 };
  char *buf;
  CHECK_INT (run_cfr (0, -1, 300, &dbg, &buf), 1000);
  CHECK_INT (trap_count (SYS_copy_file_range, TRAP_SRC), 5);  /* 4 + EOF */
  CHECK_INT (trap_nth (SYS_copy_file_range, TRAP_SRC, 3)->ret, 100);
  CHECK_INT (dbg.offload, COPY_DEBUG_YES);
  CHECK (same_content ("a", "b"));
}

TEST (sparse_copy_offload_cross_filesystem_exdev)
{
  struct stat t, s;
  if (stat ("/dev/shm", &s) != 0 || stat (".", &t) != 0 || s.st_dev == t.st_dev)
    SKIP ("no second file system (/dev/shm) for a cross-device copy");
  make_pattern ("a", 5000);
  char dst[64];
  snprintf (dst, sizeof dst, "/dev/shm/cpunit-%d", (int) getpid ());
  int fs = open_src ("a");
  int fd = open (dst, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0)
    SKIP ("/dev/shm not writable");
  unlink (dst);
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (fs, fd, &buf, 4096, true, "a", dst, COUNT_MAX,
                          NULL, &dbg), 5000);
  CHECK_INT (fstat_of (fd).st_size, 5000);
  /* kernels >= 5.19 refuse cross-fs copy_file_range with EXDEV */
  CHECK (dbg.offload == COPY_DEBUG_UNSUPPORTED || dbg.offload == COPY_DEBUG_YES);
}

TEST (sparse_copy_hole_detection_disables_offload)
{
  make_pattern ("a", 1000);
  int s = open_src ("a");
  trap_fds (s, -1);
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (TRAP_SRC, d, &buf, 4096, true, "a", "b",
                          COUNT_MAX, &hs, &dbg), 1000);
  CHECK_INT (trap_count (SYS_copy_file_range, TRAP_SRC), 0);
  CHECK_INT (dbg.offload, COPY_DEBUG_AVOIDED);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_YES);
  CHECK_INT (hs, 0);
  CHECK (same_content ("a", "b"));
}

/* ---------------- debug->sparse_detection transitions ---------------- */

static enum copy_debug_val
detection_after (enum copy_debug_val start, bool holes)
{
  write_file ("a", "z", 0644);
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { COPY_DEBUG_UNKNOWN, COPY_DEBUG_UNKNOWN, start };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          holes ? &hs : NULL, &dbg), 1);
  CHECK_INT (dbg.reflink, COPY_DEBUG_UNKNOWN);
  close (s);
  close (d);
  return dbg.sparse_detection;
}

TEST (sparse_copy_debug_sparse_detection)
{
  CHECK_INT (detection_after (COPY_DEBUG_UNKNOWN, true), COPY_DEBUG_YES);
  CHECK_INT (detection_after (COPY_DEBUG_UNKNOWN, false), COPY_DEBUG_NO);
  CHECK_INT (detection_after (COPY_DEBUG_EXTERNAL, true),
             COPY_DEBUG_EXTERNAL_INTERNAL);
  CHECK_INT (detection_after (COPY_DEBUG_EXTERNAL, false), COPY_DEBUG_EXTERNAL);
  CHECK_INT (detection_after (COPY_DEBUG_YES, false), COPY_DEBUG_YES);
  CHECK_INT (detection_after (COPY_DEBUG_NO, true), COPY_DEBUG_NO);
  CHECK_INT (detection_after (COPY_DEBUG_EXTERNAL_INTERNAL, true),
             COPY_DEBUG_EXTERNAL_INTERNAL);
}

/* ---------------- hole detection ---------------- */

TEST (sparse_copy_all_zeros_becomes_pending_hole)
{
  int fd = make_sized ("a", 0);
  put_bytes (fd, 0, 8192, '\0');
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          &hs, &dbg), 8192);
  CHECK_INT (hs, 8192);
  CHECK_INT (stat_of ("b").st_size, 0);   /* nothing written, no seek */
  CHECK_INT (fd_pos (d), 0);
}

TEST (sparse_copy_data_then_zeros)
{
  int fd = make_sized ("a", 1536);
  put_bytes (fd, 0, 512, 'A');
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          &hs, &dbg), 1536);
  CHECK_INT (hs, 1024);
  CHECK_INT (stat_of ("b").st_size, 512);
  CHECK (region_is ("b", 0, 512, 'A'));
  CHECK_INT (fd_pos (d), 512);
}

TEST (sparse_copy_zeros_then_data_creates_hole)
{
  int fd = make_sized ("a", 8192);
  put_bytes (fd, 4096, 4096, 'A');
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 8192, false, "a", "b", COUNT_MAX,
                          &hs, &dbg), 8192);
  CHECK_INT (hs, 0);
  CHECK_INT (stat_of ("b").st_size, 8192);
  CHECK (region_is ("b", 0, 4096, '\0'));
  CHECK (region_is ("b", 4096, 4096, 'A'));
  CHECK_INT (seek_of ("b", 0, SEEK_DATA), 4096);
  CHECK_INT (stat_of ("b").st_blocks, 8);
  CHECK_INT (fd_pos (d), 8192);
}

TEST (sparse_copy_zero_then_two_data_chunks)
{
  int fd = make_sized ("a", 1536);
  put_bytes (fd, 512, 512, 'A');
  put_bytes (fd, 1024, 512, 'B');
  int s = open_src ("a"), d = open_dst ("b");
  trap_fds (-1, d);
  trap_install ();
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, TRAP_DST, &buf, 4096, false, "a", "b",
                          COUNT_MAX, &hs, &dbg), 1536);
  CHECK_INT (hs, 0);
  /* one seek over the hole, then the two data chunks coalesced in one write */
  CHECK_INT (trap_count (SYS_lseek, TRAP_DST), 1);
  CHECK_INT (trap_nth (SYS_lseek, TRAP_DST, 0)->a[1], 512);
  CHECK_INT (trap_count (SYS_write, TRAP_DST), 1);
  CHECK_INT (trap_nth (SYS_write, TRAP_DST, 0)->a[2], 1024);
  CHECK (region_is ("b", 0, 512, '\0'));
  CHECK (region_is ("b", 512, 512, 'A'));
  CHECK (region_is ("b", 1024, 512, 'B'));
}

TEST (sparse_copy_data_zero_data_writes)
{
  int fd = make_sized ("a", 1536);
  put_bytes (fd, 0, 512, 'A');
  put_bytes (fd, 1024, 512, 'B');
  int s = open_src ("a"), d = open_dst ("b");
  trap_fds (-1, d);
  trap_install ();
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, TRAP_DST, &buf, 4096, false, "a", "b",
                          COUNT_MAX, &hs, &dbg), 1536);
  CHECK_INT (hs, 0);
  CHECK_INT (trap_count (SYS_write, TRAP_DST), 2);
  CHECK_INT (trap_nth (SYS_write, TRAP_DST, 0)->a[2], 512);
  CHECK_INT (trap_nth (SYS_write, TRAP_DST, 1)->a[2], 512);
  CHECK_INT (trap_count (SYS_lseek, TRAP_DST), 1);
  CHECK_INT (trap_nth (SYS_lseek, TRAP_DST, 0)->a[1], 512);   /* SEEK_CUR +512 */
  CHECK_INT (stat_of ("b").st_size, 1536);
  CHECK (region_is ("b", 512, 512, '\0'));
  CHECK (region_is ("b", 1024, 512, 'B'));
}

TEST (sparse_copy_odd_tail_chunk)
{
  int fd = make_sized ("a", 700);
  put_bytes (fd, 0, 700, 'A');
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          &hs, &dbg), 700);
  CHECK_INT (hs, 0);
  CHECK_INT (stat_of ("b").st_size, 700);
  CHECK (region_is ("b", 0, 700, 'A'));
}

TEST (sparse_copy_single_nonzero_byte_is_data)
{
  int fd = make_sized ("a", 1024);
  put_bytes (fd, 1023, 1, 'x');
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          &hs, &dbg), 1024);
  CHECK_INT (hs, 0);
  CHECK_INT (stat_of ("b").st_size, 1024);
  CHECK (region_is ("b", 0, 1023, '\0'));
  CHECK (region_is ("b", 1023, 1, 'x'));
}

TEST (sparse_copy_pending_hole_carried_in_then_data)
{
  write_file ("a", "DATA", 0644);
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 4096;   /* a hole left pending by an earlier call */
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          &hs, &dbg), 4);
  CHECK_INT (hs, 0);
  CHECK_INT (stat_of ("b").st_size, 4100);
  CHECK (region_is ("b", 0, 4096, '\0'));
  CHECK_INT (seek_of ("b", 0, SEEK_DATA), 4096);
  char *b = read_file ("b");
  CHECK (memcmp (b + 4096, "DATA", 4) == 0);
}

TEST (sparse_copy_pending_hole_carried_in_then_zeros)
{
  int fd = make_sized ("a", 1000);
  (void) fd;
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 4096;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          &hs, &dbg), 1000);
  CHECK_INT (hs, 5096);
  CHECK_INT (stat_of ("b").st_size, 0);
}

TEST (sparse_copy_pending_hole_kept_when_nothing_read)
{
  write_file ("a", "", 0644);
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 777;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          &hs, &dbg), 0);
  CHECK_INT (hs, 777);
}

TEST (sparse_copy_holes_across_reads)
{
  /* A(4K) 0(8K) B(4K) 0(100): buffer of 4K, so runs span several reads */
  int fd = make_sized ("a", 16384 + 100);
  put_bytes (fd, 0, 4096, 'A');
  put_bytes (fd, 12288, 4096, 'B');
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "a", "b", COUNT_MAX,
                          &hs, &dbg), 16484);
  CHECK_INT (hs, 100);
  CHECK_INT (stat_of ("b").st_size, 16384);
  CHECK (region_is ("b", 0, 4096, 'A'));
  CHECK (region_is ("b", 4096, 8192, '\0'));
  CHECK (region_is ("b", 12288, 4096, 'B'));
  CHECK_INT (seek_of ("b", 0, SEEK_HOLE), 4096);
  CHECK_INT (seek_of ("b", 4096, SEEK_DATA), 12288);
  CHECK_INT (stat_of ("b").st_blocks, 16);
}

TEST (sparse_copy_hole_size_overflow)
{
  int fd = make_sized ("a", 512);
  (void) fd;
  int s = open_src ("a"), d = open_dst ("b");
  char *buf = NULL;
  off_t hs = TYPE_MAXIMUM (off_t) - 100;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "src", "b", COUNT_MAX,
                          &hs, &dbg), -1);
  CHECK_STR (read_file ("err"), "cp: overflow reading 'src'\n");
  CHECK_INT (stat_of ("b").st_size, 0);
}

/* create_hole fails (the destination cannot seek): the error is diagnosed,
   but sparse_copy then does "return false" in a function returning a byte
   count, i.e. it reports success with 0 bytes copied.  */
TEST_XFAIL (sparse_copy_create_hole_failure_returns_minus_one,
            "sparse_copy returns false (0, a success count) instead of -1 "
            "when create_hole fails (copy-file-data.c:238)")
{
  int fd = make_sized ("a", 1024);
  put_bytes (fd, 512, 512, 'A');
  int s = open_src ("a");
  int p[2];
  CHECK (pipe (p) == 0);
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  int saved_err = dup (2);
  capture (stderr, "err");
  intmax_t r = sparse_copy (s, p[1], &buf, 4096, false, "a", "pipe",
                            COUNT_MAX, &hs, &dbg);
  CHECK_STR (read_file ("err"), "cp: cannot lseek 'pipe': Illegal seek\n");
  dup2 (saved_err, 2);
  CHECK_INT (r, -1);
}

/* The same failure through a regular destination whose punch fails.  */
static bool
dst_fallocate_eio (struct trap_call *c)
{
  if (c->nr == SYS_fallocate)
    {
      c->ret = -EIO;
      return true;
    }
  return false;
}

TEST_XFAIL (sparse_copy_punch_failure_returns_minus_one,
            "sparse_copy returns false (0) instead of -1 when create_hole's "
            "punch_hole fails (copy-file-data.c:238)")
{
  int fd = make_sized ("a", 8192);
  put_bytes (fd, 4096, 4096, 'A');
  int s = open_src ("a"), d = open_dst ("b");
  trap_fds (-1, d);
  trap_hook = dst_fallocate_eio;
  trap_install ();
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  int saved_err = dup (2);
  capture (stderr, "err");
  intmax_t r = sparse_copy (s, TRAP_DST, &buf, 8192, false, "a", "b",
                            COUNT_MAX, &hs, &dbg);
  CHECK_STR (read_file ("err"),
             "cp: error deallocating 'b': Input/output error\n");
  CHECK_INT (stat_of ("b").st_size, 0);   /* the data was never written */
  dup2 (saved_err, 2);
  CHECK_INT (r, -1);
}
