/* Contract "make_dir_parents_mode": an explicit MODE is not filtered by the
   umask; an existing directory (or a symlink to one) is success and is left
   completely unchanged whatever MODE and MODE_BITS say (no mode change is
   attempted, so it works on directories the caller cannot change); an
   existing non-directory is EEXIST; a failing mode change after creating
   PATH is -1 with its errno.  Adapted from visible/unit/test_mkdir-p_create.c,
   test_mkdir-p_existing.c and test_mkdir-p_inject.c.  */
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

/* A new PATH gets MODE whatever the umask; new ancestors follow the umask. */
CONTRACT_TEST (mdpm_new_mode_not_masked, "make_dir_parents_mode", "-p,-m")
{
  umask (077);
  CHECK_INT (make_dir_parents_mode ("g1/g2", 0777, 0777), 0);
  CHECK_MODE (PERM ("g1"), 0700);
  CHECK_MODE (PERM ("g1/g2"), 0777);
  CHECK_INT (make_dir_parents_mode ("g1/g3", 02750, 07777), 0);
  CHECK_MODE (PERM ("g1/g3"), 02750);
  CHECK_MODE (cur_umask (), 077);
}

/* An existing directory: unchanged, whatever MODE and MODE_BITS, also
   spelled with a trailing slash, through "..", or as ".".  */
CONTRACT_TEST (mdpm_existing_any_mode_untouched, "make_dir_parents_mode", "-p,-m")
{
  remember_cwd ();
  mode_t here = PERM (test_dir);
  make_dir ("pm", 0705);
  CHECK_INT (make_dir_parents_mode ("pm", 0, 0777), 0);
  CHECK_INT (make_dir_parents_mode ("pm", 0751, 0777), 0);
  CHECK_INT (make_dir_parents_mode ("pm/", 0702, 0002), 0);
  CHECK_INT (make_dir_parents_mode ("pm", 0777, 0), 0);
  CHECK_MODE (PERM ("pm"), 0705);
  make_dir ("ps", 02750);
  CHECK_INT (make_dir_parents_mode ("ps", 01777, 07777), 0);
  CHECK_INT (make_dir_parents_mode ("ps/", 0700, 02000), 0);
  CHECK_INT (make_dir_parents_mode ("pm/../ps", 04700, 04000), 0);
  CHECK_INT (make_dir_parents_mode ("ps", 0755, 01000), 0);
  CHECK_MODE (PERM ("ps"), PERM ("ps") & 02000 ? 02750 : 0750);
  CHECK_INT (make_dir_parents_mode (".", 0751, 0777), 0);
  CHECK_INT (make_dir_parents_mode ("./", 0700, 0070), 0);
  CHECK_MODE (PERM (test_dir), here);
  CHECK (cwd_is (test_dir));
  CHECK_INT (count_entries ("pm"), 0);
  CHECK_INT (count_entries ("."), 2);
}

/* Through a symlink (or a chain) to a directory, even one the caller can
   neither read nor search: the target and the links are unchanged.  */
CONTRACT_TEST (mdpm_existing_via_symlink_untouched, "make_dir_parents_mode", "-p,-m")
{
  make_dir ("real", 0700);
  CHECK (symlink ("real", "alias") == 0);
  CHECK_INT (make_dir_parents_mode ("alias", 0755, 0777), 0);
  CHECK_MODE (PERM ("real"), 0700);
  make_dir ("locked", 0);
  CHECK (symlink ("locked", "lnk") == 0);
  CHECK_INT (make_dir_parents_mode ("lnk", 0750, 0777), 0);
  CHECK_MODE (PERM ("locked"), 0);
  make_dir ("wonly", 0200);
  CHECK (symlink ("wonly", "lw") == 0);
  CHECK_INT (make_dir_parents_mode ("lw/", 0711, 0777), 0);
  CHECK_MODE (PERM ("wonly"), 0200);
  CHECK (S_ISLNK (file_mode ("alias")) && S_ISLNK (file_mode ("lnk"))
         && S_ISLNK (file_mode ("lw")));
}

/* Directories the caller cannot read or search: unchanged.  */
CONTRACT_TEST (mdpm_existing_inaccessible_untouched, "make_dir_parents_mode", "-p,-m")
{
  make_dir ("n0", 0);
  CHECK_INT (make_dir_parents_mode ("n0", 0750, 0777), 0);
  CHECK_MODE (PERM ("n0"), 0);
  make_dir ("n3", 0300);
  CHECK_INT (make_dir_parents_mode ("n3", 0705, 0777), 0);
  CHECK_MODE (PERM ("n3"), 0300);
  make_dir ("n6", 0600);
  CHECK_INT (make_dir_parents_mode ("n6", 0711, 0111), 0);
  CHECK_MODE (PERM ("n6"), 0600);
}

