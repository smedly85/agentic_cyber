/* modechange.c (gnulib): mode_create_from_ref -- copy the permission bits of a
   reference file (following symlinks), and every stat() failure it reports
   through errno (hidden dual of test_modechange_ref.c).  */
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
  write_file ("data", "abc", 0604);
  check_ref ("data", 0604, S_IFREG);
  write_file ("none", "", 0);
  check_ref ("none", 0, S_IFREG);
  write_file ("full", "", 0711);
  check_ref ("full", 0711, S_IFREG);
}

TEST (ref_directory_with_special_bits)
{
  make_dir ("sub", 0700);
  if (chmod ("sub", 03711) != 0 || (file_mode ("sub") & 07777) != 03711)
    SKIP ("cannot set setgid+sticky on a directory here");
  check_ref ("sub", 03711, S_IFDIR);
  check_ref ("./", file_mode (".") & 07777, S_IFDIR);
}

TEST (ref_file_with_setid_bits)
{
  write_file ("prog", "", 0600);
  if (chmod ("prog", 06701) != 0 || (file_mode ("prog") & 07777) != 06701)
    SKIP ("cannot set setuid+setgid on a file here");
  check_ref ("prog", 06701, S_IFREG);
}

TEST (ref_follows_symlinks)
{
  write_file ("t", "", 0460);
  CHECK (symlink ("t", "s1") == 0);
  CHECK (symlink ("s1", "s2") == 0);
  CHECK (symlink ("s2", "s3") == 0);
  check_ref ("s1", 0460, S_IFREG);
  check_ref ("s3", 0460, S_IFREG);
  make_dir ("dd", 0751);
  CHECK (symlink ("dd", "ldd") == 0);
  check_ref ("ldd", 0751, S_IFDIR);
  check_ref ("ldd/", 0751, S_IFDIR);
}

TEST (ref_fifo_and_device)
{
  CHECK (mkfifo ("q", 0600) == 0);
  CHECK (chmod ("q", 0412) == 0);
  check_ref ("q", 0412, S_IFIFO);
  struct stat st;
  if (stat ("/dev/zero", &st) != 0)
    SKIP ("no /dev/zero");
  check_ref ("/dev/zero", st.st_mode & 07777, S_IFCHR);
}

TEST (ref_absolute_and_dotted_paths)
{
  write_file ("g", "", 0421);
  char cwd[PATH_MAX], abs[PATH_MAX + 8];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (abs, sizeof abs, "%s/./g", cwd);
  check_ref (abs, 0421, S_IFREG);
  make_dir ("e", 0700);
  check_ref ("e/../g", 0421, S_IFREG);
  check_ref ("././g", 0421, S_IFREG);
}

TEST (ref_missing)
{
  check_ref_fails ("absent", ENOENT);
  check_ref_fails ("", ENOENT);
  make_dir ("e", 0700);
  check_ref_fails ("e/absent", ENOENT);
  check_ref_fails ("absent/y", ENOENT);
}

TEST (ref_dangling_symlink)
{
  CHECK (symlink ("gone", "dl") == 0);
  check_ref_fails ("dl", ENOENT);
}

TEST (ref_not_a_directory)
{
  write_file ("plain", "", 0600);
  check_ref_fails ("plain/y", ENOTDIR);
  check_ref_fails ("plain/", ENOTDIR);
}

TEST (ref_symlink_loop)
{
  CHECK (symlink ("q", "p") == 0);
  CHECK (symlink ("p", "q") == 0);
  check_ref_fails ("q", ELOOP);
  CHECK (symlink ("me", "me") == 0);
  check_ref_fails ("me/y", ELOOP);
}

TEST (ref_name_too_long)
{
  char *name = repeat_str ("m", NAME_MAX + 7);
  check_ref_fails (name, ENAMETOOLONG);
  free (name);
  char *path = repeat_str ("cc/", PATH_MAX / 2);
  check_ref_fails (path, ENAMETOOLONG);
  free (path);
}

TEST (ref_permission_denied)
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory search permission");
  make_dir ("locked", 0700);
  write_file ("locked/in", "", 0600);
  CHECK (chmod ("locked", 0400) == 0);  /* readable, not searchable */
  check_ref_fails ("locked/in", EACCES);
  CHECK (chmod ("locked", 0200) == 0);  /* writable, not searchable */
  check_ref_fails ("locked/in", EACCES);
  CHECK (chmod ("locked", 0700) == 0);
  check_ref ("locked/in", 0600, S_IFREG);
}

TEST (ref_unreadable_file_is_fine)
{
  /* Only stat() is needed: a write-only file in a searchable dir works. */
  write_file ("w", "", 0200);
  check_ref ("w", 0200, S_IFREG);
}

TEST (ref_independent_allocations)
{
  write_file ("x", "", 0070);
  write_file ("y", "", 0500);
  struct mode_change *mx = mode_create_from_ref ("x");
  struct mode_change *my = mode_create_from_ref ("y");
  CHECK (mx && my && mx != my);
  CHECK (chmod ("x", 0777) == 0);        /* captured at creation time */
  CHECK_INT (mode_adjust (07777, false, 0, mx, NULL), 0070);
  CHECK_INT (mode_adjust (07777, true, 0, my, NULL), 0500);
  free (mx);
  free (my);
}
