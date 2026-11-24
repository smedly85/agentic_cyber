/* Shared helpers for the test_cp_*.c files (cp.c tests).  Include after
   cp.c and unit.h.  */
#ifndef TEST_CP_UTIL_H
#define TEST_CP_UTIL_H

#include <sys/time.h>

/* stdout/stderr text of the last run_cp/run_fn call.  */
static char *cp_out, *cp_err;

/* LC_ALL for cp_main runs (cp_main calls setlocale (LC_ALL, "")); "C" keeps
   messages and quotes deterministic.  */
static char const *cp_locale = "C";

static void
cp_collect (char const *outp, char const *errp)
{
  free (cp_out);
  free (cp_err);
  cp_out = read_file (outp);
  cp_err = read_file (errp);
  if (!cp_out) cp_out = strdup ("");
  if (!cp_err) cp_err = strdup ("");
  unlink (outp);
  unlink (errp);
}

/* Run cp_main ("cp", ARGS...) in a forked child with stdout and stderr
   captured into cp_out and cp_err (files kept outside the test's cwd so
   recursive copies of "." do not see them).  Return the exit status, or
   128+signal.  */
static int
run_cp_v (char const *const *args)
{
  char outp[64], errp[64];
  snprintf (outp, sizeof outp, "/tmp/cpunit-%d.out", (int) getpid ());
  (void) cp_locale;
  snprintf (errp, sizeof errp, "/tmp/cpunit-%d.err", (int) getpid ());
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
      argv[0] = strdup ("cp");
      for (int i = 0; i < n; i++)
        argv[i + 1] = strdup (args[i]);
      setenv ("LC_ALL", cp_locale, 1);
      int r = cp_main (n + 1, argv);
      /* cp's main returns (main_exit); run atexit handlers such as
         close_stdin/close_stdout as a real return from main would.  */
      exit (r);
    }
  int w;
  waitpid (p, &w, 0);
  cp_collect (outp, errp);
  return WIFEXITED (w) ? WEXITSTATUS (w) : 128 + WTERMSIG (w);
}
#define CP(...) run_cp_v ((char const *const[]) { __VA_ARGS__, NULL })

/* Run STMT in a forked child with output captured; the child exits with
   (int) VALUE of the int expression if STMT does not exit itself.  */
#define RUN_CAPTURED(rc, expr)                                             \
  do {                                                                     \
    char o_[64], e_[64];                                                   \
    snprintf (o_, sizeof o_, "/tmp/cpunit-%d.out", (int) getpid ());       \
    snprintf (e_, sizeof e_, "/tmp/cpunit-%d.err", (int) getpid ());       \
    fflush (NULL);                                                         \
    pid_t p_ = fork ();                                                    \
    if (p_ == 0)                                                           \
      {                                                                    \
        capture (stdout, o_);                                              \
        capture (stderr, e_);                                              \
        int r_ = (expr);                                                   \
        fflush (NULL);                                                     \
        UNIT_EXIT (r_);                                                    \
      }                                                                    \
    int w_;                                                                \
    waitpid (p_, &w_, 0);                                                  \
    cp_collect (o_, e_);                                                   \
    (rc) = WIFEXITED (w_) ? WEXITSTATUS (w_) : 128 + WTERMSIG (w_);        \
  } while (0)

#define CHECK_CONTAINS(hay, needle)                                        \
  do { char const *h_ = (hay), *n_ = (needle);                             \
       if (!h_ || !strstr (h_, n_))                                        \
         UNIT_FAIL ("%s does not contain \"%s\"; it is \"%s\"", #hay, n_,  \
                    h_ ? h_ : "(null)"); } while (0)

#define CHECK_FILE(path, content)                                          \
  do { char *c_ = read_file (path);                                        \
       if (!c_) UNIT_FAIL ("cannot read %s: %s", (path), strerror (errno)); \
       CHECK_STR (c_, content); free (c_); } while (0)

static struct stat
lst (char const *path)
{
  struct stat st;
  if (lstat (path, &st) != 0)
    UNIT_FAIL ("lstat %s: %s", path, strerror (errno));
  return st;
}

static struct stat
fst (char const *path)
{
  struct stat st;
  if (stat (path, &st) != 0)
    UNIT_FAIL ("stat %s: %s", path, strerror (errno));
  return st;
}

/* Set atime/mtime of PATH (seconds, nsec 0).  */
static void
set_times (char const *path, time_t atime, time_t mtime)
{
  struct timespec ts[2] = { { atime, 0 }, { mtime, 0 } };
  if (utimensat (AT_FDCWD, path, ts, AT_SYMLINK_NOFOLLOW) != 0)
    UNIT_FAIL ("utimensat %s: %s", path, strerror (errno));
}

static char *
link_target (char const *path)
{
  static char buf[4096];
  ssize_t n = readlink (path, buf, sizeof buf - 1);
  if (n < 0)
    return NULL;
  buf[n] = '\0';
  return buf;
}

#define PERM(path) (file_mode (path) & 07777)

#endif
