/* savewd.c (gnulib): savewd_process_files (hidden dual of
   test_savewd_process.c) -- which files are acted on in which order and in
   which savewd state, when the working directory is restored (only before
   a relative name), the maximum exit status, ignored restore failures, and
   the forking mode (child statuses, delegation skips, signals).  */
#include <config.h>
#include <unistd.h>
#ifdef UNIT_COVERAGE
extern void __gcov_dump (void);
# define _exit(s) (__gcov_dump (), _exit (s))
#endif
#include "savewd.c"
#undef _exit
#include "unit.h"
#include "test_mkdirp_util.h"

SIGNATURE (savewd_process_files, int, int, char **,
           int (*) (char *, struct savewd *, void *), void *);

/* Log of act() calls in BASE/.log (O_APPEND, so a child's calls are
   recorded too): "<file> <state> <cwd==BASE> <pid==parent>".  */
static pid_t parent;

struct opts
{
  int chdir_into;        /* act chdirs (via savewd_chdir) into its file name */
  int status[10];        /* value act returns for a file whose base name
                            starts with digit i */
  void *cookie;
};

static void
log_line (char const *f, struct savewd *wd, char const *extra)
{
  char line[512];
  int n = snprintf (line, sizeof line, "%s %d %d %d%s\n", f, (int) wd->state,
                    cwd_is (BASE), getpid () == parent, extra);
  int fd = open (in_base (".log"), O_WRONLY | O_CREAT | O_APPEND, 0600);
  if (fd < 0 || write (fd, line, n) != n)
    UNIT_FAIL ("log: %s", strerror (errno));
  close (fd);
}

static int
act (char *file, struct savewd *wd, void *options)
{
  struct opts *o = options;
  CHECK (o->cookie == o);
  log_line (file, wd, "");
  char const *base = strrchr (file, '/');
  base = base ? base + 1 : file;
  int st = o->status[base[0] - '0'];
  if (o->chdir_into && file[0] != '/')
    {
      int r = savewd_chdir (wd, file, 0, NULL);
      if (r == -2)
        {
          log_line (file, wd, " delegated");
          return 0;
        }
      CHECK_INT (r, 0);
    }
  return st;
}

static char *
log_text (void)
{
  char *s = read_file (in_base (".log"));
  return s ? s : strdup ("");
}

static int
cmp_line (void const *a, void const *b)
{
  return strcmp (*(char *const *) a, *(char *const *) b);
}

static char *
sorted_lines (char const *text)
{
  char *copy = strdup (text), *lines[64], *save;
  int n = 0;
  for (char *l = strtok_r (copy, "\n", &save); l && n < 64;
       l = strtok_r (NULL, "\n", &save))
    lines[n++] = l;
  qsort (lines, n, sizeof *lines, cmp_line);
  char *out = calloc (1, strlen (text) + 2);
  for (int i = 0; i < n; i++)
    strcat (strcat (out, lines[i]), "\n");
  return out;
}

static void
setup (void)
{
  base_init ();
  parent = getpid ();
}

