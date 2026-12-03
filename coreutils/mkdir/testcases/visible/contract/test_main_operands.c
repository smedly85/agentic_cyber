/* Contract "main" (mkdir_main), checkpoint 000 behaviour: operands in order,
   default mode under many umasks, every per-operand failure and its exact
   diagnostic, path forms, byte-string names, "--" and "-", option errors
   before any mutation, and exit status / stdout / stderr including when
   stdout or stderr is unusable.  Adapted from visible/unit/test_mkdir_main.c,
   asserting only what main.md promises.  */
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

/* main with stdout / stderr replaced: "closed", or a path to open for
   writing; NULL keeps the capture file.  */
static char const *mk_stdout_to, *mk_stderr_to;

static void
redirect (int fd, char const *to)
{
  if (!to)
    return;
  if (strcmp (to, "closed") == 0)
    close (fd);
  else
    {
      int f = open (to, O_WRONLY);
      if (f < 0)
        UNIT_EXIT (77);
      dup2 (f, fd);
      close (f);
    }
}

static int
run_redirected (char const *const *args)
{
  char outp[64], errp[64];
  mk_paths (outp, errp, sizeof outp);
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      capture (stdout, outp);
      capture (stderr, errp);
      redirect (STDOUT_FILENO, mk_stdout_to);
      redirect (STDERR_FILENO, mk_stderr_to);
      int in = open ("/dev/null", O_RDONLY);
      if (in >= 0 && in != STDIN_FILENO)
        {
          dup2 (in, STDIN_FILENO);
          close (in);
        }
      int n = 0;
      while (args[n])
        n++;
      char **argv = calloc (n + 2, sizeof *argv);
      argv[0] = strdup ("mkdir");
      for (int i = 0; i < n; i++)
        argv[i + 1] = strdup (args[i]);
      setenv ("LC_ALL", "C", 1);
      umask (mk_umask);
      exit (mkdir_main (n + 1, argv));
    }
  int w;
  waitpid (p, &w, 0);
  mk_collect (outp, errp);
  if (WIFEXITED (w) && WEXITSTATUS (w) == 77)
    SKIP ("cannot open %s", mk_stdout_to ? mk_stdout_to : mk_stderr_to);
  return WIFEXITED (w) ? WEXITSTATUS (w) : 128 + WTERMSIG (w);
}
#define MKR(...) run_redirected ((char const *const[]) { __VA_ARGS__, NULL })

/* ---------- success ---------- */

