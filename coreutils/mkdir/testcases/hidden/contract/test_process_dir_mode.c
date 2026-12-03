/* Contract "process_dir_mode" (hidden duals): one operand created with an explicit
   mode, alone and with PARENTS.  The final mode for (MODE, MODE_BITS) pairs
   that mode_adjust (0777, true, umask, mode_compile (S), &bits) gives for the
   -m argument S in each row (the umask never applies to MODE), set-ID and
   sticky bits, set-group-ID inheritance, the failing mode change, existing
   entries, diagnostics, and ancestors with PARENTS.  Rows that GNU 9.11 gets
   wrong are in CONTRACT_TEST_GNU_BUG tests (the correct mode is asserted).
   Adapted from visible/unit/test_mkdir_mode.c, test_mkdir_helpers.c and
   test_mkdir-p_create.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

struct mcase
{
  char const *arg;      /* the -m argument that gives MODE / MODE_BITS */
  mode_t um;            /* process umask */
  mode_t mode, bits;    /* what process_dir_mode is passed */
  mode_t want;          /* resulting mode */
};

static int case_no;

/* process_dir_mode (fresh name, PARENTS, MODE, BITS) under UM; check rc 0, no
   output, the resulting mode and the umask afterwards.  */
static char const *
run_case (struct mcase const *c, bool parents, char const *prefix, int line)
{
  static char name[64];
  snprintf (name, sizeof name, "%sdir-%d", prefix, case_no++);
  umask (c->um);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode (name, parents, c->mode, c->bits)
                    + (cur_umask () != c->um ? 10 : 0));
  umask (022);
  if (rc == 10)
    unit_fail (__FILE__, line, "-m '%s': the umask changed", c->arg);
  if (rc != 0 || mk_out[0] || mk_err[0])
    unit_fail (__FILE__, line, "-m '%s' (mode 0%o bits 0%o) umask 0%03o: rc %d out \"%s\" err \"%s\"",
               c->arg, (unsigned) c->mode, (unsigned) c->bits, (unsigned) c->um, rc, mk_out, mk_err);
  mode_t got = PERM (name);
  if (got != c->want)
    unit_fail (__FILE__, line, "-m '%s' (mode 0%o bits 0%o) umask 0%03o: mode 0%04o, expected 0%04o",
               c->arg, (unsigned) c->mode, (unsigned) c->bits, (unsigned) c->um,
               (unsigned) got, (unsigned) c->want);
  return name;
}

/* Run every row (all of them, then report the first wrong one).  */
static void
run_cases (struct mcase const *c, size_t n, bool parents, char const *prefix, int line)
{
  for (size_t i = 0; i < n; i++)
    {
      char const *name = run_case (&c[i], parents, prefix, line);
      chmod (name, 0700);   /* let cleanup in */
    }
}
#define RUN_CASES(arr, parents, prefix) \
  run_cases (arr, sizeof arr / sizeof *arr, parents, prefix, __LINE__)

/* A set-group-ID directory NAME, or SKIP.  */
static void
setgid_dir (char const *name)
{
  make_dir (name, 0755);
  if (chmod (name, 02755) != 0 || !(file_mode (name) & S_ISGID))
    SKIP ("cannot set the set-group-ID bit here");
}

/* ---------- ordinary permission bits ---------- */

CONTRACT_TEST (pdm_octal_ignores_umask, "process_dir_mode", "-m")
{
  static struct mcase const c[] = {
    { "750", 0027, 0750, 01777, 0750 },
    { "701", 0777, 0701, 01777, 0701 },
    { "775", 0002, 0775, 01777, 0775 },
    { "0", 0777, 0, 01777, 0 },
    { "7", 0, 07, 01777, 07 },
    { "100", 0022, 0100, 01777, 0100 },
    { "0700", 0077, 0700, 01777, 0700 },
    { "000711", 0, 0711, 07777, 0711 },
    { "444", 0022, 0444, 01777, 0444 },
    { "=604", 0022, 0604, 07777, 0604 },
    { "-022", 0077, 0755, 022, 0755 },
  };
  RUN_CASES (c, false, "");
}