TEST (process_no_files)
{
  setup ();
  char f[] = "9";
  char *files[] = { f };
  struct opts o = { .status = { [9] = 4 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (0, files, act, &o), 0);
  CHECK_STR (log_text (), "");
}

TEST (process_single_relative_acts_after_finish)
{
  setup ();
  make_dir ("5", 0700);
  char f5[] = "5";
  char *files[] = { f5 };
  struct opts o = { .chdir_into = 1, .status = { [5] = 4 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (1, files, act, &o), 4);
  char want[64];
  snprintf (want, sizeof want, "5 %d 1 1\n", FINAL_STATE);
  CHECK_STR (log_text (), want);
  CHECK (cwd_is (in_base ("5")));
}

TEST (process_relative_names_restore_between)
{
  setup ();
  make_dir ("3", 0700);
  make_dir ("6", 0700);
  make_dir ("1", 0700);
  make_dir ("8", 0700);
  char f3[] = "3", f6[] = "6", f1[] = "1", f8[] = "8";
  char *files[] = { f3, f6, f1, f8 };
  struct opts o = { .chdir_into = 1,
                    .status = { [3] = 2, [6] = 5, [1] = 0, [8] = 3 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (4, files, act, &o), 5);
  char want[128];
  snprintf (want, sizeof want, "3 %d 1 1\n6 %d 1 1\n1 %d 1 1\n8 %d 1 1\n",
            INITIAL_STATE, FD_STATE, FD_STATE, FINAL_STATE);
  CHECK_STR (log_text (), want);
}

TEST (process_all_absolute_all_after_finish)
{
  setup ();
  make_dir ("4", 0700);
  make_dir ("7", 0700);
  make_dir ("2", 0700);
  char *files[] = { strdup (in_base ("4")), strdup (in_base ("7")),
                    strdup (in_base ("2")) };
  struct opts o = { .status = { [4] = 3, [7] = 1, [2] = 2 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (3, files, act, &o), 3);
  char want[13000];
  snprintf (want, sizeof want, "%s %d 1 1\n%s %d 1 1\n%s %d 1 1\n",
            files[0], FINAL_STATE, files[1], FINAL_STATE,
            files[2], FINAL_STATE);
  CHECK_STR (log_text (), want);
}

TEST (process_absolute_then_relative)
{
  setup ();
  make_dir ("6", 0700);
  char f6[] = "6";
  char *files[] = { strdup (in_base ("2")), f6 };
  struct opts o = { .chdir_into = 1, .status = { [2] = 1, [6] = 4 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (2, files, act, &o), 4);
  char want[9000];
  snprintf (want, sizeof want, "%s %d 1 1\n6 %d 1 1\n",
            files[0], INITIAL_STATE, FINAL_STATE);
  CHECK_STR (log_text (), want);
}

TEST (process_relative_then_absolute_no_restore)
{
  setup ();
  make_dir ("7", 0700);
  char f7[] = "7";
  char *files[] = { f7, strdup (in_base ("3")), strdup (in_base ("4")) };
  struct opts o = { .chdir_into = 1, .status = { [7] = 2, [3] = 1, [4] = 0 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (3, files, act, &o), 2);
  char want[13000];
  snprintf (want, sizeof want, "7 %d 1 1\n%s %d 0 1\n%s %d 0 1\n",
            FINAL_STATE, files[1], FINAL_STATE, files[2], FINAL_STATE);
  CHECK_STR (log_text (), want);
}

TEST (process_absolute_between_relatives_skips_restore)
{
  setup ();
  make_dir ("1", 0700);
  make_dir ("6", 0700);
  char f1[] = "1", f6[] = "6";
  char *files[] = { f1, strdup (in_base ("4")), f6 };
  struct opts o = { .chdir_into = 1, .status = { [1] = 1, [4] = 3, [6] = 2 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (3, files, act, &o), 3);
  char want[9000];
  snprintf (want, sizeof want, "1 %d 1 1\n%s %d 0 1\n6 %d 1 1\n",
            INITIAL_STATE, files[1], FD_POST_CHDIR_STATE, FINAL_STATE);
  CHECK_STR (log_text (), want);
}

TEST (process_status_is_maximum_and_ignores_negative)
{
  setup ();
  char a[] = "4", b[] = "5", c[] = "6", d[] = "7";
  char *files[] = { a, b, c, d };
  struct opts o = { .status = { [4] = -3, [5] = 4, [6] = -8, [7] = 2 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (4, files, act, &o), 4);
  struct opts n = { .status = { [4] = -7, [5] = -1, [6] = -100, [7] = -2 } };
  n.cookie = &n;
  CHECK_INT (savewd_process_files (4, files, act, &n), 0);
}

static int
act_lock_base (char *file, struct savewd *wd, void *options)
{
  (void) options;
  chmod (BASE, 0700);
  log_line (file, wd, "");
  if (strcmp (file, "5") == 0)
    {
      CHECK_INT (savewd_chdir (wd, "5", 0, NULL), 0);
      chmod (BASE, 0400);       /* restoring with fchdir will fail */
      return 3;
    }
  char e[32];
  snprintf (e, sizeof e, "errno=%d", savewd_errno (wd));
  log_line (file, wd, e);
  return 2;
}

TEST (process_restore_failure_is_ignored)
{
  setup ();
  need_non_root ();
  make_dir ("5", 0700);
  char f5[] = "5", f8[] = "8";
  char *files[] = { f5, f8 };
  int st = savewd_process_files (2, files, act_lock_base, NULL);
  chmod (BASE, 0700);
  CHECK_INT (st, 3);
  char want[256];
  snprintf (want, sizeof want, "5 %d 1 1\n8 %d 0 1\n8 %d 0 1errno=%d\n",
            INITIAL_STATE, FINAL_STATE, FINAL_STATE, EACCES);
  CHECK_STR (log_text (), want);
}

TEST (process_forking_child_status_is_collected)
{
  setup ();
  make_dir ("2", 0700);
  make_dir ("3", 0700);
  unreadable_cwd ();
  char f2[] = "2", f3[] = "3";
  char *files[] = { f2, f3 };
  struct opts o = { .chdir_into = 1, .status = { [2] = 7, [3] = 1 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (2, files, act, &o), 7);
  char want[256];
  snprintf (want, sizeof want,
            "2 %d 1 1\n2 %d 1 1 delegated\n3 %d 1 1\n",
            INITIAL_STATE, FORKING_STATE, FINAL_STATE);
  CHECK_STR (log_text (), want);
}

TEST (process_forking_parent_skips_absolute_names)
{
  setup ();
  make_dir ("1", 0700);
  make_dir ("3", 0700);
  unreadable_cwd ();
  char f1[] = "1", f3[] = "3";
  char *abs5 = strdup (in_base ("5"));
  char *files[] = { f1, abs5, f3 };
  struct opts o = { .chdir_into = 1, .status = { [1] = 0, [5] = 8, [3] = 2 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (3, files, act, &o), 8);
  char want[9000];
  snprintf (want, sizeof want,
            "1 %d 1 1\n1 %d 1 1 delegated\n%s %d 0 0\n3 %d 1 1\n",
            INITIAL_STATE, FORKING_STATE, abs5, FORKING_STATE, FINAL_STATE);
  CHECK_STR (sorted_lines (log_text ()), sorted_lines (want));
}

static int
act_child_dies (char *file, struct savewd *wd, void *options)
{
  (void) options;
  int r = savewd_chdir (wd, file, 0, NULL);
  if (r == 0 && wd->state == FORKING_STATE && wd->val.child == 0)
    {
      signal (SIGHUP, SIG_DFL);
      raise (SIGHUP);
    }
  return 0;
}

TEST (process_forking_child_signal_kills_parent)
{
  setup ();
  make_dir ("4", 0700);
  make_dir ("9", 0700);
  unreadable_cwd ();
  char f4[] = "4", f9[] = "9";
  char *files[] = { f4, f9 };
  CHECK_SIGNAL (SIGHUP, savewd_process_files (2, files, act_child_dies, NULL));
}
