/* copy-file-data.c: infer_scantype.  */
#include "copy-file-data.c"
#include "unit.h"
#include "test_copy-file-data_trap.h"

SIGNATURE (infer_scantype, enum scantype, int, struct stat const *, off_t,
           struct scan_inference *);

#define MIB (1 << 20)
static struct scan_inference const SENTINEL = { -12345, -54321 };

static void
check_untouched (struct scan_inference const *si)
{
  CHECK_INT (si->ext_start, SENTINEL.ext_start);
  CHECK_INT (si->hole_start, SENTINEL.hole_start);
}

TEST (infer_scantype_enum_values)
{
  CHECK_INT (ERROR_SCANTYPE, 0);
  CHECK_INT (PLAIN_SCANTYPE, 1);
  CHECK_INT (ZERO_SCANTYPE, 2);
  CHECK_INT (LSEEK_SCANTYPE, 3);
}

TEST (infer_scantype_dense_file_plain)
{
  int fd = make_sized ("f", 0);
  put_bytes (fd, 0, 8192, 'A');
  struct stat st = fstat_of (fd);
  struct scan_inference si = SENTINEL;
  CHECK_INT (lseek (fd, 5, SEEK_SET), 5);
  CHECK_INT (infer_scantype (fd, &st, 0, &si), PLAIN_SCANTYPE);
  check_untouched (&si);
  CHECK_INT (fd_pos (fd), 5);              /* no lseek done */
}

TEST (infer_scantype_empty_file_plain)
{
  int fd = make_sized ("f", 0);
  struct stat st = fstat_of (fd);
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (fd, &st, 0, &si), PLAIN_SCANTYPE);
  check_untouched (&si);
}

TEST (infer_scantype_non_regular_plain)
{
  CHECK (mkfifo ("fifo", 0600) == 0);
  int fd = open ("fifo", O_RDWR);
  struct stat st = fstat_of (fd);
  st.st_size = MIB;          /* even if it looked sparse */
  st.st_blocks = 0;
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (fd, &st, 0, &si), PLAIN_SCANTYPE);
  check_untouched (&si);

  int dfd = open (".", O_RDONLY | O_DIRECTORY);
  struct stat dst = fstat_of (dfd);
  dst.st_size = MIB;
  dst.st_blocks = 0;
  CHECK_INT (infer_scantype (dfd, &dst, 0, &si), PLAIN_SCANTYPE);
  check_untouched (&si);
}

TEST (infer_scantype_block_heuristic_boundary)
{
  /* blocks == size / 512 is "not sparse": no lseek, PLAIN */
  int fd = make_sized ("f", MIB);        /* really all hole */
  struct stat st = fstat_of (fd);
  st.st_blocks = MIB / 512;
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (fd, &st, 0, &si), PLAIN_SCANTYPE);
  check_untouched (&si);
  /* one block fewer: SEEK_DATA is consulted */
  st.st_blocks = MIB / 512 - 1;
  CHECK_INT (infer_scantype (fd, &st, 0, &si), LSEEK_SCANTYPE);
  CHECK_INT (si.ext_start, -1);
  CHECK_INT (si.hole_start, 0);
  /* size 511 rounds down to 0 blocks: never sparse */
  st.st_size = 511;
  st.st_blocks = 0;
  si = SENTINEL;
  CHECK_INT (infer_scantype (fd, &st, 0, &si), PLAIN_SCANTYPE);
  check_untouched (&si);
}

TEST (infer_scantype_data_then_hole)
{
  int fd = make_sized ("f", MIB);
  put_bytes (fd, 0, 4096, 'A');
  struct stat st = fstat_of (fd);
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (fd, &st, 0, &si), LSEEK_SCANTYPE);
  CHECK_INT (si.ext_start, 0);
  CHECK_INT (si.hole_start, 4096);
  CHECK_INT (fd_pos (fd), 4096);   /* left where SEEK_HOLE put it */
}

TEST (infer_scantype_hole_then_data)
{
  int fd = make_sized ("f", MIB);
  put_bytes (fd, MIB / 2, 4096, 'A');
  struct stat st = fstat_of (fd);
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (fd, &st, 0, &si), LSEEK_SCANTYPE);
  CHECK_INT (si.ext_start, MIB / 2);
  CHECK_INT (si.hole_start, 0);
  CHECK_INT (fd_pos (fd), MIB / 2);
}

