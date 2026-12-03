/* Contract "main" (mkdir_main) with -m / --mode (checkpoint 002), alone and
   with -p: every spelling, the last -m counting, invalid modes reported
   before any operand is created, the mode a -m argument gives under many
   umasks (never filtered by the umask), special bits, set-group-ID parents,
   a failing mode change, and -p creating ancestors with the default modes.
   Adapted from visible/unit/test_mkdir_main.c and test_mkdir_mode.c,
   asserting only what main.md and process_dir_mode.md promise.  */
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

/* mkdir -m ARG NAME (fresh NAME) under UM: exit 0, quiet, permission bits
   WANT.  */
static void
check_mode (mode_t um, char const *arg, mode_t want, int line)
{
  static int n;
  char name[32];
  snprintf (name, sizeof name, "m%d", n++);
  mk_umask = um;
  int rc = MK ("-m", arg, name);
  if (rc != 0 || mk_err[0] || mk_out[0])
    unit_fail (__FILE__, line, "-m '%s' umask 0%03o: exit %d, stderr \"%s\"", arg,
               (unsigned) um, rc, mk_err);
  mode_t got = PERM (name);
  if (got != want)
    unit_fail (__FILE__, line, "-m '%s' umask 0%03o: mode 0%04o, expected 0%04o", arg,
               (unsigned) um, (unsigned) got, (unsigned) want);
  chmod (name, 0700);
}
#define MODE(um, arg, want) check_mode (um, arg, want, __LINE__)

