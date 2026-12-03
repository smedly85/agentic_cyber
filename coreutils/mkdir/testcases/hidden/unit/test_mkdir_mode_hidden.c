/* Hidden dual of visible/unit/test_mkdir_mode.c: mode computation in
   mkdir_main (-m in every form, the umask, umask_ancestor/umask_self for -p)
   with different modes, umasks and names.  */
#define main mkdir_main
#include "mkdir.c"
#undef main
#include "unit.h"
#include "test_main_util.h"

SIGNATURE (mkdir_main, int, int, char **);

/* mkdir -m MODE <fresh name> with umask UM; check the exit status and mode.  */
static void
check_mode (mode_t um, char const *mode, mode_t want, int line)
{
  static int n;
  char name[32];
  snprintf (name, sizeof name, "dir.%02d", n++);
  mk_umask = um;
  int rc = MK ("-m", mode, name);
  if (rc != 0)
    UNIT_FAIL ("line %d: -m '%s' umask %03o: exit %d: %s", line, mode,
               (unsigned) um, rc, mk_err);
  mode_t got = PERM (name);
  if (got != want)
    UNIT_FAIL ("line %d: -m '%s' umask %03o: mode %04o, expected %04o", line,
               mode, (unsigned) um, (unsigned) got, (unsigned) want);
}
#define MODE(um, m, want) check_mode (um, m, want, __LINE__)

TEST (mode_default_is_a_rwx_minus_umask)
{
  static mode_t const um[] = { 01, 07, 033, 026, 0711, 0177, 066, 0505, 0570, 0 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      char name[16];
      snprintf (name, sizeof name, "plain%zu", i);
      mk_umask = um[i];
      CHECK_INT (MK (name), 0);
      if (um[i] & 0300)
        chmod (name, 0700);
      else
        CHECK_INT (PERM (name), 0777 & ~um[i]);
    }
  mk_umask = 0777;
  CHECK_INT (MK ("zero.d"), 0);
  CHECK_INT (PERM ("zero.d"), 0);
}

TEST (mode_octal_ignores_umask)
{
  MODE (027, "751", 0751);
  MODE (0777, "700", 0700);
  MODE (077, "775", 0775);
  MODE (022, "00", 0);
  MODE (0, "7", 07);
  MODE (022, "60", 060);
  MODE (027, "0750", 0750);
  MODE (077, "640", 0640);
  MODE (0777, "0777", 0777);
  MODE (022, "000711", 0711);
}

TEST (mode_octal_special_bits)
{
  MODE (027, "1755", 01755);
  MODE (0, "2775", 02775);
  MODE (077, "4700", 04700);
  MODE (022, "6755", 06755);
  MODE (0, "3777", 03777);
  MODE (022, "2000", 02000);
  MODE (0777, "5711", 05711);
}

TEST (mode_symbolic_set)
{
  MODE (022, "u=rwx,g=rx,o=x", 0751);
  MODE (077, "a=rwx", 0777);
  MODE (022, "a=wx", 0333);
  MODE (077, "=", 0);
  MODE (022, "u=r,g=w,o=x", 0421);
  MODE (022, "ug=rx,o=rwx", 0557);
  MODE (027, "ugo=", 0);
  MODE (0, "g=", 0707);
}

TEST (mode_symbolic_starts_from_a_rwx)
{
  MODE (027, "o-rwx", 0770);
  MODE (022, "g-wx", 0747);
  MODE (077, "o-w", 0775);
  MODE (022, "g-x", 0767);
  MODE (022, "a-w", 0555);
  MODE (0777, "u-w", 0577);
  MODE (022, "u-rx", 0277);
}

TEST (mode_symbolic_without_who_uses_umask)
{
  MODE (027, "-r", 0337);
  MODE (077, "-x", 0677);
  MODE (002, "-w", 0557);
  MODE (022, "-rw", 0133);
  MODE (0, "-rwx", 0);
  MODE (007, "-wx", 0447);
  MODE (077, "=x", 0100);
  MODE (022, "=rw", 0644);
  MODE (077, "o-w,+w", 0775);
}

TEST (mode_symbolic_copy_and_X)
{
  MODE (022, "u=rx,g=u", 0557);
  MODE (022, "u=w,o=u", 0272);
  MODE (022, "u=x,go=u", 0111);
  MODE (022, "go=X", 0711);
  MODE (022, "u=rw,g=x,o=g", 0611);
  MODE (022, "o=u-r", 0773);
}

TEST (mode_symbolic_special_bits)
{
  MODE (0, "g+s", 02777);
  MODE (027, "u+s", 04777);
  MODE (077, "ug+s", 06777);
  MODE (022, "g+s,o-rwx", 02770);
  MODE (022, "u+s,+t", 05777);
  MODE (022, "a=rwxt", 01777);
  MODE (077, "+t,a+w", 01777);
  MODE (022, "a=rwx,o+t", 01777);
  MODE (022, "o+t,a=rwx", 0777);   /* a= clears the earlier sticky bit */
}

