/* Contract "process_dir_mode": one operand created with an explicit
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
  snprintf (name, sizeof name, "%sc%d", prefix, case_no++);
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
    { "700", 0022, 0700, 01777, 0700 },
    { "700", 0777, 0700, 01777, 0700 },
    { "777", 0077, 0777, 01777, 0777 },
    { "711", 0, 0711, 01777, 0711 },
    { "0", 0022, 0, 01777, 0 },
    { "1", 0022, 01, 01777, 01 },
    { "70", 0, 070, 01777, 070 },
    { "00755", 0022, 0755, 07777, 0755 },
    { "500", 0022, 0500, 01777, 0500 },
    { "=640", 0077, 0640, 07777, 0640 },
  };
  RUN_CASES (c, false, "");
}

CONTRACT_TEST (pdm_symbolic_pairs, "process_dir_mode", "-m")
{
  static struct mcase const c[] = {
    { "u=rwx,go=", 0022, 0700, 01777, 0700 },
    { "a=rx", 0077, 0555, 01777, 0555 },
    { "=", 0022, 0, 01777, 0 },
    { "o=", 0022, 0770, 01007, 0770 },
    { "go-w", 0077, 0755, 022, 0755 },
    { "u-x", 0022, 0677, 0100, 0677 },
    { "+w", 0077, 0777, 0200, 0777 },
    { "-w", 0022, 0577, 0200, 0577 },
    { "-rwx", 0022, 022, 0755, 022 },
    { "=rx", 0077, 0500, 01777, 0500 },
    { "a=X", 0022, 0111, 01777, 0111 },
    { "g=o-w", 0, 0757, 070, 0757 },
    { "a-w,u+w", 0022, 0755, 0222, 0755 },
    { "-755", 0022, 022, 0755, 022 },
  };
  RUN_CASES (c, false, "");
}

/* An expression that selects no bit (MODE 0777, MODE_BITS 0): the umask is
   still not applied.  */
CONTRACT_TEST (pdm_without_mode_bits_not_masked, "process_dir_mode", "-m")
{
  static struct mcase const c[] = {
    { "+", 0077, 0777, 0, 0777 },
    { "u+", 0022, 0777, 0, 0777 },
    { "-", 0777, 0777, 0, 0777 },
  };
  RUN_CASES (c, false, "");
}

/* ---------- special bits ---------- */

CONTRACT_TEST (pdm_setid_bits, "process_dir_mode", "-m")
{
  static struct mcase const c[] = {
    { "g+s", 0022, 02777, 02000, 02777 },
    { "u+s", 0077, 04777, 04000, 04777 },
    { "ug+s,o-rwx", 0022, 06770, 06007, 06770 },
    { "2755", 0022, 02755, 03777, 02755 },
    { "4755", 0, 04755, 05777, 04755 },
    { "7777", 0022, 07777, 07777, 07777 },
    { "3700", 0077, 03700, 03777, 03700 },
    { "u+s,g-w", 0022, 04757, 04020, 04757 },
    { "g+s,+t", 0022, 03777, 03000, 03777 },
  };
  RUN_CASES (c, false, "");
}

CONTRACT_TEST (pdm_sticky, "process_dir_mode", "-m")
{
  static struct mcase const c[] = {
    { "1777", 0022, 01777, 01777, 01777 },
    { "01777", 0077, 01777, 07777, 01777 },
    { "a+rwxt", 0022, 01777, 01777, 01777 },
    { "a=rwx,+t", 0, 01777, 01777, 01777 },
    { "1000", 0022, 01000, 01777, 01000 },
    { "u=rwx,go=rx,+t", 0022, 01755, 01777, 01755 },
    { "go-w,+t", 0022, 01755, 01022, 01755 },
    { "1003", 0022, 01003, 01777, 01003 },
  };
  RUN_CASES (c, false, "");
}

/* The sticky bit in MODE: the permission bits are still exactly MODE & 0777,
   group and other write included.  */
