/* selinux.h (no-SELinux build stubs): ignorable_ctx_err, restorecon,
   defaultcon; ioblksize.h: io_blksize.  */
#include "selinux.c"
#include "ioblksize.h"
#include "unit.h"

SIGNATURE (ignorable_ctx_err, bool, int);
SIGNATURE (restorecon, bool, struct selabel_handle *, char const *, bool);
SIGNATURE (defaultcon, int, struct selabel_handle *, char const *, mode_t);
SIGNATURE (io_blksize, idx_t, struct stat const *);

/* This build has no <selinux/label.h>: the stubs are what cp uses.  */
#if HAVE_SELINUX_LABEL_H
# error "these tests describe the no-SELinux stub build"
#endif

/* ================= ignorable_ctx_err ================= */

TEST (ignorable_ctx_err_values)
{
  CHECK (ignorable_ctx_err (ENOTSUP));
  CHECK (ignorable_ctx_err (EOPNOTSUPP));   /* same value as ENOTSUP on Linux */
  CHECK (ignorable_ctx_err (ENODATA));
  CHECK (!ignorable_ctx_err (0));
  CHECK (!ignorable_ctx_err (ENOENT));
  CHECK (!ignorable_ctx_err (EACCES));
  CHECK (!ignorable_ctx_err (EPERM));
  CHECK (!ignorable_ctx_err (EINVAL));
  CHECK (!ignorable_ctx_err (ENOSYS));
  CHECK (!ignorable_ctx_err (-ENOTSUP));
  CHECK (!ignorable_ctx_err (-ENODATA));
}

TEST (ignorable_ctx_err_accepts_stub_errno)
{
  /* What cp relies on: the stubs' errno is ignorable.  */
  errno = 0;
  CHECK (!restorecon (NULL, "x", false));
  CHECK (ignorable_ctx_err (errno));
  errno = 0;
  CHECK_INT (defaultcon (NULL, "x", 0644), -1);
  CHECK (ignorable_ctx_err (errno));
}

/* ================= restorecon (stub) ================= */

TEST (restorecon_stub_existing_file)
{
  write_file ("f", "data", 0640);
  struct stat before, after;
  CHECK_INT (lstat ("f", &before), 0);
  errno = 0;
  CHECK (restorecon (NULL, "f", false) == false);
  CHECK_ERRNO (ENOTSUP);
  CHECK_INT (lstat ("f", &after), 0);
  CHECK_INT (after.st_mode, before.st_mode);
  CHECK_INT (after.st_ino, before.st_ino);
  CHECK_INT (after.st_size, before.st_size);
  CHECK_INT (after.st_ctim.tv_sec, before.st_ctim.tv_sec);
  CHECK_INT (after.st_ctim.tv_nsec, before.st_ctim.tv_nsec);
  CHECK_STR (read_file ("f"), "data");
}

TEST (restorecon_stub_recursive_dir)
{
  make_dir ("d", 0755);
  write_file ("d/a", "A", 0600);
  struct stat before, after;
  CHECK_INT (lstat ("d/a", &before), 0);
  errno = 0;
  CHECK (!restorecon (NULL, "d", true));
  CHECK_ERRNO (ENOTSUP);
  CHECK_INT (lstat ("d/a", &after), 0);
  CHECK_INT (after.st_ctim.tv_nsec, before.st_ctim.tv_nsec);
  CHECK_INT (after.st_ctim.tv_sec, before.st_ctim.tv_sec);
}

TEST (restorecon_stub_missing_and_odd_paths)
{
  /* The stub never touches the file system: every path reports ENOTSUP,
     not ENOENT, and nothing is created.  */
  char const *paths[] = { "missing", "/nonexistent/x", "", "/", ".", "a/../b" };
  for (size_t i = 0; i < sizeof paths / sizeof *paths; i++)
    for (int rec = 0; rec < 2; rec++)
      {
        errno = EBADF;
        CHECK (!restorecon (NULL, paths[i], rec));
        CHECK_ERRNO (ENOTSUP);
      }
  CHECK (!exists ("missing"));
  CHECK (!exists ("b"));
}

TEST (restorecon_stub_non_null_handle_not_dereferenced)
{
  /* A bogus handle must not be used.  */
  struct selabel_handle *h = (struct selabel_handle *) (uintptr_t) 0x1;
  errno = 0;
  CHECK (!restorecon (h, "x", true));
  CHECK_ERRNO (ENOTSUP);
}

