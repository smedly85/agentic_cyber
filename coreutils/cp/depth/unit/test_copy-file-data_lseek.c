/* copy-file-data.c: lseek_copy.  */
#include "copy-file-data.c"
#include "unit.h"
#include "test_copy-file-data_trap.h"

SIGNATURE (lseek_copy, off_t, int, int, char **, idx_t, off_t, count_t,
           struct scan_inference const *, off_t, enum Sparse_type, bool,
           char const *, char const *, off_t *, struct copy_debug *);

#define K 1024
#define MIB (1 << 20)

/* "a": 1 MiB with data A at [0,4K) and B at [512K,516K).  */
static int
two_extents (void)
{
  int fd = make_sized ("a", MIB);
  put_bytes (fd, 0, 4 * K, 'A');
  put_bytes (fd, 512 * K, 4 * K, 'B');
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

static struct scan_inference
infer (int fd, off_t pos)
{
  struct stat st = fstat_of (fd);
  struct scan_inference si;
  CHECK_INT (infer_scantype (fd, &st, pos, &si), LSEEK_SCANTYPE);
  return si;
}

static int
open_dst (char const *path)
{
  int fd = open (path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", path, strerror (errno));
  return fd;
}

/* ---------------- modes ---------------- */

TEST (lseek_copy_auto_preserves_holes)
{
  int s = two_extents ();
  struct scan_inference si = infer (s, 0);
  CHECK_INT (si.ext_start, 0);
  CHECK_INT (si.hole_start, 4 * K);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), MIB);
  CHECK_INT (hs, MIB - 516 * K);              /* trailing hole left pending */
  CHECK_INT (stat_of ("b").st_size, 516 * K);
  CHECK (region_is ("b", 0, 4 * K, 'A'));
  CHECK (region_is ("b", 4 * K, 508 * K, '\0'));
  CHECK (region_is ("b", 512 * K, 4 * K, 'B'));
  CHECK_INT (seek_of ("b", 0, SEEK_HOLE), 4 * K);
  CHECK_INT (seek_of ("b", 4 * K, SEEK_DATA), 512 * K);
  CHECK_INT (stat_of ("b").st_blocks, 16);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_EXTERNAL);
  CHECK_INT (dbg.offload, COPY_DEBUG_AVOIDED);
  CHECK_INT (fd_pos (s), 516 * K);
  CHECK_INT (fd_pos (d), 516 * K);
  CHECK_STR (read_file ("err"), "");
}

TEST (lseek_copy_auto_with_reflink_offloads)
{
  int s = two_extents ();
  struct scan_inference si = infer (s, 0);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_AUTO, true, "a", "b", &hs, &dbg), MIB);
  CHECK_INT (dbg.offload, COPY_DEBUG_YES);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_EXTERNAL);
  CHECK (buf == NULL);
  CHECK_INT (hs, MIB - 516 * K);
  CHECK (region_is ("b", 0, 4 * K, 'A'));
  CHECK (region_is ("b", 512 * K, 4 * K, 'B'));
  CHECK_INT (seek_of ("b", 4 * K, SEEK_DATA), 512 * K);
}

TEST (lseek_copy_never_writes_zeros)
{
  int s = two_extents ();
  struct scan_inference si = infer (s, 0);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_NEVER, false, "a", "b", &hs, &dbg), MIB);
  CHECK_INT (hs, MIB - 516 * K);
  CHECK_INT (stat_of ("b").st_size, 516 * K);
  CHECK (region_is ("b", 0, 4 * K, 'A'));
  CHECK (region_is ("b", 4 * K, 508 * K, '\0'));
  CHECK (region_is ("b", 512 * K, 4 * K, 'B'));
  CHECK_INT (stat_of ("b").st_blocks, 516 * K / 512);   /* fully allocated */
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_EXTERNAL);
}

