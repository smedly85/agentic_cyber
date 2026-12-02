/* Shared helpers for the test_remove_*.c files (remove.c: the rm engine mv uses
   to delete the source after a cross-device move).  Include after "remove.c"
   and "unit.h".

   Most of remove.c's functions take an FTS stream and an FTSENT.  Functions
   that only read fields (prompt, get_dir_status, excise, mark_ancestor_dirs,
   and rm_fts' branches that never call fts_read) are driven with hand-built
   ones (fake_fts, fake_ent), so each field's role can be checked on its own;
   everything that advances the traversal uses a real stream (real_fts).  */
#ifndef TEST_REMOVE_UTIL_H
#define TEST_REMOVE_UTIL_H

#include <signal.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/un.h>

#include "root-dev-ino.h"

/* struct rm_options exactly as mv.c's rm_option_init sets it (mv.c:88-118);
   rm_option_init is static in mv.c, so it is restated here.  mv then copies
   its own -v into verbose (mv.c:233).  */
static void
mv_rm_options (struct rm_options *x)
{
  memset (x, 0xa5, sizeof *x);  /* every field must be set explicitly */
  x->ignore_missing_files = false;
  x->remove_empty_directories = true;
  x->recursive = true;
  x->one_file_system = false;
  x->interactive = RMI_NEVER;
  x->stdin_tty = false;
  x->verbose = false;
  x->require_restore_cwd = true;
  static struct dev_ino dev_ino_buf;
  x->root_dev_ino = get_root_dev_ino (&dev_ino_buf);
  if (!x->root_dev_ino)
    UNIT_FAIL ("get_root_dev_ino: %s", strerror (errno));
  x->preserve_all_root = false;
}

/* Options with nothing enabled: not recursive, no -d, no prompts, no '/'
   protection.  Tests switch on what they need.  */
static struct rm_options
plain_opts (void)
{
  struct rm_options x;
  memset (&x, 0, sizeof x);
  x.interactive = RMI_NEVER;
  return x;
}

/* A stream whose virtual working directory is FD; nothing else is used by
   the read-only functions.  */
static FTS
fake_fts (int fd)
{
  FTS f;
  memset (&f, 0, sizeof f);
  f.fts_cwd_fd = fd;
  return f;
}

/* An entry named PATH (for diagnostics) reached as ACCPATH (for system calls),
   at LEVEL under PARENT.  */
static FTSENT *
fake_ent (char const *accpath, char const *path, ptrdiff_t level,
          FTSENT *parent, unsigned short info)
{
  FTSENT *e = calloc (1, sizeof *e + 1);
  if (!e)
    UNIT_FAIL ("calloc");
  e->fts_accpath = (char *) accpath;
  e->fts_path = (char *) path;
  e->fts_level = level;
  e->fts_parent = parent;
  e->fts_info = info;
  return e;
}

/* A chain root-parent (level -1) <- root (0) <- ... down to LEVELS levels;
   returns the deepest entry.  NODES[i] is the entry at level i - 1.  */
static FTSENT *
fake_chain (int levels, FTSENT **nodes)
{
  FTSENT *p = fake_ent ("", "", FTS_ROOTPARENTLEVEL, NULL, FTS_INIT);
  nodes[0] = p;
  for (int i = 0; i < levels; i++)
    nodes[i + 1] = p = fake_ent ("x", "x", i, p, FTS_D);
  return p;
}

/* A real stream over the NULL-terminated FILES, opened as rm() opens it.  */
static FTS *
real_fts (char *const *files, bool xdev)
{
  FTS *fts = xfts_open (files, FTS_CWDFD | FTS_NOSTAT | FTS_PHYSICAL
                        | (xdev ? FTS_XDEV : 0), NULL);
  if (!fts)
    UNIT_FAIL ("xfts_open");
  return fts;
}