TEST (restorecon_stub_symlink_untouched)
{
  CHECK_INT (symlink ("dangling", "l"), 0);
  errno = 0;
  CHECK (!restorecon (NULL, "l", false));
  CHECK_ERRNO (ENOTSUP);
  CHECK (S_ISLNK (file_mode ("l")));
  CHECK (!exists ("dangling"));
}

/* ================= defaultcon (stub) ================= */

TEST (defaultcon_stub_returns_enotsup)
{
  mode_t modes[] = { S_IFREG | 0644, S_IFDIR | 0755, S_IFLNK | 0777, S_IFIFO | 0600,
                     S_IFCHR, S_IFBLK, S_IFSOCK, 0 };
  for (size_t i = 0; i < sizeof modes / sizeof *modes; i++)
    {
      errno = 0;
      CHECK_INT (defaultcon (NULL, "new", modes[i]), -1);
      CHECK_ERRNO (ENOTSUP);
    }
  CHECK (!exists ("new"));
}

TEST (defaultcon_stub_paths_and_handle)
{
  struct selabel_handle *h = (struct selabel_handle *) (uintptr_t) 0x1;
  char const *paths[] = { "rel", "/abs/missing", "", "." };
  for (size_t i = 0; i < sizeof paths / sizeof *paths; i++)
    {
      errno = EBADF;
      CHECK_INT (defaultcon (h, paths[i], 0600), -1);
      CHECK_ERRNO (ENOTSUP);
    }
  CHECK (!exists ("rel"));
  /* The process umask / fscreate state is not altered: a new file gets
     ordinary permissions.  */
  mode_t old = umask (022);
  write_file ("after", "", 0644);
  CHECK_INT (file_mode ("after") & 07777, 0644);
  umask (old);
}

/* ================= io_blksize ================= */

static struct stat
st_with (mode_t mode, long blksize)
{
  struct stat st;
  memset (&st, 0, sizeof st);
  st.st_mode = mode;
  st.st_blksize = blksize;
  return st;
}

TEST (io_blksize_constants)
{
  CHECK_INT (IO_BUFSIZE, 262144);
  CHECK_INT (SYS_BUFSIZE_MAX, 2146435072);
}

TEST (io_blksize_common_power_of_two)
{
  struct stat st;
  long sizes[] = { 1, 2, 512, 1024, 4096, 8192, 65536, 131072, 262144 };
  for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++)
    {
      st = st_with (S_IFREG | 0644, sizes[i]);
      CHECK_INT (io_blksize (&st), 262144);
      st = st_with (S_IFIFO | 0644, sizes[i]);
      CHECK_INT (io_blksize (&st), 262144);
    }
}

TEST (io_blksize_larger_power_of_two_kept)
{
  struct stat st = st_with (S_IFREG, 524288);
  CHECK_INT (io_blksize (&st), 524288);
  st = st_with (S_IFDIR, 1 << 20);
  CHECK_INT (io_blksize (&st), 1 << 20);
  st = st_with (S_IFREG, 1L << 30);
  CHECK_INT (io_blksize (&st), 1L << 30);
}

TEST (io_blksize_invalid_blksize_uses_dev_bsize)
{
  /* STP_BLKSIZE maps <= 0 and absurdly large values to DEV_BSIZE (512),
     which then rounds up to IO_BUFSIZE.  */
  long bad[] = { 0, -1, -4096, LONG_MIN, (1L << 61) + 1, 1L << 62, LONG_MAX };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    {
      struct stat st = st_with (S_IFREG, bad[i]);
      CHECK_INT (io_blksize (&st), 262144);
      st = st_with (S_IFCHR, bad[i]);
      CHECK_INT (io_blksize (&st), 262144);
    }
}

