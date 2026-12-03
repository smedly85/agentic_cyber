/* dirchownmod.c (gnulib): dirchownmod's mode handling and error paths
   (hidden dual of test_dirchownmod_mode.c) -- which bits MODE_BITS lets
   through, no chmod when nothing changes, the fchmod / lchmod / chmod
   choice, special bits, non-directories, stat/fstat failures, and that FD
   is always closed with errno preserved.  */
#include "dirchownmod.c"
#include "unit.h"
#include "test_mkdirp_util.h"

SIGNATURE (dirchownmod, int, int, char const *, mode_t, uid_t, gid_t, mode_t, mode_t);

#define KEEP ((mode_t) -1)
#define NOUID ((uid_t) -1)
#define NOGID ((gid_t) -1)

/* A directory owned by another user, which this user cannot chmod.  */
static char const *
foreign_dir (void)
{
  need_non_root ();
  static char const *const cand[] = { "/usr", "/etc", "/" };
  for (size_t i = 0; i < sizeof cand / sizeof *cand; i++)
    {
      struct stat st;
      if (stat (cand[i], &st) == 0 && S_ISDIR (st.st_mode)
          && st.st_uid != geteuid ())
        return cand[i];
    }
  SKIP ("no directory owned by another user");
}

TEST (mode_set_by_name)
{
  make_dir ("x", 0711);
  CHECK_INT (dirchownmod (-1, "x", KEEP, NOUID, NOGID, 0705, 07777), 0);
  CHECK_INT (file_mode ("x") & 07777, 0705);
  CHECK (S_ISDIR (file_mode ("x")));
}

TEST (mode_bits_mask_preserves_other_bits)
{
  make_dir ("x", 0700);
  CHECK_INT (dirchownmod (-1, "x", KEEP, NOUID, NOGID, 0050, 0070), 0);
  CHECK_INT (file_mode ("x") & 07777, 0750);
  CHECK_INT (dirchownmod (-1, "x", KEEP, NOUID, NOGID, 0002, 0007), 0);
  CHECK_INT (file_mode ("x") & 07777, 0752);
  CHECK_INT (dirchownmod (-1, "x", KEEP, NOUID, NOGID, 0, 0400), 0);
  CHECK_INT (file_mode ("x") & 07777, 0352);
  CHECK_INT (dirchownmod (-1, "x", KEEP, NOUID, NOGID, 0, 0), 0);
  CHECK_INT (file_mode ("x") & 07777, 0352);
}

TEST (mode_special_bits)
{
  make_dir ("x", 0700);
  CHECK_INT (dirchownmod (-1, "x", KEEP, NOUID, NOGID, 01755, 07777), 0);
  CHECK_INT (file_mode ("x") & 07777, 01755);
  CHECK_INT (dirchownmod (-1, "x", KEEP, NOUID, NOGID, 02711, 07777), 0);
  CHECK_INT (file_mode ("x") & 07777, 02711);
  CHECK_INT (dirchownmod (-1, "x", KEEP, NOUID, NOGID, 04750, 07777), 0);
  CHECK_INT (file_mode ("x") & 07777, 04750);
  /* Clearing only setuid, keeping the rest.  */
  CHECK_INT (dirchownmod (-1, "x", KEEP, NOUID, NOGID, 07755, 07777), 0);
  CHECK_INT (dirchownmod (-1, "x", KEEP, NOUID, NOGID, 0, S_ISUID), 0);
  CHECK_INT (file_mode ("x") & 07777, 03755);
}

TEST (mode_unchanged_means_no_chmod)
{
  char const *d = foreign_dir ();
  mode_t m = file_mode (d) & 07777;
  CHECK_INT (dirchownmod (-1, d, KEEP, NOUID, NOGID, m, 07777), 0);
  CHECK_INT (dirchownmod (-1, d, 0700, NOUID, NOGID, 07777, 0), 0);
  CHECK_INT (dirchownmod (-1, d, KEEP, NOUID, NOGID, m & 0070, 0070), 0);
  struct stat st;
  stat (d, &st);
  CHECK_INT (dirchownmod (-1, d, KEEP, st.st_uid, st.st_gid, m, 0777), 0);
  CHECK_INT (file_mode (d) & 07777, m);
}