/* Observed 9.11 behaviour of a sticky-only mode (see the XFAIL below):
   always 1755, whatever the umask.  */
TEST_GNU_PIN (mode_sticky_only_current_output, "mode_sticky_only_is_a_rwx_plus_t")
{
  MODE (0777, "+t", 01755);
  MODE (002, "a+t", 01755);
  MODE (077, "o+t", 01755);
  MODE (0, "o+t", 01755);
  MODE (0777, "a+t", 01755);
  MODE (007, "+t", 01755);
  MODE (022, "ugo+t", 01755);
  MODE (027, "+t,o+t", 01755);
}

/* -m o+t / a+t must give 1777 (a=rwx plus the sticky bit); 9.11 gives 1755
   (same bug as the visible test).  */
TEST_XFAIL (mode_sticky_only_is_a_rwx_plus_t,
            "lib/mkdir-p.c:128 clears S_IWGRP|S_IWOTH for the initial mkdir, but "
            "lib/dirchownmod.c:121 only chmods when bits in mode_bits differ, so "
            "-m a+t / -m +t yields 1755 instead of 1777")
{
  MODE (027, "o+t", 01777);
  MODE (0777, "a+t", 01777);
}

TEST (mode_multiple_clauses_and_ops)
{
  MODE (022, "u=rx,g=r,o=", 0540);
  MODE (022, "a-r,u+r", 0733);
  MODE (022, "a=,g+rwx,o+x", 0071);
  MODE (022, "o-x+w", 0776);
  MODE (022, "u-rwx+x", 0177);
  MODE (022, "a-x+r=w", 0222);
  MODE (022, "g+", 0777);
  MODE (022, "o-", 0777);
  MODE (022, "u+,g-", 0777);
  MODE (022, "g=o+", 0777);
}