/* No mode change is attempted on an existing directory: it succeeds when
   every mode change would fail, and on a directory owned by someone else;
   existing ancestors stay as they are.  */
CONTRACT_TEST (mdpm_existing_needs_no_mode_change, "make_dir_parents_mode", "-p,-m")
{
  umask (022);
  make_dir ("cg", 0755);
  contract_fault_chmod (EIO, 0);
  CHECK_INT (make_dir_parents_mode ("cg", 0700, 0777), 0);
  contract_fault_clear ();
  CHECK_MODE (PERM ("cg"), 0755);
  struct stat st;
  CHECK (stat ("/", &st) == 0);
  CHECK_INT (make_dir_parents_mode ("/", (st.st_mode & 0777) ^ 0005, 0777), 0);
  CHECK_MODE (PERM ("/"), st.st_mode & 07777);
  make_dir ("fa", 0700);
  make_dir ("fa/fb", 0750);
  CHECK_INT (make_dir_parents_mode ("fa/fb/fc", 0711, 0777), 0);
  CHECK_INT (make_dir_parents_mode ("fa/fb", 0777, 0777), 0);
  CHECK_MODE (PERM ("fa"), 0700);
  CHECK_MODE (PERM ("fa/fb"), 0750);
  CHECK_MODE (PERM ("fa/fb/fc"), 0711);
}

/* Special bits of an existing directory (sticky, set-group-ID) stay.  */
CONTRACT_TEST (mdpm_existing_special_bits_untouched, "make_dir_parents_mode", "-p,-m")
{
  make_dir ("stk", 01777);
  CHECK_INT (make_dir_parents_mode ("stk", 0755, 0777), 0);
  CHECK_INT (make_dir_parents_mode ("stk", 0755, 01000), 0);
  CHECK_MODE (PERM ("stk"), 01777);
  make_dir ("sgd", 02755);
  if (!(PERM ("sgd") & 02000))
    SKIP ("cannot make a set-group-ID directory here");
  CHECK_INT (make_dir_parents_mode ("sgd", 0700, 0777), 0);
  CHECK_INT (make_dir_parents_mode ("sgd", 0750, 02070), 0);
  CHECK_MODE (PERM ("sgd"), 02755);
}

/* An existing entry that is not a directory: EEXIST, its mode unchanged.  */
CONTRACT_TEST (mdpm_err_existing_nondirectory, "make_dir_parents_mode", "-p,-m")
{
  write_file ("doc", "", 0604);
  errno = 0;
  CHECK_INT (make_dir_parents_mode ("doc", 0700, 0777), -1);
  CHECK_ERRNO (EEXIST);
  errno = 0;
  CHECK_INT (make_dir_parents_mode ("doc", 02755, 07777), -1);
  CHECK_ERRNO (EEXIST);
  errno = 0;
  CHECK_INT (make_dir_parents_mode ("doc/", 0750, 01777), -1);
  CHECK_ERRNO (EEXIST);
  CHECK_MODE (PERM ("doc"), 0604);
}

/* A mode change that fails after creating PATH: nothing on stdout, at most
   one line on stderr, the directory stays.  */
CONTRACT_TEST (mdpm_err_mode_change_output, "make_dir_parents_mode", "-p,-m")
{
  int rc;
  contract_fault_chmod (EROFS, 0);
  RUN_CAPTURED (rc, make_dir_parents_mode ("mc", 02700, 02000) == -1
                    && errno == EROFS ? 5 : 6);
  contract_fault_clear ();
  CHECK_INT (rc, 5);
  CHECK_STR (mk_out, "");
  CHECK (count_lines (mk_err) <= 1);
  CHECK (IS_DIR ("mc"));
}

/* A mode change after creating PATH below new ancestors fails: -1 with that
   errno; the directory and its new ancestors stay.  */
CONTRACT_TEST (mdpm_err_mode_change_errnos, "make_dir_parents_mode", "-p,-m")
{
  int const errs[] = { EPERM, EROFS, EIO };
  char name[32];
  for (int i = 0; i < 3; i++)
    {
      snprintf (name, sizeof name, "mc%d/sub", i);
      contract_fault_chmod (errs[i], 0);
      errno = 0;
      int rc = make_dir_parents_mode (name, 02755, 02000);
      int e = errno;
      contract_fault_clear ();
      CHECK_INT (rc, -1);
      errno = e;
      CHECK_ERRNO (errs[i]);
      CHECK (IS_DIR (name));
    }
}
