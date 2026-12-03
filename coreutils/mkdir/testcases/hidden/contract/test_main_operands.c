/* Hidden duals of visible/contract/test_main_operands.c: the same behaviour
   with other names, umasks, errnos and expected answers.  */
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

CONTRACT_TEST (main_one_operand_quiet_success, "main", "")
{
  mk_umask = 077;
  CHECK_INT (MK ("only.dir"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("only.dir"));
  CHECK_MODE (PERM ("only.dir"), 0700);
  CHECK_INT (count_entries ("."), 1);
  CHECK_INT (count_entries ("only.dir"), 0);
}

CONTRACT_TEST (main_default_mode_per_umask, "main", "")
{
  static mode_t const um[] = { 01, 007, 020, 0123, 0456, 0333, 0770, 0076 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      char name[16];
      snprintf (name, sizeof name, "mask_%zu", i);
      mk_umask = um[i];
      CHECK_INT (MK (name), 0);
      CHECK_STR (mk_err, "");
      CHECK_MODE (PERM (name), 0777 & ~um[i]);
      chmod (name, 0700);
    }
  CHECK_INT (count_entries ("."), 8);
}

CONTRACT_TEST (main_many_operands_in_order, "main", "")
{
  mk_umask = 002;
  CHECK_INT (MK ("root", "root/l", "root/r", "root/l/ll", "root/r/rr", "z"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("root/l/ll") && IS_DIR ("root/r/rr") && IS_DIR ("z"));
  CHECK_MODE (PERM ("root/l/ll"), 0775);
  CHECK_INT (count_entries ("root"), 2);
  CHECK_INT (MK ("k/j/i", "k/j", "k"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'k/j/i': No such file or directory\n"
             "mkdir: cannot create directory 'k/j': No such file or directory\n");
  CHECK (IS_DIR ("k") && !exists ("k/j"));
}

CONTRACT_TEST (main_hundreds_of_operands, "main", "")
{
  mk_umask = 0;
  enum { N = 512 };
  char const *args[N + 1];
  char names[N][12];
  for (int i = 0; i < N; i++)
    {
      snprintf (names[i], sizeof names[i], "item-%04d", N - i);
      args[i] = names[i];
    }
  args[N] = NULL;
  CHECK_INT (run_mk_v (args), 0);
  CHECK_STR (mk_err, "");
  CHECK_INT (count_entries ("."), N);
  CHECK_MODE (PERM ("item-0001"), 0777);
}

CONTRACT_TEST (main_existing_entries_fail, "main", "")
{
  make_dir ("folder", 0751);
  write_file ("doc", "zz", 0600);
  CHECK (symlink ("folder", "folder-link") == 0);
  CHECK (symlink ("/nonexistent-target-xyz", "abs-dangling") == 0);
  CHECK (mkfifo ("chan", 0640) == 0);
  mk_umask = 077;
  CHECK_INT (MK ("chan", "folder//", "abs-dangling", "..", "doc", "folder-link", "folder"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'chan': File exists\n"
             "mkdir: cannot create directory 'folder//': File exists\n"
             "mkdir: cannot create directory 'abs-dangling': File exists\n"
             "mkdir: cannot create directory '..': File exists\n"
             "mkdir: cannot create directory 'doc': File exists\n"
             "mkdir: cannot create directory 'folder-link': File exists\n"
             "mkdir: cannot create directory 'folder': File exists\n");
  CHECK_MODE (PERM ("folder"), 0751);
  CHECK (!exists ("/nonexistent-target-xyz"));
  CHECK_INT (count_entries ("."), 5);
}

CONTRACT_TEST (main_failures_do_not_stop_later_operands, "main", "")
{
  make_dir ("busy", 0700);
  write_file ("blob", "", 0600);
  mk_umask = 027;
  CHECK_INT (MK ("blob/x", "u1", "ghost/y", "busy", "u2", "u2", "u3"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'blob/x': Not a directory\n"
             "mkdir: cannot create directory 'ghost/y': No such file or directory\n"
             "mkdir: cannot create directory 'busy': File exists\n"
             "mkdir: cannot create directory 'u2': File exists\n");
  CHECK (IS_DIR ("u1") && IS_DIR ("u2") && IS_DIR ("u3"));
  CHECK_MODE (PERM ("u3"), 0750);
  CHECK_INT (MK ("busy", "u4"), 1);
  CHECK (IS_DIR ("u4"));
  CHECK_INT (MK ("u5"), 0);
  CHECK_STR (mk_err, "");
}

CONTRACT_TEST (main_ancestor_problems, "main", "")
{
  make_dir ("top", 0755);
  write_file ("top/data", "", 0644);
  CHECK (symlink ("../gone", "top/stale") == 0);
  CHECK (symlink ("self", "self") == 0);
  CHECK_INT (MK ("top/data/a", "self/a/b", "top/stale/q", "top/none/a/b", "top/data/a/b"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'top/data/a': Not a directory\n"
             "mkdir: cannot create directory 'self/a/b': Too many levels of symbolic links\n"
             "mkdir: cannot create directory 'top/stale/q': No such file or directory\n"
             "mkdir: cannot create directory 'top/none/a/b': No such file or directory\n"
             "mkdir: cannot create directory 'top/data/a/b': Not a directory\n");
  CHECK_INT (count_entries ("top"), 2);
}

CONTRACT_TEST (main_permission_denied, "main", "")
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  make_dir ("rx-only", 0700);
  make_dir ("rx-only/sub", 0700);
  chmod ("rx-only", 0500);
  make_dir ("w-only", 0700);
  chmod ("w-only", 0200);
  CHECK_INT (MK ("fine", "w-only/x", "rx-only/new", "rx-only/sub/ok"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'w-only/x': Permission denied\n"
             "mkdir: cannot create directory 'rx-only/new': Permission denied\n");
  CHECK (IS_DIR ("fine") && IS_DIR ("rx-only/sub/ok"));
  CHECK_INT (count_entries ("rx-only"), 1);
  chmod ("w-only", 0700);
  CHECK_INT (count_entries ("w-only"), 0);
  chmod ("rx-only", 0700);
}

CONTRACT_TEST (main_reports_mkdir_errno, "main", "")
{
  contract_fault_mkdir ("quota", EDQUOT, 0);
  CHECK_INT (MK ("quota", "q2"), 1);
  contract_fault_clear ();
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'quota': Disk quota exceeded\n");
  CHECK (IS_DIR ("q2") && !exists ("quota"));
  contract_fault_mkdir ("deep", EMLINK, 0);
  CHECK_INT (MK ("q2/deep", "q2/deeper"), 1);
  contract_fault_clear ();
  CHECK_STR (mk_err, "mkdir: cannot create directory 'q2/deep': Too many links\n");
  CHECK (IS_DIR ("q2/deeper") && !exists ("q2/deep"));
}

CONTRACT_TEST (main_path_forms, "main", "")
{
  mk_umask = 077;
  CHECK_INT (MK ("./x///", "x/./y/", "x/../w", "x//y//z", "./x/y/../v"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("x/y/z") && IS_DIR ("w") && IS_DIR ("x/v"));
  CHECK_MODE (PERM ("x/y/z"), 0700);
  CHECK_INT (count_entries ("."), 2);
  CHECK_INT (MK ("", "x/..", "//", "./."), 1);
  CHECK_STR (mk_err,
             "mkdir: cannot create directory '': No such file or directory\n"
             "mkdir: cannot create directory 'x/..': File exists\n"
             "mkdir: cannot create directory '//': File exists\n"
             "mkdir: cannot create directory './.': File exists\n");
}

CONTRACT_TEST (main_absolute_and_relative_operands, "main", "")
{
  mk_umask = 002;
  remember_cwd ();
  char a1[4200], a2[4200];
  snprintf (a1, sizeof a1, "%s/rel1/abs-in-rel", test_dir);
  snprintf (a2, sizeof a2, "%s//abs2/", test_dir);
  CHECK_INT (MK ("rel1", a1, a2, "abs2/rel2"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("rel1/abs-in-rel") && IS_DIR ("abs2/rel2"));
  CHECK_MODE (PERM ("abs2"), 0775);
  CHECK_INT (count_entries ("."), 2);
  CHECK_INT (MK (a2), 1);
  char want[4400];
  snprintf (want, sizeof want, "mkdir: cannot create directory '%s': File exists\n", a2);
  CHECK_STR (mk_err, want);
  /* a failing relative operand does not stop the absolute ones after it */
  char a3[4200], a4[4200];
  snprintf (a3, sizeof a3, "%s/abs2/tail", test_dir);
  snprintf (a4, sizeof a4, "%s/tail2", test_dir);
  CHECK_INT (MK ("nowhere/x", a3, a4), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'nowhere/x': No such file or directory\n");
  CHECK (IS_DIR ("abs2/tail") && IS_DIR ("tail2"));
}

CONTRACT_TEST (main_symlinked_ancestor_traversed, "main", "")
{
  mk_umask = 077;
  make_dir ("vol", 0700);
  make_dir ("vol/data", 0700);
  CHECK (symlink ("vol/data", "current") == 0);
  CHECK (symlink ("current", "cur2") == 0);
  CHECK_INT (MK ("cur2/2026", "current/2026/12"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("vol/data/2026/12"));
  CHECK_MODE (PERM ("vol/data/2026"), 0700);
  CHECK (S_ISLNK (file_mode ("current")) && S_ISLNK (file_mode ("cur2")));
}

CONTRACT_TEST (main_long_names, "main", "")
{
  mk_umask = 077;
  char longc[300];
  memset (longc, 'M', 256);
  longc[256] = '\0';
  char op[300];
  snprintf (op, sizeof op, "%s/", longc);
  CHECK_INT (MK ("ok", op), 1);
  char want[512];
  snprintf (want, sizeof want, "mkdir: cannot create directory '%s': File name too long\n", op);
  CHECK_STR (mk_err, want);
  CHECK (IS_DIR ("ok"));
  char path[4096] = "";
  for (int i = 0; i < 18; i++)
    {
      char comp[201];
      memset (comp, 'a' + i, 200);
      comp[200] = '\0';
      if (i)
        strcat (path, "/");
      strcat (path, comp);
      make_dir (path, 0700);
    }
  strcat (path, "/last-one");
  CHECK_INT (MK (path), 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM (path), 0700);
}

CONTRACT_TEST (main_byte_string_names, "main", "")
{
  mk_umask = 027;
  CHECK_INT (MK ("\xc0\xaf", "\xe6\x97\xa5\xe6\x9c\xac", "a,b;c", "brace{1}", "new\nline", "col\tumn"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("\xc0\xaf") && IS_DIR ("\xe6\x97\xa5\xe6\x9c\xac") && IS_DIR ("a,b;c")
         && IS_DIR ("brace{1}") && IS_DIR ("new\nline") && IS_DIR ("col\tumn"));
  CHECK_MODE (PERM ("\xc0\xaf"), 0750);
  CHECK_INT (MK ("brace{1}", "a,b;c/x/y"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'brace{1}': File exists\n"
             "mkdir: cannot create directory 'a,b;c/x/y': No such file or directory\n");
  CHECK_INT (MK ("\xe6\x97\xa5\xe6\x9c\xac"), 1);
  CHECK (strncmp (mk_err, "mkdir: cannot create directory '", 32) == 0);
}

CONTRACT_TEST (main_double_dash_and_lone_dash, "main", "")
{
  mk_umask = 077;
  CHECK_INT (MK ("--", "--", "-", "-k", "--frob=7"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("--") && IS_DIR ("-") && IS_DIR ("-k") && IS_DIR ("--frob=7"));
  CHECK_MODE (PERM ("-k"), 0700);
  CHECK_INT (count_entries ("."), 4);
  CHECK_INT (MK ("lead", "--", "-z", "--"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory '--': File exists\n");
  CHECK (IS_DIR ("lead") && IS_DIR ("-z"));
  CHECK_INT (MK ("tail", "-"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory '-': File exists\n");
  CHECK (IS_DIR ("tail"));
}

CONTRACT_TEST (main_missing_operand_forms, "main", "")
{
  static char const *const want = "mkdir: missing operand\n" TRY;
  mk_umask = 0;
  CHECK_INT (MK ("--"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, want);
  CHECK_INT (MK0 (), 1);
  CHECK_STR (mk_err, want);
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (main_unknown_options_create_nothing, "main", "")
{
  static char const *const opts[] = { "-Q", "--no-such-option", "-y", "--zzz=on", "-1" };
  for (size_t i = 0; i < sizeof opts / sizeof *opts; i++)
    {
      CHECK_INT (MK ("w1", opts[i]), 1);
      CHECK_STR (mk_out, "");
      CHECK (strncmp (mk_err, "mkdir: ", 7) == 0);
      CHECK (ends_with (mk_err, TRY));
      CHECK_INT (MK (opts[i], "w1/w2", "w3"), 1);
      CHECK (ends_with (mk_err, TRY));
      CHECK_INT (MK ("w4", "w5", opts[i], "w6"), 1);
      CHECK (strncmp (mk_err, "mkdir: ", 7) == 0);
      CHECK (ends_with (mk_err, TRY));
      CHECK_INT (count_entries ("."), 0);
    }
  CHECK_INT (MK ("--no-such-option"), 1);
  CHECK (ends_with (mk_err, TRY));
}

CONTRACT_TEST (main_stdout_unused, "main", "")
{
  mk_umask = 077;
  mk_stdout_to = "closed";
  CHECK_INT (MKR ("c1", "c2", "c3"), 0);
  CHECK (IS_DIR ("c1") && IS_DIR ("c3"));
  CHECK_STR (mk_err, "");
  mk_stdout_to = "/dev/full";
  CHECK_INT (MKR ("f1"), 0);
  CHECK (IS_DIR ("f1"));
  CHECK_MODE (PERM ("f1"), 0700);
}

CONTRACT_TEST (main_stderr_unusable_still_fails_and_continues, "main", "")
{
  mk_umask = 077;
  write_file ("plainfile", "", 0600);
  mk_stderr_to = "/dev/full";
  CHECK_INT (MKR ("plainfile/x", "ok1", "plainfile"), 1);
  CHECK (IS_DIR ("ok1"));
  CHECK_INT (MKR ("ok2", "ok3"), 0);
  mk_stderr_to = "closed";
  CHECK_INT (MKR ("ok4", "plainfile"), 1);
  CHECK (IS_DIR ("ok4"));
  CHECK_INT (MKR ("ok5", "--bogus"), 1);
  CHECK (!exists ("ok5"));
}
