/* Hidden duals of visible/contract/test_make_dir_parents_create.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

CONTRACT_TEST (mdp_creates_missing_ancestors, "make_dir_parents", "-p")
{
  umask (027);
  remember_cwd ();
  int rc;
  RUN_CAPTURED (rc, make_dir_parents ("s1/s2/s3/s4"));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("s1"), 0750);
  CHECK_MODE (PERM ("s1/s2/s3"), 0750);
  CHECK_MODE (PERM ("s1/s2/s3/s4"), 0750);
  CHECK_INT (count_entries ("s1/s2/s3/s4"), 0);
  CHECK_INT (make_dir_parents ("s1/t2"), 0);
  CHECK (cwd_is (test_dir));
  CHECK_MODE (cur_umask (), 027);
}

CONTRACT_TEST (mdp_ancestors_get_owner_wx, "make_dir_parents", "-p")
{
  umask (0177);
  CHECK_INT (make_dir_parents ("b1/b2/b3"), 0);
  CHECK_MODE (PERM ("b1"), 0700);
  CHECK_MODE (PERM ("b1/b2"), 0700);
  CHECK_MODE (PERM ("b1/b2/b3"), 0600);
  umask (0);
  CHECK_INT (make_dir_parents ("c1/c2"), 0);
  CHECK_MODE (PERM ("c1"), 0777);
  CHECK_MODE (PERM ("c1/c2"), 0777);
  CHECK_MODE (cur_umask (), 0);
}

CONTRACT_TEST (mdp_modes_per_umask, "make_dir_parents", "-p")
{
  static mode_t const um[] = { 0002, 0444, 0111, 0750, 0277, 0767, 0055 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      char solo[16], anc[16], leaf[32];
      snprintf (solo, sizeof solo, "one-%zu", i);
      snprintf (anc, sizeof anc, "tree-%zu", i);
      snprintf (leaf, sizeof leaf, "tree-%zu/p/q/r", i);
      umask (um[i]);
      CHECK_INT (make_dir_parents (solo), 0);
      CHECK_INT (make_dir_parents (leaf), 0);
      CHECK_MODE (cur_umask (), um[i]);
      umask (022);
      CHECK_MODE (PERM (solo), 0777 & ~um[i]);
      CHECK_MODE (PERM (anc), (0777 & ~um[i]) | 0300);
      snprintf (anc, sizeof anc, "tree-%zu/p/q", i);
      CHECK_MODE (PERM (anc), (0777 & ~um[i]) | 0300);
      CHECK_MODE (PERM (leaf), 0777 & ~um[i]);
    }
}

CONTRACT_TEST (mdp_setgid_parent_inherited, "make_dir_parents", "-p")
{
  umask (077);
  make_dir ("grp", 0770);
  if (chmod ("grp", 02770) != 0 || !(PERM ("grp") & 02000))
    SKIP ("cannot make a set-group-ID directory here");
  CHECK_INT (make_dir_parents ("grp/a/b/c"), 0);
  CHECK_MODE (PERM ("grp/a"), 02700);
  CHECK_MODE (PERM ("grp/a/b"), 02700);
  CHECK_MODE (PERM ("grp/a/b/c"), 02700);
  CHECK_INT (make_dir_parents ("grp/d"), 0);
  CHECK_MODE (PERM ("grp/d"), 02700);
}

CONTRACT_TEST (mdp_existing_directory_preserved, "make_dir_parents", "-p")
{
  umask (077);
  make_dir ("stay", 0750);
  CHECK_INT (make_dir_parents ("stay"), 0);
  CHECK_MODE (PERM ("stay"), 0750);
  CHECK (symlink ("stay", "points") == 0);
  CHECK_INT (make_dir_parents ("points/"), 0);
  CHECK_INT (make_dir_parents ("points/q/r"), 0);
  CHECK (IS_DIR ("stay/q/r"));
  CHECK_MODE (PERM ("stay"), 0750);
  CHECK_MODE (PERM ("stay/q/r"), 0700);
  CHECK (S_ISLNK (file_mode ("points")));
}

CONTRACT_TEST (mdp_errno_on_failure, "make_dir_parents", "-p")
{
  write_file ("obj", "z", 0600);
  errno = 0;
  CHECK_INT (make_dir_parents ("obj/"), -1);
  CHECK_ERRNO (EEXIST);
  errno = 0;
  CHECK_INT (make_dir_parents ("obj/one"), -1);
  CHECK_ERRNO (ENOTDIR);
  if (geteuid () != 0)
    {
      make_dir ("nowrite", 0500);
      errno = 0;
      CHECK_INT (make_dir_parents ("nowrite/z"), -1);
      CHECK_ERRNO (EACCES);
      CHECK_INT (count_entries ("nowrite"), 0);
    }
}

CONTRACT_TEST (mdp_injected_mkdir_failure, "make_dir_parents", "-p")
{
  contract_fault_mkdir ("alpha", EMLINK, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("alpha/beta"), -1);
  CHECK_ERRNO (EMLINK);
  CHECK (!exists ("alpha"));
  contract_fault_mkdir ("gamma", EDQUOT, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("delta/gamma"), -1);
  CHECK_ERRNO (EDQUOT);
  CHECK (IS_DIR ("delta"));
  CHECK (!exists ("delta/gamma"));
}
