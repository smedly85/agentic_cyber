/* Contract "make_dir_parents": how PATH is read -- repeated and trailing
   slashes, "." and ".." components, names that only look like dots, absolute
   names, symlinked ancestors, long names, non-UTF-8 bytes, an unreadable
   working directory; PATH is not modified.  Adapted from visible/unit/test_mkdir-p_create.c and
   test_mkancesdirs_split.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

/* Repeated slashes, "." components and a trailing slash.  */
CONTRACT_TEST (mdp_path_slashes_and_dots, "make_dir_parents", "-p")
{
  umask (022);
  CHECK_INT (make_dir_parents ("./a1//b1/./c1/"), 0);
  CHECK (IS_DIR ("a1/b1/c1"));
  CHECK_MODE (PERM ("a1"), 0755);
  CHECK_INT (count_entries ("a1"), 1);
  CHECK_INT (count_entries ("a1/b1"), 1);
  CHECK_INT (make_dir_parents ("a1///b1////d1//"), 0);
  CHECK (IS_DIR ("a1/b1/d1"));
  CHECK_INT (count_entries ("."), 1);
}

/* ".." components: what precedes them is created, then left.  */
CONTRACT_TEST (mdp_path_dotdot, "make_dir_parents", "-p")
{
  umask (022);
  CHECK_INT (make_dir_parents ("x1/../x2/leaf"), 0);
  CHECK (IS_DIR ("x1") && count_entries ("x1") == 0);
  CHECK (IS_DIR ("x2/leaf"));
  CHECK_INT (make_dir_parents ("y1/y2/../../y3"), 0);
  CHECK (IS_DIR ("y1/y2") && IS_DIR ("y3"));
  CHECK_INT (make_dir_parents ("x2/leaf/.."), 0);
  CHECK_INT (count_entries ("."), 4);
}

/* A leading "..": relative to the working directory, which stays.  */
CONTRACT_TEST (mdp_path_leading_dotdot, "make_dir_parents", "-p")
{
  make_dir ("inner", 0755);
  CHECK (chdir ("inner") == 0);
  remember_cwd ();
  CHECK_INT (make_dir_parents ("../sib/kid"), 0);
  CHECK (IS_DIR ("../sib/kid"));
  CHECK (cwd_is (test_dir));
  CHECK_INT (count_entries ("."), 0);
}

/* Names that only look like "." or "..", are created literally.  */
CONTRACT_TEST (mdp_path_dotlike_names, "make_dir_parents", "-p")
{
  CHECK_INT (make_dir_parents (".../.a/..b/c./.."), 0);
  CHECK (IS_DIR (".../.a/..b/c."));
  CHECK_INT (make_dir_parents ("-p/--/-"), 0);
  CHECK (IS_DIR ("-p/--/-"));
  CHECK_INT (count_entries ("."), 2);
}

/* An absolute name.  */
CONTRACT_TEST (mdp_path_absolute, "make_dir_parents", "-p")
{
  umask (002);
  remember_cwd ();
  char path[4200];
  snprintf (path, sizeof path, "%s/abs1/abs2/", test_dir);
  CHECK_INT (make_dir_parents (path), 0);
  CHECK (IS_DIR ("abs1/abs2"));
  CHECK_MODE (PERM ("abs1"), 0775);
  CHECK_MODE (PERM ("abs1/abs2"), 0775);
  snprintf (path, sizeof path, "/%s//abs1/abs3", test_dir);
  CHECK_INT (make_dir_parents (path), 0);
  CHECK (IS_DIR ("abs1/abs3"));
  CHECK (cwd_is (test_dir));
}

/* Symlinked ancestors are followed; new directories go into the target.  */
CONTRACT_TEST (mdp_path_symlinked_ancestors, "make_dir_parents", "-p")
{
  make_dir ("real", 0755);
  make_dir ("real/in", 0700);
  CHECK (symlink ("real", "lk") == 0);
  CHECK (symlink ("lk/in", "lk2") == 0);
  CHECK (symlink ("..", "real/up") == 0);
  CHECK_INT (make_dir_parents ("lk/in/n1/n2"), 0);
  CHECK (IS_DIR ("real/in/n1/n2"));
  CHECK_INT (make_dir_parents ("lk2/n3"), 0);
  CHECK (IS_DIR ("real/in/n3"));
  CHECK_INT (make_dir_parents ("real/up/top/t2"), 0);
  CHECK (IS_DIR ("top/t2"));
  CHECK_MODE (PERM ("real/in"), 0700);
  CHECK (S_ISLNK (file_mode ("lk")) && S_ISLNK (file_mode ("lk2")));
}

