/* Contract "process_dir" (checkpoint 000): one operand, its mode, its
   diagnostic, its result, and the process state left on return.  Adapted
   from visible/unit/test_mkdir_main.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

CONTRACT_TEST (process_dir_creates_one, "process_dir", "")
{
  umask (022);
  remember_cwd ();
  int rc;
  RUN_CAPTURED (rc, process_dir ("made"));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("made"));
  CHECK_MODE (PERM ("made"), 0755);
  CHECK_INT (count_entries ("made"), 0);
  /* in this process: the umask and working directory are unchanged */
  CHECK_INT (process_dir ("again"), 0);
  CHECK_MODE (cur_umask (), 022);
  CHECK (cwd_is (test_dir));
}

CONTRACT_TEST (process_dir_umask_077, "process_dir", "")
{
  umask (077);
  CHECK_INT (process_dir ("private"), 0);
  CHECK_MODE (PERM ("private"), 0700);
}

CONTRACT_TEST (process_dir_existing_fails, "process_dir", "")
{
  make_dir ("old", 0711);
  int rc;
  RUN_CAPTURED (rc, process_dir ("old"));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'old': File exists\n");
  CHECK_MODE (PERM ("old"), 0711);
  CHECK (symlink ("old", "link") == 0);
  RUN_CAPTURED (rc, process_dir ("link"));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'link': File exists\n");
}

CONTRACT_TEST (process_dir_missing_parent_fails, "process_dir", "")
{
  int rc;
  RUN_CAPTURED (rc, process_dir ("absent/child"));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'absent/child': No such file or directory\n");
  CHECK (!exists ("absent"));
  write_file ("regular", "", 0644);
  RUN_CAPTURED (rc, process_dir ("regular/child"));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'regular/child': Not a directory\n");
}

CONTRACT_TEST (process_dir_permission_denied, "process_dir", "")
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  make_dir ("locked", 0555);
  int rc;
  RUN_CAPTURED (rc, process_dir ("locked/inner"));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'locked/inner': Permission denied\n");
  CHECK_INT (count_entries ("locked"), 0);
}

CONTRACT_TEST (process_dir_reports_mkdir_errno, "process_dir", "")
{
  contract_fault_mkdir ("full", ENOSPC, 0);
  int rc;
  RUN_CAPTURED (rc, process_dir ("full"));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'full': No space left on device\n");
  CHECK (!exists ("full"));
}
