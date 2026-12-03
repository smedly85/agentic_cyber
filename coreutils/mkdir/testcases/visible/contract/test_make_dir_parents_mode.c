/* Contract "make_dir_parents_mode": make_dir_parents with an explicit
   mode for PATH.  A new PATH ends with MODE & 0777 whatever the umask, the
   special bits MODE_BITS selects as in MODE and set-group-ID inherited
   otherwise; new ancestors get (0777 & ~umask) | 0300; the umask and the
   working directory are unchanged; a failing mode change gives -1 and its
   errno.  (An existing PATH and the other errors are in
   test_make_dir_parents_mode_existing.c.)  Each (MODE, MODE_BITS) pair is
   what mode_adjust (0777, true, umask, mode_compile (S), &bits) gives for the
   -m argument S in its row.  Rows that GNU 9.11 gets wrong are in
   CONTRACT_TEST_GNU_BUG tests (the correct mode is asserted).  Adapted from
   visible/unit/test_mkdir-p_create.c, test_mkdir-p_existing.c,
   test_mkdir-p_errors.c and test_mkdir-p_inject.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

struct mcase
{
  char const *arg;      /* the -m argument that gives MODE / MODE_BITS */
  mode_t um;            /* process umask */
  mode_t mode, bits;    /* what make_dir_parents_mode is passed */
  mode_t want;          /* resulting mode */
};

static int case_no;

/* make_dir_parents_mode (PREFIX + fresh name, MODE, BITS) under UM: 0, no
   output, the resulting mode, the umask unchanged.  */
static void
run_cases (struct mcase const *c, size_t n, char const *prefix, int line)
{
  for (size_t i = 0; i < n; i++)
    {
      char name[64];
      snprintf (name, sizeof name, "%sn%d", prefix, case_no++);
      umask (c[i].um);
      int rc;
      RUN_CAPTURED (rc, make_dir_parents_mode (name, c[i].mode, c[i].bits) == 0
                        ? (cur_umask () != c[i].um ? 99 : 0) : 100 + errno);
      umask (022);
      if (rc == 99)
        unit_fail (__FILE__, line, "-m '%s': the umask changed", c[i].arg);
      if (rc != 0 || mk_out[0] || mk_err[0])
        unit_fail (__FILE__, line, "-m '%s' (mode 0%o bits 0%o) umask 0%03o: status %d out \"%s\" err \"%s\"",
                   c[i].arg, (unsigned) c[i].mode, (unsigned) c[i].bits, (unsigned) c[i].um, rc,
                   mk_out, mk_err);
      mode_t got = PERM (name);
      if (got != c[i].want)
        unit_fail (__FILE__, line, "-m '%s' (mode 0%o bits 0%o) umask 0%03o: mode 0%04o, expected 0%04o",
                   c[i].arg, (unsigned) c[i].mode, (unsigned) c[i].bits, (unsigned) c[i].um,
                   (unsigned) got, (unsigned) c[i].want);
      chmod (name, 0700);
    }
}
#define RUN_CASES(arr, prefix) run_cases (arr, sizeof arr / sizeof *arr, prefix, __LINE__)

static void
setgid_dir (char const *name, mode_t mode)
{
  make_dir (name, mode);
  if (chmod (name, 02000 | mode) != 0 || !(file_mode (name) & S_ISGID))
    SKIP ("cannot set the set-group-ID bit here");
}

/* ---------- a new PATH ---------- */

/* An expression that selects no bit (MODE 0777, MODE_BITS 0): MODE is still
   the exact mode, the umask does not apply.  */
CONTRACT_TEST (mdpm_new_mode_exact_without_mode_bits, "make_dir_parents_mode", "-p,-m")
{
  static struct mcase const c[] = {
    { "+", 0077, 0777, 0, 0777 },
    { "u+", 0022, 0777, 0, 0777 },
    { "-", 0, 0777, 0, 0777 },
    { "a-", 0333, 0777, 0, 0777 },
  };
  RUN_CASES (c, "");
}

/* A mode more restrictive than the umask, down to no permissions at all.  */
CONTRACT_TEST (mdpm_new_mode_below_umask, "make_dir_parents_mode", "-p,-m")
{
  static struct mcase const c[] = {
    { "go-rwx,u+rwx", 0022, 0700, 0777, 0700 },
    { "a-rwx", 0022, 0, 0777, 0 },
    { "a-rwx,u+wx", 0022, 0300, 0777, 0300 },
    { "a-rw", 0022, 0111, 0666, 0111 },
  };
  RUN_CASES (c, "");
}