/* Deep and long names (still below PATH_MAX).  */
CONTRACT_TEST (mdp_path_deep_and_long, "make_dir_parents", "-p")
{
  char path[4096];
  size_t len = 0;
  for (int i = 0; i < 150; i++)
    len += snprintf (path + len, sizeof path - len, "%sd%d", i ? "/" : "", i % 10);
  CHECK_INT (make_dir_parents (path), 0);
  CHECK (IS_DIR (path));
  char comp[61];
  memset (comp, 'L', 60);
  comp[60] = '\0';
  len = 0;
  for (int i = 0; i < 60; i++)
    len += snprintf (path + len, sizeof path - len, "%s%s", i ? "/" : "", comp);
  CHECK (len > 3600 && len < 4000);
  CHECK_INT (make_dir_parents (path), 0);
  CHECK (IS_DIR (path));
}

/* Paths are byte strings.  */
CONTRACT_TEST (mdp_path_non_utf8, "make_dir_parents", "-p")
{
  CHECK_INT (make_dir_parents ("\xff\xfe/\x80 x/\t"), 0);
  CHECK (IS_DIR ("\xff\xfe/\x80 x/\t"));
}

/* PATH is const: the caller's buffer is unchanged, on success and failure. */
CONTRACT_TEST (mdp_path_not_modified, "make_dir_parents", "-p")
{
  char ok[] = "pm1//pm2/./pm3/";
  CHECK_INT (make_dir_parents (ok), 0);
  CHECK_STR (ok, "pm1//pm2/./pm3/");
  write_file ("pm1/stop", "", 0600);
  char bad[] = "pm1/stop/pm4/pm5";
  CHECK_INT (make_dir_parents (bad), -1);
  CHECK_STR (bad, "pm1/stop/pm4/pm5");
}

/* Works in a working directory this user cannot read.  */
CONTRACT_TEST (mdp_path_unreadable_cwd, "make_dir_parents", "-p")
{
  remember_cwd ();
  CHECK (chmod (".", 0300) == 0);
  CHECK_INT (make_dir_parents ("u1/u2/u3"), 0);
  CHECK_INT (make_dir_parents ("u1/u2/u3"), 0);
  CHECK (cwd_is (test_dir));
  CHECK (chmod (".", 0700) == 0);
  CHECK (IS_DIR ("u1/u2/u3"));
}

/* In a working directory this user cannot read: failures are reported (-1
   and errno), a success writes nothing, the working directory stays.  */
CONTRACT_TEST (mdp_unreadable_cwd_failures, "make_dir_parents", "-p")
{
  remember_cwd ();
  write_file ("rock", "", 0600);
  CHECK (chmod (".", 0300) == 0);
  int rc;
  RUN_CAPTURED (rc, make_dir_parents ("s1/s2") == 0 ? 3 : 4);
  errno = 0;
  int r1 = make_dir_parents ("rock/a/b");
  int e1 = errno;
  errno = 0;
  int r2 = make_dir_parents ("rock");
  int e2 = errno;
  contract_fault_mkdir ("t3", EROFS, 0);
  errno = 0;
  int r3 = make_dir_parents ("t1/t2/t3/t4");
  int e3 = errno;
  contract_fault_clear ();
  bool same = cwd_is (test_dir);
  CHECK (chmod (".", 0700) == 0);
  CHECK_INT (rc, 3);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("s1/s2"));
  CHECK_INT (r1, -1);
  errno = e1;
  CHECK_ERRNO (ENOTDIR);
  CHECK_INT (r2, -1);
  errno = e2;
  CHECK_ERRNO (EEXIST);
  CHECK_INT (r3, -1);
  errno = e3;
  CHECK_ERRNO (EROFS);
  CHECK (IS_DIR ("t1/t2") && !exists ("t1/t2/t3"));
  CHECK (same);
}

/* Standard input closed, so file descriptor 0 is free for whatever the
   implementation opens: same results, working directory unchanged.  */
CONTRACT_TEST (mdp_closed_stdin, "make_dir_parents", "-p")
{
  umask (022);
  remember_cwd ();
  write_file ("blk", "", 0600);
  close (STDIN_FILENO);
  CHECK_INT (make_dir_parents ("c1/c2/c3"), 0);
  CHECK (cwd_is (test_dir));
  CHECK_INT (make_dir_parents ("c1/c2/c4"), 0);
  CHECK (cwd_is (test_dir));
  CHECK_INT (make_dir_parents ("c1/c2"), 0);
  CHECK (cwd_is (test_dir));
  errno = 0;
  CHECK_INT (make_dir_parents ("blk/x/y"), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK (cwd_is (test_dir));
  CHECK (IS_DIR ("c1/c2/c3") && IS_DIR ("c1/c2/c4"));
  CHECK_MODE (PERM ("c1"), 0755);
  CHECK_MODE (PERM ("c1/c2"), 0755);
}
