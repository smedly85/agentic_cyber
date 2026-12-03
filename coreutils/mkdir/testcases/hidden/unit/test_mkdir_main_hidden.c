/* Hidden dual of visible/unit/test_mkdir_main.c: mkdir_main option parsing,
   operands, diagnostics, exit statuses, -v output, -Z/--context without
   SELinux/SMACK, locale and stdout/stderr faults, with different operand
   names, modes, umasks and argument orders.  */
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
  mk_umask = 027;
  CHECK_INT (MK ("newdir"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("newdir"));
  CHECK_INT (PERM ("newdir"), 0750);
  CHECK_INT (count_entries ("newdir"), 0);
  CHECK_INT (count_entries ("."), 1);
}

TEST (main_creates_several_in_order)
{
  CHECK_INT (MK ("-v", "p", "q", "p/r", "q/s", "t"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'p'\n"
             "mkdir: created directory 'q'\n"
             "mkdir: created directory 'p/r'\n"
             "mkdir: created directory 'q/s'\n"
             "mkdir: created directory 't'\n");
  CHECK (IS_DIR ("p") && IS_DIR ("q") && IS_DIR ("p/r") && IS_DIR ("q/s")
         && IS_DIR ("t"));
  CHECK_INT (count_entries ("."), 3);
}

TEST (main_missing_operand)
{
  CHECK_INT (MK0 (), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (MK ("-v", "--mode=750", "-p"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (MK ("-v", "--"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (MK ("--mode=nonsense", "-p"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (count_entries ("."), 0);
}

TEST (main_missing_operand_uses_argv0)
{
  mk_argv0 = "/srv/tools/mkdir";
  CHECK_INT (MK ("-p"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n"
             "Try '/srv/tools/mkdir --help' for more information.\n");
  /* no arguments at all: argc == 1 */
  mk_argv0 = "./bin/mkdir";
  CHECK_INT (MK0 (), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: missing operand\n"
             "Try './bin/mkdir --help' for more information.\n");
}

TEST (main_existing_directory_fails)
{
  make_dir ("exist.d", 0750);
  CHECK_INT (MK ("exist.d"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'exist.d': File exists\n");
  CHECK_INT (PERM ("exist.d"), 0750);
  write_file ("plain.txt", "contents", 0600);
  CHECK_INT (MK ("plain.txt"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'plain.txt': File exists\n");
  CHECK (symlink ("gone", "dangle") == 0);
  CHECK_INT (MK ("dangle"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'dangle': File exists\n");
  CHECK (!exists ("gone"));
  CHECK (mkfifo ("pipe", 0600) == 0);
  CHECK_INT (MK ("pipe"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'pipe': File exists\n");
}

TEST (main_missing_parent_fails)
{
  CHECK_INT (MK ("absent/a/b"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'absent/a/b': No such file or directory\n");
  CHECK (!exists ("absent"));
  write_file ("reg", "r", 0600);
  CHECK_INT (MK ("reg/sub"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'reg/sub': Not a directory\n");
  CHECK_INT (count_entries ("."), 1);
}

TEST (main_empty_operand)
{
  CHECK_INT (MK ("-v", ""), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory '': No such file or directory\n");
  CHECK_INT (MK ("-pv", "-m", "700", ""), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory '': No such file or directory\n");
}

TEST (main_permission_denied)
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  make_dir ("locked", 0500);
  CHECK_INT (MK ("locked/new"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'locked/new': Permission denied\n");
  CHECK_INT (count_entries ("locked"), 0);
}

TEST (main_partial_failure_continues_exit_1)
{
  make_dir ("old", 0700);
  CHECK_INT (MK ("-v", "n1", "old", "gone/x", "n2", "n3"), 1);
  CHECK_STR (mk_out, "mkdir: created directory 'n1'\n"
             "mkdir: created directory 'n2'\n"
             "mkdir: created directory 'n3'\n");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'old': File exists\n"
             "mkdir: cannot create directory 'gone/x': No such file or directory\n");
  CHECK (IS_DIR ("n1") && IS_DIR ("n2") && IS_DIR ("n3"));
  CHECK_INT (MK ("dup", "x", "dup"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'dup': File exists\n");
  CHECK (IS_DIR ("dup") && IS_DIR ("x"));
}

TEST (main_trailing_slashes_and_dots)
{
  CHECK_INT (MK ("-v", "e1///", "./e2/", "e1/../e3", "././e4"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'e1///'\n"
             "mkdir: created directory './e2/'\n"
             "mkdir: created directory 'e1/../e3'\n"
             "mkdir: created directory '././e4'\n");
  CHECK (IS_DIR ("e1") && IS_DIR ("e2") && IS_DIR ("e3") && IS_DIR ("e4"));
  CHECK_INT (MK ("./"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory './': File exists\n");
  CHECK_INT (MK ("../"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory '../': File exists\n");
  CHECK_INT (MK ("-p", "./", "../", "//", "e1"), 0);
  CHECK_STR (mk_err, "");
}

TEST (main_absolute_and_relative_operands)
{
  char cwd[4096], abs1[4200], abs2[4200];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (abs1, sizeof abs1, "%s/Top", cwd);
  snprintf (abs2, sizeof abs2, "%s/Top/Mid/Leaf/End", cwd);
  char want[17000];
  snprintf (want, sizeof want,
            "mkdir: created directory 's1'\n"
            "mkdir: created directory 's1/s2'\n"
            "mkdir: created directory '%s'\n"
            "mkdir: created directory '%s/Top/Mid'\n"
            "mkdir: created directory '%s/Top/Mid/Leaf'\n"
            "mkdir: created directory '%s'\n"
            "mkdir: created directory 's3'\n", abs1, cwd, cwd, abs2);
  CHECK_INT (MK ("-pv", "s1/s2", abs1, abs2, "s3"), 0);
  CHECK_STR (mk_out, want);
  CHECK (IS_DIR ("Top/Mid/Leaf/End") && IS_DIR ("s1/s2") && IS_DIR ("s3"));
  CHECK_INT (count_entries ("."), 3);
}

TEST (main_relative_operands_resolve_from_start_dir)
{
  CHECK_INT (MK ("-p", "m/n/o", "u/v/w", "m/n/p", "m/z", "k"), 0);
  CHECK (IS_DIR ("m/n/o") && IS_DIR ("u/v/w") && IS_DIR ("m/n/p")
         && IS_DIR ("m/z") && IS_DIR ("k"));
  CHECK_INT (count_entries ("."), 3);
  CHECK_INT (count_entries ("m"), 2);
  CHECK_INT (count_entries ("m/n"), 2);
  CHECK_INT (count_entries ("u/v/w"), 0);
}

TEST (main_dash_operands)
{
  CHECK_INT (MK ("-v", "--", "-q", "--long", "-", "---"), 0);
  CHECK_STR (mk_out, "mkdir: created directory '-q'\n"
             "mkdir: created directory '--long'\n"
             "mkdir: created directory '-'\n"
             "mkdir: created directory '---'\n");
  CHECK (IS_DIR ("-q") && IS_DIR ("--long") && IS_DIR ("-") && IS_DIR ("---"));
  CHECK_INT (MK ("z", "-"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory '-': File exists\n");
  CHECK (IS_DIR ("z"));
}

TEST (main_options_after_operands_are_permuted)
{
  CHECK_INT (MK ("one", "-p", "two/three", "-v"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'one'\n"
             "mkdir: created directory 'two'\n"
             "mkdir: created directory 'two/three'\n");
  CHECK (!exists ("-v") && !exists ("-p"));
}

TEST (main_posixly_correct_stops_at_first_operand)
{
  setenv ("POSIXLY_CORRECT", "y", 1);
  CHECK_INT (MK ("first", "-p", "-v", "--verbose"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("first") && IS_DIR ("-p") && IS_DIR ("-v") && IS_DIR ("--verbose"));
  CHECK_INT (MK ("-v", "second", "-Z"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'second'\n"
             "mkdir: created directory '-Z'\n");
}

TEST (main_double_dash_after_operand)
{
  CHECK_INT (MK ("x1", "--", "-p", "--"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("x1") && IS_DIR ("-p") && IS_DIR ("--"));
}

/* ---------- options ---------- */

TEST (main_verbose_spellings)
{
  CHECK_INT (MK ("--verbos", "a1"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'a1'\n");
  CHECK_INT (MK ("-vvv", "b1"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'b1'\n");
  CHECK_INT (MK ("--verbose", "--verbose", "c1"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'c1'\n");
  CHECK_INT (MK ("-pv", "d1"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'd1'\n");
  CHECK_INT (MK ("-p", "e1/f1"), 0);
  CHECK_STR (mk_out, "");
  CHECK_INT (MK ("--verbose", "a1"), 1);
  CHECK_STR (mk_out, "");
}

TEST (main_verbose_uses_argv0_and_shell_quoting)
{
  mk_argv0 = "../tools/mkdir";
  CHECK_INT (MK ("-v", "x y z", "it's", "a\tb", "$HOME", "back\\slash", "\r",
                 "q\"q", "#hash"), 0);
  CHECK_STR (mk_out,
             "../tools/mkdir: created directory 'x y z'\n"
             "../tools/mkdir: created directory \"it's\"\n"
             "../tools/mkdir: created directory 'a'$'\\t''b'\n"
             "../tools/mkdir: created directory '$HOME'\n"
             "../tools/mkdir: created directory 'back\\slash'\n"
             "../tools/mkdir: created directory ''$'\\r'\n"
             "../tools/mkdir: created directory 'q\"q'\n"
             "../tools/mkdir: created directory '#hash'\n");
  CHECK (IS_DIR ("a\tb") && IS_DIR ("\r"));
}

TEST (main_verbose_utf8_names_depend_on_locale)
{
  CHECK_INT (MK ("-v", "\xc3\xbc" "ber"), 0);
  CHECK_STR (mk_out, "mkdir: created directory ''$'\\303\\274''ber'\n");
  mk_locale = "C.UTF-8";
  CHECK_INT (MK ("-v", "\xc3\xbc" "ber.2"), 0);
  CHECK_STR (mk_out, "mkdir: created directory '\xc3\xbc" "ber.2'\n");
}

TEST (main_locale_changes_diagnostic_quotes)
{
  mk_locale = "C.UTF-8";
  make_dir ("zz", 0700);
  CHECK_INT (MK ("zz"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory \xe2\x80\x98" "zz"
             "\xe2\x80\x99: File exists\n");
  CHECK_INT (MK ("-m", "nope", "yy"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode \xe2\x80\x98" "nope\xe2\x80\x99\n");
  CHECK_INT (MK ("-v", "p q"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'p q'\n");
}

TEST (main_parents_spellings)
{
  CHECK_INT (MK ("--parent", "k/l"), 0);
  CHECK (IS_DIR ("k/l"));
  CHECK_INT (MK ("--par", "m/n/o"), 0);
  CHECK (IS_DIR ("m/n/o"));
  CHECK_INT (MK ("-p", "-p", "q/r"), 0);
  CHECK (IS_DIR ("q/r"));
  CHECK_INT (MK ("--parents", "--parents", "s/t"), 0);
  CHECK (IS_DIR ("s/t"));
}

TEST (main_parents_existing_is_ok)
{
  make_dir ("keep", 0750);
  CHECK_INT (MK ("-pv", "keep", "keep//", "./", "keep/."), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_INT (PERM ("keep"), 0750);
  CHECK_INT (MK ("-pv", "keep/m/n/o"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'keep/m'\n"
             "mkdir: created directory 'keep/m/n'\n"
             "mkdir: created directory 'keep/m/n/o'\n");
  CHECK (symlink ("keep", "lk") == 0);
  CHECK_INT (MK ("-pv", "lk", "lk/w", "lk/m"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'lk/w'\n");
  CHECK (IS_DIR ("keep/w"));
}

TEST (main_parents_errors)
{
  write_file ("file.txt", "abc", 0600);
  CHECK_INT (MK ("-p", "file.txt"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'file.txt': File exists\n");
  CHECK_INT (MK ("-p", "file.txt/a/b/c"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'file.txt': Not a directory\n");
  CHECK (symlink ("void", "broken") == 0);
  CHECK_INT (MK ("-p", "broken"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'broken': File exists\n");
  CHECK (!exists ("void"));
  CHECK_INT (MK ("-p", "broken/q/r"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'broken': File exists\n");
  if (geteuid () != 0)
    {
      make_dir ("rdonly", 0500);
      CHECK_INT (MK ("-pv", "rdonly/m/n/o"), 1);
      CHECK_STR (mk_out, "");
      CHECK_STR (mk_err, "mkdir: cannot create directory 'rdonly/m': Permission denied\n");
      make_dir ("noexec", 0640);
      CHECK_INT (MK ("-p", "noexec/z/y"), 1);
      CHECK_STR (mk_err, "mkdir: cannot create directory 'noexec': Permission denied\n");
      chmod ("noexec", 0700);
      CHECK_INT (count_entries ("noexec"), 0);
    }
}

TEST (main_parents_partial_tree_is_kept)
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  CHECK_INT (MK ("-p", "t/u/lock"), 0);
  chmod ("t/u/lock", 0500);
  CHECK_INT (MK ("-pv", "t/u/lock/x/y", "t/v", "t/w/x"), 1);
  CHECK_STR (mk_out, "mkdir: created directory 't/v'\n"
             "mkdir: created directory 't/w'\n"
             "mkdir: created directory 't/w/x'\n");
  CHECK_STR (mk_err, "mkdir: cannot create directory 't/u/lock/x': Permission denied\n");
}

TEST (main_unknown_options)
{
  CHECK_INT (MK ("-y", "dd"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid option -- 'y'\n" TRY);
  CHECK_INT (MK ("--nonsense", "dd"), 1);
  CHECK_STR (mk_err, "mkdir: unrecognized option '--nonsense'\n" TRY);
  CHECK_INT (MK ("-vpk", "dd"), 1);
  CHECK_STR (mk_err, "mkdir: invalid option -- 'k'\n" TRY);
  CHECK_INT (MK ("--parent=no", "dd"), 1);
  CHECK_STR (mk_err, "mkdir: option '--parents' doesn't allow an argument\n" TRY);
  CHECK_INT (MK ("--verbose=", "dd"), 1);
  CHECK_STR (mk_err, "mkdir: option '--verbose' doesn't allow an argument\n" TRY);
  CHECK_INT (MK ("dd", "ee", "-y"), 1);
  CHECK (!exists ("dd") && !exists ("ee"));
  mk_argv0 = "/usr/local/bin/mkdir";
  CHECK_INT (MK ("-j", "dd"), 1);
  CHECK_STR (mk_err, "/usr/local/bin/mkdir: invalid option -- 'j'\n"
             "Try '/usr/local/bin/mkdir --help' for more information.\n");
}

TEST (main_ambiguous_long_option)
{
  CHECK_INT (MK ("--ver", "w"), 1);
  CHECK_STR (mk_err, "mkdir: option '--ver' is ambiguous; possibilities: "
             "'--verbose' '--version'\n" TRY);
  CHECK_INT (MK ("-p", "--v", "w"), 1);
  CHECK_STR (mk_err, "mkdir: option '--v' is ambiguous; possibilities: "
             "'--verbose' '--version'\n" TRY);
  CHECK (!exists ("w"));
  CHECK_INT (MK ("--mod=750", "--pa", "y/z"), 0);
  CHECK_INT (PERM ("y/z"), 0750);
  CHECK_INT (MK ("--co", "--verbo", "w"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'w'\n");
  CHECK_STR (mk_err, "");
}

TEST (main_mode_argument_forms)
{
  mk_umask = 077;
  CHECK_INT (MK ("-m", "750", "a"), 0);
  CHECK_INT (PERM ("a"), 0750);
  CHECK_INT (MK ("-m701", "b"), 0);
  CHECK_INT (PERM ("b"), 0701);
  CHECK_INT (MK ("--mode=711", "c"), 0);
  CHECK_INT (PERM ("c"), 0711);
  CHECK_INT (MK ("--mode", "770", "d"), 0);
  CHECK_INT (PERM ("d"), 0770);
  CHECK_INT (MK ("--mod=705", "e"), 0);
  CHECK_INT (PERM ("e"), 0705);
  CHECK_INT (MK ("-vpm", "731", "f"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'f'\n");
  CHECK_INT (PERM ("f"), 0731);
  CHECK_INT (MK ("-m", "777", "--mode=705", "-m", "740", "g"), 0);
  CHECK_INT (PERM ("g"), 0740);
  CHECK_INT (MK ("-m", "", "h"), 1);
  CHECK_STR (mk_err, "mkdir: invalid mode ''\n");
  CHECK (!exists ("h"));
}

TEST (main_mode_missing_argument)
{
  CHECK_INT (MK ("-p", "-m"), 1);
  CHECK_STR (mk_err, "mkdir: option requires an argument -- 'm'\n" TRY);
  CHECK_INT (MK ("-v", "--mode"), 1);
  CHECK_STR (mk_err, "mkdir: option '--mode' requires an argument\n" TRY);
  CHECK_INT (MK ("-m", "-p", "dd"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid mode '-p'\n");
  CHECK (!exists ("dd") && !exists ("-p"));
  mk_umask = 022;
  CHECK_INT (MK ("-m", "-x", "dd"), 0);
  CHECK_INT (PERM ("dd"), 0666);
  chmod ("dd", 0700);
  /* "-r" without who honours the umask: g-w,o=rwx masked, so u and g lose r */
  mk_umask = 027;
  CHECK_INT (MK ("-m", "-r", "rr"), 0);
  CHECK_INT (PERM ("rr"), 0337);
  chmod ("rr", 0700);
}

TEST (main_invalid_modes)
{
  static char const *const bad[] = {
    "bar", "9", "27777", "0o7", "g=rwxz", "64 ", " 64", "u=,", "rx", "1-2",
    "o+u,", ",g+r", "g=5", "-p", "u=r x", "g+go", "0177777", "+q", "a+X7"
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    {
      char want[128];
      snprintf (want, sizeof want, "mkdir: invalid mode '%s'\n", bad[i]);
      int rc = MK ("-m", bad[i], "dd");
      if (rc != 1 || strcmp (mk_err, want) != 0)
        UNIT_FAIL ("-m '%s': rc %d err \"%s\"", bad[i], rc, mk_err);
      CHECK_STR (mk_out, "");
      CHECK (!exists ("dd"));
    }
}

TEST (main_invalid_mode_checked_once_before_any_operand)
{
  CHECK_INT (MK ("-p", "-v", "-m", "q9", "x", "y/z", "w"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid mode 'q9'\n");
  CHECK_INT (count_entries ("."), 0);
}

/* ---------- -Z / --context (no SELinux, no SMACK in this build) ---------- */

TEST (main_Z_without_selinux_is_silently_ignored)
{
  CHECK_INT (MK ("-Z", "za"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("za"));
  CHECK_INT (MK ("--context", "zb"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("zb"));
  CHECK_INT (MK ("-vpZ", "zc/zd/ze"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'zc'\n"
             "mkdir: created directory 'zc/zd'\n"
             "mkdir: created directory 'zc/zd/ze'\n");
  CHECK_STR (mk_err, "");
  CHECK_INT (MK ("--conte", "-Z", "-m", "750", "zf"), 0);
  CHECK_INT (PERM ("zf"), 0750);
}

TEST (main_context_with_argument_warns_and_continues)
{
  CHECK_INT (MK ("--context=unconfined_u:object_r:user_tmp_t:s0", "k1"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n");
  CHECK (IS_DIR ("k1"));
  CHECK_INT (MK ("--context=", "-v", "--context=y", "--context=z", "k2"), 0);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n"
             "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n"
             "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n");
  CHECK_STR (mk_out, "mkdir: created directory 'k2'\n");
  CHECK_INT (MK ("--context", "k3"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("k3"));
  CHECK_INT (MK ("-Zvx", "k4"), 1);
  CHECK_STR (mk_err, "mkdir: invalid option -- 'x'\n" TRY);
  CHECK (!exists ("k4"));
}

TEST (main_context_warning_is_emitted_during_parsing)
{
  CHECK_INT (MK ("-v", "--context="), 1);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n"
             "mkdir: missing operand\n" TRY);
  CHECK_INT (MK ("--context=ctx", "--bad", "d"), 1);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n"
             "mkdir: unrecognized option '--bad'\n" TRY);
}

/* ---------- stdout / stderr faults, close_stdout ---------- */

TEST (main_verbose_to_full_stdout)
{
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  close (fd);
  mk_stdout = "/dev/full";
  CHECK_INT (MK ("-pv", "p", "q/r"), 1);
  CHECK_STR (mk_err, "mkdir: write error: No space left on device\n");
  CHECK (IS_DIR ("p") && IS_DIR ("q/r"));
  CHECK_INT (MK ("-p", "s/t"), 0);
  CHECK_STR (mk_err, "");
}

TEST (main_verbose_to_closed_stdout)
{
  mk_stdout = "closed";
  CHECK_INT (MK ("-pv", "u/v"), 1);
  CHECK_STR (mk_err, "mkdir: write error: Bad file descriptor\n");
  CHECK (IS_DIR ("u/v"));
  CHECK_INT (MK ("w", "x"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("w") && IS_DIR ("x"));
}

TEST (main_errors_with_closed_or_full_stderr)
{
  make_dir ("ex", 0700);
  mk_stderr = "closed";
  CHECK_INT (MK ("n1", "ex"), 1);
  CHECK (IS_DIR ("n1"));
  CHECK_INT (MK ("n2"), 0);
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  close (fd);
  mk_stderr = "/dev/full";
  CHECK_INT (MK ("ex", "n3"), 1);
  CHECK (IS_DIR ("n3"));
  CHECK_INT (MK ("--bogus", "n4"), 1);
  CHECK (!exists ("n4"));
}

TEST (main_returns_status_without_exiting)
{
  umask (077);
  setenv ("LC_ALL", "C", 1);
  char *ok[] = { (char *) "mkdir", (char *) "alpha", NULL };
  CHECK_INT (mkdir_main (2, ok), EXIT_SUCCESS);
  CHECK_INT (PERM ("alpha"), 0700);
  optind = 0;
  char *bad[] = { (char *) "mkdir", (char *) "beta", (char *) "alpha", NULL };
  int saved = dup (2);
  capture (stderr, "stderr.txt");
  int r = mkdir_main (3, bad);
  fflush (stderr);
  dup2 (saved, 2);
  CHECK_INT (r, EXIT_FAILURE);
  char *e = read_file ("stderr.txt");
  CHECK_STR (e, "mkdir: cannot create directory 'alpha': File exists\n");
  free (e);
  CHECK (IS_DIR ("beta"));
}

TEST (main_umask_left_unchanged_without_p_or_m)
{
  umask (077);
  char *argv[] = { (char *) "mkdir", (char *) "-v", (char *) "solo", NULL };
  capture (stdout, "stdout.txt");
  CHECK_INT (mkdir_main (3, argv), 0);
  CHECK_INT (cur_umask (), 077);
  CHECK_INT (PERM ("solo"), 0700);
}

TEST (main_umask_set_to_umask_self)
{
  umask (007);
  /* a writable operand: mkdir -p edits it in place while scanning */
  char op[] = "x/y";
  char *argv[] = { (char *) "mkdir", (char *) "-p", op, NULL };
  char start[4096];
  CHECK (getcwd (start, sizeof start));
  CHECK_INT (mkdir_main (3, argv), 0);
  CHECK_INT (cur_umask (), 007);
  /* main may leave the working directory in an ancestor (it exits next) */
  CHECK_INT (chdir (start), 0);
  CHECK_INT (PERM ("x/y"), 0770);
  optind = 0;
  umask (077);
  char *argv2[] = { (char *) "mkdir", (char *) "-m", (char *) "640", (char *) "z", NULL };
  CHECK_INT (mkdir_main (4, argv2), 0);
  CHECK_INT (cur_umask (), 077 & ~0640);
  CHECK_INT (PERM ("z"), 0640);
}

/* Run mkdir_main with RLIMIT_NOFILE = LIM (stdout/stderr captured).  */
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
      setlocale (LC_ALL, "C");
      umask (027);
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
  char cwd[4096], abs[4200];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (abs, sizeof abs, "%s/absdir", cwd);
  CHECK_INT (LIMITED (3, "-v", "x", "y", abs), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("x") && IS_DIR ("y") && IS_DIR ("absdir"));
  CHECK_INT (PERM ("x"), 0750);
  CHECK_INT (LIMITED (3, "-p", "z", "y", "w"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("z") && IS_DIR ("w"));
}

TEST (main_fd_limit_parents_need_descriptors)
{
  CHECK_INT (LIMITED (3, "-pv", "p/q/r"), 1);
  CHECK_STR (mk_out, "mkdir: created directory 'p'\n");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'p': Too many open files\n");
  CHECK (IS_DIR ("p") && !exists ("p/q"));
  CHECK_INT (LIMITED (4, "-pv", "g/h", "i/j", "k/l"), 1);
  CHECK_STR (mk_out, "mkdir: created directory 'g'\nmkdir: created directory 'g/h'\n");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'i/j': Too many open files\n"
             "mkdir: cannot create directory 'k/l': Too many open files\n");
  CHECK (IS_DIR ("g/h") && !exists ("i") && !exists ("k"));
  CHECK_INT (LIMITED (5, "-pv", "w/x/y/z", "w/k"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'w'\nmkdir: created directory 'w/x'\n"
             "mkdir: created directory 'w/x/y'\nmkdir: created directory 'w/x/y/z'\n"
             "mkdir: created directory 'w/k'\n");
}

/* Pinned 9.11 behaviour (see the visible test): with an explicit -m whose
   permission bits the umask could clear, mkdir reopens the new directory and
   reports a failed reopen as "cannot create directory".  */
TEST (main_fd_limit_mode_reports_created_dir_as_failure)
{
  int rc = LIMITED (3, "-v", "-m", "750", "md");
  if (UNIT_IS_GNU)
    {
      CHECK_INT (rc, 1);
      CHECK_STR (mk_out, "mkdir: created directory 'md'\n");
      CHECK_STR (mk_err, "mkdir: cannot create directory 'md': Too many open files\n");
    }
  CHECK (IS_DIR ("md"));
  CHECK_INT (PERM ("md"), 0750);
  CHECK_INT (LIMITED (3, "-m", "ugo=", "me"), 0);
  CHECK_STR (mk_err, "");
  CHECK_INT (PERM ("me"), 0);
}
