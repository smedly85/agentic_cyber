/* savewd.c (gnulib): savewd_process_files -- which files are acted on in
   which order and in which savewd state, when the working directory is
   restored (only before a relative name), the maximum exit status, ignored
   restore failures, and the forking mode (child statuses, delegation skips,
   signals).  */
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

/* Log of act() calls; written to BASE/.log (O_APPEND) so that calls made in
   a child process are recorded too.  One line per call:
   "<file> <state> <cwd==BASE> <pid==parent>".  */
static pid_t parent;

struct opts
{
  int chdir_into;        /* act chdirs (via savewd_chdir) into its file name */
  int status[8];         /* value act returns for file i (by first byte '0'+i) */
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

/* TEXT's lines in sorted order (for logs written by two processes).  */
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
  struct opts o = { 0 };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (0, NULL, act, &o), 0);
  CHECK_STR (log_text (), "");
}

TEST (process_single_relative_acts_after_finish)
{
  setup ();
  make_dir ("0", 0755);
  char f0[] = "0";
  char *files[] = { f0 };
  struct opts o = { .chdir_into = 1, .status = { 3 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (1, files, act, &o), 3);
  /* The last relative name is processed with the wd already finished.  */
  char want[64];
  snprintf (want, sizeof want, "0 %d 1 1\n", FINAL_STATE);
  CHECK_STR (log_text (), want);
  /* Nothing restores the working directory after the last act.  */
  CHECK (cwd_is (in_base ("0")));
}

TEST (process_relative_names_restore_between)
{
  setup ();
  make_dir ("0", 0755);
  make_dir ("1", 0755);
  make_dir ("2", 0755);
  char f0[] = "0", f1[] = "1", f2[] = "2";
  char *files[] = { f0, f1, f2 };
  struct opts o = { .chdir_into = 1, .status = { 1, 0, 2 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (3, files, act, &o), 2);
  /* Each relative name is acted on from the original directory.  The first
     sees INITIAL, the second FD_STATE (restored), the last FINAL.  */
  char want[128];
  snprintf (want, sizeof want, "0 %d 1 1\n1 %d 1 1\n2 %d 1 1\n",
            INITIAL_STATE, FD_STATE, FINAL_STATE);
  CHECK_STR (log_text (), want);
}

TEST (process_all_absolute_all_after_finish)
{
  setup ();
  make_dir ("0", 0755);
  make_dir ("1", 0755);
  char *files[] = { strdup (in_base ("0")), strdup (in_base ("1")) };
  struct opts o = { .status = { 4, 5 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (2, files, act, &o), 5);
  char want[9000];
  snprintf (want, sizeof want, "%s %d 1 1\n%s %d 1 1\n",
            files[0], FINAL_STATE, files[1], FINAL_STATE);
  CHECK_STR (log_text (), want);
}

TEST (process_absolute_then_relative)
{
  setup ();
  make_dir ("1", 0755);
  char f1[] = "1";
  char *files[] = { strdup (in_base ("0")), f1 };
  struct opts o = { .chdir_into = 1, .status = { 2, 1 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (2, files, act, &o), 2);
  char want[9000];
  snprintf (want, sizeof want, "%s %d 1 1\n1 %d 1 1\n",
            files[0], INITIAL_STATE, FINAL_STATE);
  CHECK_STR (log_text (), want);
}

TEST (process_relative_then_absolute_no_restore)
{
  /* After the last relative name nothing needs restoring; the trailing
     absolute name is acted on with the working directory still changed.  */
  setup ();
  make_dir ("0", 0755);
  char f0[] = "0";
  char *files[] = { f0, strdup (in_base ("1")) };
  struct opts o = { .chdir_into = 1, .status = { 0, 0 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (2, files, act, &o), 0);
  char want[9000];
  snprintf (want, sizeof want, "0 %d 1 1\n%s %d 0 1\n",
            FINAL_STATE, files[1], FINAL_STATE);
  CHECK_STR (log_text (), want);
}

TEST (process_absolute_between_relatives_skips_restore)
{
  setup ();
  make_dir ("0", 0755);
  make_dir ("2", 0755);
  char f0[] = "0", f2[] = "2";
  char *files[] = { f0, strdup (in_base ("1")), f2 };
  struct opts o = { .chdir_into = 1, .status = { 0, 0, 0 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (3, files, act, &o), 0);
  /* No restore before the absolute name (still in "0", FD_POST_CHDIR);
     restore before the relative "2".  */
  char want[9000];
  snprintf (want, sizeof want, "0 %d 1 1\n%s %d 0 1\n2 %d 1 1\n",
            INITIAL_STATE, files[1], FD_POST_CHDIR_STATE, FINAL_STATE);
  CHECK_STR (log_text (), want);
}

TEST (process_status_is_maximum_and_ignores_negative)
{
  setup ();
  char a[] = "0", b[] = "1", c[] = "2", d[] = "3";
  char *files[] = { a, b, c, d };
  struct opts o = { .status = { 1, 7, -5, 2 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (4, files, act, &o), 7);
  struct opts n = { .status = { -1, -2 } };
  n.cookie = &n;
  CHECK_INT (savewd_process_files (2, files, act, &n), 0);
}

static int
act_lock_base (char *file, struct savewd *wd, void *options)
{
  (void) options;
  chmod (BASE, 0700);
  log_line (file, wd, "");
  if (strcmp (file, "0") == 0)
    {
      CHECK_INT (savewd_chdir (wd, "0", 0, NULL), 0);
      chmod (BASE, 0600);       /* restoring with fchdir will fail */
      return 1;
    }
  char e[32];
  snprintf (e, sizeof e, "errno=%d", savewd_errno (wd));
  log_line (file, wd, e);
  return 0;
}

TEST (process_restore_failure_is_ignored)
{
  /* savewd_restore returns -1 (EACCES); the status stays the acts' maximum
     and the remaining file sees the error through savewd_errno.  */
  setup ();
  need_non_root ();
  make_dir ("0", 0755);
  char f0[] = "0", f1[] = "1";
  char *files[] = { f0, f1 };
  int st = savewd_process_files (2, files, act_lock_base, NULL);
  chmod (BASE, 0700);
  CHECK_INT (st, 1);
  char want[256];
  snprintf (want, sizeof want, "0 %d 1 1\n1 %d 0 1\n1 %d 0 1errno=%d\n",
            INITIAL_STATE, FINAL_STATE, FINAL_STATE, EACCES);
  CHECK_STR (log_text (), want);
}

TEST (process_forking_child_status_is_collected)
{
  /* "." unreadable: acting on "0" forks; the child does the chdir and its
     status (6) reaches the parent through savewd_restore.  */
  setup ();
  make_dir ("0", 0755);
  make_dir ("1", 0755);
  unreadable_cwd ();
  char f0[] = "0", f1[] = "1";
  char *files[] = { f0, f1 };
  struct opts o = { .chdir_into = 1, .status = { 6, 2 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (2, files, act, &o), 6);
  char want[256];
  /* parent: act(0) delegated; child (pid != parent) acts too (the log line
     before chdir is written by the parent, before the fork); then the
     parent acts on "1" after finish.  */
  snprintf (want, sizeof want,
            "0 %d 1 1\n0 %d 1 1 delegated\n1 %d 1 1\n",
            INITIAL_STATE, FORKING_STATE, FINAL_STATE);
  CHECK_STR (log_text (), want);
}

TEST (process_forking_parent_skips_absolute_names)
{
  /* While a child does the work, the parent does not act on the absolute
     name that follows; the child acts on it, then exits at the next
     relative name.  */
  setup ();
  make_dir ("0", 0755);
  make_dir ("2", 0755);
  unreadable_cwd ();
  char f0[] = "0", f2[] = "2";
  char *abs1 = strdup (in_base ("1"));
  char *files[] = { f0, abs1, f2 };
  struct opts o = { .chdir_into = 1, .status = { 0, 9, 1 } };
  o.cookie = &o;
  CHECK_INT (savewd_process_files (3, files, act, &o), 9);
  char want[9000];
  snprintf (want, sizeof want,
            "0 %d 1 1\n0 %d 1 1 delegated\n%s %d 0 0\n2 %d 1 1\n",
            INITIAL_STATE, FORKING_STATE, abs1, FORKING_STATE, FINAL_STATE);
  /* Parent and child write concurrently: compare the lines as a set.  */
  CHECK_STR (sorted_lines (log_text ()), sorted_lines (want));
}

static int
act_child_dies (char *file, struct savewd *wd, void *options)
{
  (void) options;
  int r = savewd_chdir (wd, file, 0, NULL);
  if (r == 0 && wd->state == FORKING_STATE && wd->val.child == 0)
    {
      signal (SIGTERM, SIG_DFL);
      raise (SIGTERM);
    }
  return 0;
}

TEST (process_forking_child_signal_kills_parent)
{
  setup ();
  make_dir ("0", 0755);
  make_dir ("1", 0755);
  unreadable_cwd ();
  char f0[] = "0", f1[] = "1";
  char *files[] = { f0, f1 };
  CHECK_SIGNAL (SIGTERM, savewd_process_files (2, files, act_child_dies, NULL));
}