CONTRACT_TEST_GNU_BUG (pdm_sticky_keeps_group_other_write, "process_dir_mode", "-m", "lib/mkdir-p.c:122-128 creates the directory without group/other write when MODE has the sticky bit and the later chmod runs only if a bit selected by MODE_BITS differs, so those write bits never come back (1777 becomes 1755)")
{
  static struct mcase const c[] = {
    { "a+t", 0022, 01777, 01000, 01777 },
    { "+t", 0, 01777, 01000, 01777 },
    { "o+t", 0077, 01777, 01000, 01777 },
    { "+1000", 0022, 01777, 01000, 01777 },
    { "u=rwx,+t", 0022, 01777, 01700, 01777 },
    { "a+X,+t", 0027, 01777, 01111, 01777 },
    { "o=t", 0022, 01770, 01007, 01770 },
    { "u-w,+t", 0022, 01577, 01200, 01577 },
    { "u=,+t", 0, 01077, 01700, 01077 },
    { "+rwxt", 0022, 01777, 01755, 01777 },
    { "o+t,g-w", 0022, 01757, 01020, 01757 },
  };
  RUN_CASES (c, false, "");
}

/* A set-ID bit selected (here: cleared): group and other write stay as MODE
   has them.  */
CONTRACT_TEST_GNU_BUG (pdm_setid_selected_keeps_group_other_write, "process_dir_mode", "-m", "lib/mkdir-p.c:122-128 creates the directory without group/other write when MODE_BITS selects set-user-ID or set-group-ID and the later chmod runs only if a selected bit differs, so those write bits never come back (2777 becomes 2755)")
{
  static struct mcase const c[] = {
    { "g-s", 0022, 0777, 02000, 0777 },
    { "u-s", 0, 0777, 04000, 0777 },
    { "ug-s,o-x", 0022, 0776, 06001, 0776 },
    { "u-s,g-w", 0022, 0757, 04020, 0757 },
  };
  RUN_CASES (c, false, "");
}

/* In a set-group-ID directory: set-group-ID not selected by MODE_BITS is
   inherited; selected, it is as MODE has it.  */
CONTRACT_TEST (pdm_setgid_parent, "process_dir_mode", "-m")
{
  umask (022);
  setgid_dir ("sg");
  static struct mcase const c[] = {
    { "700", 0022, 0700, 01777, 02700 },
    { "u=rwx,g=rx,o=", 0022, 0750, 01777, 02750 },
    { "go-w", 0, 0755, 022, 02755 },
    { "g-s", 0022, 0777, 02000, 0777 },
    { "00700", 0022, 0700, 07777, 0700 },
    { "2711", 0077, 02711, 03777, 02711 },
    { "u+s", 0022, 04777, 04000, 06777 },
    { "00311", 0022, 0311, 07777, 0311 },
  };
  RUN_CASES (c, false, "sg/");
}

CONTRACT_TEST_GNU_BUG (pdm_setgid_parent_keeps_group_other_write, "process_dir_mode", "-m", "lib/mkdir-p.c:122-128 creates the directory without group/other write when MODE_BITS selects set-user-ID or set-group-ID and the later chmod runs only if a selected bit differs, so those write bits never come back (2777 becomes 2755)")
{
  umask (022);
  setgid_dir ("sg");
  static struct mcase const c[] = {
    { "g+s", 0022, 02777, 02000, 02777 },
    { "u=rwx,g+s", 0, 02777, 02700, 02777 },
    { "g+s,o-w", 0022, 02775, 02002, 02775 },
    { "+t", 0022, 01777, 01000, 03777 },
    { "g+s,+t", 0077, 03777, 03000, 03777 },
  };
  RUN_CASES (c, false, "sg/");
}

/* ---------- failures ---------- */

/* Set-user-ID can only be set by a mode change after creation; when it fails
   the directory stays and the call reports it.  */
