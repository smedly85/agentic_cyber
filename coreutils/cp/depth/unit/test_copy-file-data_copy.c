/* copy-file-data.c: copy_file_data.  */
#include "copy-file-data.c"
#include "unit.h"
#include "test_copy-file-data_trap.h"

SIGNATURE (copy_file_data, intmax_t, int, struct stat const *, off_t,
           char const *, int, struct stat const *, off_t, char const *,
           count_t, struct cp_options const *, struct copy_debug *);

#define K 1024
#define MIB (1 << 20)

static struct cp_options
opts (enum Sparse_type sparse, enum Reflink_type reflink)
{
  struct cp_options x;
  memset (&x, 0, sizeof x);
  x.sparse_mode = sparse;
  x.reflink_mode = reflink;
  return x;
}

static int
open_dst (char const *path)
{
  int fd = open (path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", path, strerror (errno));
  return fd;
}

static int
open_src (char const *path)
{
  int fd = open (path, O_RDONLY);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", path, strerror (errno));
  return fd;
}

/* Copy "a" to "b" from offset 0 to the end with options X.  */
static intmax_t
copy_ab (struct cp_options const *x, struct copy_debug *dbg)
{
  int s = open_src ("a"), d = open_dst ("b");
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  intmax_t r = copy_file_data (s, &ist, 0, "a", d, &ost, 0, "b", COUNT_MAX,
                               x, dbg);
  close (s);
  close (d);
  return r;
}

/* "a": 1 MiB, data A at [0,4K) and B at [512K,516K), trailing hole.  */
static void
sparse_src (void)
{
  int fd = make_sized ("a", MIB);
  put_bytes (fd, 0, 4 * K, 'A');
  put_bytes (fd, 512 * K, 4 * K, 'B');
  close (fd);
}

/* "a": 16K of explicit (allocated) data: A, zeros, zeros, B... */
static void
dense_with_zeros (off_t size)
{
  int fd = make_sized ("a", 0);
  put_bytes (fd, 0, size, '\0');
  put_bytes (fd, 0, 4 * K, 'A');
  close (fd);
}

static void
check_sparse_copy_of_sparse_src (void)
{
  CHECK_INT (stat_of ("b").st_size, MIB);
  CHECK (region_is ("b", 0, 4 * K, 'A'));
  CHECK (region_is ("b", 4 * K, 508 * K, '\0'));
  CHECK (region_is ("b", 512 * K, 4 * K, 'B'));
  CHECK (region_is ("b", 516 * K, MIB - 516 * K, '\0'));
}

/* ---------------- plain copies ---------------- */

TEST (copy_file_data_dense_auto)
{
  int fd = make_sized ("a", 0);
  put_bytes (fd, 0, 300000, 'q');
  close (fd);
  struct cp_options x = opts (SPARSE_AUTO, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (copy_ab (&x, &dbg), 300000);
  CHECK_INT (stat_of ("b").st_size, 300000);
  CHECK (region_is ("b", 0, 300000, 'q'));
  CHECK_INT (dbg.offload, COPY_DEBUG_YES);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_NO);
  CHECK_INT (dbg.reflink, COPY_DEBUG_UNKNOWN);
  CHECK_STR (read_file ("err"), "");
}

TEST (copy_file_data_empty)
{
  write_file ("a", "", 0644);
  struct cp_options x = opts (SPARSE_ALWAYS, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_ab (&x, &dbg), 0);
  CHECK_INT (stat_of ("b").st_size, 0);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_YES);
}

TEST (copy_file_data_reflink_never_avoids_offload)
{
  write_file ("a", "no offload please", 0644);
  struct cp_options x = opts (SPARSE_AUTO, REFLINK_NEVER);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_ab (&x, &dbg), 17);
  CHECK_STR (read_file ("b"), "no offload please");
  CHECK_INT (dbg.offload, COPY_DEBUG_AVOIDED);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_NO);
}

TEST (copy_file_data_subrange_and_offsets)
{
  write_file ("a", "0123456789", 0644);
  write_file ("b", "XY", 0644);
  int s = open_src ("a");
  int d = open ("b", O_WRONLY);
  CHECK_INT (lseek (s, 3, SEEK_SET), 3);
  CHECK_INT (lseek (d, 2, SEEK_SET), 2);
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  struct cp_options x = opts (SPARSE_AUTO, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_file_data (s, &ist, 3, "a", d, &ost, 2, "b", 4, &x, &dbg), 4);
  CHECK_STR (read_file ("b"), "XY3456");
}

