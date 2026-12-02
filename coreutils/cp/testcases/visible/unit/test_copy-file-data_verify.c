/* copy-file-data.c: extra cases found by mutation testing (lseek_copy
   boundary branches, ...).  */
#include "copy-file-data.c"
#include "unit.h"
#include "test_copy-file-data_trap.h"

SIGNATURE (lseek_copy, off_t, int, int, char **, idx_t, off_t, count_t,
           struct scan_inference const *, off_t, enum Sparse_type, bool,
           char const *, char const *, off_t *, struct copy_debug *);

SIGNATURE (sparse_copy, intmax_t, int, int, char **, idx_t, bool,
           char const *, char const *, count_t, off_t *, struct copy_debug *);
SIGNATURE (infer_scantype, enum scantype, int, struct stat const *, off_t,
           struct scan_inference *);
SIGNATURE (copy_file_data, intmax_t, int, struct stat const *, off_t,
           char const *, int, struct stat const *, off_t, char const *,
           count_t, struct cp_options const *, struct copy_debug *);

/* free is interposed (forwarding to glibc) so a test can see whether
   copy_file_data releases its I/O buffer.  */
extern void __libc_free (void *);
#define FREES_MAX 4096
static void *frees[FREES_MAX];
static int n_frees;
void
free (void *p)
{
  if (p && n_frees < FREES_MAX)
    frees[n_frees++] = p;
  __libc_free (p);
}
static bool
was_freed (void const *p)
{
  for (int i = 0; i < n_frees; i++)
    if (frees[i] == p)
      return true;
  return false;
}

#define K 1024
#define MIB (1 << 20)

static int
open_dst (char const *path)
{
  int fd = open (path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", path, strerror (errno));
  return fd;
}

/* "a": 1 MiB with data B at [512K,516K) only.  */
static int
leading_hole (void)
{
  int fd = make_sized ("a", MIB);
  put_bytes (fd, 512 * K, 4 * K, 'B');
  return fd;
}

static int
count_whence (int whence)
{
  int n = 0;
  for (int i = 0; trap_nth (SYS_lseek, TRAP_SRC, i); i++)
    n += trap_nth (SYS_lseek, TRAP_SRC, i)->a[2] == whence;
  return n;
}

/* The first SEEK_HOLE fails with ENXIO; SEEK_END reports seek_end_value
   when that is nonnegative.  */
static off_t seek_end_value = -1;
static bool first_hole_enxio_done;
static bool
first_hole_enxio (struct trap_call *c)
{
  if (c->nr != SYS_lseek)
    return false;
  if (c->a[2] == SEEK_HOLE && !first_hole_enxio_done)
    {
      first_hole_enxio_done = true;
      c->ret = -ENXIO;
      return true;
    }
  if (c->a[2] == SEEK_END && seek_end_value >= 0)
    {
      c->ret = seek_end_value;
      return true;
    }
  return false;
}

/* lseek_copy of leading_hole() from 0, with the scan inference taken for
   real, the given stale total size and IBYTES, and the first SEEK_HOLE
   failing with ENXIO.  */
static off_t
run_enxio (off_t total, count_t ibytes, off_t *hs, struct copy_debug *dbg)
{
  int fd = leading_hole ();
  struct stat st = fstat_of (fd);
  struct scan_inference si;
  CHECK_INT (infer_scantype (fd, &st, 0, &si), LSEEK_SCANTYPE);
  CHECK_INT (si.ext_start, 512 * K);
  trap_fds (fd, -1);
  trap_hook = first_hole_enxio;
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  capture (stderr, "err");
  off_t r = lseek_copy (TRAP_SRC, d, &buf, 4096, 0, ibytes, &si, total,
                        SPARSE_AUTO, false, "a", "b", hs, dbg);
  close (d);
  return r;
}

/* ENXIO from SEEK_HOLE when the stale size equals the extent start
   exactly (ext_end <= ext_start, the boundary): the current size is
   fetched with SEEK_END and the extent runs to it.  */
TEST (lseek_copy_enxio_size_equal_to_extent_start_rechecks_size)
{
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (run_enxio (512 * K, COUNT_MAX, &hs, &dbg), MIB);
  CHECK_INT (hs, 0);
  CHECK_INT (count_whence (SEEK_END), 1);
  CHECK_INT (stat_of ("b").st_size, MIB);
  CHECK (region_is ("b", 0, 512 * K, '\0'));
  CHECK (region_is ("b", 512 * K, 4 * K, 'B'));
  CHECK (region_is ("b", 516 * K, MIB - 516 * K, '\0'));
  /* the trailing zeros were copied as data (one extent up to SEEK_END) */
  CHECK_INT (seek_of ("b", 0, SEEK_DATA), 512 * K);
  CHECK_INT (seek_of ("b", 512 * K, SEEK_HOLE), MIB);
  CHECK_STR (read_file ("err"), "");
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_EXTERNAL);
}

