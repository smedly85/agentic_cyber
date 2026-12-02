/* dirchownmod.c (gnulib): dirchownmod's mode handling and error paths --
   which bits MODE_BITS lets through, no chmod when nothing changes, the
   fchmod / lchmod / chmod choice (descriptor, freshly made, existing),
   special bits, non-directories, stat/fstat failures, and that FD is
   always closed with errno preserved.  */
#include "dirchownmod.c"
#include "unit.h"
#include "test_mkdirp_util.h"

SIGNATURE (dirchownmod, int, int, char const *, mode_t, uid_t, gid_t, mode_t, mode_t);

#define KEEP ((mode_t) -1)
#define NOUID ((uid_t) -1)
#define NOGID ((gid_t) -1)

/* A root-owned directory this user cannot chmod (for EPERM paths).  */
static char const *
foreign_dir (void)
{
  need_non_root ();
  struct stat st;
  if (stat ("/", &st) != 0 || st.st_uid == geteuid ())
    SKIP ("/ is owned by this user");
  return "/";
}

TEST (mode_set_by_name)
{
  make_dir ("d", 0700);
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, NOGID, 0750, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 0750);
  CHECK (S_ISDIR (file_mode ("d")));
}

TEST (mode_bits_mask_preserves_other_bits)
{
  /* chmod_mode = MODE | (old & CHMOD_MODE_BITS & ~MODE_BITS).  */
  make_dir ("d", 0755);
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, NOGID, 0000, 0070), 0);
  CHECK_INT (file_mode ("d") & 07777, 0705);
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, NOGID, 0020, 0020), 0);
  CHECK_INT (file_mode ("d") & 07777, 0725);
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, NOGID, 0, 0), 0);
  CHECK_INT (file_mode ("d") & 07777, 0725);
}

TEST (mode_special_bits)
{
  make_dir ("d", 0755);
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, NOGID, 01777, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 01777);
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, NOGID, 02755, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 02755);
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, NOGID, 04700, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 04700);
  /* Clearing only setgid, keeping the rest.  */
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, NOGID, 06711, 07777), 0);
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, NOGID, 0, S_ISGID), 0);
  CHECK_INT (file_mode ("d") & 07777, 04711);
}

TEST (mode_unchanged_means_no_chmod)
{
  /* On a directory this user may not chmod, a request that changes no
     masked bit succeeds because chmod is never called.  */
  char const *d = foreign_dir ();
  mode_t m = file_mode (d) & 07777;
  CHECK_INT (dirchownmod (-1, d, KEEP, NOUID, NOGID, m, 07777), 0);
  CHECK_INT (dirchownmod (-1, d, KEEP, NOUID, NOGID, 0, 0), 0);
  /* Only bits outside MODE_BITS differ: still no chmod.  */
  CHECK_INT (dirchownmod (-1, d, KEEP, NOUID, NOGID, m & 0700, 0700), 0);
  /* Owner and group equal to the current ones: no chown either.  */
  struct stat st;
  stat (d, &st);
  CHECK_INT (dirchownmod (-1, d, KEEP, st.st_uid, st.st_gid, m, 07777), 0);
  CHECK_INT (file_mode (d) & 07777, m);
}