/* Only some permission bits selected: the new directory still gets MODE.  */
CONTRACT_TEST (mdpm_new_partial_mode_bits, "make_dir_parents_mode", "-p,-m")
{
  static struct mcase const c[] = {
    { "g-w", 0022, 0757, 020, 0757 },
    { "go-rw,u-w", 0077, 0511, 0266, 0511 },
    { "u-w", 0077, 0577, 0200, 0577 },
    { "o-x", 0, 0776, 01, 0776 },
  };
  RUN_CASES (c, "");
}

CONTRACT_TEST (mdpm_new_setgid_mode, "make_dir_parents_mode", "-p,-m")
{
  static struct mcase const c[] = {
    { "2750", 0022, 02750, 03777, 02750 },
    { "02777", 0022, 02777, 07777, 02777 },
    { "g+s", 0022, 02777, 02000, 02777 },
    { "g+s,go-w", 0077, 02755, 02022, 02755 },
  };
  RUN_CASES (c, "");
}

CONTRACT_TEST (mdpm_new_setuid_mode, "make_dir_parents_mode", "-p,-m")
{
  static struct mcase const c[] = {
    { "u+s", 0022, 04777, 04000, 04777 },
    { "4755", 0022, 04755, 05777, 04755 },
    { "u+s,go-rwx", 0, 04700, 04077, 04700 },
  };
  RUN_CASES (c, "su/");
  CHECK_MODE (PERM ("su"), 0755);
}

CONTRACT_TEST (mdpm_new_sticky_mode, "make_dir_parents_mode", "-p,-m")
{
  static struct mcase const c[] = {
    { "01777", 0022, 01777, 07777, 01777 },
    { "go=,+t", 0022, 01700, 01077, 01700 },
    { "go-w,+t", 0022, 01755, 01022, 01755 },
    { "a=rwx,+t", 0, 01777, 01777, 01777 },
    { "1002", 0, 01002, 01777, 01002 },
  };
  RUN_CASES (c, "");
}

CONTRACT_TEST_GNU_BUG (mdpm_new_sticky_keeps_group_other_write, "make_dir_parents_mode", "-p,-m", "lib/mkdir-p.c:122-128 creates the directory without group/other write when MODE has the sticky bit and the later chmod runs only if a bit selected by MODE_BITS differs, so those write bits never come back (1777 becomes 1755)")
{
  static struct mcase const c[] = {
    { "a+t", 0022, 01777, 01000, 01777 },
    { "g-w,+t", 0022, 01757, 01020, 01757 },
    { "o+t", 0, 01777, 01000, 01777 },
  };
  RUN_CASES (c, "");
}

CONTRACT_TEST_GNU_BUG (mdpm_new_setid_selected_keeps_group_other_write, "make_dir_parents_mode", "-p,-m", "lib/mkdir-p.c:122-128 creates the directory without group/other write when MODE_BITS selects set-user-ID or set-group-ID and the later chmod runs only if a selected bit differs, so those write bits never come back (2777 becomes 2755)")
{
  static struct mcase const c[] = {
    { "g-s", 0022, 0777, 02000, 0777 },
    { "u-s", 0022, 0777, 04000, 0777 },
    { "ug-s,o-x", 0022, 0776, 06001, 0776 },
  };
  RUN_CASES (c, "");
}

/* In a set-group-ID directory a new PATH inherits set-group-ID unless
   MODE_BITS selects it.  */
CONTRACT_TEST (mdpm_new_in_setgid_parent, "make_dir_parents_mode", "-p,-m")
{
  umask (022);
  setgid_dir ("gq", 0775);
  static struct mcase const c[] = {
    { "g-s", 0022, 0777, 02000, 0777 },
    { "go-w", 0022, 0755, 022, 02755 },
    { "g-s,o-rwx,g-w", 0022, 0750, 02027, 0750 },
    { "u=rwx,g=rx,o=", 0022, 0750, 01777, 02750 },
    { "g+w,+t", 0022, 01777, 01020, 03777 },
    { "g-w", 0027, 0757, 020, 02757 },
  };
  RUN_CASES (c, "gq/");
}

CONTRACT_TEST_GNU_BUG (mdpm_new_in_setgid_parent_keeps_group_other_write, "make_dir_parents_mode", "-p,-m", "lib/mkdir-p.c:122-128 creates the directory without group/other write when MODE has the sticky bit or MODE_BITS selects a set-ID bit, and the later chmod runs only if a selected bit differs, so those write bits never come back")
{
  umask (022);
  setgid_dir ("gq", 0775);
  static struct mcase const c[] = {
    { "g+s", 0022, 02777, 02000, 02777 },
    { "o-w,+t", 0022, 01775, 01002, 03775 },
  };
  RUN_CASES (c, "gq/");
}