/* The size fetched with SEEK_END after the file "grew" is still bounded
   by src_pos + IBYTES.  */
TEST (lseek_copy_grown_size_bounded_by_ibytes)
{
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (run_enxio (4 * K, 600 * K, &hs, &dbg), 600 * K);
  CHECK_INT (hs, 0);
  CHECK_INT (count_whence (SEEK_END), 1);
  CHECK_INT (stat_of ("b").st_size, 600 * K);
  CHECK (region_is ("b", 512 * K, 4 * K, 'B'));
  CHECK (region_is ("b", 516 * K, 600 * K - 516 * K, '\0'));
  CHECK_STR (read_file ("err"), "");
}

/* SEEK_END reports exactly the extent start (the file shrank back to it):
   nothing more is copied, and the whole input becomes the trailing hole. */
TEST (lseek_copy_regrown_size_equal_to_extent_start_stops)
{
  seek_end_value = 512 * K;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (run_enxio (4 * K, COUNT_MAX, &hs, &dbg), 512 * K);
  CHECK_INT (hs, 512 * K);
  CHECK_INT (count_whence (SEEK_END), 1);
  CHECK_INT (count_whence (SEEK_SET), 0);     /* no extent was visited */
  CHECK_INT (trap_count (SYS_read, TRAP_SRC), 0);
  CHECK_INT (stat_of ("b").st_size, 0);
  CHECK_STR (read_file ("err"), "");
}

/* The scan inference is used for the first extent only: with a stale
   inference that claims an empty extent at SRC_POS, the next extent found
   at that same offset by SEEK_DATA is measured with SEEK_HOLE (reusing the
   inference would loop forever).  */
TEST (lseek_copy_scan_inference_used_once)
{
  alarm (5);
  int s = make_sized ("a", 8 * K);
  put_bytes (s, 0, 4 * K, 'A');
  struct scan_inference si = { 0, 0 };
  trap_fds (s, -1);
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (TRAP_SRC, d, &buf, 4096, 0, COUNT_MAX, &si, 8 * K,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), 8 * K);
  CHECK_INT (hs, 4 * K);
  CHECK_INT (count_whence (SEEK_HOLE), 1);
  CHECK_INT (trap_nth (SYS_lseek, TRAP_SRC, 0)->a[2], SEEK_SET);
  CHECK_INT (stat_of ("b").st_size, 4 * K);
  CHECK (region_is ("b", 0, 4 * K, 'A'));
}

/* The input is shorter than the extent being copied (it shrank after the
   scan): the result is the size actually reached, not the stale size.
   (*hole_size in this case is the subject of the XFAIL tests in
   test_copy-file-data_lseek.c; it is deliberately not asserted here.)  */
TEST (lseek_copy_shrunk_input_returns_bytes_read)
{
  int s = make_sized ("a", 0);
  put_bytes (s, 0, 4 * K, 'A');
  struct scan_inference si = { 0, 8 * K };   /* as if the file were 8K */
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, 8 * K,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), 4 * K);
  CHECK_INT (stat_of ("b").st_size, 4 * K);
  CHECK (region_is ("b", 0, 4 * K, 'A'));
  CHECK_INT (fd_pos (s), 4 * K);
  CHECK_INT (fd_pos (d), 4 * K);
  CHECK_STR (read_file ("err"), "");
}

/* Same with a nonzero start and --sparse=always: the input was truncated
   at the start of its only extent, so the result is that offset minus
   SRC_POS.  */
TEST (lseek_copy_always_truncated_input_result)
{
  int s = leading_hole ();
  struct stat st = fstat_of (s);
  struct scan_inference si;
  CHECK_INT (infer_scantype (s, &st, 4 * K, &si), LSEEK_SCANTYPE);
  CHECK_INT (si.ext_start, 512 * K);
  CHECK (ftruncate (s, 512 * K) == 0);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 4 * K, COUNT_MAX, &si, MIB,
                         SPARSE_ALWAYS, false, "a", "b", &hs, &dbg),
             508 * K);
  CHECK_INT (stat_of ("b").st_size, 0);
  CHECK_INT (fd_pos (s), 512 * K);
}