TEST (lseek_copy_always_finds_zero_blocks_inside_extents)
{
  /* data extent [0,12K) = A, explicit zeros, B; then a hole; then C */
  int s = make_sized ("a", MIB);
  put_bytes (s, 0, 4 * K, 'A');
  put_bytes (s, 4 * K, 4 * K, '\0');
  put_bytes (s, 8 * K, 4 * K, 'B');
  put_bytes (s, 512 * K, 4 * K, 'C');
  struct scan_inference si = infer (s, 0);
  CHECK_INT (si.hole_start, 12 * K);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_ALWAYS, false, "a", "b", &hs, &dbg), MIB);
  CHECK_INT (hs, MIB - 516 * K);
  CHECK_INT (stat_of ("b").st_size, 516 * K);
  CHECK (region_is ("b", 0, 4 * K, 'A'));
  CHECK (region_is ("b", 4 * K, 4 * K, '\0'));
  CHECK (region_is ("b", 8 * K, 4 * K, 'B'));
  CHECK (region_is ("b", 12 * K, 500 * K, '\0'));
  CHECK (region_is ("b", 512 * K, 4 * K, 'C'));
  CHECK_INT (seek_of ("b", 0, SEEK_HOLE), 4 * K);     /* zeros became a hole */
  CHECK_INT (seek_of ("b", 4 * K, SEEK_DATA), 8 * K);
  CHECK_INT (seek_of ("b", 12 * K, SEEK_DATA), 512 * K);
  CHECK_INT (stat_of ("b").st_blocks, 24);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_EXTERNAL_INTERNAL);
  CHECK_INT (dbg.offload, COPY_DEBUG_AVOIDED);
}

TEST (lseek_copy_auto_copies_zero_blocks_inside_extents)
{
  int s = make_sized ("a", MIB);
  put_bytes (s, 0, 4 * K, 'A');
  put_bytes (s, 4 * K, 4 * K, '\0');
  put_bytes (s, 8 * K, 4 * K, 'B');
  struct scan_inference si = infer (s, 0);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), MIB);
  CHECK_INT (hs, MIB - 12 * K);
  CHECK_INT (stat_of ("b").st_blocks, 24);   /* explicit zeros kept as data */
}

/* ---------------- extent walking ---------------- */

TEST (lseek_copy_uses_inference_then_seeks)
{
  int fd = two_extents ();
  struct scan_inference si = infer (fd, 0);
  trap_fds (fd, -1);
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (TRAP_SRC, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), MIB);
  /* SEEK_SET 0 (inference gives the first hole), SEEK_DATA 4K,
     SEEK_HOLE 512K, SEEK_SET 512K, SEEK_DATA 516K -> ENXIO */
  CHECK_INT (trap_count (SYS_lseek, TRAP_SRC), 5);
  long want[5][3] = { { 0, SEEK_SET, 0 }, { 4 * K, SEEK_DATA, 512 * K },
                      { 512 * K, SEEK_HOLE, 516 * K },
                      { 512 * K, SEEK_SET, 512 * K },
                      { 516 * K, SEEK_DATA, -ENXIO } };
  for (int i = 0; i < 5; i++)
    {
      struct trap_call const *c = trap_nth (SYS_lseek, TRAP_SRC, i);
      CHECK_INT (c->a[1], want[i][0]);
      CHECK_INT (c->a[2], want[i][1]);
      CHECK_INT (c->ret, want[i][2]);
    }
  /* each extent read with its exact length bound */
  CHECK_INT (trap_nth (SYS_read, TRAP_SRC, 0)->a[2], 4 * K);
}

TEST (lseek_copy_leading_hole)
{
  int s = leading_hole ();
  struct scan_inference si = infer (s, 0);
  CHECK_INT (si.ext_start, 512 * K);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), MIB);
  CHECK_INT (hs, MIB - 516 * K);
  CHECK_INT (stat_of ("b").st_size, 516 * K);
  CHECK_INT (seek_of ("b", 0, SEEK_DATA), 512 * K);
  CHECK (region_is ("b", 512 * K, 4 * K, 'B'));
}

TEST (lseek_copy_leading_hole_always_mode)
{
  int s = leading_hole ();
  struct scan_inference si = infer (s, 0);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_ALWAYS, false, "a", "b", &hs, &dbg), MIB);
  CHECK_INT (hs, MIB - 516 * K);
  CHECK_INT (stat_of ("b").st_size, 516 * K);
  CHECK_INT (seek_of ("b", 0, SEEK_DATA), 512 * K);
  CHECK (region_is ("b", 0, 512 * K, '\0'));
  CHECK (region_is ("b", 512 * K, 4 * K, 'B'));
}

TEST (lseek_copy_all_hole)
{
  int fd = make_sized ("a", MIB);
  struct scan_inference si = infer (fd, 0);
  CHECK_INT (si.ext_start, -1);
  trap_fds (fd, -1);
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 5;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (TRAP_SRC, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_NEVER, true, "a", "b", &hs, &dbg), MIB);
  CHECK_INT (hs, 5 + MIB);                 /* added to the pending hole */
  CHECK_INT (stat_of ("b").st_size, 0);
  CHECK (buf == NULL);
  CHECK_INT (trap_n, 0);                   /* no syscalls on the input */
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_EXTERNAL);
  CHECK_INT (dbg.offload, COPY_DEBUG_UNKNOWN);
}

