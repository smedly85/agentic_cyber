/* Shared helpers for the test_copy_core_*.c files (copy() and copy_internal()).
   Include after "copy.c" and "unit.h".  */
#ifndef TEST_COPY_CORE_UTIL_H
#define TEST_COPY_CORE_UTIL_H

#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>

/* The exact signatures of the functions owned by these files.  */
SIGNATURE (copy, bool, char const *, char const *, int, char const *, int,
           const struct cp_options *, bool *, bool *);
SIGNATURE (copy_internal, bool, char const *, char const *, int, char const *,
           int, struct stat const *, struct dir_list *,
           const struct cp_options *, bool, bool *, bool *, bool *);

/* Same defaults as cp.c's cp_option_init (a static function there), plus the
   hash table / dest_info / src_info set-up that cp's main performs.  */
static void
core_opts (struct cp_options *x)
{
  cp_options_default (x);
  x->copy_as_regular = true;
  x->dereference = DEREF_NEVER;
  x->interactive = I_UNSPECIFIED;
  x->reflink_mode = REFLINK_AUTO;
  x->data_copy_required = true;
  x->sparse_mode = SPARSE_AUTO;
  x->update = UPDATE_ALL;
  x->backup_type = no_backups;
  x->open_dangling_dest_symlink = false;
  set_simple_backup_suffix (NULL);
  hash_init ();
  dest_info_init (x);
  src_info_init (x);
}

/* cp -R defaults: recursive, -P, special files copied as themselves.  */
static void
core_opts_r (struct cp_options *x)
{
  core_opts (x);
  x->recursive = true;
  x->copy_as_regular = false;
  x->dereference = DEREF_NEVER;
}

/* Convenience: copy SRC to DST relative to cwd.  */
static bool
cp1 (char const *src, char const *dst, struct cp_options const *x,
     bool *into_self)
{
  bool rs = false;
  return copy (src, dst, AT_FDCWD, dst, 0, x, into_self, &rs);
}

static struct stat
lst (char const *p)
{
  struct stat st;
  if (lstat (p, &st) != 0)
    UNIT_FAIL ("lstat %s: %s", p, strerror (errno));
  return st;
}

static struct stat
fst (char const *p)
{
  struct stat st;
  if (stat (p, &st) != 0)
    UNIT_FAIL ("stat %s: %s", p, strerror (errno));
  return st;
}

static bool
same_ino (char const *a, char const *b)
{
  struct stat sa = lst (a), sb = lst (b);
  return sa.st_ino == sb.st_ino && sa.st_dev == sb.st_dev;
}

/* Contents of FILE, or "" if missing; result is malloc'd (leaks are fine).  */
static char const *
slurp (char const *p)
{
  char *s = read_file (p);
  return s ? s : "<missing>";
}

static char const *
link_target (char const *p)
{
  static char buf[4096];
  ssize_t n = readlink (p, buf, sizeof buf - 1);
  if (n < 0)
    return "<not-a-link>";
  buf[n] = '\0';
  return buf;
}

/* Set atime/mtime of P (not following symlinks) to SEC seconds.  */
static void
set_time (char const *p, time_t sec)
{
  struct timespec ts[2] = { { sec, 0 }, { sec, 0 } };
  if (utimensat (AT_FDCWD, p, ts, AT_SYMLINK_NOFOLLOW) != 0)
    UNIT_FAIL ("utimensat %s: %s", p, strerror (errno));
}

/* Make P a unix-domain socket (unprivileged).  */
static void
make_socket (char const *p)
{
  int fd = socket (AF_UNIX, SOCK_STREAM, 0);
  struct sockaddr_un a = { .sun_family = AF_UNIX };
  strncpy (a.sun_path, p, sizeof a.sun_path - 1);
  if (fd < 0 || bind (fd, (struct sockaddr *) &a, sizeof a) != 0)
    UNIT_FAIL ("socket %s: %s", p, strerror (errno));
  close (fd);
}

/* Begin capturing stderr/stdout into files.  */
/* ERR_TEXT() also restores the real stderr so later failures are visible. */
static int core_saved_err = -1;
static void
core_cap_err (void)
{
  fflush (stderr);
  if (core_saved_err < 0)
    core_saved_err = dup (2);
  capture (stderr, "err.txt");
}
static char const *
core_err_text (void)
{
  fflush (stderr);
  char const *t = slurp ("err.txt");
  if (core_saved_err >= 0)
    {
      dup2 (core_saved_err, 2);
      close (core_saved_err);
      core_saved_err = -1;
    }
  return t;
}
#define CAP_ERR() core_cap_err ()
#define CAP_OUT() capture (stdout, "out.txt")
#define ERR_TEXT() core_err_text ()
#define OUT_TEXT() (fflush (stdout), slurp ("out.txt"))

#define CHECK_CONTAINS(hay, needle)                                          \
  do { char const *h_ = (hay), *n_ = (needle);                               \
       if (!strstr (h_, n_))                                                 \
         UNIT_FAIL ("\"%s\" does not contain \"%s\"", h_, n_); } while (0)

#endif
