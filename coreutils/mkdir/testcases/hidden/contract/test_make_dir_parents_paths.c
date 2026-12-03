/* Hidden duals of visible/contract/test_make_dir_parents_paths.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

CONTRACT_TEST (mdp_path_slashes_and_dots, "make_dir_parents", "-p")
{
  umask (077);
  CHECK_INT (make_dir_parents ("s1/././/s2///s3//"), 0);
  CHECK (IS_DIR ("s1/s2/s3"));
  CHECK_MODE (PERM ("s1"), 0700);
  CHECK_MODE (PERM ("s1/s2/s3"), 0700);
  CHECK_INT (count_entries ("s1"), 1);
  CHECK_INT (count_entries ("s1/s2"), 1);
  CHECK_INT (make_dir_parents (".//s1/./s4/."), 0);
  CHECK (IS_DIR ("s1/s4"));
  CHECK_INT (count_entries ("s1"), 2);
  CHECK_INT (count_entries ("."), 1);
}

CONTRACT_TEST (mdp_path_dotdot, "make_dir_parents", "-p")
{
  umask (022);
  CHECK_INT (make_dir_parents ("g1/g2/../g3/../../g4/g5"), 0);
  CHECK (IS_DIR ("g1/g2") && IS_DIR ("g1/g3") && IS_DIR ("g4/g5"));
  CHECK_INT (count_entries ("g1"), 2);
  CHECK_INT (make_dir_parents ("h1/.."), 0);
  CHECK (IS_DIR ("h1") && count_entries ("h1") == 0);
  CHECK_INT (count_entries ("."), 3);
}

CONTRACT_TEST (mdp_path_leading_dotdot, "make_dir_parents", "-p")
{
  make_dir ("one", 0755);
  make_dir ("one/two", 0755);
  CHECK (chdir ("one/two") == 0);
  remember_cwd ();
  CHECK_INT (make_dir_parents ("../../three/four/five"), 0);
  CHECK (IS_DIR ("../../three/four/five"));
  CHECK (cwd_is (test_dir));
  CHECK_INT (count_entries ("."), 0);
  CHECK_INT (count_entries (".."), 1);
}

CONTRACT_TEST (mdp_path_dotlike_names, "make_dir_parents", "-p")
{
  CHECK_INT (make_dir_parents ("..../.x./...y/."), 0);
  CHECK (IS_DIR ("..../.x./...y"));
  CHECK_INT (make_dir_parents ("--help/-q/-"), 0);
  CHECK (IS_DIR ("--help/-q/-"));
  CHECK_INT (make_dir_parents (".h/..i"), 0);
  CHECK (IS_DIR (".h/..i"));
  CHECK_INT (count_entries ("."), 3);
}

CONTRACT_TEST (mdp_path_absolute, "make_dir_parents", "-p")
{
  umask (072);
  remember_cwd ();
  char path[4200];
  snprintf (path, sizeof path, "%s/ab/cd/ef", test_dir);
  CHECK_INT (make_dir_parents (path), 0);
  CHECK (IS_DIR ("ab/cd/ef"));
  CHECK_MODE (PERM ("ab"), 0705);
  CHECK_MODE (PERM ("ab/cd"), 0705);
  CHECK_MODE (PERM ("ab/cd/ef"), 0705);
  snprintf (path, sizeof path, "%s/./ab/../gh//", test_dir);
  CHECK_INT (make_dir_parents (path), 0);
  CHECK (IS_DIR ("gh"));
  CHECK (cwd_is (test_dir));
}

CONTRACT_TEST (mdp_path_symlinked_ancestors, "make_dir_parents", "-p")
{
  make_dir ("vault", 0711);
  make_dir ("vault/room", 0755);
  CHECK (symlink ("vault/room", "door") == 0);
  CHECK (symlink ("..", "vault/room/back") == 0);
  CHECK (symlink ("door", "porch") == 0);
  CHECK_INT (make_dir_parents ("porch/box1/box2"), 0);
  CHECK (IS_DIR ("vault/room/box1/box2"));
  CHECK_INT (make_dir_parents ("door/back/annex/a"), 0);
  CHECK (IS_DIR ("vault/annex/a"));
  CHECK_MODE (PERM ("vault"), 0711);
  CHECK (S_ISLNK (file_mode ("door")) && S_ISLNK (file_mode ("porch")));
  CHECK_INT (count_entries ("."), 3);
}

CONTRACT_TEST (mdp_path_deep_and_long, "make_dir_parents", "-p")
{
  char path[4096];
  size_t len = 0;
  for (int i = 0; i < 300; i++)
    len += snprintf (path + len, sizeof path - len, "%s%c", i ? "/" : "", 'a' + i % 26);
  CHECK_INT (make_dir_parents (path), 0);
  CHECK (IS_DIR (path));
  char comp[101];
  memset (comp, 'w', 100);
  comp[100] = '\0';
  len = 0;
  for (int i = 0; i < 39; i++)
    len += snprintf (path + len, sizeof path - len, "%s%s", i ? "//" : "", comp);
  CHECK (len > 3900 && len < 4050);
  CHECK_INT (make_dir_parents (path), 0);
  CHECK (IS_DIR (path));
}

CONTRACT_TEST (mdp_path_non_utf8, "make_dir_parents", "-p")
{
  CHECK_INT (make_dir_parents ("\x81\x82\x83/\xe9t\xe9/\x7f\x01/"), 0);
  CHECK (IS_DIR ("\x81\x82\x83/\xe9t\xe9/\x7f\x01"));
  CHECK_INT (count_entries ("\x81\x82\x83"), 1);
}

CONTRACT_TEST (mdp_path_not_modified, "make_dir_parents", "-p")
{
  char ok[] = "./nm-a/../nm-b///nm-c";
  CHECK_INT (make_dir_parents (ok), 0);
  CHECK_STR (ok, "./nm-a/../nm-b///nm-c");
  CHECK (IS_DIR ("nm-b/nm-c"));
  make_dir ("nm-b/nm-c/no", 0500);
  char bad[] = "nm-b/nm-c/no/x/y/";
  if (geteuid () != 0)
    CHECK_INT (make_dir_parents (bad), -1);
  CHECK_STR (bad, "nm-b/nm-c/no/x/y/");
}

CONTRACT_TEST (mdp_path_unreadable_cwd, "make_dir_parents", "-p")
{
  remember_cwd ();
  make_dir ("pre", 0755);
  CHECK (chmod (".", 0100) == 0);
  CHECK (chmod ("pre", 0300) == 0);
  CHECK_INT (make_dir_parents ("pre/q1/q2"), 0);
  CHECK_INT (make_dir_parents ("pre/q1"), 0);
  CHECK (cwd_is (test_dir));
  CHECK (chmod (".", 0700) == 0);
  CHECK (chmod ("pre", 0700) == 0);
  CHECK (IS_DIR ("pre/q1/q2"));
}

/* In a working directory this user cannot read: failures are reported (-1
   and errno), a success writes nothing, the working directory stays.  */