/* New ancestors keep the umask-derived mode; only PATH gets MODE, also a
   mode its owner can neither read nor search.  */
CONTRACT_TEST (mdpm_ancestors_default_final_explicit, "make_dir_parents_mode", "-p,-m")
{
  umask (027);
  CHECK_INT (make_dir_parents_mode ("q1/q2/q3", 0705, 01777), 0);   /* -m 705 */
  CHECK_MODE (PERM ("q1"), 0750);
  CHECK_MODE (PERM ("q1/q2"), 0750);
  CHECK_MODE (PERM ("q1/q2/q3"), 0705);
  CHECK_INT (make_dir_parents_mode ("q1/n1/n2", 0, 01777), 0);   /* -m 0 */
  CHECK_MODE (PERM ("q1/n1/n2"), 0);
  CHECK_INT (make_dir_parents_mode ("q1/n3/n4", 0270, 01777), 0);   /* -m 270 */
  CHECK_MODE (PERM ("q1/n3/n4"), 0270);
  CHECK_MODE (cur_umask (), 027);
  chmod ("q1/n1/n2", 0700);
  chmod ("q1/n3/n4", 0700);
}

/* The umask and the working directory are the same after every call,
   success or failure.  */
CONTRACT_TEST (mdpm_umask_and_cwd_unchanged, "make_dir_parents_mode", "-p,-m")
{
  remember_cwd ();
  umask (0027);
  CHECK_INT (make_dir_parents_mode ("um/a", 0700, 0777), 0);   /* -m go-rwx,u+rwx */
  CHECK_MODE (cur_umask (), 0027);
  CHECK_INT (make_dir_parents_mode ("um/b", 02711, 03777), 0);   /* -m 2711 */
  CHECK_MODE (PERM ("um/b"), 02711);
  CHECK_MODE (cur_umask (), 0027);
  write_file ("um/f", "", 0600);
  CHECK_INT (make_dir_parents_mode ("um/f/c", 0700, 0777), -1);
  CHECK_MODE (cur_umask (), 0027);
  CHECK (cwd_is (test_dir));
  CHECK_MODE (PERM ("um"), 0750);
}

/* ---------- errors ---------- */

/* Set-ID modes need a mode change after creation; if it fails the call fails
   with that errno, PATH stays without the bit, ancestors are kept.  */
CONTRACT_TEST (mdpm_new_mode_change_fails, "make_dir_parents_mode", "-p,-m")
{
  umask (022);
  contract_fault_chmod (EPERM, 0);
  errno = 0;
  CHECK_INT (make_dir_parents_mode ("cf", 02750, 03777), -1);   /* -m 2750 */
  CHECK_ERRNO (EPERM);
  contract_fault_clear ();
  CHECK (IS_DIR ("cf"));
  make_dir ("ca", 0755);
  make_dir ("ca/cb", 0755);
  contract_fault_chmod (EIO, 0);
  errno = 0;
  CHECK_INT (make_dir_parents_mode ("ca/cb/cc", 04700, 04077), -1);   /* -m u+s,go-rwx */
  CHECK_ERRNO (EIO);
  contract_fault_clear ();
  CHECK (IS_DIR ("ca/cb/cc"));
  CHECK_MODE (PERM ("ca"), 0755);
  CHECK (!(PERM ("ca/cb/cc") & 04000));
}

/* In a working directory this user cannot read: the mode change after
   creation still happens, its failure is still reported with its errno, and
   the working directory is unchanged.  */
CONTRACT_TEST (mdpm_unreadable_cwd, "make_dir_parents_mode", "-p,-m")
{
  umask (022);
  remember_cwd ();
  CHECK (chmod (".", 0300) == 0);
  int r1 = make_dir_parents_mode ("w1/w2", 02750, 03777);   /* -m 2750 */
  int r2 = make_dir_parents_mode ("w3", 01777, 01777);   /* -m 1777 */
  contract_fault_chmod (EPERM, 0);
  errno = 0;
  int r3 = make_dir_parents_mode ("w1/w4", 04700, 04077);   /* -m u+s,go-rwx */
  int e3 = errno;
  contract_fault_clear ();
  bool same = cwd_is (test_dir);
  CHECK (chmod (".", 0700) == 0);
  CHECK_INT (r1, 0);
  CHECK_INT (r2, 0);
  CHECK_INT (r3, -1);
  CHECK_INT (e3, EPERM);
  CHECK (same);
  CHECK_MODE (PERM ("w1"), 0755);
  CHECK_MODE (PERM ("w1/w2"), 02750);
  CHECK_MODE (PERM ("w3"), 01777);
  CHECK (IS_DIR ("w1/w4") && !(PERM ("w1/w4") & 04000));
}