TEST (infer_scantype_all_hole)
{
  int fd = make_sized ("f", MIB);
  struct stat st = fstat_of (fd);
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (fd, &st, 0, &si), LSEEK_SCANTYPE);
  CHECK_INT (si.ext_start, -1);
  CHECK_INT (si.hole_start, 0);
  CHECK_ERRNO (ENXIO);
}

TEST (infer_scantype_pos_inside_later_extent)
{
  int fd = make_sized ("f", MIB);
  put_bytes (fd, 0, 4096, 'A');
  put_bytes (fd, MIB / 2, 8192, 'B');
  struct stat st = fstat_of (fd);
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (fd, &st, MIB / 2 + 4096, &si), LSEEK_SCANTYPE);
  CHECK_INT (si.ext_start, MIB / 2 + 4096);
  CHECK_INT (si.hole_start, MIB / 2 + 8192);
}

TEST (infer_scantype_pos_in_hole_before_data)
{
  int fd = make_sized ("f", MIB);
  put_bytes (fd, 0, 4096, 'A');
  put_bytes (fd, MIB / 2, 4096, 'B');
  struct stat st = fstat_of (fd);
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (fd, &st, 8192, &si), LSEEK_SCANTYPE);
  CHECK_INT (si.ext_start, MIB / 2);
  CHECK_INT (si.hole_start, 8192);
}

TEST (infer_scantype_pos_in_trailing_hole_and_past_eof)
{
  int fd = make_sized ("f", MIB);
  put_bytes (fd, 0, 4096, 'A');
  struct stat st = fstat_of (fd);
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (fd, &st, 8192, &si), LSEEK_SCANTYPE);
  CHECK_INT (si.ext_start, -1);
  CHECK_INT (si.hole_start, 8192);
  si = SENTINEL;
  CHECK_INT (infer_scantype (fd, &st, 2 * MIB, &si), LSEEK_SCANTYPE);
  CHECK_INT (si.ext_start, -1);
  CHECK_INT (si.hole_start, 2 * MIB);
}

/* st_blocks says sparse but SEEK_HOLE finds no hole before st_size (e.g.
   compressed or squashfs files): PLAIN, with the offset restored to POS.  */
TEST (infer_scantype_no_hole_found_plain_and_rewinds)
{
  int fd = make_sized ("f", 0);
  put_bytes (fd, 0, 8192, 'A');
  struct stat st = fstat_of (fd);
  st.st_blocks = 0;
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (fd, &st, 100, &si), PLAIN_SCANTYPE);
  CHECK_INT (si.ext_start, 100);
  CHECK_INT (si.hole_start, 8192);
  CHECK_INT (fd_pos (fd), 100);
  /* st_size smaller than the real size: still no hole before st_size */
  st.st_size = 4096;
  CHECK_INT (infer_scantype (fd, &st, 0, &si), PLAIN_SCANTYPE);
  CHECK_INT (fd_pos (fd), 0);
}

TEST (infer_scantype_pipe_with_regular_stat_error)
{
  int p[2];
  CHECK (pipe (p) == 0);
  struct stat st = { 0 };
  st.st_mode = S_IFREG | 0644;
  st.st_size = MIB;
  st.st_blocks = 0;
  struct scan_inference si = SENTINEL;
  errno = 0;
  CHECK_INT (infer_scantype (p[0], &st, 0, &si), ERROR_SCANTYPE);
  CHECK_ERRNO (ESPIPE);
  CHECK_INT (si.ext_start, -1);
}

/* ---- injected lseek results ---- */

static int seek_data_err, seek_hole_err, seek_set_err;
static bool
seek_faults (struct trap_call *c)
{
  if (c->nr != SYS_lseek)
    return false;
  int e = (c->a[2] == SEEK_DATA ? seek_data_err
           : c->a[2] == SEEK_HOLE ? seek_hole_err
           : c->a[2] == SEEK_SET ? seek_set_err : 0);
  if (!e)
    return false;
  c->ret = -e;
  return true;
}