TEST (mode_chmod_failure_existing_by_name)
{
  char const *d = foreign_dir ();
  mode_t m = file_mode (d) & 07777;
  errno = 0;
  CHECK_INT (dirchownmod (-1, d, KEEP, NOUID, NOGID, m ^ 0001, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (file_mode (d) & 07777, m);
}

TEST (mode_chmod_failure_fresh_uses_lchmod)
{
  char const *d = foreign_dir ();
  mode_t m = file_mode (d) & 07777;
  errno = 0;
  CHECK_INT (dirchownmod (-1, d, 0700, NOUID, NOGID, m ^ 0001, 07777), -1);
  CHECK_ERRNO (EPERM);
}

TEST (mode_fchmod_failure_closes_fd)
{
  char const *d = foreign_dir ();
  int fd = open (d, O_RDONLY | O_DIRECTORY);
  CHECK (fd >= 0);
  mode_t m = file_mode (d) & 07777;
  errno = 0;
  CHECK_INT (dirchownmod (fd, "ignored", KEEP, NOUID, NOGID, m ^ 0001, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK (!fd_open (fd));
}

TEST (mode_by_descriptor_ignores_name)
{
  /* With FD, fstat/fchmod act on the descriptor; DIR is not looked up.  */
  make_dir ("d", 0700);
  int fd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (fd >= 0);
  CHECK_INT (dirchownmod (fd, "no-such-name", KEEP, NOUID, NOGID, 0751, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 0751);
  CHECK (!fd_open (fd));                /* closed on success */
  CHECK (!exists ("no-such-name"));
}

TEST (mode_by_descriptor_no_change_closes)
{
  make_dir ("d", 0750);
  int fd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK_INT (dirchownmod (fd, "d", 0750, NOUID, NOGID, 0750, 07777), 0);
  CHECK (!fd_open (fd));
}

TEST (mode_fresh_dir_by_name_uses_lchmod)
{
  /* MKDIR_MODE != -1: DIR was just made, so the name is changed without
     following symlinks (lchmod); a plain directory works.  */
  make_dir ("d", 0700);
  CHECK_INT (dirchownmod (-1, "d", 0700, NOUID, NOGID, 02770, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 02770);
}

TEST (mode_fresh_symlink_is_not_followed)
{
  /* stat follows the symlink (a directory), but lchmod refuses to change
     a symlink's mode on Linux: EOPNOTSUPP, and the target is untouched.  */
  make_dir ("d", 0700);
  CHECK (symlink ("d", "l") == 0);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "l", 0700, NOUID, NOGID, 0755, 07777), -1);
  CHECK_ERRNO (EOPNOTSUPP);
  CHECK_INT (file_mode ("d") & 07777, 0700);
}

TEST (mode_existing_symlink_is_followed)
{
  make_dir ("d", 0700);
  CHECK (symlink ("d", "l") == 0);
  CHECK_INT (dirchownmod (-1, "l", KEEP, NOUID, NOGID, 0755, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 0755);
  CHECK (S_ISLNK (file_mode ("l")));
}

TEST (mode_unsearchable_dir_by_name)
{
  /* stat needs search permission on the parent only.  */
  need_non_root ();
  make_dir ("d", 0000);
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, NOGID, 0700, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 0700);
}

TEST (err_missing_name)
{
  errno = 0;
  CHECK_INT (dirchownmod (-1, "missing", KEEP, NOUID, NOGID, 0700, 07777), -1);
  CHECK_ERRNO (ENOENT);
  CHECK (!exists ("missing"));
}

TEST (err_name_under_file)
{
  write_file ("f", "", 0644);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "f/x", KEEP, NOUID, NOGID, 0700, 07777), -1);
  CHECK_ERRNO (ENOTDIR);
}

TEST (err_dangling_symlink)
{
  CHECK (symlink ("nowhere", "l") == 0);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "l", 0700, NOUID, NOGID, 0700, 07777), -1);
  CHECK_ERRNO (ENOENT);
}

TEST (err_bad_descriptor)
{
  /* fstat fails with EBADF; the (failing) close keeps errno EBADF.  */
  errno = 0;
  CHECK_INT (dirchownmod (999, "d", KEEP, NOUID, NOGID, 0700, 07777), -1);
  CHECK_ERRNO (EBADF);
}

TEST (err_regular_file_by_name)
{
  write_file ("f", "", 0644);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "f", KEEP, NOUID, NOGID, 0700, 07777), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_INT (file_mode ("f") & 07777, 0644);    /* not chmodded */
}

TEST (err_symlink_to_file)
{
  write_file ("f", "", 0644);
  CHECK (symlink ("f", "l") == 0);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "l", KEEP, NOUID, NOGID, 0700, 07777), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_INT (file_mode ("f") & 07777, 0644);
}

TEST (err_non_directory_descriptor_closed)
{
  write_file ("f", "", 0644);
  int fd = open ("f", O_RDONLY);
  errno = 0;
  CHECK_INT (dirchownmod (fd, "f", 0700, NOUID, NOGID, 0700, 07777), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK (!fd_open (fd));
  CHECK_INT (file_mode ("f") & 07777, 0644);
  /* Also for a FIFO.  */
  CHECK (mkfifo ("p", 0600) == 0);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "p", KEEP, NOUID, NOGID, 0700, 07777), -1);
  CHECK_ERRNO (ENOTDIR);
}

/* Open directory PATH as descriptor 0 (stdin closed first).  */
static int
open_as_fd0 (char const *path)
{
  close (0);
  int fd = open (path, O_RDONLY | O_DIRECTORY);
  if (fd != 0)
    UNIT_FAIL ("expected descriptor 0, got %d", fd);
  return fd;
}

TEST (mode_descriptor_zero_is_a_descriptor)
{
  /* 0 is a valid FD: fstat/fchmod use it (DIR is not looked up) and it is
     closed afterwards.  */
  make_dir ("d", 0700);
  int fd = open_as_fd0 ("d");
  CHECK_INT (dirchownmod (fd, "no-such-name", KEEP, NOUID, NOGID, 0751, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 0751);
  CHECK (!fd_open (0));
  /* Also when nothing changes.  */
  fd = open_as_fd0 ("d");
  CHECK_INT (dirchownmod (fd, "no-such-name", 0700, NOUID, NOGID, 0751, 07777), 0);
  CHECK (!fd_open (0));
}

TEST (mode_descriptor_zero_failure_closes_it)
{
  /* fchmod / fchown on descriptor 0 fail with EPERM (not ENOENT from the
     unused name), and descriptor 0 is closed.  */
  char const *d = foreign_dir ();
  mode_t m = file_mode (d) & 07777;
  int fd = open_as_fd0 (d);
  errno = 0;
  CHECK_INT (dirchownmod (fd, "no-such-name", KEEP, NOUID, NOGID, m ^ 0001, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK (!fd_open (0));
  fd = open_as_fd0 (d);
  errno = 0;
  CHECK_INT (dirchownmod (fd, "no-such-name", 0700, geteuid (), NOGID, m, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK (!fd_open (0));
}
