/* mkdir.c: mode computation in mkdir_main (-m with every mode form, the
   umask, umask_ancestor/umask_self for -p) and the resulting modes of the
   directories and their ancestors.  */
#define main mkdir_main
#include "mkdir.c"
#undef main
#include "unit.h"
#include "test_main_util.h"

SIGNATURE (mkdir_main, int, int, char **);

/* mkdir -m MODE d with umask UMASK; check the exit status and mode.  */
static void
check_mode (mode_t um, char const *mode, mode_t want, int line)
{
  static int n;
  char name[32];
  snprintf (name, sizeof name, "m%d", n++);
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
  static mode_t const um[] = { 0, 02, 022, 027, 077, 0222, 0777, 0700, 0005 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      char name[16];
      snprintf (name, sizeof name, "d%zu", i);
      mk_umask = um[i];
      CHECK_INT (MK (name), 0);
      if (um[i] & 0300)
        chmod (name, 0700);   /* make it inspectable */
      else
        CHECK_INT (PERM (name), 0777 & ~um[i]);
    }
  /* umask 0777: the directory is created with mode 0 */
  mk_umask = 0777;
  CHECK_INT (MK ("z"), 0);
  CHECK_INT (PERM ("z"), 0);
}

TEST (mode_octal_ignores_umask)
{
  MODE (022, "777", 0777);
  MODE (077, "777", 0777);
  MODE (0777, "755", 0755);
  MODE (022, "0", 0);
  MODE (022, "000", 0);
  MODE (022, "1", 01);
  MODE (022, "70", 070);
  MODE (022, "0700", 0700);
  MODE (0, "711", 0711);
  MODE (022, "00755", 0755);
}

TEST (mode_octal_special_bits)
{
  MODE (022, "1777", 01777);
  MODE (022, "2755", 02755);
  MODE (0, "4755", 04755);
  MODE (022, "7777", 07777);
  MODE (077, "3700", 03700);
  MODE (022, "1000", 01000);
}

TEST (mode_symbolic_set)
{
  MODE (022, "u=rwx,go=", 0700);
  MODE (022, "a=rwx", 0777);
  MODE (077, "a=rx", 0555);
  MODE (022, "=", 0);
  MODE (022, "u=rw,g=r,o=", 0640);
  MODE (022, "ug=rwx,o=x", 0771);
  MODE (022, "a=", 0);
  MODE (0, "o=", 0770);
}

TEST (mode_symbolic_starts_from_a_rwx)
{
  /* the base is a=rwx, not a=rwx - umask */
  MODE (022, "a=rwx,o-w", 0775);
  MODE (022, "go-w", 0755);
  MODE (077, "go-w", 0755);
  MODE (022, "u-x", 0677);
  MODE (022, "a-x", 0666);
}

TEST (mode_symbolic_without_who_uses_umask)
{
  /* "+w"/"-w" without who: only bits not in the umask are affected */
  MODE (077, "+w", 0777);
  MODE (022, "-w", 0577);
  MODE (027, "o+w", 0777);
  MODE (022, "-rwx", 0022);
  MODE (077, "-rwx", 0077);
  MODE (0, "-w", 0555);
  MODE (022, "=rx", 0555);
  MODE (027, "=rwx", 0750);
}

TEST (mode_symbolic_copy_and_X)
{
  MODE (022, "o=u", 0777);
  MODE (022, "u=rw,g=u", 0667);
  MODE (022, "u=r,go=u", 0444);
  MODE (022, "a=X", 0111);
  MODE (022, "u=rwx,g=,o=g", 0700);
  MODE (022, "g=o-w", 0757);
}

TEST (mode_symbolic_special_bits)
{
  /* set-ID bits: the special bit is set and the other bits stay at a=rwx */
  MODE (022, "g+s", 02777);
  MODE (022, "u+s", 04777);
  MODE (077, "u+s", 04777);
  MODE (022, "ug+s,o-rwx", 06770);
  MODE (022, "g+s,+t", 03777);
  /* sticky together with any permission bit: correct */
  MODE (022, "a+rwxt", 01777);
  MODE (022, "a=rwx,+t", 01777);
  MODE (022, "a+t,o+w", 01777);
}

/* Observed 9.11 behaviour of a sticky-only mode (see the XFAIL below): the
   directory is first made with g-w,o-w (lib/mkdir-p.c:128) and only the
   sticky bit is fixed afterwards; umask_self is 0 (umask & ~01777), so the
   result is 1755 whatever the umask, never a=rwx +t.  */
