/* Hidden duals of visible/contract/test_make_dir_parents_mode_existing.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

static int
count_lines (char const *s)
{
  int n = 0;
  for (; *s; s++)
    n += *s == '\n';
  return n;
}

CONTRACT_TEST (mdpm_new_mode_not_masked, "make_dir_parents_mode", "-p,-m")
{
  umask (0277);
  CHECK_INT (make_dir_parents_mode ("v1/v2", 0775, 0777), 0);
  CHECK_MODE (PERM ("v1"), 0700);
  CHECK_MODE (PERM ("v1/v2"), 0775);
  CHECK_INT (make_dir_parents_mode ("v1/v3/v4", 0711, 07777), 0);
  CHECK_MODE (PERM ("v1/v3"), 0700);
  CHECK_MODE (PERM ("v1/v3/v4"), 0711);
  CHECK_MODE (cur_umask (), 0277);
}

CONTRACT_TEST (mdpm_existing_any_mode_untouched, "make_dir_parents_mode", "-p,-m")
{
  remember_cwd ();
  mode_t here = PERM (test_dir);
  make_dir ("fy", 0777);
  CHECK_INT (make_dir_parents_mode ("fy", 0700, 0077), 0);
  CHECK_INT (make_dir_parents_mode ("fy/", 0, 0700), 0);
  CHECK_INT (make_dir_parents_mode ("./fy", 0055, 0055), 0);
  CHECK_INT (make_dir_parents_mode ("fy//", 0700, 0), 0);
  CHECK_MODE (PERM ("fy"), 0777);
  make_dir ("pu", 0711);
  CHECK (chmod ("pu", 04711) == 0);
  CHECK_INT (make_dir_parents_mode ("pu", 02777, 07777), 0);
  CHECK_INT (make_dir_parents_mode ("./pu//", 0, 04000), 0);
  CHECK_INT (make_dir_parents_mode ("fy/../pu", 01777, 01000), 0);
  CHECK_INT (make_dir_parents_mode ("pu", 0750, 02000), 0);
  CHECK_MODE (PERM ("pu"), 04711);
  CHECK_INT (make_dir_parents_mode ("./", 0705, 0777), 0);
  CHECK_INT (make_dir_parents_mode (".", 0, 0007), 0);
  CHECK_MODE (PERM (test_dir), here);
  CHECK (cwd_is (test_dir));
  CHECK_INT (count_entries ("fy"), 0);
  CHECK_INT (count_entries ("."), 2);
}

CONTRACT_TEST (mdpm_existing_via_symlink_untouched, "make_dir_parents_mode", "-p,-m")
{
  make_dir ("store", 0755);
  CHECK (symlink ("store", "ln1") == 0);
  CHECK (symlink ("ln1", "ln2") == 0);
  CHECK_INT (make_dir_parents_mode ("ln2", 0711, 0777), 0);
  CHECK_MODE (PERM ("store"), 0755);
  make_dir ("vault", 0200);
  CHECK (symlink ("vault", "s1") == 0);
  CHECK_INT (make_dir_parents_mode ("s1", 0751, 0777), 0);
  CHECK_MODE (PERM ("vault"), 0200);
  make_dir ("nil", 0);
  CHECK (symlink ("./nil/", "toward") == 0);
  CHECK_INT (make_dir_parents_mode ("toward//", 0500, 0700), 0);
  CHECK_MODE (PERM ("nil"), 0);
  CHECK (S_ISLNK (file_mode ("ln1")) && S_ISLNK (file_mode ("ln2"))
         && S_ISLNK (file_mode ("s1")) && S_ISLNK (file_mode ("toward")));
}

CONTRACT_TEST (mdpm_existing_inaccessible_untouched, "make_dir_parents_mode", "-p,-m")
{
  make_dir ("k0", 0);
  CHECK_INT (make_dir_parents_mode ("k0/", 0705, 0777), 0);
  CHECK_MODE (PERM ("k0"), 0);
  make_dir ("k2", 0200);
  CHECK_INT (make_dir_parents_mode ("k2", 0750, 0777), 0);
  CHECK_MODE (PERM ("k2"), 0200);
  make_dir ("k4", 0400);
  CHECK_INT (make_dir_parents_mode ("k4", 0500, 0100), 0);
  CHECK_MODE (PERM ("k4"), 0400);
}

CONTRACT_TEST (mdpm_existing_needs_no_mode_change, "make_dir_parents_mode", "-p,-m")
{
  umask (077);
  make_dir ("ch", 0700);
  contract_fault_chmod (EROFS, 0);
  CHECK_INT (make_dir_parents_mode ("ch/", 0755, 0777), 0);
  contract_fault_clear ();
  CHECK_MODE (PERM ("ch"), 0700);
  struct stat st;
  CHECK (stat ("/", &st) == 0);
  CHECK_INT (make_dir_parents_mode ("//", (st.st_mode & 0777) ^ 0050, 0070), 0);
  CHECK_MODE (PERM ("/"), st.st_mode & 07777);
  make_dir ("ga", 0711);
  make_dir ("ga/gb", 0700);
  CHECK_INT (make_dir_parents_mode ("ga/gb/gc", 0750, 0777), 0);
  CHECK_INT (make_dir_parents_mode ("ga/gb", 0750, 0777), 0);
  CHECK_MODE (PERM ("ga"), 0711);
  CHECK_MODE (PERM ("ga/gb"), 0700);
  CHECK_MODE (PERM ("ga/gb/gc"), 0750);
}

CONTRACT_TEST (mdpm_existing_special_bits_untouched, "make_dir_parents_mode", "-p,-m")
{
  make_dir ("tk", 01700);
  CHECK_INT (make_dir_parents_mode ("tk/", 0711, 0777), 0);
  CHECK_INT (make_dir_parents_mode ("tk", 0700, 01000), 0);
  CHECK_MODE (PERM ("tk"), 01700);
  make_dir ("gx", 02711);
  if (!(PERM ("gx") & 02000))
    SKIP ("cannot make a set-group-ID directory here");
  CHECK_INT (make_dir_parents_mode ("gx", 0750, 0777), 0);
  CHECK_INT (make_dir_parents_mode ("gx/.", 0701, 02007), 0);
  CHECK_MODE (PERM ("gx"), 02711);
}

CONTRACT_TEST (mdpm_err_existing_nondirectory, "make_dir_parents_mode", "-p,-m")
{
  write_file ("cfg", "1", 0460);
  errno = 0;
  CHECK_INT (make_dir_parents_mode ("cfg", 04777, 07777), -1);
  CHECK_ERRNO (EEXIST);
  errno = 0;
  CHECK_INT (make_dir_parents_mode ("cfg/", 0, 0777), -1);
  CHECK_ERRNO (EEXIST);
  CHECK_MODE (PERM ("cfg"), 0460);
}

CONTRACT_TEST (mdpm_err_mode_change_output, "make_dir_parents_mode", "-p,-m")
{
  int rc;
  make_dir ("up", 0755);
  contract_fault_chmod (EPERM, 0);
  RUN_CAPTURED (rc, make_dir_parents_mode ("up/mc2", 04750, 04000) == -1
                    && errno == EPERM ? 21 : 22);
  contract_fault_clear ();
  CHECK_INT (rc, 21);
  CHECK_STR (mk_out, "");
  CHECK (count_lines (mk_err) <= 1);
  CHECK (IS_DIR ("up/mc2"));
}

CONTRACT_TEST (mdpm_err_mode_change_errnos, "make_dir_parents_mode", "-p,-m")
{
  int const errs[] = { EIO, EPERM, ENOSPC, EROFS };
  char name[32];
  for (int i = 0; i < 4; i++)
    {
      snprintf (name, sizeof name, "p%d/q%d/r", i, i);
      contract_fault_chmod (errs[i], 0);
      errno = 0;
      int rc = make_dir_parents_mode (name, 04711, 04000);
      int e = errno;
      contract_fault_clear ();
      CHECK_INT (rc, -1);
      errno = e;
      CHECK_ERRNO (errs[i]);
      CHECK (IS_DIR (name));
      CHECK (!(PERM (name) & 04000));
    }
}