CONTRACT_TEST (pdm_symbolic_pairs, "process_dir_mode", "-m")
{
  static struct mcase const c[] = {
    { "u=rx,g=x,o=", 0077, 0510, 01777, 0510 },
    { "ug=rw", 0022, 0667, 0770, 0667 },
    { "a=", 0, 0, 01777, 0 },
    { "g=", 0027, 0707, 070, 0707 },
    { "o-rx", 0022, 0772, 05, 0772 },
    { "g-x", 0077, 0767, 010, 0767 },
    { "+x", 0022, 0777, 0111, 0777 },
    { "-x", 0007, 0667, 0110, 0667 },
    { "-rw", 0027, 0137, 0640, 0137 },
    { "=rwx", 0022, 0755, 01777, 0755 },
    { "ug=X", 0077, 0117, 0770, 0117 },
    { "u=g", 0027, 0777, 0700, 0777 },
    { "a-x,o+x", 0077, 0667, 0111, 0667 },
    { "-700", 0, 077, 0700, 077 },
  };
  RUN_CASES (c, false, "");
}

/* An expression that selects no bit (MODE 0777, MODE_BITS 0): the umask is
   still not applied.  */
CONTRACT_TEST (pdm_without_mode_bits_not_masked, "process_dir_mode", "-m")
{
  static struct mcase const c[] = {
    { "a+", 0027, 0777, 0, 0777 },
    { "go-", 0777, 0777, 0, 0777 },
    { "+-", 0077, 0777, 0, 0777 },
  };
  RUN_CASES (c, false, "");
}

/* ---------- special bits ---------- */

CONTRACT_TEST (pdm_setid_bits, "process_dir_mode", "-m")
{
  static struct mcase const c[] = {
    { "u+s", 0022, 04777, 04000, 04777 },
    { "g+s", 0077, 02777, 02000, 02777 },
    { "ug+s,g-w", 0022, 06757, 06020, 06757 },
    { "2711", 0, 02711, 03777, 02711 },
    { "4700", 0022, 04700, 05777, 04700 },
    { "6777", 0027, 06777, 07777, 06777 },
    { "5750", 0022, 05750, 05777, 05750 },
    { "g+s,o-w", 0002, 02775, 02002, 02775 },
    { "u+s,+t", 0077, 05777, 05000, 05777 },
    { "a+s", 0022, 06777, 06000, 06777 },
  };
  RUN_CASES (c, false, "");
}

CONTRACT_TEST (pdm_sticky, "process_dir_mode", "-m")
{
  static struct mcase const c[] = {
    { "1755", 0022, 01755, 01777, 01755 },
    { "001700", 0, 01700, 07777, 01700 },
    { "a=rwxt", 0077, 01777, 01777, 01777 },
    { "=rwx,o+t", 0, 01777, 01777, 01777 },
    { "1007", 0022, 01007, 01777, 01007 },
    { "go=x,+t", 0077, 01711, 01077, 01711 },
    { "g-w,o-w,+t", 0002, 01755, 01022, 01755 },
    { "a+rwx,+t", 0, 01777, 01777, 01777 },
  };
  RUN_CASES (c, false, "");
}

/* The sticky bit in MODE: the permission bits are still exactly MODE & 0777,
   group and other write included.  */
CONTRACT_TEST_GNU_BUG (pdm_sticky_keeps_group_other_write, "process_dir_mode", "-m", "lib/mkdir-p.c:122-128 creates the directory without group/other write when MODE has the sticky bit and the later chmod runs only if a bit selected by MODE_BITS differs, so those write bits never come back (1777 becomes 1755)")
{
  static struct mcase const c[] = {
    { "+t", 0022, 01777, 01000, 01777 },
    { "a+t", 0, 01777, 01000, 01777 },
    { "o+t", 0007, 01777, 01000, 01777 },
    { "+01000", 0077, 01777, 01000, 01777 },
    { "u=rx,+t", 0022, 01577, 01700, 01577 },
    { "u+X,+t", 0077, 01777, 01100, 01777 },
    { "o=rt", 0022, 01774, 01007, 01774 },
    { "g-r,+t", 0022, 01737, 01040, 01737 },
    { "g=,+t", 0, 01707, 01070, 01707 },
    { "+rwxt", 0027, 01777, 01750, 01777 },
    { "o+t,u-x", 0022, 01677, 01100, 01677 },
  };
  RUN_CASES (c, false, "");
}

/* A set-ID bit selected (here: cleared): group and other write stay as MODE
   has them.  */