TEST (mode_last_m_option_wins)
{
  mk_umask = 077;
  CHECK_INT (MK ("-m", "nope", "--mode=750", "first"), 0);
  CHECK_INT (PERM ("first"), 0750);
  CHECK_INT (MK ("--mode=750", "-m", "nope", "second"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode 'nope'\n");
  CHECK (!exists ("second"));
}

TEST (mode_applies_to_every_operand)
{
  mk_umask = 077;
  CHECK_INT (MK ("-m", "750", "x", "y", "z", "w"), 0);
  CHECK_INT (PERM ("x"), 0750);
  CHECK_INT (PERM ("y"), 0750);
  CHECK_INT (PERM ("z"), 0750);
  CHECK_INT (PERM ("w"), 0750);
  CHECK_INT (MK ("-m", "ug+s,o=", "d", "e"), 0);
  CHECK_INT (PERM ("d"), 06770);
  CHECK_INT (PERM ("e"), 06770);
}

TEST (mode_does_not_change_existing)
{
  make_dir ("k", 0750);
  mk_umask = 077;
  CHECK_INT (MK ("-p", "-m", "700", "k"), 0);
  CHECK_INT (PERM ("k"), 0750);
  CHECK_INT (MK ("-m", "1777", "k"), 1);
  CHECK_INT (PERM ("k"), 0750);
}

/* ---------- -p: ancestors ---------- */

TEST (parents_ancestors_use_umask_without_user_wx)
{
  mk_umask = 027;
  CHECK_INT (MK ("-p", "a/b/c/d"), 0);
  CHECK_INT (PERM ("a"), 0750);
  CHECK_INT (PERM ("a/b"), 0750);
  CHECK_INT (PERM ("a/b/c"), 0750);
  CHECK_INT (PERM ("a/b/c/d"), 0750);
  mk_umask = 0100;
  CHECK_INT (MK ("-p", "w/v/u"), 0);
  CHECK_INT (PERM ("w"), 0777);
  CHECK_INT (PERM ("w/v"), 0777);
  CHECK_INT (PERM ("w/v/u"), 0677);
  mk_umask = 0322;
  CHECK_INT (MK ("-p", "x1/x2"), 0);
  CHECK_INT (PERM ("x1"), 0755);
  CHECK_INT (PERM ("x1/x2"), 0455);
  mk_umask = 007;
  CHECK_INT (MK ("-p", "q1/q2"), 0);
  CHECK_INT (PERM ("q1"), 0770);
  CHECK_INT (PERM ("q1/q2"), 0770);
  mk_umask = 002;
  CHECK_INT (MK ("-p", "z1/z2/z3"), 0);
  CHECK_INT (PERM ("z1"), 0775);
  CHECK_INT (PERM ("z1/z2"), 0775);
  CHECK_INT (PERM ("z1/z2/z3"), 0775);
}

TEST (parents_unreadable_ancestors)
{
  if (geteuid () == 0)
    SKIP ("root ignores the missing read permission");
  mk_umask = 0420;
  CHECK_INT (MK ("-pv", "k/l/m/n"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'k'\n"
             "mkdir: created directory 'k/l'\n"
             "mkdir: created directory 'k/l/m'\n"
             "mkdir: created directory 'k/l/m/n'\n");
  CHECK_STR (mk_err, "");
  CHECK_INT (PERM ("k"), 0357);
  CHECK_INT (PERM ("k/l"), 0357);
  CHECK_INT (PERM ("k/l/m"), 0357);
  CHECK_INT (PERM ("k/l/m/n"), 0357);
  chmod ("k", 0700);
  chmod ("k/l", 0700);
  chmod ("k/l/m", 0700);
  chmod ("k/l/m/n", 0700);
  CHECK_INT (MK ("-p", "-m", "705", "r/s/t"), 0);
  CHECK_INT (PERM ("r"), 0357);
  CHECK_INT (PERM ("r/s"), 0357);
  CHECK_INT (PERM ("r/s/t"), 0705);
  chmod ("r", 0700);
  chmod ("r/s", 0700);
}

TEST (parents_mode_only_for_final_directory)
{
  mk_umask = 027;
  CHECK_INT (MK ("-pm", "711", "p/q/r"), 0);
  CHECK_INT (PERM ("p"), 0750);
  CHECK_INT (PERM ("p/q"), 0750);
  CHECK_INT (PERM ("p/q/r"), 0711);
  CHECK_INT (MK ("--parents", "--mode=700", "L1/L2"), 0);
  CHECK_INT (PERM ("L1"), 0750);
  CHECK_INT (PERM ("L1/L2"), 0700);
  CHECK_INT (MK ("-p", "-m", "u+s", "s1/s2"), 0);
  CHECK_INT (PERM ("s1"), 0750);
  CHECK_INT (PERM ("s1/s2"), 04777);
  CHECK_INT (MK ("-p", "-m", "1770", "t1/t2"), 0);
  CHECK_INT (PERM ("t1"), 0750);
  CHECK_INT (PERM ("t1/t2"), 01770);
  mk_umask = 0;
  CHECK_INT (MK ("-p", "-m", "700", "u1/u2"), 0);
  CHECK_INT (PERM ("u1"), 0777);
  CHECK_INT (PERM ("u1/u2"), 0700);
  mk_umask = 027;
  CHECK_INT (MK ("-p", "-m", "555", "v1/v2"), 0);
  CHECK_INT (PERM ("v1"), 0750);
  CHECK_INT (PERM ("v1/v2"), 0555);
}

TEST (parents_with_trailing_slashes_and_dots)
{
  mk_umask = 027;
  CHECK_INT (MK ("-pv", "x///y/./z//", "x/y/../w"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'x'\n"
             "mkdir: created directory 'x///y'\n"
             "mkdir: created directory 'x///y/./z//'\n"
             "mkdir: created directory 'x/y/../w'\n");
  CHECK (IS_DIR ("x/y/z") && IS_DIR ("x/w"));
}

/* ---------- setgid parents ---------- */

TEST (setgid_parent_bit_inherited)
{
  make_dir ("sgd", 0750);
  if (chmod ("sgd", 02750) != 0 || !(file_mode ("sgd") & S_ISGID))
    SKIP ("cannot set the setgid bit here");
  mk_umask = 027;
  CHECK_INT (MK ("sgd/a"), 0);
  CHECK_INT (PERM ("sgd/a"), 02750);
  CHECK_INT (MK ("-p", "sgd/b/c/d"), 0);
  CHECK_INT (PERM ("sgd/b"), 02750);
  CHECK_INT (PERM ("sgd/b/c"), 02750);
  CHECK_INT (PERM ("sgd/b/c/d"), 02750);
  CHECK_INT (MK ("-m", "711", "sgd/d"), 0);
  CHECK_INT (PERM ("sgd/d"), 02711);
  CHECK_INT (MK ("-m", "g-s", "sgd/e"), 0);
  CHECK_INT (PERM ("sgd/e"), 0777);
  CHECK_INT (MK ("-m", "u=rwx,g=x,o=", "sgd/f"), 0);
  CHECK_INT (PERM ("sgd/f"), 02710);
}

/* ---------- the umask main leaves behind ---------- */

TEST (umask_during_run)
{
  mk_umask = 0777;
  CHECK_INT (MK ("-m", "701", "a"), 0);
  CHECK_INT (PERM ("a"), 0701);
  mk_umask = 0757;
  CHECK_INT (MK ("-p", "b/c"), 0);
  CHECK_INT (PERM ("b"), 0320);
  chmod ("b", 0700);
  CHECK_INT (PERM ("b/c"), 0020);
}
