/* Hidden duals of visible/contract/test_make_dir_parents_existing.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

CONTRACT_TEST (mdp_existing_nested_untouched, "make_dir_parents", "-p")
{
  umask (077);
  make_dir ("top", 0750);
  make_dir ("top/mid", 0705);
  make_dir ("top/mid/bot", 0555);
  CHECK_INT (make_dir_parents ("top/mid/bot"), 0);
  CHECK_MODE (PERM ("top"), 0750);
  CHECK_MODE (PERM ("top/mid"), 0705);
  CHECK_MODE (PERM ("top/mid/bot"), 0555);
  CHECK_INT (count_entries ("top/mid/bot"), 0);
  CHECK_INT (make_dir_parents ("top/mid/side"), 0);
  CHECK_MODE (PERM ("top"), 0750);
  CHECK_MODE (PERM ("top/mid"), 0705);
  CHECK_MODE (PERM ("top/mid/side"), 0700);
}

CONTRACT_TEST (mdp_repeat_call_idempotent, "make_dir_parents", "-p")
{
  umask (0);
  CHECK_INT (make_dir_parents ("q/r/s/t"), 0);
  CHECK_INT (make_dir_parents ("q/r/s/t/"), 0);
  CHECK_INT (make_dir_parents ("q/r"), 0);
  CHECK_INT (make_dir_parents ("q/r/s/t"), 0);
  CHECK_MODE (PERM ("q"), 0777);
  CHECK_MODE (PERM ("q/r/s/t"), 0777);
  CHECK_INT (count_entries ("q/r"), 1);
  CHECK_INT (count_entries ("q/r/s"), 1);
  CHECK_INT (count_entries ("q/r/s/t"), 0);
}

CONTRACT_TEST (mdp_existing_special_names, "make_dir_parents", "-p")
{
  make_dir ("box", 0715);
  make_dir ("other", 0755);
  CHECK (chdir ("box") == 0);
  CHECK_INT (make_dir_parents ("./."), 0);
  CHECK_INT (make_dir_parents ("..//"), 0);
  CHECK_INT (make_dir_parents ("//"), 0);
  CHECK_INT (make_dir_parents ("../other/."), 0);
  CHECK_INT (make_dir_parents (".././box"), 0);
  CHECK_MODE (PERM ("."), 0715);
  CHECK_INT (count_entries ("."), 0);
  CHECK_INT (count_entries (".."), 2);
}

CONTRACT_TEST (mdp_existing_symlink_chain, "make_dir_parents", "-p")
{
  make_dir ("dest", 0501);
  CHECK (symlink ("dest", "c1") == 0);
  CHECK (symlink ("./c1", "c2") == 0);
  CHECK (symlink ("c2/", "c3") == 0);
  CHECK_INT (make_dir_parents ("c3"), 0);
  CHECK_INT (make_dir_parents ("c3//"), 0);
  CHECK (S_ISLNK (file_mode ("c1")) && S_ISLNK (file_mode ("c2"))
         && S_ISLNK (file_mode ("c3")));
  CHECK_MODE (PERM ("dest"), 0501);
  CHECK_INT (count_entries ("dest"), 0);
  CHECK_INT (count_entries ("."), 4);
}

CONTRACT_TEST (mdp_existing_in_unwritable_parent, "make_dir_parents", "-p")
{
  if (geteuid () == 0)
    SKIP ("needs a normal user");
  make_dir ("rx", 0755);
  make_dir ("rx/sub", 0750);
  make_dir ("rx/sub/deeper", 0705);
  CHECK (chmod ("rx", 0500) == 0);
  CHECK (chmod ("rx/sub", 0550) == 0);
  CHECK_INT (make_dir_parents ("rx/./sub"), 0);
  CHECK_INT (make_dir_parents ("rx/sub/deeper"), 0);
  CHECK_MODE (PERM ("rx/sub"), 0550);
  CHECK_MODE (PERM ("rx/sub/deeper"), 0705);
  CHECK_INT (count_entries ("rx"), 1);
}

CONTRACT_TEST (mdp_existing_dir_despite_mkdir_error, "make_dir_parents", "-p")
{
  umask (077);
  make_dir ("root1", 0711);
  make_dir ("root1/have", 0750);
  contract_fault_mkdir ("have", EACCES, 0);
  CHECK_INT (make_dir_parents ("root1/have/"), 0);
  contract_fault_clear ();
  contract_fault_mkdir ("root1", EROFS, 0);
  CHECK_INT (make_dir_parents ("root1/have/novel"), 0);
  contract_fault_clear ();
  CHECK (IS_DIR ("root1/have/novel"));
  CHECK_MODE (PERM ("root1/have/novel"), 0700);
  CHECK_MODE (PERM ("root1"), 0711);
  CHECK_MODE (PERM ("root1/have"), 0750);
}

/* An existing directory without write permission: success, unchanged.  */
CONTRACT_TEST (mdp_existing_readonly_directory_untouched, "make_dir_parents", "-p")
{
  make_dir ("zb", 0555);
  CHECK_INT (make_dir_parents ("zb/"), 0);
  CHECK_MODE (PERM ("zb"), 0555);
}