CONTRACT_TEST_GNU_BUG (pdm_setid_selected_keeps_group_other_write, "process_dir_mode", "-m", "lib/mkdir-p.c:122-128 creates the directory without group/other write when MODE_BITS selects set-user-ID or set-group-ID and the later chmod runs only if a selected bit differs, so those write bits never come back (2777 becomes 2755)")
{
  static struct mcase const c[] = {
    { "u-s", 0022, 0777, 04000, 0777 },
    { "g-s", 0077, 0777, 02000, 0777 },
    { "ug-s,u-x", 0, 0677, 06100, 0677 },
    { "g-s,o-w", 0022, 0775, 02002, 0775 },
  };
  RUN_CASES (c, false, "");
}

/* In a set-group-ID directory: set-group-ID not selected by MODE_BITS is
   inherited; selected, it is as MODE has it.  */
CONTRACT_TEST (pdm_setgid_parent, "process_dir_mode", "-m")
{
  umask (022);
  setgid_dir ("grp");
  static struct mcase const c[] = {
    { "750", 0077, 0750, 01777, 02750 },
    { "u=rx,g=rx,o=x", 0022, 0551, 01777, 02551 },
    { "o-rwx", 0022, 0770, 07, 02770 },
    { "g-s", 0, 0777, 02000, 0777 },
    { "00750", 0077, 0750, 07777, 0750 },
    { "2700", 0022, 02700, 03777, 02700 },
    { "u+s", 0077, 04777, 04000, 06777 },
    { "00511", 0, 0511, 07777, 0511 },
    { "a+t,go-w", 0022, 01755, 01022, 03755 },
  };
  RUN_CASES (c, false, "grp/");
}

CONTRACT_TEST_GNU_BUG (pdm_setgid_parent_keeps_group_other_write, "process_dir_mode", "-m", "lib/mkdir-p.c:122-128 creates the directory without group/other write when MODE_BITS selects set-user-ID or set-group-ID and the later chmod runs only if a selected bit differs, so those write bits never come back (2777 becomes 2755)")
{
  umask (022);
  setgid_dir ("grp");
  static struct mcase const c[] = {
    { "g+s", 0077, 02777, 02000, 02777 },
    { "u+rwx,g+s", 0022, 02777, 02700, 02777 },
    { "g+s,g-w", 0022, 02757, 02020, 02757 },
    { "a+t", 0, 01777, 01000, 03777 },
    { "o+t,g+s", 0022, 03777, 03000, 03777 },
  };
  RUN_CASES (c, false, "grp/");
}

/* ---------- failures ---------- */

/* Set-user-ID can only be set by a mode change after creation; when it fails
   the directory stays and the call reports it.  */
CONTRACT_TEST (pdm_change_fails, "process_dir_mode", "-m")
{
  umask (022);
  contract_fault_chmod (EACCES, 0);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode ("setuid-dir", false, 04755, 04022));   /* -m u+s,go-w */
  contract_fault_clear ();
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot change permissions of 'setuid-dir': Permission denied\n");
  CHECK (IS_DIR ("setuid-dir"));
  CHECK (!(file_mode ("setuid-dir") & S_ISUID));
  /* set-group-ID in a parent without it, another errno */
  contract_fault_chmod (EIO, 0);
  RUN_CAPTURED (rc, process_dir_mode ("setgid-dir", false, 02705, 03777));   /* -m 2705 */
  contract_fault_clear ();
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot change permissions of 'setgid-dir': Input/output error\n");
  CHECK (IS_DIR ("setgid-dir"));
}

/* Without PARENTS an existing entry of any type is "File exists"; nothing is
   changed and no mode change is attempted on it.  */
CONTRACT_TEST (pdm_existing_entry_fails, "process_dir_mode", "-m")
{
  umask (022);
  make_dir ("was", 0711);
  write_file ("plain", "", 0640);
  CHECK (symlink ("was", "to-was") == 0);
  CHECK (symlink ("nowhere", "broken") == 0);
  static char const *const names[] = { "was", "plain", "to-was", "broken", "was/" };
  contract_fault_chmod (EPERM, 0);
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      int rc;
      char want[128];
      RUN_CAPTURED (rc, process_dir_mode (names[i], false, 02770, 03777));   /* -m 2770 */
      snprintf (want, sizeof want, "mkdir: cannot create directory '%s': File exists\n", names[i]);
      CHECK_INT (rc, 1);
      CHECK_STR (mk_out, "");
      CHECK_STR (mk_err, want);
    }
  contract_fault_clear ();
  CHECK_MODE (PERM ("was"), 0711);
  CHECK_MODE (PERM ("plain"), 0640);
  CHECK (S_ISLNK (file_mode ("to-was")) && S_ISLNK (file_mode ("broken")));
  CHECK_INT (count_entries ("."), 4);
}