TEST (io_blksize_non_power_of_two_regular_rounds_to_power)
{
  /* 3000: smallest multiple >= 262144 is 264000; regular files round to 2^19.  */
  struct stat st = st_with (S_IFREG, 3000);
  CHECK_INT (io_blksize (&st), 524288);
  /* 262145 itself (already >= IO_BUFSIZE) -> next power of two.  */
  st = st_with (S_IFREG, 262145);
  CHECK_INT (io_blksize (&st), 524288);
  /* 262143 -> 262143 * 2 = 524286 -> 524288.  */
  st = st_with (S_IFREG, 262143);
  CHECK_INT (io_blksize (&st), 524288);
  /* 3 -> 262146 -> 524288.  */
  st = st_with (S_IFREG, 3);
  CHECK_INT (io_blksize (&st), 524288);
  /* 1000000 -> 1048576.  */
  st = st_with (S_IFREG, 1000000);
  CHECK_INT (io_blksize (&st), 1048576);
  /* A multiple of IO_BUFSIZE that is not a power of two: 3 * 262144.  */
  st = st_with (S_IFREG, 3 * 262144);
  CHECK_INT (io_blksize (&st), 1048576);
}

TEST (io_blksize_non_power_of_two_non_regular_kept)
{
  mode_t types[] = { S_IFIFO, S_IFCHR, S_IFBLK, S_IFDIR, S_IFSOCK, S_IFLNK, 0 };
  for (size_t i = 0; i < sizeof types / sizeof *types; i++)
    {
      struct stat st = st_with (types[i], 3000);
      CHECK_INT (io_blksize (&st), 264000);
      st = st_with (types[i], 262145);
      CHECK_INT (io_blksize (&st), 262145);
      st = st_with (types[i], 262143);
      CHECK_INT (io_blksize (&st), 524286);
      st = st_with (types[i], 3 * 262144);
      CHECK_INT (io_blksize (&st), 3 * 262144);
    }
}

TEST (io_blksize_capped_at_sys_bufsize_max)
{
  struct stat st = st_with (S_IFREG, 1L << 31);
  CHECK_INT (io_blksize (&st), SYS_BUFSIZE_MAX);
  st = st_with (S_IFIFO, 1L << 31);
  CHECK_INT (io_blksize (&st), SYS_BUFSIZE_MAX);
  /* The largest accepted st_blksize, 2^61.  */
  st = st_with (S_IFREG, 1L << 61);
  CHECK_INT (io_blksize (&st), SYS_BUFSIZE_MAX);
  /* Non-power just below 2^61: regular rounds to 2^61, still capped.  */
  st = st_with (S_IFREG, (1L << 61) - 1);
  CHECK_INT (io_blksize (&st), SYS_BUFSIZE_MAX);
  st = st_with (S_IFSOCK, (1L << 61) - 1);
  CHECK_INT (io_blksize (&st), SYS_BUFSIZE_MAX);
  /* Exactly at the cap and one above.  */
  st = st_with (S_IFIFO, SYS_BUFSIZE_MAX);
  CHECK_INT (io_blksize (&st), SYS_BUFSIZE_MAX);
  st = st_with (S_IFIFO, SYS_BUFSIZE_MAX + 1L);
  CHECK_INT (io_blksize (&st), SYS_BUFSIZE_MAX);
  st = st_with (S_IFIFO, SYS_BUFSIZE_MAX - 1L);
  CHECK_INT (io_blksize (&st), SYS_BUFSIZE_MAX - 1L);
}

TEST (io_blksize_result_is_multiple_of_blksize_for_non_regular)
{
  for (long b = 1; b <= 70000; b += 997)
    {
      struct stat st = st_with (S_IFIFO, b);
      idx_t r = io_blksize (&st);
      if (r % b != 0 || r < 262144 || r - b >= 262144)
        UNIT_FAIL ("blksize %ld -> %td", b, r);
      st = st_with (S_IFREG, b);
      idx_t q = io_blksize (&st);
      if ((q & (q - 1)) != 0 || q < r || q >= 2 * r)
        UNIT_FAIL ("regular blksize %ld -> %td", b, q);
    }
}

TEST (io_blksize_real_files)
{
  write_file ("f", "x", 0600);
  CHECK_INT (mkfifo ("p", 0600), 0);
  struct stat st;
  CHECK_INT (stat ("f", &st), 0);
  idx_t r = io_blksize (&st);
  CHECK (r >= 262144 && (r & (r - 1)) == 0);
  CHECK (r % st.st_blksize == 0);
  CHECK_INT (stat ("p", &st), 0);
  r = io_blksize (&st);
  CHECK (r >= 262144 && r % (st.st_blksize > 0 ? st.st_blksize : 512) == 0);
  /* The argument is not modified.  */
  struct stat copy = st;
  io_blksize (&st);
  CHECK (memcmp (&copy, &st, sizeof st) == 0);
}