CONTRACT_TEST (pdm_change_fails, "process_dir_mode", "-m")
{
  umask (022);
  contract_fault_chmod (EPERM, 0);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode ("suid", false, 04777, 04000));   /* -m u+s */
  contract_fault_clear ();
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot change permissions of 'suid': Operation not permitted\n");
  CHECK (IS_DIR ("suid"));
  CHECK (!(file_mode ("suid") & S_ISUID));
  /* set-group-ID in a parent without it, another errno */
  contract_fault_chmod (EROFS, 0);
  RUN_CAPTURED (rc, process_dir_mode ("sgid", false, 02750, 03777));   /* -m 2750 */
  contract_fault_clear ();
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot change permissions of 'sgid': Read-only file system\n");
  CHECK (IS_DIR ("sgid"));
}

/* Without PARENTS an existing entry of any type is "File exists"; nothing is
   changed and no mode change is attempted on it.  */
CONTRACT_TEST (pdm_existing_entry_fails, "process_dir_mode", "-m")
{
  umask (022);
  make_dir ("old", 0705);
  write_file ("doc", "", 0604);
  CHECK (symlink ("old", "lold") == 0);
  CHECK (symlink ("nowhere", "dang") == 0);
  static char const *const names[] = { "old", "doc", "lold", "dang", "old/" };
  contract_fault_chmod (EPERM, 0);
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      int rc;
      char want[128];
      RUN_CAPTURED (rc, process_dir_mode (names[i], false, 04777, 05777));   /* -m 4777 */
      snprintf (want, sizeof want, "mkdir: cannot create directory '%s': File exists\n", names[i]);
      CHECK_INT (rc, 1);
      CHECK_STR (mk_out, "");
      CHECK_STR (mk_err, want);
    }
  contract_fault_clear ();
  CHECK_MODE (PERM ("old"), 0705);
  CHECK_MODE (PERM ("doc"), 0604);
  CHECK (S_ISLNK (file_mode ("lold")) && S_ISLNK (file_mode ("dang")));
  CHECK_INT (count_entries ("."), 4);
}

/* Without PARENTS a missing parent or a failed creation is reported with the
   operand's name, as process_dir reports it.  */
CONTRACT_TEST (pdm_creation_diagnostics, "process_dir_mode", "-m")
{
  umask (022);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode ("no/such", false, 0700, 01777));   /* -m 700 */
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'no/such': No such file or directory\n");
  contract_fault_mkdir ("made", ENOSPC, 0);
  RUN_CAPTURED (rc, process_dir_mode ("made", false, 02777, 02000));   /* -m g+s */
  contract_fault_clear ();
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'made': No space left on device\n");
  CHECK_INT (count_entries ("."), 0);
}

/* ---------- MODE and the process state ---------- */

CONTRACT_TEST (pdm_umask_and_cwd_restored, "process_dir_mode", "-m")
{
  remember_cwd ();
  static mode_t const um[] = { 077, 0, 0777, 022 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      umask (um[i]);
      char name[16];
      snprintf (name, sizeof name, "r%zu", i);
      CHECK_INT (process_dir_mode (name, i % 2 == 1, 02751, 03777), 0);   /* -m 2751 */
      CHECK_MODE (cur_umask (), um[i]);
      CHECK (cwd_is (test_dir));
      umask (022);
      CHECK_MODE (PERM (name), 02751);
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
    { "a1/a2/a3", "a1/a2", "700", 0022, 0700, 01777, 0755, 0700 },
    { "b1/b2", "b1", "777", 0077, 0777, 01777, 0700, 0777 },
    { "c1/c2", "c1", "g+s", 0022, 02777, 02000, 0755, 02777 },
    { "d1/d2", "d1", "1777", 0, 01777, 01777, 0777, 01777 },
    { "e1/e2", "e1", "500", 0022, 0500, 01777, 0755, 0500 },
    { "f1/f2", "f1", "750", 0700, 0750, 01777, 0377, 0750 },
    { "h1/h2", "h1", "0", 0277, 0, 01777, 0700, 0 },
    { "k1/k2", "k1", "go-w,+t", 0022, 01755, 01022, 0755, 01755 },
  };
  RUN_PCASES (c);
}