TEST (copy_file_data_pipe_source)
{
  int p[2];
  CHECK (pipe (p) == 0);
  CHECK_INT (write (p[1], "from a pipe", 11), 11);
  close (p[1]);
  int d = open_dst ("b");
  struct stat ist = fstat_of (p[0]), ost = fstat_of (d);
  struct cp_options x = opts (SPARSE_AUTO, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_file_data (p[0], &ist, -1, "-", d, &ost, 0, "b", COUNT_MAX,
                             &x, &dbg), 11);
  CHECK_STR (read_file ("b"), "from a pipe");
  CHECK_INT (dbg.offload, COPY_DEBUG_UNSUPPORTED);
}

TEST (copy_file_data_read_error)
{
  int s = open (".", O_RDONLY | O_DIRECTORY);
  int d = open_dst ("b");
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  struct cp_options x = opts (SPARSE_ALWAYS, REFLINK_NEVER);
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (copy_file_data (s, &ist, 0, "dir", d, &ost, 0, "b", COUNT_MAX,
                             &x, &dbg), -1);
  CHECK_STR (read_file ("err"), "cp: error reading 'dir': Is a directory\n");
  CHECK_INT (stat_of ("b").st_size, 0);
}

TEST (copy_file_data_scan_error)
{
  int p[2];
  CHECK (pipe (p) == 0);
  CHECK_INT (write (p[1], "x", 1), 1);
  int d = open_dst ("b");
  struct stat ist = { 0 }, ost = fstat_of (d);
  ist.st_mode = S_IFREG | 0644;    /* claims to be a sparse regular file */
  ist.st_size = MIB;
  ist.st_blocks = 0;
  struct cp_options x = opts (SPARSE_AUTO, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  errno = 0;
  CHECK_INT (copy_file_data (p[0], &ist, 0, "in", d, &ost, 0, "b", COUNT_MAX,
                             &x, &dbg), -1);
  CHECK_ERRNO (ESPIPE);
  CHECK_STR (read_file ("err"), "cp: cannot lseek 'in': Illegal seek\n");
  CHECK_INT (stat_of ("b").st_size, 0);
  CHECK_INT (dbg.offload, COPY_DEBUG_UNKNOWN);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_UNKNOWN);
  char c;
  CHECK_INT (read (p[0], &c, 1), 1);   /* input not consumed */
}

/* ---------------- sparse modes ---------------- */

TEST (copy_file_data_sparse_src_auto_keeps_holes)
{
  sparse_src ();
  struct cp_options x = opts (SPARSE_AUTO, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_ab (&x, &dbg), MIB);
  check_sparse_copy_of_sparse_src ();
  CHECK_INT (stat_of ("b").st_blocks, 16);
  CHECK_INT (seek_of ("b", 0, SEEK_HOLE), 4 * K);
  CHECK_INT (seek_of ("b", 4 * K, SEEK_DATA), 512 * K);
  errno = 0;
  CHECK_INT (seek_of ("b", 516 * K, SEEK_DATA), -1);   /* trailing hole */
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_EXTERNAL);
  CHECK_INT (dbg.offload, COPY_DEBUG_YES);
}

TEST (copy_file_data_sparse_src_always)
{
  sparse_src ();
  struct cp_options x = opts (SPARSE_ALWAYS, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_ab (&x, &dbg), MIB);
  check_sparse_copy_of_sparse_src ();
  CHECK_INT (stat_of ("b").st_blocks, 16);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_EXTERNAL_INTERNAL);
  CHECK_INT (dbg.offload, COPY_DEBUG_AVOIDED);
}

TEST (copy_file_data_sparse_src_never_is_dense)
{
  sparse_src ();
  struct cp_options x = opts (SPARSE_NEVER, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_ab (&x, &dbg), MIB);
  check_sparse_copy_of_sparse_src ();
  CHECK_INT (stat_of ("b").st_blocks, MIB / 512);
  CHECK_INT (seek_of ("b", 0, SEEK_HOLE), MIB);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_EXTERNAL);
}

