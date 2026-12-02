/* Shared helpers for the test_copy_ops_*.c files (copy.c: copy_reg, copy_dir,
   clone_file, handle_clone_fail, copy_attr, create_hard_link, same_file_ok,
   overwrite_ok).  Include after "copy.c" and "unit.h".  */
#ifndef TEST_COPY_OPS_COMMON_H
#define TEST_COPY_OPS_COMMON_H

#include <sys/time.h>
#include <time.h>

/* Options as cp(1) sets them by default (cp.c's cp_option_init), with
   -P semantics (copy symlinks as symlinks).  */
static void
ops_opts (struct cp_options *x)
{
  cp_options_default (x);
  x->backup_type = no_backups;
  x->dereference = DEREF_NEVER;
  x->interactive = I_UNSPECIFIED;
  x->sparse_mode = SPARSE_AUTO;
  x->reflink_mode = REFLINK_AUTO;
  x->data_copy_required = true;
  x->update = UPDATE_ALL;
  x->rename_errno = -1;
  x->dest_info = NULL;
  x->src_info = NULL;
}

static struct stat
ops_lstat (char const *path)
{
  struct stat st;
  if (lstat (path, &st) != 0)
    UNIT_FAIL ("lstat %s: %s", path, strerror (errno));
  return st;
}

static struct stat
ops_stat (char const *path)
{
  struct stat st;
  if (stat (path, &st) != 0)
    UNIT_FAIL ("stat %s: %s", path, strerror (errno));
  return st;
}

static int ops_saved_out = -1, ops_saved_err = -1;

/* Redirect both stdout and stderr into files "out" and "err".  */
static void
ops_capture (void)
{
  fflush (stdout);
  fflush (stderr);
  if (ops_saved_out < 0)
    ops_saved_out = dup (STDOUT_FILENO);
  if (ops_saved_err < 0)
    ops_saved_err = dup (STDERR_FILENO);
  capture (stdout, "out");
  capture (stderr, "err");
}

/* Flush and return the captured text of PATH ("out" or "err").  Grabbing
   "err" (resp. "out") restores the original stderr (stdout), so that a
   failing assertion afterwards is visible; call ops_capture again to
   capture more.  */
static char *
ops_grab (char const *path)
{
  fflush (stdout);
  fflush (stderr);
  char *s = read_file (path);
  if (!s)
    UNIT_FAIL ("cannot read capture %s", path);
  if (strcmp (path, "err") == 0 && ops_saved_err >= 0)
    dup2 (ops_saved_err, STDERR_FILENO);
  if (strcmp (path, "out") == 0 && ops_saved_out >= 0)
    dup2 (ops_saved_out, STDOUT_FILENO);
  return s;
}

/* Write LEN bytes of a position-dependent pattern to PATH.  */
static void
ops_write_pattern (char const *path, size_t len, mode_t mode)
{
  int fd = open (path, O_WRONLY | O_CREAT | O_TRUNC, mode);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", path, strerror (errno));
  char buf[8192];
  size_t off = 0;
  while (off < len)
    {
      size_t n = len - off < sizeof buf ? len - off : sizeof buf;
      for (size_t i = 0; i < n; i++)
        buf[i] = (char) ((off + i) * 31 + ((off + i) >> 9) + 1);
      if (write (fd, buf, n) != (ssize_t) n)
        UNIT_FAIL ("write %s: %s", path, strerror (errno));
      off += n;
    }
  close (fd);
  if (chmod (path, mode) != 0)
    UNIT_FAIL ("chmod %s", path);
}

/* True if files A and B have identical contents (and size).  */
static bool
ops_same_content (char const *a, char const *b)
{
  int fa = open (a, O_RDONLY), fb = open (b, O_RDONLY);
  if (fa < 0 || fb < 0)
    return false;
  char ba[8192], bb[8192];
  bool same = true;
  for (;;)
    {
      ssize_t na = read (fa, ba, sizeof ba);
      ssize_t nb = 0;
      while (nb < na)
        {
          ssize_t r = read (fb, bb + nb, na - nb);
          if (r <= 0)
            break;
          nb += r;
        }
      if (na != nb || memcmp (ba, bb, na) != 0)
        { same = false; break; }
      if (na == 0)
        {
          same = read (fb, bb, 1) == 0;
          break;
        }
    }
  close (fa);
  close (fb);
  return same;
}

static void
ops_set_times (char const *path, time_t at, long ans, time_t mt, long mns)
{
  struct timespec ts[2] = { { at, ans }, { mt, mns } };
  if (utimensat (AT_FDCWD, path, ts, AT_SYMLINK_NOFOLLOW) != 0)
    UNIT_FAIL ("utimensat %s: %s", path, strerror (errno));
}

static void
ops_symlink (char const *target, char const *path)
{
  if (symlink (target, path) != 0)
    UNIT_FAIL ("symlink %s: %s", path, strerror (errno));
}

static void
ops_link (char const *target, char const *path)
{
  if (link (target, path) != 0)
    UNIT_FAIL ("link %s: %s", path, strerror (errno));
}

#define PERM(path) (file_mode (path) & 07777)

#endif
