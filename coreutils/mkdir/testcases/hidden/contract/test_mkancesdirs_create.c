/* Hidden duals of visible/contract/test_mkancesdirs_create.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

CONTRACT_TEST (anc_creates_only_ancestors, "mkancesdirs", "-p")
{
  umask (077);
  remember_cwd ();
  int rc;
  RUN_CAPTURED (rc, mkancesdirs ("red/green/blue/end"));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("red/green/blue"));
  CHECK (!exists ("red/green/blue/end"));
  CHECK_MODE (PERM ("red"), 0700);
  CHECK_MODE (PERM ("red/green/blue"), 0700);
  CHECK_INT (mkancesdirs ("red/cyan/x"), 0);
  CHECK (IS_DIR ("red/cyan") && !exists ("red/cyan/x"));
  CHECK (cwd_is (test_dir));
}

CONTRACT_TEST (anc_name_forms, "mkancesdirs", "-p")
{
  CHECK_INT (mkancesdirs ("solo//"), 0);
  CHECK_INT (count_entries ("."), 0);
  CHECK_INT (mkancesdirs ("."), 0);
  CHECK_INT (count_entries ("."), 0);
  CHECK_INT (mkancesdirs ("./m///n/o"), 0);
  CHECK (IS_DIR ("m/n") && !exists ("m/n/o"));
  CHECK_INT (mkancesdirs ("m/n/../k/z/"), 0);
  CHECK (IS_DIR ("m/k") && !exists ("m/k/z"));
}

CONTRACT_TEST (anc_mode_ensures_owner_wx, "mkancesdirs", "-p")
{
  umask (0353);
  CHECK_INT (mkancesdirs ("d1/d2/d3/d4"), 0);
  CHECK_MODE (PERM ("d1"), 0724);
  CHECK_MODE (PERM ("d1/d2/d3"), 0724);
  CHECK_MODE (cur_umask (), 0353);
}

CONTRACT_TEST (anc_follows_symlinked_ancestor, "mkancesdirs", "-p")
{
  make_dir ("target", 0700);
  make_dir ("target/inner", 0700);
  CHECK (symlink ("target/inner", "jump") == 0);
  CHECK_INT (mkancesdirs ("jump/a1/a2/a3"), 0);
  CHECK (IS_DIR ("target/inner/a1/a2"));
  CHECK (S_ISLNK (file_mode ("jump")));
}

CONTRACT_TEST (anc_errors, "mkancesdirs", "-p")
{
  make_dir ("ok", 0755);
  write_file ("ok/file", "", 0600);
  errno = 0;
  CHECK_INT (mkancesdirs ("ok/file/z"), -1);
  CHECK_ERRNO (ENOTDIR);
  if (geteuid () != 0)
    {
      make_dir ("closed", 0555);
      errno = 0;
      CHECK_INT (mkancesdirs ("closed/p/q/r"), -1);
      CHECK_ERRNO (EACCES);
    }
  contract_fault_mkdir ("disk", ENOSPC, 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("ok/disk/y/z"), -1);
  CHECK_ERRNO (ENOSPC);
  CHECK (!exists ("ok/disk"));
}