TEST_GNU_PIN (mode_sticky_only_current_output, "mode_sticky_only_is_a_rwx_plus_t")
{
  MODE (022, "a+t", 01755);
  MODE (022, "o+t", 01755);
  MODE (022, "+t", 01755);
  MODE (0, "+t", 01755);
  MODE (0, "a+t", 01755);
  MODE (077, "+t", 01755);
  MODE (027, "a+t", 01755);
}

/* -m uses a=rwx as the point of departure ("set file mode (as in chmod),
   not a=rwx - umask"), so -m a+t must give 1777 like -m 1777, -m a+rwxt or
   chmod a+t on a 0777 directory.  make_dir_parents creates the directory
   without group/other write when special bits are involved, then
   dirchownmod only rewrites the bits in mode_bits (just S_ISVTX here), so the
   temporarily removed write bits are never restored.  */
TEST_XFAIL (mode_sticky_only_is_a_rwx_plus_t,
            "lib/mkdir-p.c:128 clears S_IWGRP|S_IWOTH for the initial mkdir, but "
            "lib/dirchownmod.c:121 only chmods when bits in mode_bits differ, so "
            "-m a+t / -m +t yields 1755 instead of 1777")
{
  MODE (022, "a+t", 01777);
  MODE (0, "+t", 01777);
}

TEST (mode_multiple_clauses_and_ops)
{
  MODE (022, "u=rwx,g=rx,o=", 0750);
  MODE (022, "a-w,u+w", 0755);
  MODE (022, "a=,u+rwx,g+rx", 0750);
  MODE (022, "u-r+w", 0377);
  MODE (022, "a+r-w=x", 0111);
  MODE (022, "+", 0777);
  MODE (022, "a+", 0777);
  MODE (022, "-", 0777);
  MODE (022, "u=g+", 0777);
}