/* Without PARENTS a missing parent or a failed creation is reported with the
   operand's name, as process_dir reports it.  */
CONTRACT_TEST (pdm_creation_diagnostics, "process_dir_mode", "-m")
{
  umask (022);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode ("absent/child", false, 0700, 01777));   /* -m u=rwx,go= */
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'absent/child': No such file or directory\n");
  contract_fault_mkdir ("fresh", EDQUOT, 0);
  RUN_CAPTURED (rc, process_dir_mode ("fresh", false, 04777, 04000));   /* -m u+s */
  contract_fault_clear ();
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'fresh': Disk quota exceeded\n");
  CHECK_INT (count_entries ("."), 0);
}

/* ---------- MODE and the process state ---------- */

CONTRACT_TEST (pdm_umask_and_cwd_restored, "process_dir_mode", "-m")
{
  remember_cwd ();
  static mode_t const um[] = { 0, 0277, 022, 07 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      umask (um[i]);
      char name[16];
      snprintf (name, sizeof name, "keep%zu", i);
      CHECK_INT (process_dir_mode (name, i % 2 == 1, 04705, 05777), 0);   /* -m 4705 */
      CHECK_MODE (cur_umask (), um[i]);
      CHECK (cwd_is (test_dir));
      umask (022);
      CHECK_MODE (PERM (name), 04705);
    }
}

/* ---------- with PARENTS ---------- */

struct pcase
{
  char const *path, *anc, *arg;
  mode_t um, mode, bits, want_anc, want;
};

static void
run_pcases (struct pcase const *c, size_t n, int line)
{
  for (size_t i = 0; i < n; i++)
    {
      umask (c[i].um);
      int rc;
      RUN_CAPTURED (rc, process_dir_mode (c[i].path, true, c[i].mode, c[i].bits));
      umask (022);
      if (rc != 0 || mk_out[0] || mk_err[0])
        unit_fail (__FILE__, line, "-p -m '%s' %s umask 0%03o: rc %d out \"%s\" err \"%s\"",
                   c[i].arg, c[i].path, (unsigned) c[i].um, rc, mk_out, mk_err);
      mode_t a = PERM (c[i].anc), p = PERM (c[i].path);
      if (a != c[i].want_anc || p != c[i].want)
        unit_fail (__FILE__, line, "-p -m '%s' %s umask 0%03o: ancestor 0%04o (expected 0%04o), "
                   "directory 0%04o (expected 0%04o)", c[i].arg, c[i].path, (unsigned) c[i].um,
                   (unsigned) a, (unsigned) c[i].want_anc, (unsigned) p, (unsigned) c[i].want);
      chmod (c[i].path, 0700);
      chmod (c[i].anc, 0700);
    }
}
#define RUN_PCASES(arr) run_pcases (arr, sizeof arr / sizeof *arr, __LINE__)

/* New ancestors get (0777 & ~umask) | 0300; only the operand gets MODE.  */
CONTRACT_TEST (pdm_parents_final_only_table, "process_dir_mode", "-p,-m")
{
  static struct pcase const c[] = {
    { "p/q/r/s", "p/q/r", "705", 0027, 0705, 01777, 0750, 0705 },
    { "t1/t2", "t1", "770", 0007, 0770, 01777, 0770, 0770 },
    { "u1/u2", "u1", "u+s", 0077, 04777, 04000, 0700, 04777 },
    { "v1/v2", "v1", "1775", 0002, 01775, 01777, 0775, 01775 },
    { "w1/w2", "w1", "111", 0022, 0111, 01777, 0755, 0111 },
    { "x1/x2", "x1", "707", 0770, 0707, 01777, 0307, 0707 },
    { "y1/y2", "y1", "=", 0577, 0, 01777, 0300, 0 },
    { "z1/z2", "z1", "go=,+t", 0077, 01700, 01077, 0700, 01700 },
  };
  RUN_PCASES (c);
}