TEST (copy_file_data_dense_zeros_always_makes_holes)
{
  dense_with_zeros (16 * K);
  struct cp_options x = opts (SPARSE_ALWAYS, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_ab (&x, &dbg), 16 * K);
  CHECK_INT (stat_of ("b").st_size, 16 * K);
  CHECK (region_is ("b", 0, 4 * K, 'A'));
  CHECK (region_is ("b", 4 * K, 12 * K, '\0'));
  CHECK_INT (stat_of ("b").st_blocks, 8);
  errno = 0;
  CHECK_INT (seek_of ("b", 4 * K, SEEK_DATA), -1);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_YES);
  CHECK_INT (dbg.offload, COPY_DEBUG_AVOIDED);
}

TEST (copy_file_data_dense_zeros_auto_stays_dense)
{
  dense_with_zeros (16 * K);
  struct cp_options x = opts (SPARSE_AUTO, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_ab (&x, &dbg), 16 * K);
  CHECK_INT (stat_of ("b").st_size, 16 * K);
  CHECK_INT (stat_of ("b").st_blocks, 32);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_NO);
}

TEST (copy_file_data_all_zero_always_extends_and_punches)
{
  int fd = make_sized ("a", 0);
  put_bytes (fd, 0, 8 * K, '\0');
  close (fd);
  int s = open_src ("a"), d = open_dst ("b");
  trap_fds (-1, d);
  trap_install ();
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  struct cp_options x = opts (SPARSE_ALWAYS, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_file_data (s, &ist, 0, "a", TRAP_DST, &ost, 0, "b",
                             COUNT_MAX, &x, &dbg), 8 * K);
  CHECK_INT (trap_count (SYS_write, TRAP_DST), 0);
  CHECK_INT (trap_count (SYS_ftruncate, TRAP_DST), 1);
  CHECK_INT (trap_nth (SYS_ftruncate, TRAP_DST, 0)->a[1], 8 * K);
  CHECK_INT (trap_count (SYS_fallocate, TRAP_DST), 1);
  struct trap_call const *c = trap_nth (SYS_fallocate, TRAP_DST, 0);
  CHECK_INT (c->a[1], FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE);
  CHECK_INT (c->a[2], 0);
  CHECK_INT (c->a[3], 8 * K);
  CHECK_INT (stat_of ("b").st_size, 8 * K);
  CHECK_INT (stat_of ("b").st_blocks, 0);
}

TEST (copy_file_data_trailing_hole_respects_opos)
{
  int fd = make_sized ("a", 0);
  put_bytes (fd, 0, 8 * K, '\0');
  close (fd);
  write_file ("b", "", 0644);
  int d = open ("b", O_WRONLY);
  put_bytes (d, 0, 100, 'P');
  CHECK_INT (lseek (d, 100, SEEK_SET), 100);
  int s = open_src ("a");
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  struct cp_options x = opts (SPARSE_ALWAYS, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_file_data (s, &ist, 0, "a", d, &ost, 100, "b", COUNT_MAX,
                             &x, &dbg), 8 * K);
  CHECK_INT (stat_of ("b").st_size, 100 + 8 * K);
  CHECK (region_is ("b", 0, 100, 'P'));
  CHECK (region_is ("b", 100, 8 * K, '\0'));
}

TEST (copy_file_data_sparse_src_to_pipe_writes_zeros)
{
  int fd = make_sized ("a", 16 * K);
  put_bytes (fd, 4 * K, 4 * K, 'A');   /* hole, A, trailing hole */
  close (fd);
  int s = open_src ("a");
  int p[2];
  CHECK (pipe (p) == 0);
  struct stat ist = fstat_of (s), ost = fstat_of (p[1]);
  /* --sparse=always cannot make holes in a pipe */
  struct cp_options x = opts (SPARSE_ALWAYS, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_file_data (s, &ist, 0, "a", p[1], &ost, -1, "p", COUNT_MAX,
                             &x, &dbg), 16 * K);
  close (p[1]);
  char got[20 * K];
  ssize_t n = 0, r;
  while ((r = read (p[0], got + n, sizeof got - n)) > 0)
    n += r;
  CHECK_INT (n, 16 * K);
  for (int i = 0; i < 16 * K; i++)
    if (got[i] != (i >= 4 * K && i < 8 * K ? 'A' : '\0'))
      UNIT_FAIL ("byte %d wrong", i);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_EXTERNAL);
}

