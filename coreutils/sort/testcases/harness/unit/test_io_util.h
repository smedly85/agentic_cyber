/* Shared helpers for sort.c's process, temp-file and I/O tests
   (test_sort_io.c, test_sort_temp.c, test_sort_proc.c, test_sort_inject.c).
   Include after sort.c and unit.h.  */
#ifndef TEST_IO_UTIL_H
#define TEST_IO_UTIL_H

#include <signal.h>
#include <sys/resource.h>

/* Coverage builds write their counters before a test deliberately ends a
   process with a signal (which would otherwise lose them).  */
static void
io_cov_dump (void)
{
#ifdef UNIT_COVERAGE
  __gcov_dump ();
#endif
}

/* Run STMT in a forked child and return its wait status.  */
#define RUN_STATUS(stmt)                                                    \
  ({ fflush (NULL); pid_t rp_ = fork ();                                    \
     if (rp_ == 0) { stmt; UNIT_EXIT (0); }                                 \
     int rw_ = 0; waitpid (rp_, &rw_, 0); rw_; })

/* STMT, run in a child, must end it with signal SIG.  */
#define CHECK_KILLED(sig, stmt)                                             \
  do { int kw_ = RUN_STATUS (stmt);                                         \
       if (!WIFSIGNALED (kw_) || WTERMSIG (kw_) != (sig))                   \
         UNIT_FAIL ("%s: expected signal %d, got %s %d", #stmt, (sig),      \
                    WIFSIGNALED (kw_) ? "signal" : "exit",                  \
                    WIFSIGNALED (kw_) ? WTERMSIG (kw_) : WEXITSTATUS (kw_)); \
  } while (0)

/* Text a child wrote to the file "err" (see CHECK_EXITS (..., (io_err (), f ()))). */
static void
io_err (void)
{
  capture (stderr, "err");
}

static char *
err_text (void)
{
  char *s = read_file ("err");
  return s ? s : strdup ("");
}

#define CHECK_ERR(expected)                                                 \
  do { char *et_ = err_text (); CHECK_STR (et_, expected); free (et_); } while (0)

/* Point fd 1 (or 0) at PATH opened with FLAGS.  */
static void
redirect_fd (int fd, char const *path, int flags)
{
  fflush (NULL);
  int f = open (path, flags, 0644);
  if (f < 0 || dup2 (f, fd) < 0)
    UNIT_FAIL ("redirect %d to %s: %s", fd, path, strerror (errno));
  if (f != fd)
    close (f);
}

static bool
fd_is_open (int fd)
{
  return fcntl (fd, F_GETFD) >= 0;
}

static bool
fd_cloexec (int fd)
{
  int f = fcntl (fd, F_GETFD);
  return f >= 0 && (f & FD_CLOEXEC);
}

/* Highest open descriptor (scanning /proc/self/fd would itself open one).  */
static int
max_open_fd (void)
{
  int m = -1;
  for (int fd = 0; fd < 1024; fd++)
    if (fd_is_open (fd))
      m = fd;
  return m;
}

static int
count_open_fds (void)
{
  int n = 0;
  for (int fd = 0; fd < 1024; fd++)
    n += fd_is_open (fd);
  return n;
}

/* The descriptor limit before limit_fds lowered it.  */
static rlim_t saved_nofile = RLIM_INFINITY;
static bool nofile_saved;

/* Undo limit_fds.  Tests that lowered the limit call it before they end,
   and it runs at exit, so a coverage build can still write its counters
   (an exhausted descriptor table would make that fail).  */
static void
unlimit_fds (void)
{
  if (nofile_saved)
    {
      struct rlimit rl;
      getrlimit (RLIMIT_NOFILE, &rl);
      rl.rlim_cur = saved_nofile;
      setrlimit (RLIMIT_NOFILE, &rl);
    }
}

/* Allow only descriptors below LIMIT to be opened.  */
static void
limit_fds (rlim_t limit)
{
  struct rlimit rl;
  if (getrlimit (RLIMIT_NOFILE, &rl) != 0)
    UNIT_FAIL ("getrlimit: %s", strerror (errno));
  if (!nofile_saved)
    {
      saved_nofile = rl.rlim_cur;
      nofile_saved = true;
      atexit (unlimit_fds);
    }
  rl.rlim_cur = limit;
  if (setrlimit (RLIMIT_NOFILE, &rl) != 0)
    UNIT_FAIL ("setrlimit: %s", strerror (errno));
}

/* Number of entries on sort's temp-file list.  */
static int
temp_count (void)
{
  int n = 0;
  for (struct tempnode *p = temphead; p; p = p->next)
    n++;
  return n;
}

/* Number of directory entries in DIR whose names start with "sort".  */
static int
sort_files_in (char const *dir)
{
  char cmd[512];
  snprintf (cmd, sizeof cmd, "ls -a %s | grep -c '^sort' > .count", dir);
  if (system (cmd) < 0)
    UNIT_FAIL ("system");
  char *s = read_file (".count");
  int n = s ? atoi (s) : -1;
  free (s);
  unlink (".count");
  return n;
}

/* A child process that exits with CODE after DELAY_MS milliseconds
   (or kills itself with -CODE when CODE is negative).  */
static pid_t
spawn_exiting (int code, int delay_ms)
{
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      if (delay_ms)
        usleep (delay_ms * 1000);
      if (code < 0)
        {
          signal (-code, SIG_DFL);
          raise (-code);
        }
      _exit (code);
    }
  if (p < 0)
    UNIT_FAIL ("fork: %s", strerror (errno));
  return p;
}

/* Wait until child P has exited, without reaping it.  */
static void
wait_exited (pid_t p)
{
  siginfo_t si;
  if (waitid (P_PID, p, &si, WEXITED | WNOWAIT) != 0)
    UNIT_FAIL ("waitid: %s", strerror (errno));
}

/* A tempnode (as sort allocates them) for NAME with process P.  */
static struct tempnode *
new_node (char const *name, pid_t p)
{
  size_t len = strlen (name);
  struct tempnode *n = xmalloc (FLEXSIZEOF (struct tempnode, name, len + 1));
  memcpy (n->name, name, len + 1);
  n->next = NULL;
  n->pid = p;
  n->state = UNCOMPRESSED;
  return n;
}

/* Register child P the way pipe_child + register_proc do.  */
static struct tempnode *
track_child (pid_t p)
{
  struct tempnode *n = new_node ("unused", p);
  register_proc (n);
  nprocs++;
  return n;
}

/* Write all of S to FD.  */
static void
write_all (int fd, char const *s)
{
  size_t n = strlen (s);
  if (write (fd, s, n) != (ssize_t) n)
    UNIT_FAIL ("write: %s", strerror (errno));
}

/* An executable shell script.  */
static void
write_script (char const *path, char const *body)
{
  char buf[4096];
  snprintf (buf, sizeof buf, "#!/bin/sh\n%s\n", body);
  write_file (path, buf, 0755);
}

#endif