TEST (lseek_copy_empty_file_size_zero)
{
  int fd = make_sized ("a", 0);
  struct scan_inference si = { -1, 0 };
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (fd, d, &buf, 4096, 0, COUNT_MAX, &si, 0,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), 0);
  CHECK_INT (hs, 0);
}

TEST (lseek_copy_from_position_in_hole)
{
  int s = two_extents ();
  struct scan_inference si = infer (s, 8 * K);
  CHECK_INT (si.ext_start, 512 * K);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  /* src_pos + COUNT_MAX overflows: treated as "to end of file" */
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 8 * K, COUNT_MAX, &si, MIB,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg),
             MIB - 8 * K);
  CHECK_INT (hs, MIB - 516 * K);
  CHECK_INT (stat_of ("b").st_size, 508 * K);
  CHECK_INT (seek_of ("b", 0, SEEK_DATA), 504 * K);
  CHECK (region_is ("b", 504 * K, 4 * K, 'B'));
}

TEST (lseek_copy_from_position_in_data)
{
  int s = two_extents ();
  struct scan_inference si = infer (s, 2 * K);
  CHECK_INT (si.ext_start, 2 * K);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 2 * K, COUNT_MAX, &si, MIB,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg),
             MIB - 2 * K);
  CHECK_INT (stat_of ("b").st_size, 514 * K);
  CHECK (region_is ("b", 0, 2 * K, 'A'));
  CHECK (region_is ("b", 2 * K, 508 * K, '\0'));
  CHECK (region_is ("b", 510 * K, 4 * K, 'B'));
}

TEST (lseek_copy_ibytes_ends_inside_extent)
{
  int s = two_extents ();
  struct scan_inference si = infer (s, 0);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, 512 * K + 100, &si, MIB,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg),
             512 * K + 100);
  CHECK_INT (hs, 0);
  CHECK_INT (stat_of ("b").st_size, 512 * K + 100);
  CHECK (region_is ("b", 512 * K, 100, 'B'));
  CHECK_INT (fd_pos (s), 512 * K + 100);
}

TEST (lseek_copy_ibytes_within_first_extent)
{
  int s = two_extents ();
  struct scan_inference si = infer (s, 0);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, 2 * K, &si, MIB,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), 2 * K);
  CHECK_INT (hs, 0);
  CHECK_INT (stat_of ("b").st_size, 2 * K);
  CHECK (region_is ("b", 0, 2 * K, 'A'));
}

TEST (lseek_copy_ibytes_ends_in_hole)
{
  int s = two_extents ();
  struct scan_inference si = infer (s, 0);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, 8 * K, &si, MIB,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), 8 * K);
  CHECK_INT (hs, 4 * K);
  CHECK_INT (stat_of ("b").st_size, 4 * K);
}

TEST (lseek_copy_total_size_grows_to_extent_end)
{
  int s = two_extents ();
  struct scan_inference si = infer (s, 0);
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  /* caller's stale size (100K) is smaller than the data seen at 512K */
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, 100 * K,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), 516 * K);
  CHECK_INT (hs, 0);
  CHECK_INT (stat_of ("b").st_size, 516 * K);
  CHECK (region_is ("b", 512 * K, 4 * K, 'B'));
}

/* ---------------- errors ---------------- */

TEST (lseek_copy_auto_hole_on_pipe_fails)
{
  int s = two_extents ();
  struct scan_inference si = infer (s, 0);
  int p[2];
  CHECK (pipe (p) == 0);
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (lseek_copy (s, p[1], &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_AUTO, false, "a", "pipe", &hs, &dbg), -1);
  CHECK_STR (read_file ("err"), "cp: cannot lseek 'pipe': Illegal seek\n");
  char got[8192];
  CHECK_INT (read (p[0], got, sizeof got), 4 * K);   /* first extent sent */
  CHECK_INT (hs, 0);
}

TEST (lseek_copy_never_write_zeros_fails)
{
  int s = leading_hole ();
  struct scan_inference si = infer (s, 0);
  int d = open ("/dev/full", O_WRONLY);
  if (d < 0)
    SKIP ("/dev/full unavailable");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_NEVER, false, "a", "/dev/full", &hs, &dbg), -1);
  CHECK_STR (read_file ("err"),
             "cp: /dev/full: write failed: No space left on device\n");
}