CONTRACT_TEST (mdp_unreadable_cwd_failures, "make_dir_parents", "-p")
{
  remember_cwd ();
  write_file ("stone", "", 0600);
  CHECK (symlink ("stone", "lnk") == 0);
  CHECK (symlink ("void", "dang") == 0);
  CHECK (chmod (".", 0300) == 0);
  int rc;
  RUN_CAPTURED (rc, make_dir_parents ("e1/e2/e3") == 0 ? 5 : 6);
  errno = 0;
  int r1 = make_dir_parents ("e1/../lnk/q");
  int e1 = errno;
  errno = 0;
  int r2 = make_dir_parents ("dang");
  int e2 = errno;
  contract_fault_mkdir ("u2", ENOSPC, 0);
  errno = 0;
  int r3 = make_dir_parents ("u1/u2/u3");
  int e3 = errno;
  contract_fault_clear ();
  bool same = cwd_is (test_dir);
  CHECK (chmod (".", 0700) == 0);
  CHECK_INT (rc, 5);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("e1/e2/e3"));
  CHECK_INT (r1, -1);
  errno = e1;
  CHECK_ERRNO (ENOTDIR);
  CHECK_INT (r2, -1);
  errno = e2;
  CHECK_ERRNO (EEXIST);
  CHECK_INT (r3, -1);
  errno = e3;
  CHECK_ERRNO (ENOSPC);
  CHECK (IS_DIR ("u1") && !exists ("u1/u2"));
  CHECK (!exists ("void"));
  CHECK (same);
}

/* Standard input closed, so file descriptor 0 is free for whatever the
   implementation opens: same results, working directory unchanged.  */
CONTRACT_TEST (mdp_closed_stdin, "make_dir_parents", "-p")
{
  umask (077);
  remember_cwd ();
  CHECK (symlink ("nothing", "ghost") == 0);
  close (STDIN_FILENO);
  CHECK_INT (make_dir_parents ("k1/k2"), 0);
  CHECK (cwd_is (test_dir));
  CHECK_INT (make_dir_parents ("k1/k2/k3/k4"), 0);
  CHECK (cwd_is (test_dir));
  CHECK_INT (make_dir_parents ("k1/k2/k3"), 0);
  CHECK (cwd_is (test_dir));
  errno = 0;
  CHECK_INT (make_dir_parents ("ghost"), -1);
  CHECK_ERRNO (EEXIST);
  CHECK (cwd_is (test_dir));
  CHECK (IS_DIR ("k1/k2/k3/k4"));
  CHECK_MODE (PERM ("k1"), 0700);
  CHECK_MODE (PERM ("k1/k2/k3"), 0700);
}
