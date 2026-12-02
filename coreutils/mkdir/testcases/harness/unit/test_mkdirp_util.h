/* Shared helpers for the gnulib mkdir-p / mkancesdirs / savewd / dirchownmod
   tests (included after unit.h).  Every test runs as a normal user in its own
   temp dir; the helpers below cover what those tests need beyond unit.h:
   - BASE: the test's temp dir as an absolute path (tests chdir away from it).
   - CHECK_SIGNAL: run a statement in a grandchild and require it to die of a
     signal (assure() failures in savewd.c abort).
   - fd_open: whether a descriptor number is open.
   - same_dir / cwd_is: compare directories by device and inode.
   - err_begin / err_text: capture stderr (error() diagnostics) into BASE/.err.
   - need_non_root: SKIP permission-based tests when running as root.
   - unreadable_cwd: make "." unopenable (mode 0311) so savewd falls back to
     forking.  */

#ifndef TEST_MKDIRP_UTIL_H
#define TEST_MKDIRP_UTIL_H

#include <signal.h>
#include <sys/resource.h>
#include <sys/time.h>

static char BASE[4096];

/* Record the test's temp dir (call first in tests that chdir).  */
static void
base_init (void)
{
  if (!getcwd (BASE, sizeof BASE))
    UNIT_FAIL ("getcwd: %s", strerror (errno));
}

/* Absolute name of NAME inside BASE, in a rotating static buffer.  */
static char const *
in_base (char const *name)
{
  static char bufs[8][4352];
  static int i;
  char *b = bufs[i++ % 8];
  snprintf (b, sizeof bufs[0], "%s/%s", BASE, name);
  return b;
}

/* In coverage builds a process killed by a signal would lose its counters;
   dump them from a handler, then die of the signal as before.  */
#ifdef UNIT_COVERAGE
static void
unit_cov_on_signal (int sig)
{
  __gcov_dump ();
  signal (sig, SIG_DFL);
  raise (sig);
}
# define UNIT_COV_SIGNAL(sig) signal ((sig), unit_cov_on_signal)
#else
# define UNIT_COV_SIGNAL(sig) ((void) 0)
#endif

#define CHECK_SIGNAL(sig, stmt)                                             \
  do { fflush (NULL); pid_t p_ = fork ();                                   \
       if (p_ == 0) { int n_ = open ("/dev/null", O_WRONLY);                \
                      dup2 (n_, 2); UNIT_COV_SIGNAL (sig); stmt;            \
                      UNIT_EXIT (0); }                                      \
       int w_; waitpid (p_, &w_, 0);                                        \
       if (!WIFSIGNALED (w_) || WTERMSIG (w_) != (sig))                     \
         UNIT_FAIL ("%s: expected signal %d, got %s %d", #stmt, (sig),      \
                    WIFSIGNALED (w_) ? "signal" : "exit",                   \
                    WIFSIGNALED (w_) ? WTERMSIG (w_) : WEXITSTATUS (w_));   \
  } while (0)

static bool
fd_open (int fd)
{
  return 0 <= fd && fcntl (fd, F_GETFD) != -1;
}

static bool
same_st (struct stat const *a, struct stat const *b)
{
  return a->st_dev == b->st_dev && a->st_ino == b->st_ino;
}

/* True if the working directory is the directory PATH (absolute or relative
   to the working directory).  */
static bool
cwd_is (char const *path)
{
  struct stat a, b;
  return stat (".", &a) == 0 && stat (path, &b) == 0 && same_st (&a, &b);
}

/* True if descriptor FD refers to directory PATH.  */
static bool
fd_is (int fd, char const *path)
{
  struct stat a, b;
  return fstat (fd, &a) == 0 && stat (path, &b) == 0 && same_st (&a, &b);
}

/* Capture stderr into BASE/.err (base_init must have run); err_text puts
   the original stderr back, so assertion messages stay visible.  */
static int err_saved = -1;

static void
err_begin (void)
{
  fflush (stderr);
  if (err_saved < 0)
    err_saved = fcntl (2, F_DUPFD_CLOEXEC, 50);
  capture (stderr, in_base (".err"));
}

/* Everything written to stderr since err_begin (malloc'd).  */
static char *
err_text (void)
{
  fflush (stderr);
  char *s = read_file (in_base (".err"));
  if (err_saved >= 0)
    dup2 (err_saved, 2);
  return s ? s : strdup ("");
}

static void
need_non_root (void)
{
  if (geteuid () == 0)
    SKIP ("needs a non-root user (root bypasses permission checks)");
}

/* Make the working directory unopenable for reading but still searchable and
   writable, so open (".", O_SEARCH) fails with EACCES (O_SEARCH is O_RDONLY
   on Linux) and savewd falls back to a child process.  */