TEST (copy_file_data_dense_src_always_to_pipe)
{
  dense_with_zeros (8 * K);
  int s = open_src ("a");
  int p[2];
  CHECK (pipe (p) == 0);
  struct stat ist = fstat_of (s), ost = fstat_of (p[1]);
  struct cp_options x = opts (SPARSE_ALWAYS, REFLINK_NEVER);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_file_data (s, &ist, 0, "a", p[1], &ost, -1, "p", COUNT_MAX,
                             &x, &dbg), 8 * K);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_NO);   /* no hole detection */
  char got[16 * K];
  CHECK_INT (read (p[0], got, sizeof got), 8 * K);
}

/* ---- ZERO_SCANTYPE (SEEK_DATA unsupported) ---- */

static bool
seek_data_einval (struct trap_call *c)
{
  if (c->nr == SYS_lseek && c->a[2] == SEEK_DATA)
    {
      c->ret = -EINVAL;
      return true;
    }
  return false;
}

static intmax_t
copy_zero_scan (enum Sparse_type mode, struct copy_debug *dbg)
{
  sparse_src ();
  int s = open_src ("a");
  trap_fds (s, -1);
  trap_hook = seek_data_einval;
  trap_install ();
  int d = open_dst ("b");
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  struct cp_options x = opts (mode, REFLINK_AUTO);
  return copy_file_data (TRAP_SRC, &ist, 0, "a", d, &ost, 0, "b", COUNT_MAX,
                         &x, dbg);
}

TEST (copy_file_data_zero_scan_auto_detects_holes)
{
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_zero_scan (SPARSE_AUTO, &dbg), MIB);
  check_sparse_copy_of_sparse_src ();
  CHECK_INT (stat_of ("b").st_blocks, 16);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_YES);
  CHECK_INT (dbg.offload, COPY_DEBUG_AVOIDED);
  CHECK_INT (trap_count (SYS_copy_file_range, TRAP_SRC), 0);
}

TEST (copy_file_data_zero_scan_never_is_dense)
{
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_zero_scan (SPARSE_NEVER, &dbg), MIB);
  check_sparse_copy_of_sparse_src ();
  CHECK_INT (stat_of ("b").st_blocks, MIB / 512);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_NO);
}

/* ---------------- fadvise hint ---------------- */

static int
fadvise_calls (enum Sparse_type sp, enum Reflink_type rl, off_t ipos,
               count_t ibytes)
{
  int fd = make_sized ("a", 0);
  put_bytes (fd, 0, 1000, 'f');
  close (fd);
  int s = open_src ("a");
  CHECK_INT (lseek (s, ipos, SEEK_SET), ipos);
  trap_fds (s, -1);
  trap_install ();
  trap_n = 0;
  int d = open_dst ("b");
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  struct cp_options x = opts (sp, rl);
  struct copy_debug dbg = { 0 };
  intmax_t want = MIN (1000 - ipos, ibytes);
  CHECK_INT (copy_file_data (TRAP_SRC, &ist, ipos, "a", d, &ost, 0, "b",
                             ibytes, &x, &dbg), want);
  CHECK_INT (stat_of ("b").st_size, want);
  int n = trap_count (SYS_fadvise64, TRAP_SRC);
  if (n)
    {
      struct trap_call const *c = trap_nth (SYS_fadvise64, TRAP_SRC, 0);
      CHECK_INT (c->a[1], 0);
      CHECK_INT (c->a[2], 0);
      CHECK_INT (c->a[3], POSIX_FADV_SEQUENTIAL);
    }
  close (s);
  close (d);
  close (TRAP_SRC);
  close (TRAP_SRC + 1);
  return n;
}

