/* Shared helpers for the test_mv_*.c files (mv.c tests).  Include after mv.c
   and unit.h.  Modelled on cp's test_cp_util.h and mkdir's test_main_util.h.  */
#ifndef TEST_MV_UTIL_H
#define TEST_MV_UTIL_H

#include <dirent.h>
#include <sys/resource.h>
#include <sys/time.h>

/* stdout/stderr text of the last MV/RUN_CAPTURED call.  */
static char *mv_out, *mv_err;

/* Settings for the next MV runs (inherited by the forked child).  */
static char const *mv_locale = "C";     /* LC_ALL; mv_main calls setlocale */
static char const *mv_argv0 = "mv";     /* argv[0], i.e. program_name */
static mode_t mv_umask = 022;           /* umask the program starts with */
/* Where the child's stdout goes: NULL = captured into mv_out, "closed" = fd 1
   closed before mv_main runs, otherwise a path opened for writing (e.g.
   "/dev/full").  */
static char const *mv_stdout;
static char const *mv_stderr;           /* the same for stderr */
/* stdin of the child: NULL = inherited (the test's stdin, /dev/null under
   make), "closed" = fd 0 closed, otherwise the text it reads (from a file).  */
static char const *mv_stdin;

static void
mv_collect (char const *outp, char const *errp)
{
  free (mv_out);
  free (mv_err);
  mv_out = read_file (outp);
  mv_err = read_file (errp);
  if (!mv_out) mv_out = strdup ("");
  if (!mv_err) mv_err = strdup ("");
  unlink (outp);
  unlink (errp);
}

/* Capture files live outside the test's cwd, so moves of "." or "*" never
   see them.  */
static void
mv_paths (char *outp, char *errp, size_t n)
{
  snprintf (outp, n, "/tmp/mvunit-%d.out", (int) getpid ());
  snprintf (errp, n, "/tmp/mvunit-%d.err", (int) getpid ());
}

static void
mv_redirect (FILE *stream, char const *spec, char const *capture_path)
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

static void
mv_set_stdin (void)
{
  if (!mv_stdin)
    return;
  if (strcmp (mv_stdin, "closed") == 0)
    {
      close (STDIN_FILENO);
      return;
    }
  char p[64];
  snprintf (p, sizeof p, "/tmp/mvunit-%d.in", (int) getpid ());
  write_file (p, mv_stdin, 0600);
  if (!freopen (p, "r", stdin))
    UNIT_EXIT (91);
  unlink (p);
}

/* Run mv_main (mv_argv0, ARGS...) in a forked child with stdout and stderr
   captured into mv_out and mv_err, the umask set to mv_umask and LC_ALL to
   mv_locale.  The child exits with main's return value, so atexit handlers
   (close_stdin, close_stdout) run as for a real return from main.  Return
   the exit status, or 128+signal.  */
static int
run_mv_v (char const *const *args)
{
  char outp[64], errp[64];
  mv_paths (outp, errp, sizeof outp);
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      mv_redirect (stdout, mv_stdout, outp);
      mv_redirect (stderr, mv_stderr, errp);
      mv_set_stdin ();
      int n = 0;
      while (args[n])
        n++;
      char **argv = calloc (n + 2, sizeof *argv);
      argv[0] = strdup (mv_argv0);
      for (int i = 0; i < n; i++)
        argv[i + 1] = strdup (args[i]);
      if (mv_locale)
        setenv ("LC_ALL", mv_locale, 1);
      umask (mv_umask);
      exit (mv_main (n + 1, argv));
    }
  int w;
  waitpid (p, &w, 0);
  mv_collect (outp, errp);
  return WIFEXITED (w) ? WEXITSTATUS (w) : 128 + WTERMSIG (w);
}
#define MV(...) run_mv_v ((char const *const[]) { __VA_ARGS__, NULL })
#define MV0() run_mv_v ((char const *const[]) { NULL })

/* Run EXPR (an int expression) in a forked child with output captured; the
   child exits with its value unless it exits itself first.  */
#define RUN_CAPTURED(rc, expr)                                             \
  do {                                                                     \
    char o_[64], e_[64];                                                   \
    mv_paths (o_, e_, sizeof o_);                                          \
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
    mv_collect (o_, e_);                                                   \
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

#define PERM(path) (file_mode (path) & 07777)
#define IS_DIR(path) (exists (path) && S_ISDIR (file_mode (path)))

static struct stat
lst (char const *path)
{
  struct stat st;
  if (lstat (path, &st) != 0)
    UNIT_FAIL ("lstat %s: %s", path, strerror (errno));
  return st;
}

/* Inode number of PATH (lstat), to tell a rename from a copy.  */
static ino_t
ino (char const *path)
{
  return lst (path).st_ino;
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

/* A fresh directory on a second file system: /dev/shm is a separate tmpfs
   from the test's /tmp in Docker.  SKIPs when there is none.  The path is
   absolute; shm_cleanup removes it (a leftover is gone with the container's
   /dev/shm anyway).  */
static char shm_path[256];

static void
shm_cleanup (void)
{
  if (!shm_path[0])
    return;
  char cmd[600];
  snprintf (cmd, sizeof cmd, "chmod -R u+rwx %s 2>/dev/null; rm -rf %s",
            shm_path, shm_path);
  if (system (cmd) != 0) { /* best effort */ }
}

static char const *
shm_dir (void)
{
  snprintf (shm_path, sizeof shm_path, "/dev/shm/mv-unit-%d", (int) getpid ());
  struct stat a, b;
  if (mkdir (shm_path, 0700) != 0)
    SKIP ("cannot create %s: %s", shm_path, strerror (errno));
  if (stat (shm_path, &a) != 0 || stat (".", &b) != 0 || a.st_dev == b.st_dev)
    {
      rmdir (shm_path);
      SKIP ("/dev/shm is not a second file system here");
    }
  /* No atexit: MV children exit() and would remove it mid-test.  Tests
     call shm_cleanup () before their checks.  */
  return shm_path;
}

/* "<shm_dir>/<name>" in a static buffer (one of four, so a few can be
   live at once).  */
static char const *
shm (char const *name)
{
  static char buf[4][512];
  static int k;
  char *b = buf[k++ & 3];
  snprintf (b, sizeof buf[0], "%s/%s", shm_path, name);
  return b;
}

#define TRY "Try 'mv --help' for more information.\n"

#endif
