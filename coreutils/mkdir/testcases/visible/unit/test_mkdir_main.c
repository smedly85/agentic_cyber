/* mkdir.c: mkdir_main option parsing, operands, diagnostics, exit statuses,
   -v output, -Z/--context without SELinux/SMACK, locale and stdout/stderr
   faults.  Mode computation is in test_mkdir_mode.c.  */
#define main mkdir_main
#include "mkdir.c"
#undef main
#include "unit.h"
#include "test_main_util.h"

SIGNATURE (mkdir_main, int, int, char **);

#define TRY "Try 'mkdir --help' for more information.\n"

/* ---------- operands ---------- */

TEST (main_creates_one_directory)
{
  CHECK_INT (MK ("d"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("d"));
  CHECK_INT (PERM ("d"), 0755);
  CHECK_INT (count_entries ("d"), 0);
  CHECK_INT (count_entries ("."), 1);
}

TEST (main_creates_several_in_order)
{
  CHECK_INT (MK ("-v", "a", "b", "a/c", "c"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'a'\n"
             "mkdir: created directory 'b'\n"
             "mkdir: created directory 'a/c'\n"
             "mkdir: created directory 'c'\n");
  CHECK (IS_DIR ("a") && IS_DIR ("b") && IS_DIR ("a/c") && IS_DIR ("c"));
}

TEST (main_missing_operand)
{
  CHECK_INT (MK0 (), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  /* options alone are not operands */
  CHECK_INT (MK ("-p", "-v", "-m", "700"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (MK ("--"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  /* checked before -m is compiled: no "invalid mode" */
  CHECK_INT (MK ("-m", "bogus"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (count_entries ("."), 0);
}

TEST (main_missing_operand_uses_argv0)
{
  mk_argv0 = "/usr/bin/mkdir";
  CHECK_INT (MK0 (), 1);
  /* error () prints the short program name, usage the full argv[0] */
  CHECK_STR (mk_err, "mkdir: missing operand\n"
             "Try '/usr/bin/mkdir --help' for more information.\n");
}

TEST (main_existing_directory_fails)
{
  make_dir ("d", 0700);
  CHECK_INT (MK ("d"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'd': File exists\n");
  CHECK_INT (PERM ("d"), 0700);
  /* any existing type */
  write_file ("f", "x", 0644);
  CHECK_INT (MK ("f"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'f': File exists\n");
  CHECK (symlink ("nowhere", "l") == 0);
  CHECK_INT (MK ("l"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'l': File exists\n");
  CHECK (!exists ("nowhere"));
}

TEST (main_missing_parent_fails)
{
  CHECK_INT (MK ("no/x"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'no/x': No such file or directory\n");
  CHECK (!exists ("no"));
  write_file ("f", "", 0644);
  CHECK_INT (MK ("f/x"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'f/x': Not a directory\n");
}

TEST (main_empty_operand)
{
  CHECK_INT (MK (""), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory '': No such file or directory\n");
  CHECK_INT (MK ("-p", ""), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory '': No such file or directory\n");
}

TEST (main_permission_denied)
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  make_dir ("ro", 0555);
  CHECK_INT (MK ("ro/x"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'ro/x': Permission denied\n");
  CHECK_INT (count_entries ("ro"), 0);
}

TEST (main_partial_failure_continues_exit_1)
{
  make_dir ("e", 0755);
  CHECK_INT (MK ("-v", "a", "e", "no/x", "b"), 1);
  CHECK_STR (mk_out, "mkdir: created directory 'a'\n"
             "mkdir: created directory 'b'\n");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'e': File exists\n"
             "mkdir: cannot create directory 'no/x': No such file or directory\n");
  CHECK (IS_DIR ("a") && IS_DIR ("b"));
  /* the same operand twice: the second fails */
  CHECK_INT (MK ("t", "t"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 't': File exists\n");
  CHECK (IS_DIR ("t"));
}

TEST (main_trailing_slashes_and_dots)
{
  CHECK_INT (MK ("-v", "d1/", "d2//", "./d3", "d1/../d4"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'd1/'\n"
             "mkdir: created directory 'd2//'\n"
             "mkdir: created directory './d3'\n"
             "mkdir: created directory 'd1/../d4'\n");
  CHECK (IS_DIR ("d1") && IS_DIR ("d2") && IS_DIR ("d3") && IS_DIR ("d4"));
  CHECK_INT (MK ("."), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory '.': File exists\n");
  CHECK_INT (MK (".."), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory '..': File exists\n");
  CHECK_INT (MK ("-p", ".", "..", "/"), 0);
  CHECK_STR (mk_err, "");
}

TEST (main_absolute_and_relative_operands)
{
  char cwd[4096], abs1[4200], abs2[4200];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (abs1, sizeof abs1, "%s/A", cwd);
  snprintf (abs2, sizeof abs2, "%s/A/B/C", cwd);
  char want[13000];
  snprintf (want, sizeof want,
            "mkdir: created directory '%s'\n"
            "mkdir: created directory 'r1'\n"
            "mkdir: created directory 'r1/r2'\n"
            "mkdir: created directory '%s/A/B'\n"
            "mkdir: created directory '%s'\n"
            "mkdir: created directory 'r3'\n", abs1, cwd, abs2);
  CHECK_INT (MK ("-pv", abs1, "r1/r2", abs2, "r3"), 0);
  CHECK_STR (mk_out, want);
  CHECK (IS_DIR ("A/B/C") && IS_DIR ("r1/r2") && IS_DIR ("r3"));
  CHECK_INT (count_entries ("."), 3);
}

TEST (main_relative_operands_resolve_from_start_dir)
{
  /* with -p, mkdir may chdir into ancestors; every relative operand must still
     be resolved from the original working directory */
  CHECK_INT (MK ("-p", "a/b/c", "x/y", "a/b/z", "q"), 0);
  CHECK (IS_DIR ("a/b/c") && IS_DIR ("x/y") && IS_DIR ("a/b/z") && IS_DIR ("q"));
  CHECK_INT (count_entries ("."), 3);
  CHECK_INT (count_entries ("a/b"), 2);
  CHECK_INT (count_entries ("a/b/c"), 0);
}

TEST (main_dash_operands)
{
  CHECK_INT (MK ("-v", "--", "-d", "--x", "-"), 0);
  CHECK_STR (mk_out, "mkdir: created directory '-d'\n"
             "mkdir: created directory '--x'\n"
             "mkdir: created directory '-'\n");
  CHECK (IS_DIR ("-d") && IS_DIR ("--x") && IS_DIR ("-"));
  /* a lone "-" is an operand even without "--" */
  CHECK_INT (MK ("-", "y"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory '-': File exists\n");
  CHECK (IS_DIR ("y"));
}

TEST (main_options_after_operands_are_permuted)
{
  CHECK_INT (MK ("a", "-v", "b/c", "-p"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'a'\n"
             "mkdir: created directory 'b'\n"
             "mkdir: created directory 'b/c'\n");
  CHECK (!exists ("-v") && !exists ("-p"));
}

TEST (main_posixly_correct_stops_at_first_operand)
{
  setenv ("POSIXLY_CORRECT", "1", 1);
  CHECK_INT (MK ("a", "-v", "-p"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("a") && IS_DIR ("-v") && IS_DIR ("-p"));
  /* options before the first operand still work */
  CHECK_INT (MK ("-v", "b", "-m"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'b'\n"
             "mkdir: created directory '-m'\n");
}

TEST (main_double_dash_after_operand)
{
  CHECK_INT (MK ("a", "--", "-v"), 0);
  CHECK_STR (mk_out, "");
  CHECK (IS_DIR ("a") && IS_DIR ("-v"));
}

/* ---------- options ---------- */

TEST (main_verbose_spellings)
{
  CHECK_INT (MK ("-v", "a"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'a'\n");
  CHECK_INT (MK ("--verbose", "b"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'b'\n");
  CHECK_INT (MK ("--verb", "c"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'c'\n");
  CHECK_INT (MK ("-v", "-v", "--verbose", "d"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'd'\n");
  /* not verbose: nothing on stdout */
  CHECK_INT (MK ("e"), 0);
  CHECK_STR (mk_out, "");
  /* failure: nothing on stdout for that operand */
  CHECK_INT (MK ("-v", "e"), 1);
  CHECK_STR (mk_out, "");
}

TEST (main_verbose_uses_argv0_and_shell_quoting)
{
  mk_argv0 = "./bin/mkdir";
  CHECK_INT (MK ("-v", "a b", "c'd", "e\nf", "g$h", "plain", "t\tx", "\x7f"), 0);
  CHECK_STR (mk_out,
             "./bin/mkdir: created directory 'a b'\n"
             "./bin/mkdir: created directory \"c'd\"\n"
             "./bin/mkdir: created directory 'e'$'\\n''f'\n"
             "./bin/mkdir: created directory 'g$h'\n"
             "./bin/mkdir: created directory 'plain'\n"
             "./bin/mkdir: created directory 't'$'\\t''x'\n"
             "./bin/mkdir: created directory ''$'\\177'\n");
  CHECK (IS_DIR ("e\nf") && IS_DIR ("\x7f"));
}

TEST (main_verbose_utf8_names_depend_on_locale)
{
  CHECK_INT (MK ("-v", "\xc3\xa9t\xc3\xa9"), 0);
  CHECK_STR (mk_out, "mkdir: created directory ''$'\\303\\251''t'$'\\303\\251'\n");
  mk_locale = "C.UTF-8";
  CHECK_INT (MK ("-v", "\xc3\xa9t\xc3\xa9" "2"), 0);
  CHECK_STR (mk_out, "mkdir: created directory '\xc3\xa9t\xc3\xa9" "2'\n");
}

TEST (main_locale_changes_diagnostic_quotes)
{
  mk_locale = "C.UTF-8";
  make_dir ("a", 0755);
  CHECK_INT (MK ("a"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory \xe2\x80\x98" "a"
             "\xe2\x80\x99: File exists\n");
  CHECK_INT (MK ("-m", "bad", "b"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode \xe2\x80\x98" "bad\xe2\x80\x99\n");
  /* -v uses shell quoting, which stays ASCII */
  CHECK_INT (MK ("-v", "u v"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'u v'\n");
}

TEST (main_parents_spellings)
{
  CHECK_INT (MK ("-p", "a/b"), 0);
  CHECK (IS_DIR ("a/b"));
  CHECK_INT (MK ("--parents", "c/d"), 0);
  CHECK (IS_DIR ("c/d"));
  CHECK_INT (MK ("--pa", "e/f"), 0);
  CHECK (IS_DIR ("e/f"));
  CHECK_INT (MK ("-pp", "g/h"), 0);
  CHECK (IS_DIR ("g/h"));
}

TEST (main_parents_existing_is_ok)
{
  make_dir ("d", 0700);
  CHECK_INT (MK ("-pv", "d", "d/", "."), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_INT (PERM ("d"), 0700);
  /* existing ancestors are not announced */
  CHECK_INT (MK ("-pv", "d/x/y"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'd/x'\n"
             "mkdir: created directory 'd/x/y'\n");
  /* a symlink to a directory counts as existing */
  CHECK (symlink ("d", "ld") == 0);
  CHECK_INT (MK ("-pv", "ld", "ld/z"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'ld/z'\n");
  CHECK (IS_DIR ("d/z"));
}

TEST (main_parents_errors)
{
  write_file ("f", "", 0644);
  CHECK_INT (MK ("-p", "f"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'f': File exists\n");
  CHECK_INT (MK ("-p", "f/x/y"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'f': Not a directory\n");
  CHECK (symlink ("nowhere", "dang") == 0);
  CHECK_INT (MK ("-p", "dang"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'dang': File exists\n");
  CHECK (!exists ("nowhere"));
  CHECK_INT (MK ("-p", "dang/x"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'dang': File exists\n");
  if (geteuid () != 0)
    {
      make_dir ("ro", 0555);
      CHECK_INT (MK ("-pv", "ro/x/y"), 1);
      CHECK_STR (mk_out, "");
      CHECK_STR (mk_err, "mkdir: cannot create directory 'ro/x': Permission denied\n");
      make_dir ("nox", 0600);
      CHECK_INT (MK ("-p", "nox/a"), 1);
      CHECK_STR (mk_err, "mkdir: cannot create directory 'nox': Permission denied\n");
      chmod ("nox", 0700);
      CHECK_INT (count_entries ("nox"), 0);
    }
}

TEST (main_parents_partial_tree_is_kept)
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  /* a/b is created, then a/b/ro denies the rest */
  CHECK_INT (MK ("-p", "a/b/ro"), 0);
  chmod ("a/b/ro", 0555);
  CHECK_INT (MK ("-pv", "a/b/ro/c/d", "a/k"), 1);
  CHECK_STR (mk_out, "mkdir: created directory 'a/k'\n");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'a/b/ro/c': Permission denied\n");
}

TEST (main_unknown_options)
{
  CHECK_INT (MK ("-x", "d"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid option -- 'x'\n" TRY);
  CHECK_INT (MK ("--bogus", "d"), 1);
  CHECK_STR (mk_err, "mkdir: unrecognized option '--bogus'\n" TRY);
  CHECK_INT (MK ("-pvx", "d"), 1);
  CHECK_STR (mk_err, "mkdir: invalid option -- 'x'\n" TRY);
  CHECK_INT (MK ("--parents=yes", "d"), 1);
  CHECK_STR (mk_err, "mkdir: option '--parents' doesn't allow an argument\n" TRY);
  CHECK_INT (MK ("--verbose=1", "d"), 1);
  CHECK_STR (mk_err, "mkdir: option '--verbose' doesn't allow an argument\n" TRY);
  /* nothing is created when option parsing fails, even for earlier operands */
  CHECK_INT (MK ("d", "-x"), 1);
  CHECK (!exists ("d"));
  /* getopt reports with the full argv[0] */
  mk_argv0 = "/bin/mkdir";
  CHECK_INT (MK ("-q", "d"), 1);
  CHECK_STR (mk_err, "/bin/mkdir: invalid option -- 'q'\n"
             "Try '/bin/mkdir --help' for more information.\n");
}

TEST (main_ambiguous_long_option)
{
  CHECK_INT (MK ("--v", "d"), 1);
  CHECK_STR (mk_err, "mkdir: option '--v' is ambiguous; possibilities: "
             "'--verbose' '--version'\n" TRY);
  CHECK_INT (MK ("--ve", "d"), 1);
  CHECK_STR (mk_err, "mkdir: option '--ve' is ambiguous; possibilities: "
             "'--verbose' '--version'\n" TRY);
  CHECK (!exists ("d"));
  /* single-letter prefixes that are unique */
  CHECK_INT (MK ("--m=700", "--p", "x/y"), 0);
  CHECK_INT (PERM ("x/y"), 0700);
  CHECK_INT (MK ("--c", "z"), 0);
  CHECK_STR (mk_err, "");
}

TEST (main_mode_argument_forms)
{
  umask (022);
  CHECK_INT (MK ("-m", "700", "a"), 0);
  CHECK_INT (PERM ("a"), 0700);
  CHECK_INT (MK ("-m711", "b"), 0);
  CHECK_INT (PERM ("b"), 0711);
  CHECK_INT (MK ("--mode=750", "c"), 0);
  CHECK_INT (PERM ("c"), 0750);
  CHECK_INT (MK ("--mode", "705", "d"), 0);
  CHECK_INT (PERM ("d"), 0705);
  CHECK_INT (MK ("--mo=701", "e"), 0);
  CHECK_INT (PERM ("e"), 0701);
  CHECK_INT (MK ("-pm", "730", "f"), 0);
  CHECK_INT (PERM ("f"), 0730);
  /* the last -m wins */
  CHECK_INT (MK ("-m", "700", "-m", "770", "g"), 0);
  CHECK_INT (PERM ("g"), 0770);
  /* "--mode=" gives an empty mode, which is invalid */
  CHECK_INT (MK ("--mode=", "h"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode ''\n");
  CHECK (!exists ("h"));
}

TEST (main_mode_missing_argument)
{
  CHECK_INT (MK ("-m"), 1);
  CHECK_STR (mk_err, "mkdir: option requires an argument -- 'm'\n" TRY);
  CHECK_INT (MK ("--mode"), 1);
  CHECK_STR (mk_err, "mkdir: option '--mode' requires an argument\n" TRY);
  /* -m takes the next word even if it looks like an option */
  CHECK_INT (MK ("-m", "-v", "d"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid mode '-v'\n");
  CHECK (!exists ("d") && !exists ("-v"));
  CHECK_INT (MK ("-m", "-w", "d"), 0);
  CHECK_INT (PERM ("d"), 0577);
}

TEST (main_invalid_modes)
{
  static char const *const bad[] = {
    "foo", "8", "17777", "0x7", "u=rwxq", "7 ", " 7", "=,", "rwx", "0-1",
    "u+g,", ",u+x", "u=7", "-v", "a=r w", "u+ug", "077777"
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    {
      char want[128];
      snprintf (want, sizeof want, "mkdir: invalid mode '%s'\n", bad[i]);
      int rc = MK ("-m", bad[i], "d");
      if (rc != 1 || strcmp (mk_err, want) != 0)
        UNIT_FAIL ("-m '%s': rc %d err \"%s\"", bad[i], rc, mk_err);
      CHECK_STR (mk_out, "");
      CHECK (!exists ("d"));
    }
}

TEST (main_invalid_mode_checked_once_before_any_operand)
{
  CHECK_INT (MK ("-v", "-p", "-m", "zz", "a", "b/c"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid mode 'zz'\n");
  CHECK_INT (count_entries ("."), 0);
}

/* ---------- -Z / --context (no SELinux, no SMACK in this build) ---------- */

TEST (main_Z_without_selinux_is_silently_ignored)
{
  CHECK_INT (MK ("-Z", "a"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("a"));
  CHECK_INT (MK ("--context", "b"), 0);
  CHECK_STR (mk_err, "");
  CHECK_INT (MK ("-pZv", "c/d"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'c'\n"
             "mkdir: created directory 'c/d'\n");
  CHECK_STR (mk_err, "");
  CHECK_INT (MK ("--cont", "-Z", "-m", "700", "e"), 0);
  CHECK_INT (PERM ("e"), 0700);
}

TEST (main_context_with_argument_warns_and_continues)
{
  CHECK_INT (MK ("--context=system_u:object_r:tmp_t:s0", "a"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n");
  CHECK (IS_DIR ("a"));
  /* once per occurrence; an empty argument counts as an argument */
  CHECK_INT (MK ("--context=x", "--context=", "-v", "b"), 0);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n"
             "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n");
  CHECK_STR (mk_out, "mkdir: created directory 'b'\n");
  /* "--context X" does not take X as its argument (optional argument) */
  CHECK_INT (MK ("--context", "c"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("c"));
  /* -Z never takes an argument: "-Zfoo" is -Z -f -o -o */
  CHECK_INT (MK ("-Zfoo", "d"), 1);
  CHECK_STR (mk_err, "mkdir: invalid option -- 'f'\n" TRY);
}

TEST (main_context_warning_is_emitted_during_parsing)
{
  /* the warning comes before "missing operand" and before option errors */
  CHECK_INT (MK ("--context=x"), 1);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n"
             "mkdir: missing operand\n" TRY);
  CHECK_INT (MK ("--context=x", "-k", "d"), 1);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n"
             "mkdir: invalid option -- 'k'\n" TRY);
}

/* ---------- stdout / stderr faults, close_stdout ---------- */

TEST (main_verbose_to_full_stdout)
{
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  close (fd);
  mk_stdout = "/dev/full";
  CHECK_INT (MK ("-v", "a", "b"), 1);
  CHECK_STR (mk_err, "mkdir: write error: No space left on device\n");
  /* the directories are still made */
  CHECK (IS_DIR ("a") && IS_DIR ("b"));
  /* without -v nothing is written: success */
  CHECK_INT (MK ("c"), 0);
  CHECK_STR (mk_err, "");
}

TEST (main_verbose_to_closed_stdout)
{
  mk_stdout = "closed";
  CHECK_INT (MK ("-v", "a"), 1);
  CHECK_STR (mk_err, "mkdir: write error: Bad file descriptor\n");
  CHECK (IS_DIR ("a"));
  /* nothing written to the closed stdout: close_stdout ignores EBADF */
  CHECK_INT (MK ("b"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("b"));
}

TEST (main_errors_with_closed_or_full_stderr)
{
  make_dir ("e", 0755);
  mk_stderr = "closed";
  CHECK_INT (MK ("e", "a"), 1);
  CHECK (IS_DIR ("a"));
  CHECK_INT (MK ("b"), 0);
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  close (fd);
  mk_stderr = "/dev/full";
  CHECK_INT (MK ("e", "c"), 1);
  CHECK (IS_DIR ("c"));
  CHECK_INT (MK ("-x", "d"), 1);
  CHECK (!exists ("d"));
}

TEST (main_returns_status_without_exiting)
{
  /* main returns its status (the exit happens in the caller) */
  umask (022);
  setenv ("LC_ALL", "C", 1);
  char *ok[] = { (char *) "mkdir", (char *) "a", NULL };
  CHECK_INT (mkdir_main (2, ok), EXIT_SUCCESS);
  optind = 0;   /* reinitialize getopt for another call in this process */
  char *bad[] = { (char *) "mkdir", (char *) "a", (char *) "b", NULL };
  int saved = dup (2);
  capture (stderr, "err");
  int r = mkdir_main (3, bad);
  fflush (stderr);
  dup2 (saved, 2);
  CHECK_INT (r, EXIT_FAILURE);
  char *e = read_file ("err");
  CHECK_STR (e, "mkdir: cannot create directory 'a': File exists\n");
  free (e);
  CHECK (IS_DIR ("b"));
}

TEST (main_umask_left_unchanged_without_p_or_m)
{
  /* without -p and -m main does not touch the umask */
  umask (027);
  char *argv[] = { (char *) "mkdir", (char *) "a", NULL };
  CHECK_INT (mkdir_main (2, argv), 0);
  CHECK_INT (cur_umask (), 027);
  CHECK_INT (PERM ("a"), 0750);
}

TEST (main_umask_set_to_umask_self)
{
  /* with -p only: umask_self is the original umask */
  umask (027);
  char *argv[] = { (char *) "mkdir", (char *) "-p", (char *) "a", NULL };
  CHECK_INT (mkdir_main (3, argv), 0);
  CHECK_INT (cur_umask (), 027);
  /* with -m: umask & ~mode */
  optind = 0;
  umask (027);
  char *argv2[] = { (char *) "mkdir", (char *) "-m", (char *) "751", (char *) "b", NULL };
  CHECK_INT (mkdir_main (4, argv2), 0);
  CHECK_INT (cur_umask (), 027 & ~0751);
  CHECK_INT (PERM ("b"), 0751);
}

/* Run mkdir_main with RLIMIT_NOFILE = LIM (stdout/stderr captured).  argv
   strings are writable copies: mkdir -p temporarily edits its operands.  */
static int
run_limited (rlim_t lim, char const *const *args)
{
  char outp[64], errp[64];
  mk_paths (outp, errp, sizeof outp);
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      capture (stdout, outp);
      capture (stderr, errp);
      int n = 0;
      while (args[n])
        n++;
      char **argv = calloc (n + 2, sizeof *argv);
      argv[0] = strdup ("mkdir");
      for (int i = 0; i < n; i++)
        argv[i + 1] = strdup (args[i]);
      setenv ("LC_ALL", "C", 1);
      setlocale (LC_ALL, "C");  /* load the locale before the limit */
      umask (022);
      /* only 0-2 may be open, whatever the runner inherited */
      for (int fd = 3; fd < 1024; fd++)
        close (fd);
      struct rlimit rl = { lim, lim };
      if (setrlimit (RLIMIT_NOFILE, &rl) != 0)
        UNIT_EXIT (77);
      exit (mkdir_main (n + 1, argv));
    }
  int w;
  waitpid (p, &w, 0);
  mk_collect (outp, errp);
  if (WIFEXITED (w) && WEXITSTATUS (w) == 77)
    SKIP ("setrlimit failed");
  return WIFEXITED (w) ? WEXITSTATUS (w) : 128 + WTERMSIG (w);
}
#define LIMITED(lim, ...) run_limited (lim, (char const *const[]) { __VA_ARGS__, NULL })

TEST (main_fd_limit_plain_mkdir_needs_no_descriptor)
{
  /* only fds 0-2 usable: plain mkdir and -p of single components work */
  char cwd[4096], abs[4200];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (abs, sizeof abs, "%s/abs", cwd);
  CHECK_INT (LIMITED (3, "-v", "a", abs, "b"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("a") && IS_DIR ("abs") && IS_DIR ("b"));
  CHECK_INT (LIMITED (3, "-p", "c", "a"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("c"));
}

TEST (main_fd_limit_parents_need_descriptors)
{
  /* -p a/b must open "a" to descend into it: with no free descriptor the
     ancestor is made, then the operand fails with EMFILE */
  CHECK_INT (LIMITED (3, "-pv", "a/b"), 1);
  CHECK_STR (mk_out, "mkdir: created directory 'a'\n");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'a': Too many open files\n");
  CHECK (IS_DIR ("a") && !exists ("a/b"));
  /* one free descriptor: the first relative -p operand works, but the
     working directory cannot be saved, so the next relative one fails */
  CHECK_INT (LIMITED (4, "-pv", "k/a", "m/b"), 1);
  CHECK_STR (mk_out, "mkdir: created directory 'k'\nmkdir: created directory 'k/a'\n");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'm/b': Too many open files\n");
  CHECK (IS_DIR ("k/a") && !exists ("m"));
  /* two free descriptors are enough */
  CHECK_INT (LIMITED (5, "-pv", "q/b/c", "q/r"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'q'\nmkdir: created directory 'q/b'\n"
             "mkdir: created directory 'q/b/c'\nmkdir: created directory 'q/r'\n");
}

/* With an explicit -m whose permission bits the umask could clear, mkdir
   reopens the new directory to verify/fix its mode; when that open fails it
   reports the failure as "cannot create directory" although the directory
   was made (lib/mkdir-p.c make_dir_parents: savewd_chdir failure sets
   mkdir_errno).  That diagnostic and exit status are pinned for GNU only
   (UNIT_IS_GNU): another tree need not report a directory it made as a
   failure; the directory and its mode are required everywhere.  */
TEST (main_fd_limit_mode_reports_created_dir_as_failure)
{
  int rc = LIMITED (3, "-v", "-m", "700", "d");
  if (UNIT_IS_GNU)
    {
      CHECK_INT (rc, 1);
      CHECK_STR (mk_out, "mkdir: created directory 'd'\n");
      CHECK_STR (mk_err, "mkdir: cannot create directory 'd': Too many open files\n");
    }
  CHECK (IS_DIR ("d"));
  CHECK_INT (PERM ("d"), 0700);
  /* a mode the umask cannot affect (special bits aside) needs no reopen */
  CHECK_INT (LIMITED (3, "-m", "a-rwx", "e"), 0);
  CHECK_INT (PERM ("e"), 0);
}
