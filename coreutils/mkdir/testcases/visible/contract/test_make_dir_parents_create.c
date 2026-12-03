/* Contract "make_dir_parents": missing ancestors and PATH are created, new
   ancestors get (0777 & ~umask) | 0300 and a new PATH 0777 & ~umask under
   many umasks, set-group-ID inherited from the parent, an existing directory
   is left alone, errno on failure.  Adapted from
   visible/unit/test_mkdir-p_create.c, test_mkdir-p_existing.c,
   test_mkdir-p_errors.c and test_mkdir-p_inject.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

CONTRACT_TEST (mdp_creates_missing_ancestors, "make_dir_parents", "-p")
{
  umask (022);
  remember_cwd ();
  int rc;
  RUN_CAPTURED (rc, make_dir_parents ("top/mid/leaf"));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("top"), 0755);
  CHECK_MODE (PERM ("top/mid"), 0755);
  CHECK_MODE (PERM ("top/mid/leaf"), 0755);
  CHECK_INT (count_entries ("top/mid/leaf"), 0);
  /* in this process: working directory and umask unchanged */
  CHECK_INT (make_dir_parents ("top/other/x"), 0);
  CHECK (cwd_is (test_dir));
  CHECK_MODE (cur_umask (), 022);
}

/* New ancestors get owner write and search on top of 0777 & ~umask; PATH
   itself does not.  */
CONTRACT_TEST (mdp_ancestors_get_owner_wx, "make_dir_parents", "-p")
{
  umask (0300);
  CHECK_INT (make_dir_parents ("k1/k2/k3"), 0);
  CHECK_MODE (PERM ("k1"), 0777);
  CHECK_MODE (PERM ("k1/k2"), 0777);
  CHECK_MODE (PERM ("k1/k2/k3"), 0477);
  umask (077);
  CHECK_INT (make_dir_parents ("j1/j2"), 0);
  CHECK_MODE (PERM ("j1"), 0700);
  CHECK_MODE (PERM ("j1/j2"), 0700);
  CHECK_MODE (cur_umask (), 077);
}

/* The modes of new ancestors and of PATH under a range of umasks; the umask
   is the same afterwards.  */
CONTRACT_TEST (mdp_modes_per_umask, "make_dir_parents", "-p")
{
  static mode_t const um[] = { 027, 0, 0333, 0222, 0700, 0577 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      char solo[16], anc[16], leaf[24];
      snprintf (solo, sizeof solo, "u%zu", i);
      snprintf (anc, sizeof anc, "w%zu", i);
      snprintf (leaf, sizeof leaf, "w%zu/x/y", i);
      umask (um[i]);
      CHECK_INT (make_dir_parents (solo), 0);
      CHECK_INT (make_dir_parents (leaf), 0);
      CHECK_MODE (cur_umask (), um[i]);
      umask (022);
      CHECK_MODE (PERM (solo), 0777 & ~um[i]);
      CHECK_MODE (PERM (anc), (0777 & ~um[i]) | 0300);
      CHECK_MODE (PERM (leaf), 0777 & ~um[i]);
      CHECK (chmod (anc, 0700) == 0);
      snprintf (anc, sizeof anc, "w%zu/x", i);
      CHECK_MODE (PERM (anc), (0777 & ~um[i]) | 0300);
    }
}

/* In a set-group-ID directory, new ancestors and PATH inherit the bit.  */
CONTRACT_TEST (mdp_setgid_parent_inherited, "make_dir_parents", "-p")
{
  umask (022);
  make_dir ("gp", 0755);
  if (chmod ("gp", 02755) != 0 || !(PERM ("gp") & 02000))
    SKIP ("cannot make a set-group-ID directory here");
  CHECK_INT (make_dir_parents ("gp/child"), 0);
  CHECK_MODE (PERM ("gp/child"), 02755);
  CHECK_INT (make_dir_parents ("gp/anc/leaf"), 0);
  CHECK_MODE (PERM ("gp/anc"), 02755);
  CHECK_MODE (PERM ("gp/anc/leaf"), 02755);
}

CONTRACT_TEST (mdp_existing_directory_preserved, "make_dir_parents", "-p")
{
  umask (0);
  make_dir ("keep", 0705);
  CHECK_INT (make_dir_parents ("keep"), 0);
  CHECK_MODE (PERM ("keep"), 0705);
  /* a symlink to a directory counts as an existing directory */
  CHECK (symlink ("keep", "alias") == 0);
  CHECK_INT (make_dir_parents ("alias"), 0);
  CHECK_INT (make_dir_parents ("alias/sub"), 0);
  CHECK (IS_DIR ("keep/sub"));
  CHECK_MODE (PERM ("keep"), 0705);
  CHECK_MODE (PERM ("keep/sub"), 0777);
  CHECK (S_ISLNK (file_mode ("alias")));
}

CONTRACT_TEST (mdp_errno_on_failure, "make_dir_parents", "-p")
{
  write_file ("blocker", "", 0644);
  errno = 0;
  CHECK_INT (make_dir_parents ("blocker"), -1);
  CHECK_ERRNO (EEXIST);
  errno = 0;
  CHECK_INT (make_dir_parents ("blocker/a/b"), -1);
  CHECK_ERRNO (ENOTDIR);
  if (geteuid () != 0)
    {
      make_dir ("shut", 0555);
      errno = 0;
      CHECK_INT (make_dir_parents ("shut/a/b"), -1);
      CHECK_ERRNO (EACCES);
      CHECK_INT (count_entries ("shut"), 0);
    }
}

CONTRACT_TEST (mdp_injected_mkdir_failure, "make_dir_parents", "-p")
{
  contract_fault_mkdir ("second", EROFS, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("first/second/third"), -1);
  CHECK_ERRNO (EROFS);
  CHECK (IS_DIR ("first"));
  CHECK (!exists ("first/second"));
  /* and on the final component */
  contract_fault_mkdir ("third", ENOSPC, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("first/third"), -1);
  CHECK_ERRNO (ENOSPC);
  CHECK (!exists ("first/third"));
}