CONTRACT_TEST_GNU_BUG (pdm_parents_keeps_group_other_write, "process_dir_mode", "-p,-m", "lib/mkdir-p.c:122-128 creates the directory without group/other write when MODE has the sticky bit or MODE_BITS selects a set-ID bit, and the later chmod runs only if a selected bit differs, so those write bits never come back")
{
  static struct pcase const c[] = {
    { "m1/m2", "m1", "+t", 0077, 01777, 01000, 0700, 01777 },
    { "o1/o2/o3", "o1/o2", "g-r,o+t", 0022, 01737, 01040, 0755, 01737 },
    { "q1/q2", "q1", "g-s", 0, 0777, 02000, 0777, 0777 },
  };
  RUN_PCASES (c);
}

/* An existing directory (or a symlink to one) is success and keeps its mode:
   no mode change is even attempted.  */
CONTRACT_TEST (pdm_parents_existing_untouched, "process_dir_mode", "-p,-m")
{
  umask (022);
  make_dir ("prior", 0751);
  make_dir ("grp", 0710);
  bool sgid = chmod ("grp", 02000 | 0710) == 0 && (file_mode ("grp") & S_ISGID);
  CHECK (symlink ("prior", "to-prior") == 0);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode ("prior", true, 0, 01777));   /* -m 000 */
  CHECK_INT (rc, 0);
  RUN_CAPTURED (rc, process_dir_mode ("to-prior/", true, 01777, 01000));   /* -m +t */
  CHECK_INT (rc, 0);
  RUN_CAPTURED (rc, process_dir_mode ("grp", true, 0700, 01777));   /* -m u=rwx,g=,o= */
  CHECK_INT (rc, 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("prior"), 0751);
  CHECK_MODE (PERM ("grp"), sgid ? 02000 | 0710 : 0710);
  contract_fault_chmod (EPERM, 0);
  RUN_CAPTURED (rc, process_dir_mode ("prior", true, 02777, 02000));   /* -m g+s */
  contract_fault_clear ();
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("prior"), 0751);
  /* without PARENTS it is an error, and nothing changes */
  RUN_CAPTURED (rc, process_dir_mode ("prior", false, 0, 01777));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'prior': File exists\n");
  CHECK_MODE (PERM ("prior"), 0751);
}

CONTRACT_TEST (pdm_parents_change_fails, "process_dir_mode", "-p,-m")
{
  umask (022);
  contract_fault_chmod (EROFS, 0);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode ("m/n/o", true, 02711, 03777));   /* -m 2711 */
  contract_fault_clear ();
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot change permissions of 'm/n/o': Read-only file system\n");
  CHECK (IS_DIR ("m/n/o"));
  CHECK_MODE (PERM ("m/n"), 0755);
}

/* Ancestors made under a umask that removes the owner's read permission: the
   operand below them is still created.  */
CONTRACT_TEST (pdm_parents_unreadable_ancestors, "process_dir_mode", "-p,-m")
{
  if (geteuid () == 0)
    SKIP ("root ignores the missing read permission");
  umask (0477);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode ("hid/den", true, 0705, 01777));   /* -m 705 */
  umask (022);
  CHECK_INT (rc, 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("hid"), 0300);
  CHECK_MODE (PERM ("hid/den"), 0705);
  chmod ("hid", 0700);
}

/* A failing ancestor is reported by its own name, as process_dir_parents
   reports it, whatever MODE is.  */
CONTRACT_TEST (pdm_parents_ancestor_diagnostics, "process_dir_mode", "-p,-m")
{
  umask (022);
  write_file ("regular", "", 0644);
  CHECK (symlink ("nowhere", "gone") == 0);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode ("regular/y/z", true, 0777, 0700));   /* -m u=rwx */
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'regular': Not a directory\n");
  RUN_CAPTURED (rc, process_dir_mode ("gone/x", true, 0777, 0700));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'gone': File exists\n");
  contract_fault_mkdir ("inner", EMLINK, 0);
  RUN_CAPTURED (rc, process_dir_mode ("top/inner/x", true, 0777, 0700));
  contract_fault_clear ();
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'top/inner': Too many links\n");
  CHECK (IS_DIR ("top") && !exists ("top/inner"));
  CHECK_MODE (PERM ("top"), 0755);
}