CONTRACT_TEST_GNU_BUG (pdm_parents_keeps_group_other_write, "process_dir_mode", "-p,-m", "lib/mkdir-p.c:122-128 creates the directory without group/other write when MODE has the sticky bit or MODE_BITS selects a set-ID bit, and the later chmod runs only if a selected bit differs, so those write bits never come back")
{
  static struct pcase const c[] = {
    { "g1/g2", "g1", "a+t", 0022, 01777, 01000, 0755, 01777 },
    { "j1/j2/j3", "j1/j2", "+t,u-w", 0, 01577, 01200, 0777, 01577 },
    { "n1/n2", "n1", "u-s", 0022, 0777, 04000, 0755, 0777 },
  };
  RUN_PCASES (c);
}

/* An existing directory (or a symlink to one) is success and keeps its mode:
   no mode change is even attempted.  */
CONTRACT_TEST (pdm_parents_existing_untouched, "process_dir_mode", "-p,-m")
{
  umask (022);
  make_dir ("old", 0705);
  make_dir ("sg", 0750);
  bool sgid = chmod ("sg", 02000 | 0750) == 0 && (file_mode ("sg") & S_ISGID);
  CHECK (symlink ("old", "lold") == 0);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode ("old", true, 0777, 01777));   /* -m 777 */
  CHECK_INT (rc, 0);
  RUN_CAPTURED (rc, process_dir_mode ("lold/", true, 01777, 01000));   /* -m a+t */
  CHECK_INT (rc, 0);
  RUN_CAPTURED (rc, process_dir_mode ("sg", true, 0700, 01777));   /* -m 700 */
  CHECK_INT (rc, 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("old"), 0705);
  CHECK_MODE (PERM ("sg"), sgid ? 02000 | 0750 : 0750);
  contract_fault_chmod (EPERM, 0);
  RUN_CAPTURED (rc, process_dir_mode ("old", true, 04777, 04000));   /* -m u+s */
  contract_fault_clear ();
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("old"), 0705);
  /* without PARENTS it is an error, and nothing changes */
  RUN_CAPTURED (rc, process_dir_mode ("old", false, 0777, 01777));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'old': File exists\n");
  CHECK_MODE (PERM ("old"), 0705);
}

CONTRACT_TEST (pdm_parents_change_fails, "process_dir_mode", "-p,-m")
{
  umask (022);
  contract_fault_chmod (EPERM, 0);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode ("x/y/z", true, 04755, 05777));   /* -m 4755 */
  contract_fault_clear ();
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot change permissions of 'x/y/z': Operation not permitted\n");
  CHECK (IS_DIR ("x/y/z"));
  CHECK_MODE (PERM ("x/y"), 0755);
}

/* Ancestors made under a umask that removes the owner's read permission: the
   operand below them is still created.  */
CONTRACT_TEST (pdm_parents_unreadable_ancestors, "process_dir_mode", "-p,-m")
{
  if (geteuid () == 0)
    SKIP ("root ignores the missing read permission");
  umask (0400);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode ("r/s", true, 0750, 01777));   /* -m 750 */
  umask (022);
  CHECK_INT (rc, 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("r"), 0377);
  CHECK_MODE (PERM ("r/s"), 0750);
  chmod ("r", 0700);
}

/* A failing ancestor is reported by its own name, as process_dir_parents
   reports it, whatever MODE is.  */
CONTRACT_TEST (pdm_parents_ancestor_diagnostics, "process_dir_mode", "-p,-m")
{
  umask (022);
  write_file ("f", "", 0644);
  CHECK (symlink ("nowhere", "dang") == 0);
  int rc;
  RUN_CAPTURED (rc, process_dir_mode ("f/y/z", true, 0755, 01777));   /* -m 755 */
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'f': Not a directory\n");
  RUN_CAPTURED (rc, process_dir_mode ("dang/x", true, 0755, 01777));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'dang': File exists\n");
  contract_fault_mkdir ("mid", EROFS, 0);
  RUN_CAPTURED (rc, process_dir_mode ("top/mid/x", true, 0755, 01777));
  contract_fault_clear ();
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'top/mid': Read-only file system\n");
  CHECK (IS_DIR ("top") && !exists ("top/mid"));
  CHECK_MODE (PERM ("top"), 0755);
}