CONTRACT_TEST (main_one_operand_quiet_success, "main", "")
{
  mk_umask = 022;
  CHECK_INT (MK ("solo"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("solo"));
  CHECK_MODE (PERM ("solo"), 0755);
  CHECK_INT (count_entries ("."), 1);
  CHECK_INT (count_entries ("solo"), 0);
}

CONTRACT_TEST (main_default_mode_per_umask, "main", "")
{
  static mode_t const um[] = { 0, 02, 022, 027, 077, 0222, 0700, 0005, 0777 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      char name[16];
      snprintf (name, sizeof name, "u%03o", (unsigned) um[i]);
      mk_umask = um[i];
      CHECK_INT (MK (name), 0);
      CHECK_STR (mk_err, "");
      CHECK_MODE (PERM (name), 0777 & ~um[i]);
      chmod (name, 0700);
    }
  CHECK_INT (count_entries ("."), 9);
}

CONTRACT_TEST (main_many_operands_in_order, "main", "")
{
  mk_umask = 022;
  /* each operand may need the ones before it */
  CHECK_INT (MK ("p", "p/q", "p/q/r", "s", "p/t", "s/u"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("p/q/r") && IS_DIR ("p/t") && IS_DIR ("s/u"));
  CHECK_INT (count_entries ("."), 2);
  CHECK_INT (count_entries ("p"), 2);
  /* the reverse order fails for the ones whose parent comes later */
  CHECK_INT (MK ("w/x", "w"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'w/x': No such file or directory\n");
  CHECK (IS_DIR ("w") && !exists ("w/x"));
}

CONTRACT_TEST (main_hundreds_of_operands, "main", "")
{
  mk_umask = 027;
  enum { N = 300 };
  char const *args[N + 1];
  char names[N][8];
  for (int i = 0; i < N; i++)
    {
      snprintf (names[i], sizeof names[i], "n%03d", i);
      args[i] = names[i];
    }
  args[N] = NULL;
  CHECK_INT (run_mk_v (args), 0);
  CHECK_STR (mk_err, "");
  CHECK_INT (count_entries ("."), N);
  CHECK_MODE (PERM ("n299"), 0750);
}

/* ---------- failures ---------- */

CONTRACT_TEST (main_existing_entries_fail, "main", "")
{
  make_dir ("dir", 0700);
  write_file ("file", "x", 0644);
  CHECK (symlink ("dir", "ldir") == 0);
  CHECK (symlink ("nowhere", "dang") == 0);
  CHECK (mkfifo ("fifo", 0600) == 0);
  mk_umask = 022;
  CHECK_INT (MK ("dir", "file", "ldir", "dang", "fifo", "dir/", "."), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'dir': File exists\n"
             "mkdir: cannot create directory 'file': File exists\n"
             "mkdir: cannot create directory 'ldir': File exists\n"
             "mkdir: cannot create directory 'dang': File exists\n"
             "mkdir: cannot create directory 'fifo': File exists\n"
             "mkdir: cannot create directory 'dir/': File exists\n"
             "mkdir: cannot create directory '.': File exists\n");
  CHECK_MODE (PERM ("dir"), 0700);
  CHECK (!exists ("nowhere"));
  CHECK_INT (count_entries ("dir"), 0);
  CHECK_INT (count_entries ("."), 5);
}

CONTRACT_TEST (main_failures_do_not_stop_later_operands, "main", "")
{
  make_dir ("taken", 0755);
  write_file ("f", "", 0644);
  mk_umask = 022;
  CHECK_INT (MK ("a", "taken", "b", "missing/c", "d", "f/e", "g", "g"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'taken': File exists\n"
             "mkdir: cannot create directory 'missing/c': No such file or directory\n"
             "mkdir: cannot create directory 'f/e': Not a directory\n"
             "mkdir: cannot create directory 'g': File exists\n");
  CHECK (IS_DIR ("a") && IS_DIR ("b") && IS_DIR ("d") && IS_DIR ("g"));
  CHECK (!exists ("missing"));
  /* the last operand failing alone also gives 1; all succeeding gives 0 */
  CHECK_INT (MK ("h", "taken"), 1);
  CHECK_INT (MK ("i", "j"), 0);
  CHECK_STR (mk_err, "");
}

CONTRACT_TEST (main_ancestor_problems, "main", "")
{
  write_file ("f", "", 0644);
  CHECK (symlink ("gone", "dang") == 0);
  CHECK (symlink ("loop", "loop") == 0);
  CHECK_INT (MK ("no/x", "no/x/y", "f/x", "f/x/y", "dang/x", "loop/x"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'no/x': No such file or directory\n"
             "mkdir: cannot create directory 'no/x/y': No such file or directory\n"
             "mkdir: cannot create directory 'f/x': Not a directory\n"
             "mkdir: cannot create directory 'f/x/y': Not a directory\n"
             "mkdir: cannot create directory 'dang/x': No such file or directory\n"
             "mkdir: cannot create directory 'loop/x': Too many levels of symbolic links\n");
  CHECK (!exists ("no") && !exists ("gone"));
}

CONTRACT_TEST (main_permission_denied, "main", "")
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  make_dir ("ro", 0555);
  make_dir ("nox", 0700);
  make_dir ("nox/in", 0700);
  chmod ("nox", 0600);
  CHECK_INT (MK ("ro/x", "nox/x", "nox/in/x", "ok"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'ro/x': Permission denied\n"
             "mkdir: cannot create directory 'nox/x': Permission denied\n"
             "mkdir: cannot create directory 'nox/in/x': Permission denied\n");
  CHECK (IS_DIR ("ok"));
  CHECK_INT (count_entries ("ro"), 0);
  chmod ("nox", 0700);
  CHECK_INT (count_entries ("nox"), 1);
}

CONTRACT_TEST (main_reports_mkdir_errno, "main", "")
{
  contract_fault_mkdir ("full", ENOSPC, 0);
  CHECK_INT (MK ("before", "full", "after"), 1);
  contract_fault_clear ();
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'full': No space left on device\n");
  CHECK (IS_DIR ("before") && IS_DIR ("after") && !exists ("full"));
  contract_fault_mkdir ("r2", EROFS, 0);
  CHECK_INT (MK ("r1", "r2", "r3"), 1);
  contract_fault_clear ();
  CHECK_STR (mk_err, "mkdir: cannot create directory 'r2': Read-only file system\n");
  CHECK (IS_DIR ("r1") && !exists ("r2") && IS_DIR ("r3"));
}

/* ---------- path forms ---------- */

CONTRACT_TEST (main_path_forms, "main", "")
{
  mk_umask = 022;
  CHECK_INT (MK ("d1/", "d2//", "./d3", "d1/../d4", ".//d5/", "d2/./d6"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("d1") && IS_DIR ("d2") && IS_DIR ("d3") && IS_DIR ("d4")
         && IS_DIR ("d5") && IS_DIR ("d2/d6"));
  CHECK_INT (count_entries ("."), 5);
  CHECK_INT (MK (".", "..", "/", ""), 1);
  CHECK_STR (mk_err,
             "mkdir: cannot create directory '.': File exists\n"
             "mkdir: cannot create directory '..': File exists\n"
             "mkdir: cannot create directory '/': File exists\n"
             "mkdir: cannot create directory '': No such file or directory\n");
}

CONTRACT_TEST (main_absolute_and_relative_operands, "main", "")
{
  mk_umask = 022;
  remember_cwd ();
  char a1[4200], a2[4200];
  snprintf (a1, sizeof a1, "%s/abs", test_dir);
  snprintf (a2, sizeof a2, "%s/abs/inner", test_dir);
  CHECK_INT (MK (a1, "rel", a2, "rel/two"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("abs/inner") && IS_DIR ("rel/two"));
  CHECK_INT (count_entries ("."), 2);
  CHECK_INT (MK (a1), 1);
  char want[4400];
  snprintf (want, sizeof want, "mkdir: cannot create directory '%s': File exists\n", a1);
  CHECK_STR (mk_err, want);
  /* a failing relative operand does not stop the absolute ones after it */
  char a3[4200];
  snprintf (a3, sizeof a3, "%s/after", test_dir);
  CHECK_INT (MK ("rel", a3), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'rel': File exists\n");
  CHECK (IS_DIR ("after"));
}

CONTRACT_TEST (main_symlinked_ancestor_traversed, "main", "")
{
  mk_umask = 022;
  make_dir ("target", 0755);
  CHECK (symlink ("target", "alias") == 0);
  CHECK_INT (MK ("alias/made", "alias/made/deeper"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("target/made/deeper"));
  CHECK (S_ISLNK (file_mode ("alias")));
}

CONTRACT_TEST (main_long_names, "main", "")
{
  mk_umask = 022;
  char longc[301];
  memset (longc, 'z', 300);
  longc[300] = '\0';
  CHECK_INT (MK (longc), 1);
  char want[512];
  snprintf (want, sizeof want, "mkdir: cannot create directory '%s': File name too long\n", longc);
  CHECK_STR (mk_err, want);
  /* a 3000-byte relative name below PATH_MAX works */
  char path[4096] = "";
  for (int i = 0; i < 30; i++)
    {
      char comp[100];
      memset (comp, '0' + i % 10, 99);
      comp[99] = '\0';
      if (i)
        strcat (path, "/");
      strcat (path, comp);
      make_dir (path, 0755);
    }
  strcat (path, "/end");
  CHECK_INT (MK (path), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR (path));
}

CONTRACT_TEST (main_byte_string_names, "main", "")
{
  mk_umask = 022;
  CHECK_INT (MK ("\xff\xfe\xfd", "\xc3\xa9t\xc3\xa9", "sp ace", "q$u*o?te", "tab\there", "car\rret"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("\xff\xfe\xfd") && IS_DIR ("\xc3\xa9t\xc3\xa9") && IS_DIR ("sp ace")
         && IS_DIR ("q$u*o?te") && IS_DIR ("tab\there") && IS_DIR ("car\rret"));
  CHECK_INT (MK ("sp ace", "q$u*o?te"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'sp ace': File exists\n"
             "mkdir: cannot create directory 'q$u*o?te': File exists\n");
  CHECK_INT (MK ("\xff\xfe\xfd"), 1);
  CHECK (strncmp (mk_err, "mkdir: cannot create directory '", 32) == 0);
}

/* ---------- "--", "-" and option errors ---------- */

CONTRACT_TEST (main_double_dash_and_lone_dash, "main", "")
{
  mk_umask = 022;
  CHECK_INT (MK ("--", "-k", "--long", "-", "--"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("-k") && IS_DIR ("--long") && IS_DIR ("-") && IS_DIR ("--"));
  CHECK_INT (count_entries ("."), 4);
  /* "--" after an operand; a lone "-" without "--" */
  CHECK_INT (MK ("first", "--", "-x"), 0);
  CHECK (IS_DIR ("first") && IS_DIR ("-x"));
  CHECK_INT (MK ("-", "second"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory '-': File exists\n");
  CHECK (IS_DIR ("second"));
}

CONTRACT_TEST (main_missing_operand_forms, "main", "")
{
  static char const *const want = "mkdir: missing operand\n" TRY;
  CHECK_INT (MK0 (), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, want);
  CHECK_INT (MK ("--"), 1);
  CHECK_STR (mk_err, want);
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (main_unknown_options_create_nothing, "main", "")
{
  static char const *const opts[] = { "-x", "--bogus", "-q", "--frob=1", "-k" };
  for (size_t i = 0; i < sizeof opts / sizeof *opts; i++)
    {
      /* before, between and after operands */
      CHECK_INT (MK (opts[i], "o1"), 1);
      CHECK_STR (mk_out, "");
      CHECK (strncmp (mk_err, "mkdir: ", 7) == 0);
      CHECK (ends_with (mk_err, "\n" TRY) || strcmp (mk_err, TRY) == 0);
      CHECK_INT (MK ("o1", opts[i], "o2"), 1);
      CHECK (ends_with (mk_err, TRY));
      CHECK_INT (MK ("o1", "o2/o3", opts[i]), 1);
      CHECK (strncmp (mk_err, "mkdir: ", 7) == 0);
      CHECK (ends_with (mk_err, TRY));
      CHECK_INT (count_entries ("."), 0);
    }
  /* an unknown option with no operand is still an error */
  CHECK_INT (MK ("-x"), 1);
  CHECK (ends_with (mk_err, TRY));
}

/* ---------- unusable stdout / stderr ---------- */

CONTRACT_TEST (main_stdout_unused, "main", "")
{
  mk_umask = 022;
  mk_stdout_to = "/dev/full";
  CHECK_INT (MKR ("full1", "full2"), 0);
  CHECK (IS_DIR ("full1") && IS_DIR ("full2"));
  mk_stdout_to = "closed";
  CHECK_INT (MKR ("closed1"), 0);
  CHECK (IS_DIR ("closed1"));
  CHECK_STR (mk_err, "");
}

CONTRACT_TEST (main_stderr_unusable_still_fails_and_continues, "main", "")
{
  mk_umask = 022;
  make_dir ("there", 0755);
  mk_stderr_to = "closed";
  CHECK_INT (MKR ("there", "made1"), 1);
  CHECK (IS_DIR ("made1"));
  CHECK_INT (MKR ("made2"), 0);
  mk_stderr_to = "/dev/full";
  CHECK_INT (MKR ("there", "made3"), 1);
  CHECK (IS_DIR ("made3"));
  CHECK_INT (MKR ("-x", "never"), 1);
  CHECK (!exists ("never"));
}