TEST (lseek_copy_extent_copy_fails)
{
  int s = two_extents ();
  struct scan_inference si = infer (s, 0);
  int d = open ("/dev/full", O_WRONLY);
  if (d < 0)
    SKIP ("/dev/full unavailable");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_AUTO, false, "a", "/dev/full", &hs, &dbg), -1);
  CHECK_STR (read_file ("err"),
             "cp: error writing '/dev/full': No space left on device\n");
}

/* ---- injected lseek results ---- */

static int fail_whence = -1, fail_err, fail_nth, seen_whence;
static off_t seek_end_value = -1;
static bool
seek_script (struct trap_call *c)
{
  if (c->nr != SYS_lseek)
    return false;
  if (c->a[2] == SEEK_END && seek_end_value >= 0)
    {
      c->ret = seek_end_value;
      return true;
    }
  if (c->a[2] == fail_whence && seen_whence++ == fail_nth)
    {
      c->ret = -fail_err;
      return true;
    }
  return false;
}

static off_t
run_seek_fault (int fd, off_t total, int whence, int nth, int err,
                off_t *hs, enum Sparse_type mode)
{
  struct scan_inference si = infer (fd, 0);
  trap_fds (fd, -1);
  fail_whence = whence;
  fail_nth = nth;
  fail_err = err;
  trap_hook = seek_script;
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  return lseek_copy (TRAP_SRC, d, &buf, 4096, 0, COUNT_MAX, &si, total,
                     mode, false, "a", "b", hs, &dbg);
}

TEST (lseek_copy_seek_hole_error)
{
  off_t hs = 0;
  CHECK_INT (run_seek_fault (two_extents (), MIB, SEEK_HOLE, 0, EIO, &hs,
                             SPARSE_AUTO), -1);
  CHECK_STR (read_file ("err"), "cp: cannot lseek 'a': Input/output error\n");
  CHECK_INT (stat_of ("b").st_size, 4 * K);   /* first extent was copied */
}

TEST (lseek_copy_seek_data_error)
{
  off_t hs = 0;
  CHECK_INT (run_seek_fault (two_extents (), MIB, SEEK_DATA, 0, EIO, &hs,
                             SPARSE_AUTO), -1);
  CHECK_STR (read_file ("err"), "cp: cannot lseek 'a': Input/output error\n");
}

TEST (lseek_copy_seek_set_error)
{
  off_t hs = 0;
  CHECK_INT (run_seek_fault (two_extents (), MIB, SEEK_SET, 0, EIO, &hs,
                             SPARSE_AUTO), -1);
  CHECK_STR (read_file ("err"), "cp: cannot lseek 'a': Input/output error\n");
  CHECK_INT (stat_of ("b").st_size, 0);
}

TEST (lseek_copy_seek_hole_enxio_uses_total_size)
{
  off_t hs = 0;
  CHECK_INT (run_seek_fault (leading_hole (), MIB, SEEK_HOLE, 0, ENXIO, &hs,
                             SPARSE_AUTO), MIB);
  CHECK_INT (hs, 0);
  /* the extent was taken to run to the end: its trailing zeros are copied */
  CHECK_INT (stat_of ("b").st_size, MIB);
  CHECK (region_is ("b", 512 * K, 4 * K, 'B'));
  CHECK (region_is ("b", 516 * K, MIB - 516 * K, '\0'));
  CHECK_STR (read_file ("err"), "");
}

TEST (lseek_copy_file_grew_rechecks_size)
{
  /* stale size 4K, data at 512K and SEEK_HOLE says ENXIO: SEEK_END is used */
  off_t hs = 0;
  CHECK_INT (run_seek_fault (leading_hole (), 4 * K, SEEK_HOLE, 0, ENXIO, &hs,
                             SPARSE_AUTO), MIB);
  CHECK_INT (hs, 0);
  CHECK_INT (stat_of ("b").st_size, MIB);
  CHECK (region_is ("b", 512 * K, 4 * K, 'B'));
  int n = 0;
  for (int i = 0; trap_nth (SYS_lseek, TRAP_SRC, i); i++)
    n += trap_nth (SYS_lseek, TRAP_SRC, i)->a[2] == SEEK_END;
  CHECK_INT (n, 1);
}

