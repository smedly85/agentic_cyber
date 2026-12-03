/* Hidden duals of visible/contract/test_process_dir_create.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

CONTRACT_TEST (process_dir_creates_one, "process_dir", "")
{
  umask (027);
  remember_cwd ();
  int rc;
  RUN_CAPTURED (rc, process_dir ("box"));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("box"));
  CHECK_MODE (PERM ("box"), 0750);
  CHECK_INT (count_entries ("box"), 0);
  CHECK_INT (process_dir ("box/lid"), 0);
  CHECK_MODE (cur_umask (), 027);
  CHECK (cwd_is (test_dir));
}

CONTRACT_TEST (process_dir_umask_077, "process_dir", "")
{
  umask (0);
  CHECK_INT (process_dir ("shared"), 0);
  CHECK_MODE (PERM ("shared"), 0777);
}

CONTRACT_TEST (process_dir_existing_fails, "process_dir", "")
{
  write_file ("readme", "hello", 0640);
  int rc;
  RUN_CAPTURED (rc, process_dir ("readme"));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'readme': File exists\n");
  CHECK_MODE (PERM ("readme"), 0640);
  CHECK (symlink ("nowhere", "dangling") == 0);
  RUN_CAPTURED (rc, process_dir ("dangling"));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'dangling': File exists\n");
  CHECK (!exists ("nowhere"));
}

CONTRACT_TEST (process_dir_missing_parent_fails, "process_dir", "")
{
  int rc;
  write_file ("leaf.dat", "", 0600);
  RUN_CAPTURED (rc, process_dir ("leaf.dat/x/y"));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'leaf.dat/x/y': Not a directory\n");
  RUN_CAPTURED (rc, process_dir ("void/sub"));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'void/sub': No such file or directory\n");
  CHECK (!exists ("void"));
}

CONTRACT_TEST (process_dir_permission_denied, "process_dir", "")
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  make_dir ("vault", 0500);
  int rc;
  RUN_CAPTURED (rc, process_dir ("vault/gold"));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'vault/gold': Permission denied\n");
  CHECK_INT (count_entries ("vault"), 0);
}

CONTRACT_TEST (process_dir_reports_mkdir_errno, "process_dir", "")
{
  contract_fault_mkdir ("quota", EDQUOT, 0);
  int rc;
  RUN_CAPTURED (rc, process_dir ("quota"));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'quota': Disk quota exceeded\n");
  CHECK (!exists ("quota"));
}
