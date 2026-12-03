/* Contract "make_dir_parents" (hidden duals): the modes it gives -- a new PATH
   gets 0777 filtered by the umask, new ancestors (0777 & ~umask) | 0300, and
   set-group-ID is inherited from a set-group-ID parent; the umask is the same
   afterwards.  Adapted from visible/unit/test_mkdir-p_create.c and
   test_mkdir-p_smoke.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"

CONTRACT_TEST (mdp_new_default_mode_follows_umask, "make_dir_parents", "-p")
{
  umask (0077);
  CHECK_INT (make_dir_parents ("k1"), 0);
  CHECK_MODE (PERM ("k1"), 0700);
  umask (0002);
  CHECK_INT (make_dir_parents ("k2"), 0);
  CHECK_MODE (PERM ("k2"), 0775);
  umask (0555);
  CHECK_INT (make_dir_parents ("k3"), 0);
  CHECK_MODE (PERM ("k3"), 0222);
  CHECK_MODE (cur_umask (), 0555);
}

/* A second call for a PATH just made by the first changes nothing.  */
CONTRACT_TEST (mdp_new_dir_then_existing, "make_dir_parents", "-p")
{
  umask (007);
  CHECK_INT (make_dir_parents ("nn/mm"), 0);
  CHECK_MODE (PERM ("nn"), 0770);
  CHECK_MODE (PERM ("nn/mm"), 0770);
  umask (0);
  CHECK_INT (make_dir_parents ("nn/mm"), 0);
  CHECK_MODE (PERM ("nn/mm"), 0770);
}

/* New ancestors: (0777 & ~umask) | 0300; the final directory: 0777 & ~umask. */
CONTRACT_TEST (mdp_ancestor_mode_umask_variants, "make_dir_parents", "-p")
{
  umask (0007);
  CHECK_INT (make_dir_parents ("a/b/c/d"), 0);
  CHECK_MODE (PERM ("a"), 0770);
  CHECK_MODE (PERM ("a/b"), 0770);
  CHECK_MODE (PERM ("a/b/c"), 0770);
  CHECK_MODE (PERM ("a/b/c/d"), 0770);
  umask (0333);
  CHECK_INT (make_dir_parents ("e1/e2"), 0);
  CHECK_MODE (PERM ("e1"), 0744);
  CHECK_MODE (PERM ("e1/e2"), 0444);
  umask (0750);
  CHECK_INT (make_dir_parents ("f1/f2/f3"), 0);
  CHECK_MODE (PERM ("f1"), 0327);
  CHECK_MODE (PERM ("f1/f2"), 0327);
  CHECK_MODE (PERM ("f1/f2/f3"), 027);
  CHECK_MODE (cur_umask (), 0750);
}

/* In a set-group-ID directory a new directory, and a new ancestor, inherit
   set-group-ID.  */
CONTRACT_TEST (mdp_new_setgid_inherited, "make_dir_parents", "-p")
{
  umask (027);
  make_dir ("setg", 02775);
  if (!(PERM ("setg") & 02000))
    SKIP ("cannot make a set-group-ID directory here");
  CHECK_INT (make_dir_parents ("setg/child"), 0);
  CHECK_MODE (PERM ("setg/child"), 02750);
  CHECK_INT (make_dir_parents ("setg/anc/leaf"), 0);
  CHECK_MODE (PERM ("setg/anc") & 0777, 0750);
  CHECK_MODE (PERM ("setg/anc/leaf"), 02750);
}