#define FADVISE_CASE(name, sp, rl, ipos, ib, expect)                  \
  TEST (copy_file_data_fadvise_##name)                                \
  { CHECK_INT (fadvise_calls (sp, rl, ipos, ib), expect); }

FADVISE_CASE (auto_auto_none, SPARSE_AUTO, REFLINK_AUTO, 0, COUNT_MAX, 0)
FADVISE_CASE (reflink_never, SPARSE_AUTO, REFLINK_NEVER, 0, COUNT_MAX, 1)
FADVISE_CASE (reflink_always, SPARSE_AUTO, REFLINK_ALWAYS, 0, COUNT_MAX, 1)
FADVISE_CASE (sparse_never, SPARSE_NEVER, REFLINK_AUTO, 0, COUNT_MAX, 1)
FADVISE_CASE (sparse_always, SPARSE_ALWAYS, REFLINK_AUTO, 0, COUNT_MAX, 1)
FADVISE_CASE (nonzero_ipos, SPARSE_NEVER, REFLINK_NEVER, 1, COUNT_MAX, 0)
FADVISE_CASE (limited_bytes, SPARSE_NEVER, REFLINK_NEVER, 0, 500, 0)

/* ---------------- buffer size ---------------- */

/* Length of the first read() on TRAP_SRC when copying a pipe whose stat
   claims ISTBLK and a regular "b" whose stat claims OSTBLK.  */
static long
first_read_len (blksize_t istblk, blksize_t ostblk, enum Sparse_type sp,
                off_t fake_isize, mode_t imode)
{
  int p[2];
  CHECK (pipe (p) == 0);
  CHECK_INT (write (p[1], "buffer", 6), 6);
  close (p[1]);
  trap_fds (p[0], -1);
  trap_install ();
  int d = open_dst ("b");
  struct stat ist = fstat_of (p[0]), ost = fstat_of (d);
  ist.st_blksize = istblk;
  ist.st_mode = imode;
  ist.st_size = fake_isize;
  ost.st_blksize = ostblk;
  struct cp_options x = opts (sp, REFLINK_NEVER);
  struct copy_debug dbg = { 0 };
  CHECK_INT (copy_file_data (TRAP_SRC, &ist, -1, "a", d, &ost, 0, "b",
                             COUNT_MAX, &x, &dbg), 6);
  CHECK_STR (read_file ("b"), "buffer");
  struct trap_call const *c = trap_nth (SYS_read, TRAP_SRC, 0);
  CHECK (c);
  return c->a[2];
}

TEST (copy_file_data_buffer_is_lcm_of_block_sizes)
{
  /* io_blksize: FIFO 12288 -> 270336 (= 2^13 * 33), regular 4096 -> 2^18;
     their least common multiple is 2^18 * 33 = 8650752.  */
  CHECK_INT (first_read_len (12288, 4096, SPARSE_AUTO, 0, S_IFIFO | 0600),
             8650752);
}

TEST (copy_file_data_buffer_without_lcm_when_making_holes)
{
  /* --sparse=always to a regular file: the output's io_blksize only */
  CHECK_INT (first_read_len (12288, 4096, SPARSE_ALWAYS, 0, S_IFIFO | 0600),
             262144);
}

TEST (copy_file_data_buffer_small_regular_input_rounded_to_lcm)
{
  /* a tiny regular input would want size+1 bytes, but the buffer stays a
     multiple of the block size lcm (1 MiB here) */
  CHECK_INT (first_read_len (4096, 1 << 20, SPARSE_AUTO, 6, S_IFREG | 0644),
             1 << 20);
}

TEST (copy_file_data_buffer_bogus_blksize)
{
  /* st_blksize <= 0 is treated as IO_BUFSIZE */
  CHECK_INT (first_read_len (0, -1, SPARSE_AUTO, 0, S_IFIFO | 0600), 262144);
}

/* ---------------- failures extending the output ---------------- */

TEST (copy_file_data_extend_overflow)
{
  int fd = make_sized ("a", 0);
  put_bytes (fd, 0, 8 * K, '\0');
  close (fd);
  int s = open_src ("a"), d = open_dst ("b");
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  struct cp_options x = opts (SPARSE_ALWAYS, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  errno = 0;
  CHECK_INT (copy_file_data (s, &ist, 0, "a", d, &ost, TYPE_MAXIMUM (off_t),
                             "b", COUNT_MAX, &x, &dbg), -1);
  CHECK_ERRNO (EOVERFLOW);
  CHECK_STR (read_file ("err"),
             "cp: failed to extend 'b': Value too large for defined data type\n");
  CHECK_INT (stat_of ("b").st_size, 0);
}

static bool
dst_fail (struct trap_call *c)
{
  if (c->nr == SYS_ftruncate || c->nr == SYS_fallocate)
    {
      c->ret = -EIO;
      return true;
    }
  return false;
}

static bool
dst_fail_punch_only (struct trap_call *c)
{
  if (c->nr == SYS_fallocate)
    {
      c->ret = -EIO;
      return true;
    }
  return false;
}

static intmax_t
copy_zeros_trapped_dst (bool (*hook) (struct trap_call *))
{
  int fd = make_sized ("a", 0);
  put_bytes (fd, 0, 8 * K, '\0');
  close (fd);
  int s = open_src ("a"), d = open_dst ("b");
  trap_fds (-1, d);
  trap_hook = hook;
  trap_install ();
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  struct cp_options x = opts (SPARSE_ALWAYS, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  return copy_file_data (s, &ist, 0, "a", TRAP_DST, &ost, 0, "b", COUNT_MAX,
                         &x, &dbg);
}

TEST (copy_file_data_ftruncate_fails)
{
  CHECK_INT (copy_zeros_trapped_dst (dst_fail), -1);
  CHECK_STR (read_file ("err"), "cp: failed to extend 'b': Input/output error\n");
  CHECK_INT (trap_count (SYS_fallocate, TRAP_DST), 0);   /* no punch tried */
  CHECK_INT (stat_of ("b").st_size, 0);
}

TEST (copy_file_data_final_punch_fails)
{
  CHECK_INT (copy_zeros_trapped_dst (dst_fail_punch_only), -1);
  CHECK_STR (read_file ("err"),
             "cp: error deallocating 'b': Input/output error\n");
  CHECK_INT (stat_of ("b").st_size, 8 * K);   /* extended before the punch */
}

TEST (copy_file_data_trailing_zeros_write_fails)
{
  int fd = make_sized ("a", MIB);   /* all hole: LSEEK scan, no extents */
  close (fd);
  int s = open_src ("a");
  int d = open ("/dev/full", O_WRONLY);
  if (d < 0)
    SKIP ("/dev/full unavailable");
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  struct cp_options x = opts (SPARSE_AUTO, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (copy_file_data (s, &ist, 0, "a", d, &ost, 0, "/dev/full",
                             COUNT_MAX, &x, &dbg), -1);
  CHECK_STR (read_file ("err"),
             "cp: failed to extend '/dev/full': No space left on device\n");
}

TEST (copy_file_data_lseek_copy_error_propagates)
{
  sparse_src ();
  int s = open_src ("a");
  int p[2];
  CHECK (pipe (p) == 0);
  int d = open_dst ("b");
  struct stat ist = fstat_of (s), ost = fstat_of (d);   /* regular ost... */
  struct cp_options x = opts (SPARSE_AUTO, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  /* ...but the descriptor is a pipe, so creating the hole fails */
  CHECK_INT (copy_file_data (s, &ist, 0, "a", p[1], &ost, 0, "p", COUNT_MAX,
                             &x, &dbg), -1);
  CHECK_STR (read_file ("err"), "cp: cannot lseek 'p': Illegal seek\n");
}

/* End to end: with --sparse=always a hole followed by data needs
   create_hole; when its punch fails, the error is printed but sparse_copy
   returns 0 ("return false"), so copy_file_data reports success with 0
   bytes copied and the destination is left empty.  */
TEST_XFAIL (copy_file_data_hole_creation_failure_is_reported,
            "copy_file_data returns 0 (success) after 'error deallocating' "
            "because sparse_copy returns false instead of -1 when "
            "create_hole fails (copy-file-data.c:238)")
{
  int fd = make_sized ("a", 8 * K);
  put_bytes (fd, 0, 4 * K, '\0');
  put_bytes (fd, 4 * K, 4 * K, 'A');
  close (fd);
  int s = open_src ("a"), d = open_dst ("b");
  trap_fds (-1, d);
  trap_hook = dst_fail_punch_only;
  trap_install ();
  struct stat ist = fstat_of (s), ost = fstat_of (d);
  struct cp_options x = opts (SPARSE_ALWAYS, REFLINK_AUTO);
  struct copy_debug dbg = { 0 };
  int saved_err = dup (2);
  capture (stderr, "err");
  intmax_t r = copy_file_data (s, &ist, 0, "a", TRAP_DST, &ost, 0, "b",
                               COUNT_MAX, &x, &dbg);
  dup2 (saved_err, 2);
  CHECK_STR (read_file ("err"),
             "cp: error deallocating 'b': Input/output error\n");
  CHECK_INT (stat_of ("b").st_size, 0);
  CHECK_INT (r, -1);
}
