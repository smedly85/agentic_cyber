/* Hidden duals of visible/contract/test_main_mode.c: the same behaviour
   with other names, modes, umasks and expected answers.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

#define TRY "Try 'mkdir --help' for more information.\n"

static bool
ends_with (char const *s, char const *suffix)
{
  size_t a = strlen (s), b = strlen (suffix);
  return a >= b && strcmp (s + a - b, suffix) == 0;
}

static void
check_mode (mode_t um, char const *arg, mode_t want, int line)
{
  static int n;
  char name[32];
  snprintf (name, sizeof name, "mode.%d", n++);
  mk_umask = um;
  int rc = MK (name, "--mode", arg);
  if (rc != 0 || mk_err[0] || mk_out[0])
    unit_fail (__FILE__, line, "--mode '%s' umask 0%03o: exit %d, stderr \"%s\"", arg,
               (unsigned) um, rc, mk_err);
  mode_t got = PERM (name);
  if (got != want)
    unit_fail (__FILE__, line, "--mode '%s' umask 0%03o: mode 0%04o, expected 0%04o", arg,
               (unsigned) um, (unsigned) got, (unsigned) want);
  chmod (name, 0700);
}
#define MODE(um, arg, want) check_mode (um, arg, want, __LINE__)

CONTRACT_TEST (main_mode, "main", "-m")
{
  mk_umask = 077;
  CHECK_INT (MK ("--mode", "751", "oct"), 0);
  CHECK_MODE (PERM ("oct"), 0751);
  CHECK_INT (MK ("-m0775", "wide"), 0);
  CHECK_MODE (PERM ("wide"), 0775);
  CHECK_INT (MK ("--mode=u=rwx,g=rx,o=", "sym"), 0);
  CHECK_MODE (PERM ("sym"), 0750);
  CHECK_INT (MK ("-m", "9", "never"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid mode '9'\n");
  CHECK (!exists ("never"));
  CHECK_INT (MK ("-m", "700", "-m", "u+q", "nope"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode 'u+q'\n");
  CHECK (!exists ("nope"));
}

CONTRACT_TEST (main_mode_spellings, "main", "-m")
{
  mk_umask = 077;
  CHECK_INT (MK ("--mode", "751", "a1"), 0);
  CHECK_INT (MK ("-m0755", "a2"), 0);
  CHECK_INT (MK ("a3", "--mode=a=rx"), 0);
  CHECK_INT (MK ("-m", "go=", "a4"), 0);
  CHECK_INT (MK ("--mode=711", "a5", "a6"), 0);
  CHECK_INT (MK ("-mg+w", "a7"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("a1"), 0751);
  CHECK_MODE (PERM ("a2"), 0755);
  CHECK_MODE (PERM ("a3"), 0555);
  CHECK_MODE (PERM ("a4"), 0700);
  CHECK_MODE (PERM ("a5"), 0711);
  CHECK_MODE (PERM ("a6"), 0711);
  CHECK_MODE (PERM ("a7"), 0777);
  CHECK_INT (count_entries ("."), 7);
}

CONTRACT_TEST (main_mode_last_wins, "main", "-m")
{
  mk_umask = 0;
  CHECK_INT (MK ("--mode=700", "z1", "-m", "555"), 0);
  CHECK_MODE (PERM ("z1"), 0555);
  CHECK_INT (MK ("-m", "9", "--mode", "o-rwx", "z2"), 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("z2"), 0770);
  CHECK_INT (MK ("-m", "u=r", "-m", "u=q", "z3"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode 'u=q'\n");
  CHECK (!exists ("z3"));
}

CONTRACT_TEST (main_mode_invalid, "main", "-m")
{
  static char const *const bad[] = {
    "9", "-8", "10000", "+0x1", "a=rwxy", "\t755", "755\n", "u+r,", ",", "R", "x",
    "1-1", "u=0", "o+uw", "a+go", "0777777", "ug", "a", "o=r,,u=w", "755,u+x",
    "u=r=q", "=,,=", "-+q",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    {
      char want[128];
      snprintf (want, sizeof want, "mkdir: invalid mode '%s'\n", bad[i]);
      int rc = MK ("x/y", "--mode", bad[i], "z");
      if (rc != 1 || strcmp (mk_err, want) != 0)
        {
          /* names with a tab or newline only need the prefix */
          if (rc == 1 && strchr (bad[i], '\t') == NULL && strchr (bad[i], '\n') == NULL)
            UNIT_FAIL ("--mode '%s': exit %d stderr \"%s\"", bad[i], rc, mk_err);
          if (rc != 1 || strncmp (mk_err, "mkdir: invalid mode '", 21) != 0)
            UNIT_FAIL ("--mode '%s': exit %d stderr \"%s\"", bad[i], rc, mk_err);
        }
      CHECK_STR (mk_out, "");
      CHECK_INT (count_entries ("."), 0);
    }
}

