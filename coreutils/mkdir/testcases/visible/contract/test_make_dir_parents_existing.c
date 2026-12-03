/* Contract "make_dir_parents": PATH that already exists.  A directory (or a
   symlink resolving to one) is success and is left alone, and existing
   ancestors are never changed.  Adapted from visible/unit/test_mkdir-p_existing.c and
   test_mkdir-p_inject.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

/* Existing ancestors and PATH: nothing changes.  */
CONTRACT_TEST (mdp_existing_nested_untouched, "make_dir_parents", "-p")
{
  umask (022);
  make_dir ("e1", 0700);
  make_dir ("e1/e2", 0751);
  make_dir ("e1/e2/e3", 0711);
  CHECK_INT (make_dir_parents ("e1/e2/e3"), 0);
  CHECK_MODE (PERM ("e1"), 0700);
  CHECK_MODE (PERM ("e1/e2"), 0751);
  CHECK_MODE (PERM ("e1/e2/e3"), 0711);
  CHECK_INT (count_entries ("e1/e2/e3"), 0);
  /* a new leaf below existing ancestors: they stay as they are */
  CHECK_INT (make_dir_parents ("e1/e2/e4"), 0);
  CHECK_MODE (PERM ("e1"), 0700);
  CHECK_MODE (PERM ("e1/e2"), 0751);
  CHECK_MODE (PERM ("e1/e2/e4"), 0755);
}

/* Idempotent: a second identical call succeeds and changes nothing.  */
CONTRACT_TEST (mdp_repeat_call_idempotent, "make_dir_parents", "-p")
{
  umask (077);
  CHECK_INT (make_dir_parents ("i1/i2/i3"), 0);
  CHECK_INT (make_dir_parents ("i1/i2/i3"), 0);
  CHECK_INT (make_dir_parents ("i1/i2"), 0);
  CHECK_MODE (PERM ("i1"), 0700);
  CHECK_MODE (PERM ("i1/i2/i3"), 0700);
  CHECK_INT (count_entries ("i1"), 1);
  CHECK_INT (count_entries ("i1/i2"), 1);
}

/* ".", "..", "/" and "./" are existing directories.  */
CONTRACT_TEST (mdp_existing_special_names, "make_dir_parents", "-p")
{
  make_dir ("in", 0751);
  CHECK (chdir ("in") == 0);
  CHECK_INT (make_dir_parents ("."), 0);
  CHECK_INT (make_dir_parents ("./"), 0);
  CHECK_INT (make_dir_parents (".."), 0);
  CHECK_INT (make_dir_parents ("/"), 0);
  CHECK_INT (make_dir_parents ("../in//"), 0);
  CHECK_MODE (PERM ("."), 0751);
  CHECK_INT (count_entries ("."), 0);
  CHECK_INT (count_entries (".."), 1);
}

/* A symlink (or chain of symlinks) resolving to a directory is an existing
   directory; the links stay links.  */
CONTRACT_TEST (mdp_existing_symlink_chain, "make_dir_parents", "-p")
{
  make_dir ("target", 0710);
  CHECK (symlink ("target", "l1") == 0);
  CHECK (symlink ("l1", "l2") == 0);
  CHECK_INT (make_dir_parents ("l2"), 0);
  CHECK_INT (make_dir_parents ("l2/"), 0);
  CHECK (S_ISLNK (file_mode ("l1")) && S_ISLNK (file_mode ("l2")));
  CHECK_MODE (PERM ("target"), 0710);
  CHECK_INT (count_entries ("target"), 0);
  CHECK_INT (count_entries ("."), 3);
}

/* An existing directory inside an unwritable directory is still success.  */
CONTRACT_TEST (mdp_existing_in_unwritable_parent, "make_dir_parents", "-p")
{
  if (geteuid () == 0)
    SKIP ("needs a normal user");
  make_dir ("ro", 0755);
  make_dir ("ro/have", 0700);
  CHECK (chmod ("ro", 0555) == 0);
  CHECK_INT (make_dir_parents ("ro/have"), 0);
  CHECK_INT (make_dir_parents ("ro/have/"), 0);
  CHECK_MODE (PERM ("ro/have"), 0700);
  CHECK_INT (count_entries ("ro"), 1);
}

/* An existing directory is success even when mkdir on it reports an error
   other than EEXIST (e.g. a read-only file system).  */
CONTRACT_TEST (mdp_existing_dir_despite_mkdir_error, "make_dir_parents", "-p")
{
  umask (022);
  make_dir ("anc", 0750);
  make_dir ("anc/leaf", 0700);
  contract_fault_mkdir ("leaf", EROFS, 0);
  CHECK_INT (make_dir_parents ("anc/leaf"), 0);
  contract_fault_clear ();
  contract_fault_mkdir ("anc", EACCES, 0);
  CHECK_INT (make_dir_parents ("anc/fresh"), 0);
  contract_fault_clear ();
  CHECK (IS_DIR ("anc/fresh"));
  CHECK_MODE (PERM ("anc"), 0750);
  CHECK_MODE (PERM ("anc/leaf"), 0700);
}

/* An existing directory without write permission: success, unchanged.  */
CONTRACT_TEST (mdp_existing_readonly_directory_untouched, "make_dir_parents", "-p")
{
  make_dir ("nb", 0711);
  CHECK_INT (make_dir_parents ("nb"), 0);
  CHECK_MODE (PERM ("nb"), 0711);
}