static bool
grew_then_end_fails (struct trap_call *c)
{
  if (c->nr != SYS_lseek)
    return false;
  if (c->a[2] == SEEK_HOLE)
    {
      c->ret = -ENXIO;
      return true;
    }
  if (c->a[2] == SEEK_END)
    {
      c->ret = -EIO;
      return true;
    }
  return false;
}

TEST (lseek_copy_file_grew_size_check_error)
{
  int fd = leading_hole ();
  struct scan_inference si = infer (fd, 0);
  trap_fds (fd, -1);
  trap_hook = grew_then_end_fails;
  trap_install ();
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  capture (stderr, "err");
  CHECK_INT (lseek_copy (TRAP_SRC, d, &buf, 4096, 0, COUNT_MAX, &si, 4 * K,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), -1);
  CHECK_STR (read_file ("err"), "cp: cannot lseek 'a': Input/output error\n");
  CHECK_INT (stat_of ("b").st_size, 0);
}

TEST (lseek_copy_file_grew_then_shrank_stops)
{
  /* SEEK_END reports 100 bytes (< the extent start): copying stops */
  seek_end_value = 100;
  off_t hs = 0;
  CHECK_INT (run_seek_fault (leading_hole (), 4 * K, SEEK_HOLE, 0, ENXIO, &hs,
                             SPARSE_AUTO), 100);
  CHECK_INT (hs, 100);
  CHECK_INT (stat_of ("b").st_size, 0);
  CHECK_STR (read_file ("err"), "");
}

/* The input is shorter than the scan inference claimed (it shrank between
   the scan and the copy).  Copying stops at the real end, but *hole_size
   is then computed from the extent length that was never read, so it goes
   negative instead of being the (zero) hole at the end of the input.  */
TEST_XFAIL (lseek_copy_shrunk_input_hole_size_not_negative,
            "after the input shrinks mid-extent, lseek_copy sets *hole_size "
            "to src_total_size - (last_ext_start + last_ext_len) using the "
            "unread extent length, giving -4096 instead of 0 "
            "(copy-file-data.c:436-445)")
{
  int s = make_sized ("a", 0);
  put_bytes (s, 0, 4 * K, 'A');
  struct scan_inference si = { 0, 8 * K };   /* as if the file were 8K */
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, 8 * K,
                         SPARSE_AUTO, false, "a", "b", &hs, &dbg), 4 * K);
  CHECK_INT (stat_of ("b").st_size, 4 * K);
  CHECK (region_is ("b", 0, 4 * K, 'A'));
  CHECK_INT (hs, 0);
}

TEST (lseek_copy_sparse_detection_set_even_on_error)
{
  int s = two_extents ();
  struct scan_inference si = infer (s, 0);
  int p[2];
  CHECK (pipe (p) == 0);
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { COPY_DEBUG_UNKNOWN, COPY_DEBUG_UNKNOWN,
                            COPY_DEBUG_YES };
  capture (stderr, "err");
  CHECK_INT (lseek_copy (s, p[1], &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_AUTO, false, "a", "p", &hs, &dbg), -1);
  CHECK_INT (dbg.sparse_detection, COPY_DEBUG_EXTERNAL);
}

/* With --sparse=always, a hole before an extent is carried in *hole_size.
   If the input was truncated to that extent's start after the scan, the
   extent reads 0 bytes and the carried hole is cancelled by the unread
   extent length: *hole_size becomes 0 although the input (512K of hole)
   ends with a 512K hole, so the caller never extends the output and the
   copy comes out 0 bytes long while lseek_copy reports 512K copied.  */
TEST_XFAIL (lseek_copy_always_truncated_input_keeps_carried_hole,
            "--sparse=always: when the input shrinks to the start of an "
            "extent after the scan, *hole_size loses the carried leading "
            "hole (0 instead of 524288), so the output is not extended to "
            "the reported 524288 bytes (copy-file-data.c:436-445)")
{
  int s = leading_hole ();
  struct scan_inference si = infer (s, 0);
  CHECK_INT (si.ext_start, 512 * K);
  CHECK (ftruncate (s, 512 * K) == 0);          /* shrinks after the scan */
  int d = open_dst ("b");
  char *buf = NULL;
  off_t hs = 0;
  struct copy_debug dbg = { 0 };
  CHECK_INT (lseek_copy (s, d, &buf, 4096, 0, COUNT_MAX, &si, MIB,
                         SPARSE_ALWAYS, false, "a", "b", &hs, &dbg), 512 * K);
  CHECK_INT (stat_of ("b").st_size, 0);
  CHECK_INT (hs, 512 * K);
}