TEST (mode_last_m_option_wins)
{
  mk_umask = 022;
  CHECK_INT (MK ("-m", "bogus", "-m", "700", "a"), 0);
  CHECK_INT (PERM ("a"), 0700);
  CHECK_INT (MK ("-m", "700", "-m", "bogus", "b"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode 'bogus'\n");
  CHECK (!exists ("b"));
}

TEST (mode_applies_to_every_operand)
{
  mk_umask = 022;
  CHECK_INT (MK ("-m", "711", "a", "b", "c"), 0);
  CHECK_INT (PERM ("a"), 0711);
  CHECK_INT (PERM ("b"), 0711);
  CHECK_INT (PERM ("c"), 0711);
  CHECK_INT (MK ("-m", "g+s", "d", "e"), 0);
  CHECK_INT (PERM ("d"), 02777);
  CHECK_INT (PERM ("e"), 02777);
}

TEST (mode_does_not_change_existing)
{
  make_dir ("d", 0700);
  mk_umask = 022;
  CHECK_INT (MK ("-p", "-m", "777", "d"), 0);
  CHECK_INT (PERM ("d"), 0700);
  CHECK_INT (MK ("-m", "777", "d"), 1);
  CHECK_INT (PERM ("d"), 0700);
}

/* ---------- -p: ancestors ---------- */

TEST (parents_ancestors_use_umask_without_user_wx)
{
  mk_umask = 022;
  CHECK_INT (MK ("-p", "a/b/c"), 0);
  CHECK_INT (PERM ("a"), 0755);
  CHECK_INT (PERM ("a/b"), 0755);
  CHECK_INT (PERM ("a/b/c"), 0755);
  /* the umask's u+w/u+x bits are ignored for ancestors (they must be
     usable), but kept for the final directory */
  mk_umask = 0200;
  CHECK_INT (MK ("-p", "w/v/u"), 0);
  CHECK_INT (PERM ("w"), 0777);
  CHECK_INT (PERM ("w/v"), 0777);
  CHECK_INT (PERM ("w/v/u"), 0577);
  mk_umask = 0300;
  CHECK_INT (MK ("-p", "x1/x2"), 0);
  CHECK_INT (PERM ("x1"), 0777);
  CHECK_INT (PERM ("x1/x2"), 0477);
  mk_umask = 077;
  CHECK_INT (MK ("-p", "q1/q2"), 0);
  CHECK_INT (PERM ("q1"), 0700);
  CHECK_INT (PERM ("q1/q2"), 0700);
  mk_umask = 0;
  CHECK_INT (MK ("-p", "z1/z2"), 0);
  CHECK_INT (PERM ("z1"), 0777);
  CHECK_INT (PERM ("z1/z2"), 0777);
}

TEST (parents_unreadable_ancestors)
{
  if (geteuid () == 0)
    SKIP ("root ignores the missing read permission");
  /* umask 0400: ancestors are made without u+r (make_ancestor returns 1);
     mkdir still descends through them */
  mk_umask = 0400;
  CHECK_INT (MK ("-pv", "x/y/z"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'x'\n"
             "mkdir: created directory 'x/y'\n"
             "mkdir: created directory 'x/y/z'\n");
  CHECK_STR (mk_err, "");
  CHECK_INT (PERM ("x"), 0377);
  CHECK_INT (PERM ("x/y"), 0377);
  CHECK_INT (PERM ("x/y/z"), 0377);
  chmod ("x", 0700);
  chmod ("x/y", 0700);
  chmod ("x/y/z", 0700);
  /* with a mode as well */
  CHECK_INT (MK ("-p", "-m", "750", "r/s"), 0);
  CHECK_INT (PERM ("r"), 0377);
  CHECK_INT (PERM ("r/s"), 0750);
  chmod ("r", 0700);
}

TEST (parents_mode_only_for_final_directory)
{
  mk_umask = 022;
  CHECK_INT (MK ("-pm", "700", "p/q/r"), 0);
  CHECK_INT (PERM ("p"), 0755);
  CHECK_INT (PERM ("p/q"), 0755);
  CHECK_INT (PERM ("p/q/r"), 0700);
  CHECK_INT (MK ("--parents", "--mode=711", "L1/L2"), 0);
  CHECK_INT (PERM ("L1"), 0755);
  CHECK_INT (PERM ("L1/L2"), 0711);
  CHECK_INT (MK ("-p", "-m", "g+s", "s1/s2"), 0);
  CHECK_INT (PERM ("s1"), 0755);
  CHECK_INT (PERM ("s1/s2"), 02777);
  CHECK_INT (MK ("-p", "-m", "1777", "t1/t2"), 0);
  CHECK_INT (PERM ("t1"), 0755);
  CHECK_INT (PERM ("t1/t2"), 01777);
  /* a mode with fewer bits than the umask allows */
  mk_umask = 077;
  CHECK_INT (MK ("-p", "-m", "777", "u1/u2"), 0);
  CHECK_INT (PERM ("u1"), 0700);
  CHECK_INT (PERM ("u1/u2"), 0777);
  /* a mode that denies the owner write access to the final directory only */
  mk_umask = 022;
  CHECK_INT (MK ("-p", "-m", "500", "v1/v2"), 0);
  CHECK_INT (PERM ("v1"), 0755);
  CHECK_INT (PERM ("v1/v2"), 0500);
}

TEST (parents_with_trailing_slashes_and_dots)
{
  mk_umask = 022;
  CHECK_INT (MK ("-pv", "a//b/./c/", "a/b/../d"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'a'\n"
             "mkdir: created directory 'a//b'\n"
             "mkdir: created directory 'a//b/./c/'\n"
             "mkdir: created directory 'a/b/../d'\n");
  CHECK (IS_DIR ("a/b/c") && IS_DIR ("a/d"));
}

/* ---------- setgid parents ---------- */

TEST (setgid_parent_bit_inherited)
{
  make_dir ("sg", 0755);
  if (chmod ("sg", 02755) != 0 || !(file_mode ("sg") & S_ISGID))
    SKIP ("cannot set the setgid bit here");
  mk_umask = 022;
  CHECK_INT (MK ("sg/a"), 0);
  CHECK_INT (PERM ("sg/a"), 02755);
  CHECK_INT (MK ("-p", "sg/b/c"), 0);
  CHECK_INT (PERM ("sg/b"), 02755);
  CHECK_INT (PERM ("sg/b/c"), 02755);
  /* an explicit octal mode keeps the inherited setgid bit (directories
     keep set-ID bits unless the mode clears them explicitly) */
  CHECK_INT (MK ("-m", "700", "sg/d"), 0);
  CHECK_INT (PERM ("sg/d"), 02700);
  /* a symbolic mode that clears it */
  CHECK_INT (MK ("-m", "g-s", "sg/e"), 0);
  CHECK_INT (PERM ("sg/e"), 0777);
  CHECK_INT (MK ("-m", "u=rwx,g=rx,o=", "sg/f"), 0);
  CHECK_INT (PERM ("sg/f"), 02750);
}

/* ---------- the umask main leaves behind ---------- */

TEST (umask_during_run)
{
  /* -m: umask_self = umask & ~mode, so the umask cannot remove mode bits */
  mk_umask = 0777;
  CHECK_INT (MK ("-m", "755", "a"), 0);
  CHECK_INT (PERM ("a"), 0755);
  /* -p alone: the umask is unchanged for the final directory */
  CHECK_INT (MK ("-p", "b/c"), 0);
  CHECK_INT (PERM ("b"), 0300);
  chmod ("b", 0700);
  CHECK_INT (PERM ("b/c"), 0);
}