static int
sparse_trapped (struct stat *st)
{
  int fd = make_sized ("f", MIB);
  put_bytes (fd, 0, 4096, 'A');
  *st = fstat_of (fd);
  trap_fds (fd, -1);
  trap_hook = seek_faults;
  trap_install ();
  return fd;
}

TEST (infer_scantype_seek_data_einval_zero)
{
  struct stat st;
  sparse_trapped (&st);
  seek_data_err = EINVAL;
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (TRAP_SRC, &st, 0, &si), ZERO_SCANTYPE);
  CHECK_INT (si.ext_start, -1);
  CHECK_INT (si.hole_start, SENTINEL.hole_start);
}

TEST (infer_scantype_seek_data_enotsup_zero)
{
  struct stat st;
  sparse_trapped (&st);
  seek_data_err = EOPNOTSUPP;
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (TRAP_SRC, &st, 0, &si), ZERO_SCANTYPE);
  CHECK_INT (si.ext_start, -1);
}

TEST (infer_scantype_seek_data_eio_error)
{
  struct stat st;
  sparse_trapped (&st);
  seek_data_err = EIO;
  struct scan_inference si = SENTINEL;
  errno = 0;
  CHECK_INT (infer_scantype (TRAP_SRC, &st, 0, &si), ERROR_SCANTYPE);
  CHECK_ERRNO (EIO);
}

TEST (infer_scantype_seek_hole_failure_zero)
{
  struct stat st;
  sparse_trapped (&st);
  seek_hole_err = EIO;
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (TRAP_SRC, &st, 0, &si), ZERO_SCANTYPE);
  CHECK_INT (si.ext_start, 0);
  CHECK_INT (si.hole_start, -1);
  CHECK_INT (trap_count (SYS_lseek, TRAP_SRC), 2);
}

TEST (infer_scantype_rewind_failure_error)
{
  int fd = make_sized ("f", 0);
  put_bytes (fd, 0, 8192, 'A');
  struct stat st = fstat_of (fd);
  st.st_blocks = 0;
  trap_fds (fd, -1);
  trap_hook = seek_faults;
  seek_set_err = EIO;
  trap_install ();
  struct scan_inference si = SENTINEL;
  errno = 0;
  CHECK_INT (infer_scantype (TRAP_SRC, &st, 0, &si), ERROR_SCANTYPE);
  CHECK_ERRNO (EIO);
  CHECK_INT (trap_count (SYS_lseek, TRAP_SRC), 3);
  CHECK_INT (trap_nth (SYS_lseek, TRAP_SRC, 2)->a[2], SEEK_SET);
}

TEST (infer_scantype_lseek_arguments)
{
  struct stat st;
  sparse_trapped (&st);
  struct scan_inference si = SENTINEL;
  CHECK_INT (infer_scantype (TRAP_SRC, &st, 0, &si), LSEEK_SCANTYPE);
  CHECK_INT (trap_count (SYS_lseek, TRAP_SRC), 2);
  CHECK_INT (trap_nth (SYS_lseek, TRAP_SRC, 0)->a[1], 0);
  CHECK_INT (trap_nth (SYS_lseek, TRAP_SRC, 0)->a[2], SEEK_DATA);
  CHECK_INT (trap_nth (SYS_lseek, TRAP_SRC, 1)->a[1], 0);
  CHECK_INT (trap_nth (SYS_lseek, TRAP_SRC, 1)->a[2], SEEK_HOLE);
}

/* SEEK_DATA returning an offset below POS (not ENXIO) with errno left 0:
   it is neither LSEEK nor an "unsupported" errno, so it is an error.  */
static bool
data_below_pos (struct trap_call *c)
{
  if (c->nr == SYS_lseek && c->a[2] == SEEK_DATA)
    {
      c->ret = 0;
      return true;
    }
  return false;
}

TEST (infer_scantype_seek_data_below_pos_error)
{
  struct stat st;
  sparse_trapped (&st);
  trap_hook = data_below_pos;
  struct scan_inference si = SENTINEL;
  errno = 0;
  CHECK_INT (infer_scantype (TRAP_SRC, &st, 100, &si), ERROR_SCANTYPE);
  CHECK_INT (si.ext_start, 0);
}