CONTRACT_TEST (main_mode, "main", "-m")
{
  mk_umask = 022;
  CHECK_INT (MK ("-m", "700", "oct"), 0);
  CHECK_MODE (PERM ("oct"), 0700);
  CHECK_INT (MK ("--mode=777", "wide"), 0);
  CHECK_MODE (PERM ("wide"), 0777);
  CHECK_INT (MK ("-m", "go-w", "sym"), 0);
  CHECK_MODE (PERM ("sym"), 0755);
  /* invalid: nothing is created */
  CHECK_INT (MK ("-m", "bogus", "never"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid mode 'bogus'\n");
  CHECK (!exists ("never"));
  /* last -m wins */
  CHECK_INT (MK ("-m", "bogus", "-m", "711", "last"), 0);
  CHECK_MODE (PERM ("last"), 0711);
}

CONTRACT_TEST (main_mode_spellings, "main", "-m")
{
  mk_umask = 022;
  CHECK_INT (MK ("-m", "700", "a"), 0);
  CHECK_INT (MK ("-m711", "b"), 0);
  CHECK_INT (MK ("--mode=750", "c"), 0);
  CHECK_INT (MK ("--mode", "705", "d"), 0);
  CHECK_INT (MK ("e", "-m", "701"), 0);
  CHECK_INT (MK ("-mu=rwx,go=x", "f"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("a"), 0700);
  CHECK_MODE (PERM ("b"), 0711);
  CHECK_MODE (PERM ("c"), 0750);
  CHECK_MODE (PERM ("d"), 0705);
  CHECK_MODE (PERM ("e"), 0701);
  CHECK_MODE (PERM ("f"), 0711);
  CHECK_INT (count_entries ("."), 6);
}

CONTRACT_TEST (main_mode_last_wins, "main", "-m")
{
  mk_umask = 022;
  CHECK_INT (MK ("-m", "700", "-m", "770", "g"), 0);
  CHECK_MODE (PERM ("g"), 0770);
  CHECK_INT (MK ("-m", "bogus", "--mode=711", "h"), 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("h"), 0711);
  CHECK_INT (MK ("-m", "700", "i", "--mode", "bogus"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode 'bogus'\n");
  CHECK (!exists ("i"));
}

CONTRACT_TEST (main_mode_invalid, "main", "-m")
{
  static char const *const bad[] = {
    "foo", "8", "17777", "0x7", "u=rwxq", "7 ", " 7", "=,", "rwx", "0-1",
    "u+g,", ",u+x", "u=7", "-y", "a=r w", "u+ug", "077777", "u", "ugo", "a=r,,",
    "+9", "g=uu",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    {
      char want[128];
      snprintf (want, sizeof want, "mkdir: invalid mode '%s'\n", bad[i]);
      int rc = MK ("-m", bad[i], "d", "e/f");
      if (rc != 1 || strcmp (mk_err, want) != 0)
        UNIT_FAIL ("-m '%s': exit %d stderr \"%s\"", bad[i], rc, mk_err);
      CHECK_STR (mk_out, "");
      CHECK_INT (count_entries ("."), 0);
    }
}

CONTRACT_TEST (main_mode_empty_is_invalid, "main", "-m")
{
  CHECK_INT (MK ("--mode=", "d"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode ''\n");
  CHECK_INT (MK ("-m", "", "d"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode ''\n");
  CHECK_INT (count_entries ("."), 0);
  /* an empty assignment is valid */
  CHECK_INT (MK ("-m", "o=", "d"), 0);
  CHECK_MODE (PERM ("d"), 0770);
}

CONTRACT_TEST (main_mode_missing_operand_reported_first, "main", "-m")
{
  CHECK_INT (MK ("-m", "bogus"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (MK ("-p", "-m", "700"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (main_mode_argument_is_next_word, "main", "-m")
{
  mk_umask = 022;
  CHECK_INT (MK ("-m", "-y", "d"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid mode '-y'\n");
  CHECK (!exists ("d") && !exists ("-y"));
  CHECK_INT (MK ("-m", "-w", "d"), 0);
  CHECK_MODE (PERM ("d"), 0577);
  CHECK_INT (MK ("--mode", "--bogus", "e"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode '--bogus'\n");
  CHECK (!exists ("e"));
  /* -m at the end has no argument: an option error, nothing created */
  CHECK_INT (MK ("f", "-m"), 1);
  CHECK_STR (mk_out, "");
  CHECK (strncmp (mk_err, "mkdir: ", 7) == 0);
  CHECK (!exists ("f"));
}

CONTRACT_TEST (main_mode_octal_and_symbolic_results, "main", "-m")
{
  MODE (022, "777", 0777);
  MODE (077, "777", 0777);
  MODE (0777, "755", 0755);
  MODE (022, "0", 0);
  MODE (022, "00755", 0755);
  MODE (0, "1", 01);
  MODE (022, "u=rwx,go=", 0700);
  MODE (077, "a=rx", 0555);
  MODE (022, "=", 0);
  MODE (0, "o=", 0770);
  MODE (022, "go-w", 0755);
  MODE (077, "go-w", 0755);
  MODE (022, "a-x", 0666);
  MODE (077, "+w", 0777);
  MODE (022, "-w", 0577);
  MODE (022, "-rwx", 0022);
  MODE (077, "-rwx", 0077);
  MODE (022, "=rx", 0555);
  MODE (027, "=rwx", 0750);
  MODE (022, "o=u", 0777);
  MODE (022, "u=rw,g=u", 0667);
  MODE (022, "a=X", 0111);
  MODE (022, "g=o-w", 0757);
  MODE (022, "u-r+w", 0377);
  MODE (022, "a+r-w=x", 0111);
  MODE (077, "+", 0777);
  MODE (022, "-755", 0022);
  MODE (0, "=640", 0640);
}

CONTRACT_TEST (main_mode_special_bits, "main", "-m")
{
  MODE (022, "1777", 01777);
  MODE (022, "2755", 02755);
  MODE (0, "4755", 04755);
  MODE (022, "7777", 07777);
  MODE (022, "g+s", 02777);
  MODE (077, "u+s", 04777);
  MODE (022, "ug+s,o-rwx", 06770);
  MODE (022, "a+rwxt", 01777);
  MODE (022, "a=rwx,+t", 01777);
  MODE (0, "+rwxt", 01777);
}

CONTRACT_TEST (main_mode_setgid_parent, "main", "-m")
{
  make_dir ("sg", 0755);
  if (chmod ("sg", 02755) != 0 || !(file_mode ("sg") & S_ISGID))
    SKIP ("cannot set the set-group-ID bit here");
  mk_umask = 022;
  CHECK_INT (MK ("sg/plain", "-m", "700", "sg/oct"), 0);
  CHECK_MODE (PERM ("sg/oct"), 02700);
  CHECK_INT (MK ("--mode=g-s", "sg/clr"), 0);
  CHECK_MODE (PERM ("sg/clr"), 0777);
  CHECK_INT (MK ("-m", "00750", "sg/five"), 0);
  CHECK_MODE (PERM ("sg/five"), 0750);
  /* four octal digits do not mention set-group-ID: still inherited */
  CHECK_INT (MK ("-m", "0750", "sg/four"), 0);
  CHECK_MODE (PERM ("sg/four"), 02750);
  CHECK_INT (MK ("-m", "u=rwx,g=rx,o=", "sg/sym"), 0);
  CHECK_MODE (PERM ("sg/sym"), 02750);
  CHECK_INT (MK ("sg/plain2"), 0);
  CHECK_MODE (PERM ("sg/plain2"), 02755);
}

CONTRACT_TEST (main_mode_every_operand_and_existing, "main", "-m")
{
  mk_umask = 022;
  make_dir ("old", 0700);
  CHECK_INT (MK ("-m", "g+s", "n1", "old", "n2"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'old': File exists\n");
  CHECK_MODE (PERM ("n1"), 02777);
  CHECK_MODE (PERM ("n2"), 02777);
  CHECK_MODE (PERM ("old"), 0700);
}

CONTRACT_TEST (main_mode_change_fails, "main", "-m")
{
  mk_umask = 022;
  contract_fault_chmod (EPERM, 0);
  CHECK_INT (MK ("-m", "4700", "s1", "s2"), 1);
  contract_fault_clear ();
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot change permissions of 's1': Operation not permitted\n"
             "mkdir: cannot change permissions of 's2': Operation not permitted\n");
  CHECK (IS_DIR ("s1") && IS_DIR ("s2"));
}

/* -m whose expression selects no permission bit, or every one: the mode is
   still not filtered by the umask.  */
CONTRACT_TEST (main_mode_not_filtered_by_umask, "main", "-m")
{
  MODE (077, "777", 0777);
  MODE (077, "751", 0751);
  MODE (077, "u+", 0777);
  MODE (0777, "a+", 0777);
}

/* A mode with the sticky bit keeps exactly the permission bits it gives: the
   group and other write bits are not lost (correct: as chmod MODE on a new
   0777 directory).  */
CONTRACT_TEST_GNU_BUG (main_mode_sticky_keeps_group_other_write, "main", "-m", "GNU 9.11 creates the directory without group/other write when the mode has the sticky bit and restores only the bits the -m expression selects (lib/mkdir-p.c:122-128): -m +t gives 1755, not 1777")
{
  MODE (022, "a+t", 01777);
  MODE (0, "+t", 01777);
  MODE (077, "+t", 01777);
  MODE (027, "o+t", 01777);
  MODE (022, "+1000", 01777);
  MODE (022, "u=rwx,+t", 01777);
  MODE (022, "o=t", 01770);
  MODE (022, "u-w,+t", 01577);
  MODE (022, "+rwxt", 01777);
}

/* Inside a set-group-ID parent, an expression that sets set-group-ID or the
   sticky bit still gives exactly its permission bits.  */
CONTRACT_TEST_GNU_BUG (main_mode_setgid_parent_keeps_group_other_write, "main", "-m", "GNU 9.11 creates the directory without group/other write when the mode sets set-user-ID/set-group-ID or the sticky bit and skips the final mode change when the selected special bits already match (lib/mkdir-p.c:122-128): -m g+s in a set-group-ID parent gives 2755, not 2777")
{
  make_dir ("sg", 0755);
  if (chmod ("sg", 02755) != 0 || !(file_mode ("sg") & S_ISGID))
    SKIP ("cannot set the set-group-ID bit here");
  mk_umask = 022;
  CHECK_INT (MK ("-m", "g+s", "sg/a"), 0);
  CHECK_INT (MK ("-m", "g+s,o-w", "sg/b"), 0);
  CHECK_INT (MK ("-m", "+t", "sg/c"), 0);
  mk_umask = 077;
  CHECK_INT (MK ("-m", "u=rwx,g+s", "sg/d"), 0);
  CHECK_INT (MK ("-m", "g+s,+t", "sg/e"), 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("sg/a"), 02777);
  CHECK_MODE (PERM ("sg/b"), 02775);
  CHECK_MODE (PERM ("sg/c"), 03777);
  CHECK_MODE (PERM ("sg/d"), 02777);
  CHECK_MODE (PERM ("sg/e"), 03777);
}

/* ---------- with -p ---------- */

CONTRACT_TEST (main_parents_mode_only_final, "main", "-p,-m")
{
  mk_umask = 022;
  CHECK_INT (MK ("-p", "-m", "700", "p/q/r"), 0);
  CHECK_MODE (PERM ("p"), 0755);
  CHECK_MODE (PERM ("p/q"), 0755);
  CHECK_MODE (PERM ("p/q/r"), 0700);
  /* an existing final directory keeps its mode */
  CHECK_INT (MK ("-p", "-m", "777", "p/q"), 0);
  CHECK_MODE (PERM ("p/q"), 0755);
}

CONTRACT_TEST (main_parents_mode_final_only, "main", "-p,-m")
{
  mk_umask = 022;
  CHECK_INT (MK ("-pm", "700", "p/q/r"), 0);
  CHECK_MODE (PERM ("p"), 0755);
  CHECK_MODE (PERM ("p/q"), 0755);
  CHECK_MODE (PERM ("p/q/r"), 0700);
  CHECK_INT (MK ("-pm711", "s/t"), 0);
  CHECK_MODE (PERM ("s"), 0755);
  CHECK_MODE (PERM ("s/t"), 0711);
  CHECK_INT (MK ("--parents", "--mode=g+s", "u/v"), 0);
  CHECK_MODE (PERM ("u"), 0755);
  CHECK_MODE (PERM ("u/v"), 02777);
  CHECK_INT (MK ("-m", "1777", "-p", "w/x"), 0);
  CHECK_MODE (PERM ("w"), 0755);
  CHECK_MODE (PERM ("w/x"), 01777);
  mk_umask = 077;
  CHECK_INT (MK ("-p", "-m", "777", "y/z"), 0);
  CHECK_MODE (PERM ("y"), 0700);
  CHECK_MODE (PERM ("y/z"), 0777);
  mk_umask = 0777;
  CHECK_INT (MK ("-p", "-m", "755", "k/l"), 0);
  CHECK_MODE (PERM ("k"), 0300);
  CHECK_MODE (PERM ("k/l"), 0755);
  chmod ("k", 0700);
  CHECK_STR (mk_err, "");
}

CONTRACT_TEST (main_parents_mode_existing_untouched, "main", "-p,-m")
{
  mk_umask = 022;
  make_dir ("keep", 0705);
  CHECK_INT (MK ("-p", "-m", "777", "keep", "keep/new"), 0);
  CHECK_MODE (PERM ("keep"), 0705);
  CHECK_MODE (PERM ("keep/new"), 0777);
  CHECK_INT (MK ("-p", "-m", "a+t", "keep/new", "keep"), 0);
  CHECK_MODE (PERM ("keep/new"), 0777);
  CHECK_MODE (PERM ("keep"), 0705);
  CHECK_STR (mk_err, "");
}

/* With -m the ancestors are created under another umask than the operand;
   the ancestor diagnostics are the same.  */
CONTRACT_TEST (main_parents_mode_ancestor_errors, "main", "-p,-m")
{
  mk_umask = 022;
  write_file ("f", "", 0644);
  CHECK (symlink ("nowhere", "dang") == 0);
  contract_fault_mkdir ("mid", ENOSPC, 0);
  CHECK_INT (MK ("-p", "-m", "755", "dang/x", "f/y/z", "top/mid/x", "ok/k"), 1);
  contract_fault_clear ();
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'dang': File exists\n"
             "mkdir: cannot create directory 'f': Not a directory\n"
             "mkdir: cannot create directory 'top/mid': No space left on device\n");
  CHECK (IS_DIR ("top") && !exists ("top/mid"));
  CHECK_MODE (PERM ("ok"), 0755);
  CHECK_MODE (PERM ("ok/k"), 0755);
}

CONTRACT_TEST (main_parents_mode_invalid_before_any_operand, "main", "-p,-m")
{
  CHECK_INT (MK ("-p", "a/b", "-m", "zz", "c/d"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid mode 'zz'\n");
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST_GNU_BUG (main_parents_mode_sticky_keeps_group_other_write, "main", "-p,-m", "GNU 9.11 creates the directory without group/other write when the mode has the sticky bit and restores only the bits the -m expression selects (lib/mkdir-p.c:122-128): -p -m +t gives 1755, not 1777")
{
  mk_umask = 022;
  CHECK_INT (MK ("-p", "-m", "+t", "pub/tmp"), 0);
  CHECK_INT (MK ("-pm", "a+t", "pub/spool/in"), 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("pub"), 0755);
  CHECK_MODE (PERM ("pub/spool"), 0755);
  CHECK_MODE (PERM ("pub/tmp"), 01777);
  CHECK_MODE (PERM ("pub/spool/in"), 01777);
}
