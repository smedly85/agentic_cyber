/* Contract "make_dir_parents": the modes it gives -- a new PATH
   gets 0777 filtered by the umask, new ancestors (0777 & ~umask) | 0300, and
   set-group-ID is inherited from a set-group-ID parent; the umask is the same
   afterwards.  Adapted from visible/unit/test_mkdir-p_create.c and
   test_mkdir-p_smoke.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"

CONTRACT_TEST (mdp_new_default_mode_follows_umask, "make_dir_parents", "-p")
{
  umask (0027);
  CHECK_INT (make_dir_parents ("u1"), 0);
  CHECK_MODE (PERM ("u1"), 0750);
  umask (0);
  CHECK_INT (make_dir_parents ("u2"), 0);
  CHECK_MODE (PERM ("u2"), 0777);
  umask (0333);
  CHECK_INT (make_dir_parents ("u3"), 0);
  CHECK_MODE (PERM ("u3"), 0444);
  CHECK_MODE (cur_umask (), 0333);
}

/* A second call for a PATH just made by the first changes nothing.  */
CONTRACT_TEST (mdp_new_dir_then_existing, "make_dir_parents", "-p")
{
  umask (022);
  CHECK_INT (make_dir_parents ("pf/pg"), 0);
  CHECK_MODE (PERM ("pf"), 0755);
  CHECK_MODE (PERM ("pf/pg"), 0755);
  umask (0);
  CHECK_INT (make_dir_parents ("pf/pg"), 0);
  CHECK_MODE (PERM ("pf/pg"), 0755);
}

/* New ancestors: (0777 & ~umask) | 0300; the final directory: 0777 & ~umask. */
CONTRACT_TEST (mdp_ancestor_mode_umask_variants, "make_dir_parents", "-p")
{
  umask (0);
  CHECK_INT (make_dir_parents ("z1/z2/z3"), 0);
  CHECK_MODE (PERM ("z1"), 0777);
  CHECK_MODE (PERM ("z1/z2"), 0777);
  CHECK_MODE (PERM ("z1/z2/z3"), 0777);
  umask (0222);
  CHECK_INT (make_dir_parents ("w1/w2"), 0);
  CHECK_MODE (PERM ("w1"), 0755);
  CHECK_MODE (PERM ("w1/w2"), 0555);
  umask (0700);
  CHECK_INT (make_dir_parents ("v1/v2/v3"), 0);
  CHECK_MODE (PERM ("v1"), 0377);
  CHECK_MODE (PERM ("v1/v2"), 0377);
  CHECK_MODE (PERM ("v1/v2/v3"), 077);
  CHECK_MODE (cur_umask (), 0700);
}

/* In a set-group-ID directory a new directory, and a new ancestor, inherit
   set-group-ID.  */
CONTRACT_TEST (mdp_new_setgid_inherited, "make_dir_parents", "-p")
{
  umask (022);
  make_dir ("gp", 02755);
  if (!(PERM ("gp") & 02000))
    SKIP ("cannot make a set-group-ID directory here");
  CHECK_INT (make_dir_parents ("gp/child"), 0);
  CHECK_MODE (PERM ("gp/child"), 02755);
  CHECK_INT (make_dir_parents ("gp/anc/leaf"), 0);
  CHECK_MODE (PERM ("gp/anc") & 0777, 0755);
  CHECK_MODE (PERM ("gp/anc/leaf"), 02755);
}