static void
unreadable_cwd (void)
{
  need_non_root ();
  if (chmod (".", 0311) != 0)
    UNIT_FAIL ("chmod .: %s", strerror (errno));
  int fd = open (".", O_RDONLY);
  if (fd >= 0)
    SKIP ("open (\".\") still succeeds on an unreadable directory here");
}

/* Lower RLIMIT_NOFILE so that the next open() fails with EMFILE: every
   descriptor below the limit is taken.  Returns the old soft limit.  */
static rlim_t
exhaust_fds (void)
{
  struct rlimit rl;
  getrlimit (RLIMIT_NOFILE, &rl);
  rlim_t old = rl.rlim_cur;
  int hi = 0;
  for (int fd = 0; fd < 64; fd++)
    if (fd_open (fd))
      hi = fd;
  rl.rlim_cur = hi + 1;
  if (setrlimit (RLIMIT_NOFILE, &rl) != 0)
    UNIT_FAIL ("setrlimit: %s", strerror (errno));
  for (int fd = 0; fd <= hi; fd++)
    if (!fd_open (fd) && open ("/dev/null", O_RDONLY) != fd)
      UNIT_FAIL ("could not fill fd %d", fd);
  return old;
}

static void
restore_fds (rlim_t old)
{
  struct rlimit rl;
  getrlimit (RLIMIT_NOFILE, &rl);
  rl.rlim_cur = old;
  setrlimit (RLIMIT_NOFILE, &rl);
}

/* Make fork() fail with EAGAIN for this (non-root) process.  */
static void
forbid_fork (void)
{
  need_non_root ();
  struct rlimit rl = { 0, 0 };
  if (setrlimit (RLIMIT_NPROC, &rl) != 0)
    UNIT_FAIL ("setrlimit NPROC: %s", strerror (errno));
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    _exit (0);
  if (p > 0)
    {
      waitpid (p, NULL, 0);
      SKIP ("RLIMIT_NPROC=0 does not stop fork() here");
    }
}

/* Wait for child PID; return its exit status, or 128+signal.  */
static int
wait_status (pid_t pid)
{
  int w;
  if (waitpid (pid, &w, 0) != pid)
    UNIT_FAIL ("waitpid: %s", strerror (errno));
  return WIFEXITED (w) ? WEXITSTATUS (w) : 128 + WTERMSIG (w);
}

/* ---- make_dir_parents helpers (tests of mkdir-p.c define MKDIRP_TEST_MDP) ---- */
#ifdef MKDIRP_TEST_MDP

#define NOUID ((uid_t) -1)
#define NOGID ((gid_t) -1)

/* ANNOUNCE recorder: the names announced, and the mode (st_mode & 07777)
   the new directory had at that moment.  The directory is looked up by its
   last component (the working directory is its parent when MAKE_ANCESTOR
   was used) or by its full name (ann_full).  */
static char ann[8][512];
static mode_t ann_mode[8];
static int nann;
static void *ann_opts;
static bool ann_full;

static void
announce (char const *dir, void *options)
{
  ann_opts = options;
  char const *name = dir;
  if (!ann_full)
    {
      char const *s = strrchr (dir, '/');
      name = s && s[1] ? s + 1 : dir;
    }
  struct stat st;
  ann_mode[nann] = stat (name, &st) == 0 ? st.st_mode & 07777 : (mode_t) -1;
  snprintf (ann[nann], sizeof ann[0], "%s", dir);
  nann++;
}

static int nanc;
static int
make_ancestor (char const *dir, char const *component, void *options)
{
  (void) dir; (void) options;
  nanc++;
  return mkdir (component, 0777);
}

/* make_dir_parents on a copy of NAME (in mdp_dir, which keeps any '\0'
   it stores) with a fresh savewd (left in *WD).  */
static char mdp_dir[4352];
static bool
mdp (char const *name, struct savewd *wd, bool ancestors, mode_t mode,
     mode_t mode_bits, uid_t owner, gid_t group, bool preserve)
{
  snprintf (mdp_dir, sizeof mdp_dir, "%s", name);
  savewd_init (wd);
  nann = nanc = 0;
  ann_opts = NULL;
  static int opts;
  bool r = make_dir_parents (mdp_dir, wd, ancestors ? make_ancestor : NULL, &opts,
                             mode, announce, mode_bits, owner, group, preserve);
  if (nann)
    CHECK (ann_opts == &opts);
  return r;
}

static mode_t
perm (char const *path)
{
  return file_mode (path) & 07777;
}

/* The stderr text expected from error (0, ERRNUM, FMT, quote (NAME)) in the
   C locale (quote uses 'single quotes' there).  */
static char const *
diag (char const *fmt, char const *name, int errnum)
{
  static char buf[8192];
  char q[4400], msg[8000];
  snprintf (q, sizeof q, "'%s'", name);
  snprintf (msg, sizeof msg, fmt, q);
  snprintf (buf, sizeof buf, "mkdir: %s: %s\n", msg, strerror (errnum));
  return buf;
}

#endif

#endif