/* Read entries until one has PATH; fail if the stream ends first.  */
static FTSENT *
read_until (FTS *fts, char const *path)
{
  for (FTSENT *e; (e = fts_read (fts)); )
    if (streq (e->fts_path, path))
      return e;
  UNIT_FAIL ("fts never reached %s", path);
  return NULL;
}

/* ---- output capture ----
   err() / out() return everything written to stderr / stdout since
   begin_capture(), as a malloc'd string.  */
static void
begin_capture (void)
{
#ifdef REMOVE_UNIT_DEBUG
  return;   /* debugging: let assertion messages through */
#endif
  fflush (stdout);
  fflush (stderr);
  capture (stdout, ".out");
  capture (stderr, ".err");
}

static char *
err (void)
{
  fflush (stderr);
  return read_file (".err");
}

static char *
out (void)
{
  fflush (stdout);
  return read_file (".out");
}

/* Sorted lines of S (for verbose output whose order follows readdir).  */
static int
cmp_lines (void const *a, void const *b)
{
  return strcmp (*(char *const *) a, *(char *const *) b);
}

static char *
sorted_lines (char const *s)
{
  char *copy = strdup (s), *lines[256], *save;
  int n = 0;
  for (char *l = strtok_r (copy, "\n", &save); l && n < 256;
       l = strtok_r (NULL, "\n", &save))
    lines[n++] = l;
  qsort (lines, n, sizeof *lines, cmp_lines);
  char *res = calloc (1, strlen (s) + 2);
  for (int i = 0; i < n; i++)
    strcat (strcat (res, lines[i]), "\n");
  free (copy);
  return res;
}

/* ---- fixtures ---- */

static void
make_symlink (char const *target, char const *path)
{
  if (symlink (target, path) != 0)
    UNIT_FAIL ("symlink %s: %s", path, strerror (errno));
}

static void
make_fifo (char const *path)
{
  if (mkfifo (path, 0644) != 0)
    UNIT_FAIL ("mkfifo %s: %s", path, strerror (errno));
}

static void
make_socket (char const *path)
{
  int s = socket (AF_UNIX, SOCK_STREAM, 0);
  struct sockaddr_un a = { .sun_family = AF_UNIX };
  strcpy (a.sun_path, path);
  if (s < 0 || bind (s, (struct sockaddr *) &a, sizeof a) != 0)
    UNIT_FAIL ("socket %s: %s", path, strerror (errno));
  close (s);
}

static void
skip_if_root (void)
{
  if (geteuid () == 0)
    SKIP ("needs a normal user: root bypasses permission checks");
}

/* The lowest descriptor number not in use.  */
static int
first_free_fd (void)
{
  int fd = dup (0);
  if (fd < 0)
    UNIT_FAIL ("dup: %s", strerror (errno));
  close (fd);
  return fd;
}

static void
limit_fds (rlim_t n)
{
  struct rlimit rl = { n, n };
  if (setrlimit (RLIMIT_NOFILE, &rl) != 0)
    UNIT_FAIL ("setrlimit: %s", strerror (errno));
}

/* Run STMT in a grandchild and require it to die of SIG.  Coverage builds
   write the grandchild's counters before the signal kills it.  */
#ifdef UNIT_COVERAGE
static void
dump_and_die (int sig)
{
  __gcov_dump ();
  signal (sig, SIG_DFL);
  raise (sig);
}
# define UNIT_SIGNAL_SETUP(sig) signal (sig, dump_and_die)
#else
# define UNIT_SIGNAL_SETUP(sig) signal (sig, SIG_DFL)
#endif
#define CHECK_SIGNALED(sig, stmt)                                           \
  do { fflush (NULL); pid_t p_ = fork ();                                   \
       if (p_ == 0) { UNIT_SIGNAL_SETUP (sig); stmt; UNIT_EXIT (0); }        \
       int w_; waitpid (p_, &w_, 0);                                        \
       if (!WIFSIGNALED (w_) || WTERMSIG (w_) != (sig))                     \
         UNIT_FAIL ("%s: expected signal %d", #stmt, (sig)); } while (0)

#endif
