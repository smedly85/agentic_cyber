/* Contract "mkancesdirs": which ancestors a name has (slashes, dots), their
   mode, the final component left alone, working directory unchanged, errno.
   Adapted from visible/unit/test_mkancesdirs_split.c and
   test_mkancesdirs_errors.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

CONTRACT_TEST (anc_creates_only_ancestors, "mkancesdirs", "-p")
{
  umask (022);
  remember_cwd ();
  int rc;
  RUN_CAPTURED (rc, mkancesdirs ("one/two/three"));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("one") && IS_DIR ("one/two"));
  CHECK (!exists ("one/two/three"));
  CHECK_MODE (PERM ("one"), 0755);
  CHECK_MODE (PERM ("one/two"), 0755);
  CHECK_INT (mkancesdirs ("one/two/four/five"), 0);
  CHECK (IS_DIR ("one/two/four") && !exists ("one/two/four/five"));
  CHECK (cwd_is (test_dir));
}

CONTRACT_TEST (anc_name_forms, "mkancesdirs", "-p")
{
  CHECK_INT (mkancesdirs ("single"), 0);
  CHECK_INT (count_entries ("."), 0);
  CHECK_INT (mkancesdirs ("lone/"), 0);
  CHECK_INT (count_entries ("."), 0);
  CHECK_INT (mkancesdirs ("p//q/./r/"), 0);
  CHECK (IS_DIR ("p/q"));
  CHECK (!exists ("p/q/r"));
  CHECK_INT (mkancesdirs ("p/../s/t"), 0);
  CHECK (IS_DIR ("s") && !exists ("s/t"));
}

CONTRACT_TEST (anc_mode_ensures_owner_wx, "mkancesdirs", "-p")
{
  umask (0577);
  CHECK_INT (mkancesdirs ("h1/h2/h3"), 0);
  CHECK_MODE (PERM ("h1"), 0300);
  CHECK_MODE (PERM ("h1/h2"), 0300);
  CHECK_MODE (cur_umask (), 0577);
}

CONTRACT_TEST (anc_follows_symlinked_ancestor, "mkancesdirs", "-p")
{
  make_dir ("real", 0755);
  CHECK (symlink ("real", "via") == 0);
  CHECK_INT (mkancesdirs ("via/new/last"), 0);
  CHECK (IS_DIR ("real/new"));
  CHECK (S_ISLNK (file_mode ("via")));
}

CONTRACT_TEST (anc_errors, "mkancesdirs", "-p")
{
  write_file ("data", "", 0600);
  errno = 0;
  CHECK_INT (mkancesdirs ("data/x/y"), -1);
  CHECK_ERRNO (ENOTDIR);
  if (geteuid () != 0)
    {
      make_dir ("sealed", 0500);
      errno = 0;
      CHECK_INT (mkancesdirs ("sealed/x/y"), -1);
      CHECK_ERRNO (EACCES);
    }
  contract_fault_mkdir ("ro", EROFS, 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("ro/x"), -1);
  CHECK_ERRNO (EROFS);
  CHECK (!exists ("ro"));
}
