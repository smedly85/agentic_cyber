/* Shared helpers for the test_mkdir_*.c files (mkdir.c tests).  Include after
   mkdir.c and unit.h.  */
#ifndef TEST_MAIN_UTIL_H
#define TEST_MAIN_UTIL_H

#include <sys/resource.h>

/* stdout/stderr text of the last MK/RUN_CAPTURED call.  */
static char *mk_out, *mk_err;

/* Settings for the next MK runs (inherited by the forked child).  */
static char const *mk_locale = "C";     /* LC_ALL; mkdir_main calls setlocale */
static char const *mk_argv0 = "mkdir";  /* argv[0], i.e. program_name */
static mode_t mk_umask = 022;           /* umask the program starts with */
/* Where the child's stdout goes: NULL = captured into mk_out, "closed" = fd 1
   closed before mkdir_main runs, otherwise a path opened for writing (e.g.
   "/dev/full").  */
static char const *mk_stdout;
static char const *mk_stderr;           /* the same for stderr */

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

static void
mk_paths (char *outp, char *errp, size_t n)
{
  snprintf (outp, n, "/tmp/mkunit-%d.out", (int) getpid ());
  snprintf (errp, n, "/tmp/mkunit-%d.err", (int) getpid ());
}

static void
mk_redirect (FILE *stream, char const *spec, char const *capture_path)
{
  if (!spec)
    capture (stream, capture_path);
  else if (strcmp (spec, "closed") == 0)
    {
      fflush (stream);
      close (fileno (stream));
    }
  else
    {
      fflush (stream);
      int fd = open (spec, O_WRONLY);
      if (fd < 0 || dup2 (fd, fileno (stream)) < 0)
        UNIT_EXIT (90);
      close (fd);
    }
}

/* Run mkdir_main (mk_argv0, ARGS...) in a forked child with stdout and stderr
   captured into mk_out and mk_err, the umask set to mk_umask and LC_ALL to
   mk_locale.  The child exits with main's return value, so atexit handlers
   (close_stdout) run as for a real return from main.  Return the exit
   status, or 128+signal.  */
static int
run_mk_v (char const *const *args)
{
  char outp[64], errp[64];
  mk_paths (outp, errp, sizeof outp);
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      mk_redirect (stdout, mk_stdout, outp);
      mk_redirect (stderr, mk_stderr, errp);
      int n = 0;
      while (args[n])
        n++;
      char **argv = calloc (n + 2, sizeof *argv);
      argv[0] = strdup (mk_argv0);
      for (int i = 0; i < n; i++)
        argv[i + 1] = strdup (args[i]);
      if (mk_locale)
        setenv ("LC_ALL", mk_locale, 1);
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

/* Run EXPR (an int expression) in a forked child with output captured; the
   child exits with its value unless it exits itself first.  */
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
        UNIT_EXIT (r_);                                                    \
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
#include <dirent.h>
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

/* Options as main builds them: mode a=rwx, no -p, no -v, no context.  */
static struct mkdir_options
default_options (void)
{
  struct mkdir_options o;
  memset (&o, 0, sizeof o);
  o.mode = S_IRWXUGO;
  o.umask_ancestor = o.umask_self = cur_umask ();
  return o;
}

static char const verbose_fmt[] = "created directory %s";

#endif
