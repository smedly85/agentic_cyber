/* Shared helpers for mkdir contract tests.  Include after contract_unit.h.
   Adapted from ../unit/test_main_util.h; only contract functions are called.  */
#ifndef MKDIR_CONTRACT_UTIL_H
#define MKDIR_CONTRACT_UTIL_H

#include <dirent.h>

/* stdout/stderr text of the last MK or RUN_CAPTURED call.  */
static char *mk_out, *mk_err;

/* Settings for the next MK runs (inherited by the forked child).  */
static char const *mk_argv0 = "mkdir";  /* argv[0]; diagnostics say "mkdir:" */
static mode_t mk_umask = 022;           /* umask the program starts with */

static void
mk_collect (char const *outp, char const *errp)
{
  free (mk_out);
  free (mk_err);
  mk_out = read_file (outp);
  mk_err = read_file (errp);
  if (!mk_out) mk_out = strdup ("");
  if (!mk_err) mk_err = strdup ("");
  unlink (outp);
  unlink (errp);
}

/* Capture files live outside the test directory, so they never show up in
   directory listings of the test.  */
static void
mk_paths (char *outp, char *errp, size_t n)
{
  snprintf (outp, n, "/tmp/mkcontract-%d.out", (int) getpid ());
  snprintf (errp, n, "/tmp/mkcontract-%d.err", (int) getpid ());
}

/* Run mkdir_main (mk_argv0, ARGS...) in a forked child with stdout and stderr
   captured into mk_out and mk_err, stdin from /dev/null, the umask set to
   mk_umask and LC_ALL=C.  The child exits with main's return value (or exits
   by itself).  Return the exit status, or 128+signal.  */
static int
run_mk_v (char const *const *args)
{
  char outp[64], errp[64];
  mk_paths (outp, errp, sizeof outp);
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      capture (stdout, outp);
      capture (stderr, errp);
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
      argv[0] = strdup (mk_argv0);
      for (int i = 0; i < n; i++)
        argv[i + 1] = strdup (args[i]);
      setenv ("LC_ALL", "C", 1);
      umask (mk_umask);
      exit (mkdir_main (n + 1, argv));
    }
  int w;
  waitpid (p, &w, 0);
  mk_collect (outp, errp);
  return WIFEXITED (w) ? WEXITSTATUS (w) : 128 + WTERMSIG (w);
}
#define MK(...) run_mk_v ((char const *const[]) { __VA_ARGS__, NULL })
#define MK0() run_mk_v ((char const *const[]) { NULL })

/* Run EXPR (an int expression) in a forked child with stdout and stderr
   captured; the child exits with EXPR's value (0..255) unless it exits
   itself first.  RC gets the exit status, or 128+signal.  */
#define RUN_CAPTURED(rc, expr)                                             \
  do {                                                                     \
    char o_[64], e_[64];                                                   \
    mk_paths (o_, e_, sizeof o_);                                          \
    fflush (NULL);                                                         \
    pid_t p_ = fork ();                                                    \
    if (p_ == 0)                                                           \
      {                                                                    \
        capture (stdout, o_);                                              \
        capture (stderr, e_);                                              \
        int r_ = (expr);                                                   \
        fflush (NULL);                                                     \
        UNIT_EXIT (r_ & 0xff);                                             \
      }                                                                    \
    int w_;                                                                \
    waitpid (p_, &w_, 0);                                                  \
    mk_collect (o_, e_);                                                   \
    (rc) = WIFEXITED (w_) ? WEXITSTATUS (w_) : 128 + WTERMSIG (w_);        \
  } while (0)

#define CHECK_CONTAINS(hay, needle)                                        \
  do { char const *h_ = (hay), *n_ = (needle);                             \
       if (!h_ || !strstr (h_, n_))                                        \
         UNIT_FAIL ("%s does not contain \"%s\"; it is \"%s\"", #hay, n_,  \
                    h_ ? h_ : "(null)"); } while (0)

#define PERM(path) (file_mode (path) & 07777)
#define IS_DIR(path) (exists (path) && S_ISDIR (file_mode (path)))

/* The process umask, without changing it.  */
static mode_t
cur_umask (void)
{
  mode_t m = umask (0);
  umask (m);
  return m;
}

/* Count the entries of directory PATH other than . and .. (-1 on error).  */
static int
count_entries (char const *path)
{
  DIR *d = opendir (path);
  if (!d)
    return -1;
  int n = 0;
  struct dirent *e;
  while ((e = readdir (d)))
    if (strcmp (e->d_name, ".") != 0 && strcmp (e->d_name, ".."))
      n++;
  closedir (d);
  return n;
}

/* True if the working directory is (still) the same directory as PATH.  */
static bool
cwd_is (char const *path)
{
  struct stat a, b;
  return stat (".", &a) == 0 && stat (path, &b) == 0
         && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

/* The test's directory, as an absolute name (set by remember_cwd).  */
static char test_dir[4096];
static void
remember_cwd (void)
{
  if (!getcwd (test_dir, sizeof test_dir))
    UNIT_FAIL ("getcwd: %s", strerror (errno));
}

/* The permissions a plain directory creation gives under the current umask.  */
#define DEFAULT_MODE() (0777 & ~cur_umask ())

#endif