/* ---------------- infer_scantype ---------------- */

static bool
seek_hole_zero (struct trap_call *c)
{
  if (c->nr == SYS_lseek && c->a[2] == SEEK_HOLE)
    {
      c->ret = 0;
      return true;
    }
  return false;
}

/* SEEK_HOLE reporting offset 0 (nonnegative, below the size) is a valid
   answer: LSEEK_SCANTYPE with hole_start 0.  */
TEST (infer_scantype_seek_hole_at_zero_is_lseek)
{
  int fd = make_sized ("a", MIB);
  put_bytes (fd, 0, 4 * K, 'A');
  struct stat st = fstat_of (fd);
  trap_fds (fd, -1);
  trap_hook = seek_hole_zero;
  trap_install ();
  struct scan_inference si = { -7, -7 };
  CHECK_INT (infer_scantype (TRAP_SRC, &st, 0, &si), LSEEK_SCANTYPE);
  CHECK_INT (si.ext_start, 0);
  CHECK_INT (si.hole_start, 0);
  CHECK_INT (trap_count (SYS_lseek, TRAP_SRC), 2);
}

/* ---------------- copy_file_data: buffer size and release ---------------- */

static struct cp_options
opts (enum Sparse_type sparse, enum Reflink_type reflink)
{
  struct cp_options x;
  memset (&x, 0, sizeof x);
  x.sparse_mode = sparse;
  x.reflink_mode = reflink;
  return x;
}

/* Copy 6 bytes from a pipe whose stat claims a regular file of FAKE_SIZE
   bytes (as /proc files claim 0) to "b"; return the first read() length
   and store the buffer address it used in *BUFP.  */
static long
pipe_as_regular (off_t fake_size, long *bufp)
{
  int p[2];
  CHECK (pipe (p) == 0);
  CHECK_INT (write (p[1], "buffer", 6), 6);
  close (p[1]);
  trap_fds (p[0], -1);
  trap_install ();
  trap_n = 0;
  int d = open_dst ("b");
  struct stat ist = fstat_of (p[0]), ost = fstat_of (d);
  ist.st_mode = S_IFREG | 0644;
  ist.st_blksize = 4096;
  ist.st_size = fake_size;
  ist.st_blocks = (fake_size + 511) / 512;   /* dense: PLAIN_SCANTYPE */
  ost.st_blksize = 4096;
  struct cp_options x = opts (SPARSE_AUTO, REFLINK_NEVER);
  struct copy_debug dbg = { 0 };
  n_frees = 0;
  CHECK_INT (copy_file_data (TRAP_SRC, &ist, -1, "a", d, &ost, 0, "b",
                             COUNT_MAX, &x, &dbg), 6);
  CHECK_STR (read_file ("b"), "buffer");
  CHECK_INT (dbg.offload, COPY_DEBUG_AVOIDED);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_NO);
  struct trap_call const *c = trap_nth (SYS_read, TRAP_SRC, 0);
  CHECK (c);
  *bufp = c->a[1];
  return c->a[2];
}

/* A regular input claiming size 0 (procfs-like) still gets a full block
   buffer: size + 1 = 1, rounded up to the 256 KiB block lcm.  */
TEST (copy_file_data_regular_size_zero_still_copies)
{
  long b;
  CHECK_INT (pipe_as_regular (0, &b), 262144);
}

/* An input exactly one block (262144) long is not "smaller than the
   buffer", so the buffer stays one block rather than growing to two.  */
TEST (copy_file_data_input_exactly_buffer_size)
{
  long b;
  CHECK_INT (pipe_as_regular (262144, &b), 262144);
  CHECK_INT (pipe_as_regular (262143, &b), 262144);
}

/* The lazily allocated I/O buffer is freed before returning.  */
TEST (copy_file_data_frees_buffer)
{
  long b;
  pipe_as_regular (10, &b);
  CHECK (b != 0);
  CHECK (was_freed ((void *) b));
}

/* ---------------- lseek_copy: holes between later extents ---------------- */

/* A leading hole and two extents: the hole before the second extent is
   measured from the end of the first extent, not from SRC_POS.  */
