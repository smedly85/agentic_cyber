/* modechange.c (gnulib): mode_create_from_ref -- copy the permission bits of a
   reference file (following symlinks), and every stat() failure it reports
   through errno.  */
#include "modechange.c"
#include "unit.h"
#include "test_modechange_util.h"

#include <limits.h>

SIGNATURE (mode_create_from_ref, struct mode_change *, char const *);
SIGNATURE (mode_adjust, mode_t, mode_t, bool, mode_t, struct mode_change const *, mode_t *);

static void
check_ref (char const *ref, mode_t expect_value_perm, mode_t expect_type)
{
  errno = 0;
  struct mode_change *m = mode_create_from_ref (ref);
  if (!m)
    UNIT_FAIL ("mode_create_from_ref (\"%s\"): %s", ref, strerror (errno));
  CHECK_INT (m[0].op, '=');
  CHECK_INT (m[0].flag, MODE_ORDINARY_CHANGE);
  CHECK_INT (m[0].affected, CHMOD_MODE_BITS);
  CHECK_INT (m[0].mentioned, CHMOD_MODE_BITS);
  CHECK_INT (m[0].value, expect_type | expect_value_perm);  /* raw st_mode */
  CHECK_INT (m[1].flag, MODE_DONE);
  /* Applied: exactly the reference's permission bits, umask and directory
     rules notwithstanding (everything is mentioned). */
  mode_t bits;
  CHECK_INT (mode_adjust (07777, false, 0777, m, &bits), expect_value_perm);
  CHECK_INT (bits, 07777);
  CHECK_INT (mode_adjust (06000, true, 0, m, &bits), expect_value_perm);
  CHECK_INT (bits, 07777);
  free (m);
}

static void
check_ref_fails (char const *ref, int err)
{
  errno = 0;
  CHECK (mode_create_from_ref (ref) == NULL);
  CHECK_ERRNO (err);
}

TEST (ref_regular_file)
{
  write_file ("f", "x", 0640);
  check_ref ("f", 0640, S_IFREG);
  write_file ("z", "", 0);
  check_ref ("z", 0, S_IFREG);
  write_file ("all", "", 0777);
  check_ref ("all", 0777, S_IFREG);
}

TEST (ref_directory_with_special_bits)
{
  make_dir ("d", 0755);
  if (chmod ("d", 03775) != 0 || (file_mode ("d") & 07777) != 03775)
    SKIP ("cannot set setgid+sticky on a directory here");
  check_ref ("d", 03775, S_IFDIR);
  check_ref (".", file_mode (".") & 07777, S_IFDIR);
}

TEST (ref_file_with_setid_bits)
{
  write_file ("f", "", 0644);
  if (chmod ("f", 06755) != 0 || (file_mode ("f") & 07777) != 06755)
    SKIP ("cannot set setuid+setgid on a file here");
  check_ref ("f", 06755, S_IFREG);
}

TEST (ref_follows_symlinks)
{
  write_file ("f", "", 0604);
  CHECK (symlink ("f", "l") == 0);
  CHECK (symlink ("l", "ll") == 0);
  check_ref ("l", 0604, S_IFREG);
  check_ref ("ll", 0604, S_IFREG);
  make_dir ("d", 0711);
  CHECK (symlink ("d", "ld") == 0);
  check_ref ("ld", 0711, S_IFDIR);
  check_ref ("ld/", 0711, S_IFDIR);
}

TEST (ref_fifo_and_device)
{
  CHECK (mkfifo ("p", 0600) == 0);
  CHECK (chmod ("p", 0621) == 0);
  check_ref ("p", 0621, S_IFIFO);
  struct stat st;
  if (stat ("/dev/null", &st) != 0)
    SKIP ("no /dev/null");
  check_ref ("/dev/null", st.st_mode & 07777, S_IFCHR);
}

TEST (ref_absolute_and_dotted_paths)
{
  write_file ("f", "", 0612);
  char cwd[PATH_MAX], abs[PATH_MAX + 8];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (abs, sizeof abs, "%s/f", cwd);
  check_ref (abs, 0612, S_IFREG);
  make_dir ("d", 0755);
  check_ref ("d/../f", 0612, S_IFREG);
  check_ref ("./f", 0612, S_IFREG);
}

TEST (ref_missing)
{
  check_ref_fails ("nope", ENOENT);
  check_ref_fails ("", ENOENT);
  make_dir ("d", 0755);
  check_ref_fails ("d/nope", ENOENT);
  check_ref_fails ("nope/x", ENOENT);
}

TEST (ref_dangling_symlink)
{
  CHECK (symlink ("missing", "l") == 0);
  check_ref_fails ("l", ENOENT);
}

TEST (ref_not_a_directory)
{
  write_file ("f", "", 0644);
  check_ref_fails ("f/x", ENOTDIR);
  check_ref_fails ("f/", ENOTDIR);
}

TEST (ref_symlink_loop)
{
  CHECK (symlink ("b", "a") == 0);
  CHECK (symlink ("a", "b") == 0);
  check_ref_fails ("a", ELOOP);
  CHECK (symlink ("self", "self") == 0);
  check_ref_fails ("self/x", ELOOP);
}

TEST (ref_name_too_long)
{
  char *name = repeat_str ("n", NAME_MAX + 1);
  check_ref_fails (name, ENAMETOOLONG);
  free (name);
  char *path = repeat_str ("a/", PATH_MAX);
  check_ref_fails (path, ENAMETOOLONG);
  free (path);
}

TEST (ref_permission_denied)
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory search permission");
  make_dir ("d", 0755);
  write_file ("d/f", "", 0644);
  CHECK (chmod ("d", 0600) == 0);       /* readable, not searchable */
  check_ref_fails ("d/f", EACCES);
  CHECK (chmod ("d", 0) == 0);
  check_ref_fails ("d/f", EACCES);
  CHECK (chmod ("d", 0755) == 0);
  check_ref ("d/f", 0644, S_IFREG);
}

TEST (ref_unreadable_file_is_fine)
{
  /* Only stat() is needed: a mode-0 file in a searchable dir works. */
  write_file ("f", "", 0);
  check_ref ("f", 0, S_IFREG);
}

TEST (ref_independent_allocations)
{
  write_file ("a", "", 0700);
  write_file ("b", "", 0007);
  struct mode_change *ma = mode_create_from_ref ("a");
  struct mode_change *mb = mode_create_from_ref ("b");
  CHECK (ma && mb && ma != mb);
  CHECK (chmod ("a", 0) == 0);           /* captured at creation time */
  CHECK_INT (mode_adjust (0, false, 0, ma, NULL), 0700);
  CHECK_INT (mode_adjust (0, false, 0, mb, NULL), 0007);
  free (ma);
  free (mb);
}