CONTRACT_TEST (main_mode_empty_is_invalid, "main", "-m")
{
  CHECK_INT (MK ("-m", "", "-p", "q"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode ''\n");
  CHECK_INT (MK ("q", "--mode="), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode ''\n");
  CHECK_INT (count_entries ("."), 0);
  CHECK_INT (MK ("--mode=u=", "q"), 0);
  CHECK_MODE (PERM ("q"), 0077);
}

CONTRACT_TEST (main_mode_missing_operand_reported_first, "main", "-m")
{
  CHECK_INT (MK ("--mode=nonsense"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (MK ("-m", "", "--"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (main_mode_argument_is_next_word, "main", "-m")
{
  mk_umask = 077;
  CHECK_INT (MK ("-m", "-p", "a/b"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid mode '-p'\n");
  CHECK (!exists ("a") && !exists ("-p"));
  CHECK_INT (MK ("--mode", "-x", "e"), 0);
  CHECK_MODE (PERM ("e"), 0677);
  CHECK_INT (MK ("-m", "-rwxq", "g"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode '-rwxq'\n");
  CHECK (!exists ("g"));
  CHECK_INT (MK ("h", "--mode"), 1);
  CHECK_STR (mk_out, "");
  CHECK (strncmp (mk_err, "mkdir: ", 7) == 0);
  CHECK (!exists ("h"));
}

CONTRACT_TEST (main_mode_octal_and_symbolic_results, "main", "-m")
{
  MODE (077, "750", 0750);
  MODE (0777, "0711", 0711);
  MODE (0, "000", 0);
  MODE (022, "7", 07);
  MODE (027, "000555", 0555);
  MODE (022, "u=rx,g=,o=x", 0501);
  MODE (077, "a=rw", 0666);
  MODE (022, "g=", 0707);
  MODE (077, "o-rx", 0772);
  MODE (0, "g-x", 0767);
  MODE (077, "+x", 0777);
  MODE (022, "-x", 0666);
  MODE (077, "-x", 0677);
  MODE (022, "-rw", 0133);
  MODE (077, "-rw", 0177);
  MODE (022, "=w", 0200);
  MODE (0, "=w", 0222);
  MODE (077, "u=X", 0177);
  MODE (022, "g=u-w", 0757);
  MODE (0, "a-r,u+r", 0733);
  MODE (022, "+rwx", 0777);
  MODE (022, "a+", 0777);
  MODE (077, "=0", 0);
  MODE (0, "=750", 0750);
  MODE (077, "u=g", 0777);
  MODE (022, "o-t", 0777);
}

CONTRACT_TEST (main_mode_special_bits, "main", "-m")
{
  MODE (022, "6750", 06750);
  MODE (077, "02711", 02711);
  MODE (0, "4500", 04500);
  MODE (022, "1700", 01700);
  MODE (022, "u+s,o=", 04770);
  MODE (0, "g+s,o-w", 02775);
  MODE (022, "g+s,u-w", 02577);
  MODE (077, "o=rwxt", 01777);
  MODE (022, "a=rwx,o+t", 01777);
  MODE (022, "a+rwxt", 01777);
}

CONTRACT_TEST (main_mode_setgid_parent, "main", "-m")
{
  make_dir ("crew", 0770);
  if (chmod ("crew", 02770) != 0 || !(file_mode ("crew") & S_ISGID))
    SKIP ("cannot set the set-group-ID bit here");
  mk_umask = 077;
  CHECK_INT (MK ("-m", "751", "crew/a", "crew/b"), 0);
  CHECK_MODE (PERM ("crew/a"), 02751);
  CHECK_MODE (PERM ("crew/b"), 02751);
  CHECK_INT (MK ("crew/c", "--mode=g-s,o+w"), 0);
  CHECK_MODE (PERM ("crew/c"), 0777);
  CHECK_INT (MK ("-m", "000711", "crew/d"), 0);
  CHECK_MODE (PERM ("crew/d"), 0711);
  CHECK_INT (MK ("-m", "1711", "crew/four"), 0);
  CHECK_MODE (PERM ("crew/four"), 03711);
  CHECK_INT (MK ("-m", "a=rx", "crew/e"), 0);
  CHECK_MODE (PERM ("crew/e"), 02555);
  CHECK_INT (MK ("crew/f"), 0);
  CHECK_MODE (PERM ("crew/f"), 02700);
}

CONTRACT_TEST (main_mode_every_operand_and_existing, "main", "-m")
{
  mk_umask = 077;
  write_file ("taken", "", 0600);
  CHECK_INT (MK ("-m", "1751", "taken", "e1", "e2", "e3"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'taken': File exists\n");
  CHECK_MODE (PERM ("e1"), 01751);
  CHECK_MODE (PERM ("e2"), 01751);
  CHECK_MODE (PERM ("e3"), 01751);
  CHECK (S_ISREG (file_mode ("taken")));
  CHECK_MODE (PERM ("taken"), 0600);
}

CONTRACT_TEST (main_mode_change_fails, "main", "-m")
{
  mk_umask = 077;
  contract_fault_chmod (EROFS, 0);
  CHECK_INT (MK ("--mode=g+s", "grp1"), 1);
  contract_fault_clear ();
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot change permissions of 'grp1': Read-only file system\n");
  CHECK (IS_DIR ("grp1"));
  CHECK (!(file_mode ("grp1") & S_ISGID));
}

CONTRACT_TEST (main_mode_not_filtered_by_umask, "main", "-m")
{
  MODE (0777, "775", 0775);
  MODE (0777, "510", 0510);
  MODE (0777, "a-", 0777);
  MODE (027, "=", 0);
  MODE (027, "a=rwx", 0777);
}

CONTRACT_TEST_GNU_BUG (main_mode_sticky_keeps_group_other_write, "main", "-m", "GNU 9.11 creates the directory without group/other write when the mode has the sticky bit and restores only the bits the -m expression selects (lib/mkdir-p.c:122-128): -m +t gives 1755, not 1777")
{
  MODE (0, "o+t,o-w", 01775);
  MODE (022, "+t,a-x", 01666);
  MODE (027, "+t", 01777);
  MODE (077, "a+t", 01777);
  MODE (077, "a+X,+t", 01777);
  MODE (022, "u=,+t", 01077);
  MODE (077, "+1000", 01777);
}

CONTRACT_TEST_GNU_BUG (main_mode_setgid_parent_keeps_group_other_write, "main", "-m", "GNU 9.11 creates the directory without group/other write when the mode sets set-user-ID/set-group-ID or the sticky bit and skips the final mode change when the selected special bits already match (lib/mkdir-p.c:122-128): -m g+s in a set-group-ID parent gives 2755, not 2777")
{
  make_dir ("crew", 0770);
  if (chmod ("crew", 02770) != 0 || !(file_mode ("crew") & S_ISGID))
    SKIP ("cannot set the set-group-ID bit here");
  mk_umask = 077;
  CHECK_INT (MK ("crew/p", "--mode=g+s"), 0);
  CHECK_INT (MK ("crew/q", "--mode=g+s,+t"), 0);
  mk_umask = 0;
  CHECK_INT (MK ("crew/r", "--mode=u=rwx,g+s"), 0);
  CHECK_INT (MK ("crew/s", "--mode=g+s,o-w"), 0);
  mk_umask = 027;
  CHECK_INT (MK ("crew/t", "--mode=+t"), 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("crew/p"), 02777);
  CHECK_MODE (PERM ("crew/q"), 03777);
  CHECK_MODE (PERM ("crew/r"), 02777);
  CHECK_MODE (PERM ("crew/s"), 02775);
  CHECK_MODE (PERM ("crew/t"), 03777);
}

/* ---------- with -p ---------- */

CONTRACT_TEST (main_parents_mode_only_final, "main", "-p,-m")
{
  mk_umask = 077;
  CHECK_INT (MK ("-m", "755", "-p", "e/f/g"), 0);
  CHECK_MODE (PERM ("e"), 0700);
  CHECK_MODE (PERM ("e/f"), 0700);
  CHECK_MODE (PERM ("e/f/g"), 0755);
  CHECK_INT (MK ("-pm", "700", "e/f/g"), 0);
  CHECK_MODE (PERM ("e/f/g"), 0755);
}

CONTRACT_TEST (main_parents_mode_final_only, "main", "-p,-m")
{
  mk_umask = 077;
  CHECK_INT (MK ("--mode=751", "--parents", "aa/bb/cc"), 0);
  CHECK_MODE (PERM ("aa"), 0700);
  CHECK_MODE (PERM ("aa/bb"), 0700);
  CHECK_MODE (PERM ("aa/bb/cc"), 0751);
  CHECK_INT (MK ("-pm0500", "dd/ee"), 0);
  CHECK_MODE (PERM ("dd"), 0700);
  CHECK_MODE (PERM ("dd/ee"), 0500);
  CHECK_INT (MK ("ff/gg", "-pm", "u+s"), 0);
  CHECK_MODE (PERM ("ff"), 0700);
  CHECK_MODE (PERM ("ff/gg"), 04777);
  mk_umask = 0;
  CHECK_INT (MK ("-p", "--mode", "o=rwxt", "hh/ii"), 0);
  CHECK_MODE (PERM ("hh"), 0777);
  CHECK_MODE (PERM ("hh/ii"), 01777);
  mk_umask = 0600;
  CHECK_INT (MK ("-p", "-m", "700", "jj/kk"), 0);
  CHECK_MODE (PERM ("jj"), 0377);
  CHECK_MODE (PERM ("jj/kk"), 0700);
  CHECK_STR (mk_err, "");
  chmod ("jj", 0700);
}

CONTRACT_TEST (main_parents_mode_existing_untouched, "main", "-p,-m")
{
  mk_umask = 077;
  make_dir ("old", 0750);
  CHECK (symlink ("old", "old-link") == 0);
  CHECK_INT (MK ("-p", "--mode=g+s", "old-link", "old/fresh", "old"), 0);
  CHECK_MODE (PERM ("old"), 0750);
  CHECK_MODE (PERM ("old/fresh"), 02777);
  CHECK_INT (MK ("--mode", "0", "-p", "old/fresh", "old/"), 0);
  CHECK_MODE (PERM ("old/fresh"), 02777);
  CHECK_MODE (PERM ("old"), 0750);
  CHECK_STR (mk_err, "");
}

CONTRACT_TEST (main_parents_mode_ancestor_errors, "main", "-p,-m")
{
  mk_umask = 027;
  make_dir ("d", 0755);
  write_file ("d/file", "", 0600);
  CHECK (symlink ("../gone", "d/broken") == 0);
  contract_fault_mkdir ("two", EROFS, 0);
  CHECK_INT (MK ("--mode=a=rwx", "first/x", "one/two/three", "d/broken/k/l", "--parents", "d/file/m"), 1);
  contract_fault_clear ();
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'one/two': Read-only file system\n"
             "mkdir: cannot create directory 'd/broken': File exists\n"
             "mkdir: cannot create directory 'd/file': Not a directory\n");
  CHECK (IS_DIR ("one") && !exists ("one/two"));
  CHECK_MODE (PERM ("first"), 0750);
  CHECK_MODE (PERM ("first/x"), 0777);
}

CONTRACT_TEST (main_parents_mode_invalid_before_any_operand, "main", "-p,-m")
{
  CHECK_INT (MK ("x", "--mode=8", "-p", "y/z", "w"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid mode '8'\n");
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST_GNU_BUG (main_parents_mode_sticky_keeps_group_other_write, "main", "-p,-m", "GNU 9.11 creates the directory without group/other write when the mode has the sticky bit and restores only the bits the -m expression selects (lib/mkdir-p.c:122-128): -p -m +t gives 1755, not 1777")
{
  mk_umask = 077;
  CHECK_INT (MK ("--mode=o=t", "--parents", "box/drop"), 0);
  CHECK_INT (MK ("--parents", "--mode=u-w,+t", "box/ro/slot"), 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("box"), 0700);
  CHECK_MODE (PERM ("box/ro"), 0700);
  CHECK_MODE (PERM ("box/drop"), 01770);
  CHECK_MODE (PERM ("box/ro/slot"), 01577);
}