TEST (lseek_copy_hole_between_second_and_third_extent)
{
  int s = make_sized ("a", MIB);
  put_bytes (s, 64 * K, 4 * K, 'A');
  put_bytes (s, 512 * K, 4 * K, 'B');
  struct stat st = fstat_of (s);
  struct scan_inference si;
  CHECK_INT (infer_scantype (s, &st, 0, &si), LSEEK_SCANTYPE);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), MIB);
  CHECK_INT (hs, MIB - 516 * K);
  CHECK_INT (stat_of ("b").st_size, 516 * K);
  CHECK_INT (fd_pos (d), 516 * K);
  CHECK (region_is ("b", 0, 64 * K, '\0'));
  CHECK (region_is ("b", 64 * K, 4 * K, 'A'));
  CHECK (region_is ("b", 68 * K, 444 * K, '\0'));
  CHECK (region_is ("b", 512 * K, 4 * K, 'B'));
  CHECK_INT (seek_of ("b", 0, SEEK_DATA), 64 * K);
  CHECK_INT (seek_of ("b", 64 * K, SEEK_HOLE), 68 * K);
  CHECK_INT (seek_of ("b", 68 * K, SEEK_DATA), 512 * K);
}

/* ---------------- sparse_copy: overflow message ---------------- */

/* The overflow diagnostic carries no errno text even when errno happens
   to be nonzero.  */
TEST (sparse_copy_overflow_message_ignores_stale_errno)
{
  int fd = make_sized ("a", 512);
  close (fd);
  int s = open ("a", O_RDONLY), d = open_dst ("b");
  char *buf = xalignalloc (getpagesize (), 4096);
  off_t hs = TYPE_MAXIMUM (off_t) - 100;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  errno = EIO;
  CHECK_INT (sparse_copy (s, d, &buf, 4096, false, "src", "b", COUNT_MAX,
                          &hs, &dbg), -1);
  CHECK_STR (read_file ("err"), "cp: overflow reading 'src'\n");
  CHECK_INT (hs, TYPE_MAXIMUM (off_t) - 100);   /* not updated on failure */
}

/* ---------------- copy_file_data: lseek path details ---------------- */

/* IBYTES limits an extent-based (LSEEK_SCANTYPE) copy too.  */
TEST (copy_file_data_lseek_copy_respects_ibytes)
{
  int fd = make_sized ("a", MIB);
  put_bytes (fd, 0, 4 * K, 'A');
  put_bytes (fd, 512 * K, 200 * K, 'B');
  close (fd);
  int s = open ("a", O_RDONLY), d = open_dst ("b");
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  struct cp_options x = opts (SPARSE_AUTO, REFLINK_NEVER);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_file_data (s, &ist, 0, "a", d, &ost, 0, "b", 600 * K,
                             &x, &dbg), 600 * K);
  CHECK_INT (stat_of ("b").st_size, 600 * K);
  CHECK (region_is ("b", 0, 4 * K, 'A'));
  CHECK (region_is ("b", 4 * K, 508 * K, '\0'));
  CHECK (region_is ("b", 512 * K, 88 * K, 'B'));
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_EXTERNAL);
}

static bool
src_read_eio (struct trap_call *c)
{
  if (c->nr == SYS_read && c->a[0] == TRAP_SRC)
    {
      c->ret = -EIO;
      return true;
    }
  return false;
}

/* --sparse=always: a leading hole is pending in hole_size when the
   extent's read fails; the failed copy must not then try to extend the
   output by that hole.  */
TEST (copy_file_data_failure_with_pending_hole_does_not_extend)
{
  int fd = leading_hole ();
  close (fd);
  int s = open ("a", O_RDONLY), d = open_dst ("b");
  trap_fds (s, d);
  trap_hook = src_read_eio;
  trap_install ();
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  struct cp_options x = opts (SPARSE_ALWAYS, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (copy_file_data (TRAP_SRC, &ist, 0, "a", TRAP_DST, &ost, 0, "b",
                             COUNT_MAX, &x, &dbg), -1);
  CHECK_STR (read_file ("err"), "cp: error reading 'a': Input/output error\n");
  CHECK_INT (trap_count (SYS_ftruncate, TRAP_DST), 0);
  CHECK_INT (trap_count (SYS_fallocate, TRAP_DST), 0);
  CHECK_INT (trap_count (SYS_write, TRAP_DST), 0);
  CHECK_INT (stat_of ("b").st_size, 0);
}