TEST (mode_chmod_failure_existing_by_name)
{
  char const *d = foreign_dir ();
  mode_t m = file_mode (d) & 07777;
  errno = 0;
  CHECK_INT (dirchownmod (-1, d, KEEP, NOUID, NOGID, m ^ 0004, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (file_mode (d) & 07777, m);
}

TEST (mode_chmod_failure_fresh_uses_lchmod)
{
  char const *d = foreign_dir ();
  mode_t m = file_mode (d) & 07777;
  errno = 0;
  CHECK_INT (dirchownmod (-1, d, 0755, NOUID, NOGID, m ^ 0020, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (file_mode (d) & 07777, m);
}

TEST (mode_fchmod_failure_closes_fd)
{
  char const *d = foreign_dir ();
  int fd = open (d, O_RDONLY | O_DIRECTORY);
  CHECK (fd >= 0);
  mode_t m = file_mode (d) & 07777;
  errno = 0;
  CHECK_INT (dirchownmod (fd, "whatever", 0700, NOUID, NOGID, m ^ 0002, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK (!fd_open (fd));
}

TEST (mode_by_descriptor_ignores_name)
{
  make_dir ("dd", 0750);
  int fd = open ("dd", O_RDONLY | O_DIRECTORY);
  CHECK (fd >= 0);
  CHECK_INT (dirchownmod (fd, "phantom", 0750, NOUID, NOGID, 0705, 07777), 0);
  CHECK_INT (file_mode ("dd") & 07777, 0705);
  CHECK (!fd_open (fd));
  CHECK (!exists ("phantom"));
}

TEST (mode_by_descriptor_no_change_closes)
{
  make_dir ("dd", 0705);
  int fd = open ("dd", O_RDONLY | O_DIRECTORY);
  CHECK_INT (dirchownmod (fd, "phantom", KEEP, NOUID, NOGID, 0705, 0777), 0);
  CHECK (!fd_open (fd));
  CHECK_INT (file_mode ("dd") & 07777, 0705);
}

TEST (mode_fresh_dir_by_name_uses_lchmod)
{
  make_dir ("nd", 0700);
  CHECK_INT (dirchownmod (-1, "nd", 0700, NOUID, NOGID, 01750, 07777), 0);
  CHECK_INT (file_mode ("nd") & 07777, 01750);
}

TEST (mode_fresh_symlink_is_not_followed)
{
  make_dir ("real", 0750);
  CHECK (symlink ("real", "sym") == 0);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "sym", 0750, NOUID, NOGID, 0700, 0777), -1);
  CHECK_ERRNO (EOPNOTSUPP);
  CHECK_INT (file_mode ("real") & 07777, 0750);
}

TEST (mode_existing_symlink_is_followed)
{
  make_dir ("real", 0750);
  CHECK (symlink ("real", "sym") == 0);
  CHECK_INT (dirchownmod (-1, "sym", KEEP, NOUID, NOGID, 0711, 0777), 0);
  CHECK_INT (file_mode ("real") & 07777, 0711);
  CHECK (S_ISLNK (file_mode ("sym")));
}

TEST (mode_unsearchable_dir_by_name)
{
  need_non_root ();
  make_dir ("shut", 0200);
  CHECK_INT (dirchownmod (-1, "shut", KEEP, NOUID, NOGID, 0705, 07777), 0);
  CHECK_INT (file_mode ("shut") & 07777, 0705);
}

TEST (err_missing_name)
{
  errno = 0;
  CHECK_INT (dirchownmod (-1, "void", 0700, NOUID, NOGID, 0750, 0777), -1);
  CHECK_ERRNO (ENOENT);
  CHECK (!exists ("void"));
}

TEST (err_name_under_file)
{
  write_file ("reg", "contents", 0600);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "reg/sub", 0700, NOUID, NOGID, 0750, 0777), -1);
  CHECK_ERRNO (ENOTDIR);
}

TEST (err_dangling_symlink)
{
  CHECK (symlink ("gone", "dang") == 0);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "dang", KEEP, NOUID, NOGID, 0750, 0777), -1);
  CHECK_ERRNO (ENOENT);
  CHECK (!exists ("gone"));
}

TEST (err_bad_descriptor)
{
  errno = 0;
  CHECK_INT (dirchownmod (777, "x", 0700, NOUID, NOGID, 0750, 0777), -1);
  CHECK_ERRNO (EBADF);
}

TEST (err_regular_file_by_name)
{
  write_file ("reg", "contents", 0600);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "reg", 0600, NOUID, NOGID, 0750, 0777), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_INT (file_mode ("reg") & 07777, 0600);
}

TEST (err_symlink_to_file)
{
  write_file ("reg", "contents", 0640);
  CHECK (symlink ("reg", "rl") == 0);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "rl", KEEP, NOUID, NOGID, 0750, 0777), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_INT (file_mode ("reg") & 07777, 0640);
}

TEST (err_non_directory_descriptor_closed)
{
  write_file ("reg", "contents", 0640);
  int fd = open ("reg", O_RDONLY);
  errno = 0;
  CHECK_INT (dirchownmod (fd, "reg", KEEP, NOUID, NOGID, 0750, 0777), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK (!fd_open (fd));
  CHECK_INT (file_mode ("reg") & 07777, 0640);
  /* Also for a character device, by name.  */
  errno = 0;
  CHECK_INT (dirchownmod (-1, "/dev/null", 0700, NOUID, NOGID, 0700, 07777), -1);
  CHECK_ERRNO (ENOTDIR);
}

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
  make_dir ("z", 0750);
  int fd = open_as_fd0 ("z");
  CHECK_INT (dirchownmod (fd, "phantom", 0750, NOUID, NOGID, 0711, 07777), 0);
  CHECK_INT (file_mode ("z") & 07777, 0711);
  CHECK (!fd_open (0));
  fd = open_as_fd0 ("z");
  CHECK_INT (dirchownmod (fd, "phantom", KEEP, NOUID, NOGID, 0711, 07777), 0);
  CHECK (!fd_open (0));
  CHECK (!exists ("phantom"));
}

TEST (mode_descriptor_zero_failure_closes_it)
{
  char const *d = foreign_dir ();
  mode_t m = file_mode (d) & 07777;
  int fd = open_as_fd0 (d);
  errno = 0;
  CHECK_INT (dirchownmod (fd, "phantom", 0700, NOUID, NOGID, m ^ 0004, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK (!fd_open (0));
  fd = open_as_fd0 (d);
  errno = 0;
  CHECK_INT (dirchownmod (fd, "phantom", KEEP, geteuid (), getegid (), m, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK (!fd_open (0));
}
