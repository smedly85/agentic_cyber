/* Shared helpers for the move-mode copy-layer tests (test_copy_move*.c): copy()
   and copy_internal() driven exactly the way GNU mv 9.11 drives them.
   Include after "copy.c" and "unit.h".

   mv's own option set-up (cp_option_init, rm_option_init) and do_move are static
   in mv.c, so they cannot be called from copy.c's test binaries; mc_opts,
   mc_rm_opts and mc_move below are line-for-line copies of them (mv.c:88-161 and
   168-244), plus the hash-table set-up mv's main performs before moving
   (mv.c:539-550).  Every field mv sets is set here, so copy() sees what it sees
   under mv.  */
#ifndef TEST_MOVECOPY_UTIL_H
#define TEST_MOVECOPY_UTIL_H

#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>

#include "remove.h"
#include "root-dev-ino.h"

/* mv.c's cp_option_init, with is_selinux_enabled () == 0 (no libselinux) and
   STDIN_TTY given by the test, followed by what main does before the first
   move: backup type/suffix, hash_init and (for two or more files moved into a
   directory) dest_info_init.  */
static void
mc_opts (struct cp_options *x)
{
  cp_options_default (x);
  x->copy_as_regular = false;
  x->reflink_mode = REFLINK_AUTO;
  x->dereference = DEREF_NEVER;
  x->unlink_dest_before_opening = false;
  x->unlink_dest_after_failed_open = false;
  x->hard_link = false;
  x->interactive = I_UNSPECIFIED;
  x->move_mode = true;
  x->install_mode = false;
  x->one_file_system = false;
  x->preserve_ownership = true;
  x->preserve_links = true;
  x->preserve_mode = true;
  x->preserve_timestamps = true;
  x->explicit_no_preserve_mode = false;
  x->preserve_security_context = false;
  x->set_security_context = NULL;
  x->reduce_diagnostics = false;
  x->data_copy_required = true;
  x->require_preserve = false;
  x->require_preserve_context = false;
  x->preserve_xattr = true;
  x->require_preserve_xattr = false;
  x->recursive = true;
  x->sparse_mode = SPARSE_AUTO;
  x->symbolic_link = false;
  x->set_mode = false;
  x->mode = 0;
  x->stdin_tty = false;
  x->open_dangling_dest_symlink = false;
  x->update = UPDATE_ALL;
  x->verbose = false;
  x->dest_info = NULL;
  x->src_info = NULL;
  x->backup_type = no_backups;
  x->last_file = true;
  set_simple_backup_suffix (NULL);
  hash_init ();
}

/* Like mv's main for 'mv SRC... DIR' with two or more sources.  */
static void
mc_opts_multi (struct cp_options *x)
{
  mc_opts (x);
  dest_info_init (x);
  x->last_file = false;
}

/* mv.c's rm_option_init.  */
static void
mc_rm_opts (struct rm_options *x)
{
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
  if (x->root_dev_ino == NULL)
    UNIT_FAIL ("get_root_dev_ino: %s", strerror (errno));
  x->preserve_all_root = false;
}

/* mv.c's do_move: copy (), then remove the source when it was copied rather
   than renamed.  *INTO_SELF and *RENAMED (if non-null) receive copy()'s
   outputs.  */
static bool
mc_move_at (char const *source, char const *dest, int dest_dirfd,
            char const *dest_relname, struct cp_options const *x,
            bool *into_self, bool *renamed)
{
  bool copy_into_self = false;
  bool rename_succeeded = false;
  bool ok = copy (source, dest, dest_dirfd, dest_relname, 0, x,
                  &copy_into_self, &rename_succeeded);
  if (into_self)
    *into_self = copy_into_self;
  if (renamed)
    *renamed = rename_succeeded;
  if (ok)
    {
      char const *dir_to_remove;
      if (copy_into_self)
        {
          dir_to_remove = NULL;
          ok = false;
        }
      else if (rename_succeeded)
        dir_to_remove = NULL;
      else
        dir_to_remove = source;
      if (dir_to_remove != NULL)
        {
          struct rm_options rm_options;
          mc_rm_opts (&rm_options);
          rm_options.verbose = x->verbose;
          char const *dir[2] = { dir_to_remove, NULL };
          enum RM_status status = rm ((void *) dir, &rm_options);
          if (!VALID_STATUS (status))
            UNIT_FAIL ("rm returned %d", (int) status);
          if (status == RM_ERROR)
            ok = false;
        }
    }
  return ok;
}

static bool
mc_move (char const *source, char const *dest, struct cp_options const *x)
{
  return mc_move_at (source, dest, AT_FDCWD, dest, x, NULL, NULL);
}

/* copy () with mv's arguments (nonexistent_dst 0); returns copy's result and
   stores *INTO and *RS.  */
static bool
mc_copy (char const *src, char const *dst, struct cp_options const *x,
         bool *into, bool *rs)
{
  *into = true;
  *rs = !x->move_mode;
  return copy (src, dst, AT_FDCWD, dst, 0, x, into, rs);
}

/* ---- file-system helpers ---- */

static struct stat
mc_lst (char const *p)
{
  struct stat st;
  if (lstat (p, &st) != 0)
    UNIT_FAIL ("lstat %s: %s", p, strerror (errno));
  return st;
}

static bool
mc_same_ino (char const *a, char const *b)
{
  struct stat sa = mc_lst (a), sb = mc_lst (b);
  return sa.st_ino == sb.st_ino && sa.st_dev == sb.st_dev;
}

static char const *
mc_slurp (char const *p)
{
  char *s = read_file (p);
  return s ? s : "<missing>";
}

static char const *
mc_link_target (char const *p)
{
  static char buf[4096];
  ssize_t n = readlink (p, buf, sizeof buf - 1);
  if (n < 0)
    return "<not-a-link>";
  buf[n] = '\0';
  return buf;
}

/* Set atime and mtime of P (not following symlinks) exactly.  */
static void
mc_set_times (char const *p, time_t asec, long ansec, time_t msec, long mnsec)
{
  struct timespec ts[2] = { { asec, ansec }, { msec, mnsec } };
  if (utimensat (AT_FDCWD, p, ts, AT_SYMLINK_NOFOLLOW) != 0)
    UNIT_FAIL ("utimensat %s: %s", p, strerror (errno));
}

static void
mc_set_time (char const *p, time_t sec)
{
  mc_set_times (p, sec, 0, sec, 0);
}

static void
mc_symlink (char const *target, char const *p)
{
  if (symlink (target, p) != 0)
    UNIT_FAIL ("symlink %s: %s", p, strerror (errno));
}

static void
mc_link (char const *a, char const *b)
{
  if (link (a, b) != 0)
    UNIT_FAIL ("link %s %s: %s", a, b, strerror (errno));
}

static void
mc_fifo (char const *p, mode_t mode)
{
  if (mkfifo (p, mode) != 0 || chmod (p, mode) != 0)
    UNIT_FAIL ("mkfifo %s: %s", p, strerror (errno));
}

static void
mc_socket (char const *p)
{
  int fd = socket (AF_UNIX, SOCK_STREAM, 0);
  struct sockaddr_un a = { .sun_family = AF_UNIX };
  strncpy (a.sun_path, p, sizeof a.sun_path - 1);
  if (fd < 0 || bind (fd, (struct sockaddr *) &a, sizeof a) != 0)
    UNIT_FAIL ("socket %s: %s", p, strerror (errno));
  close (fd);
}

static void
mc_chmod (char const *p, mode_t mode)
{
  if (chmod (p, mode) != 0)
    UNIT_FAIL ("chmod %s: %s", p, strerror (errno));
}

static void
mc_need_non_root (void)
{
  if (geteuid () == 0)
    SKIP ("root bypasses the permission checks this test relies on");
}

/* ---- a second file system: /dev/shm is a tmpfs other than the test's /tmp,
   so renaming between them fails with EXDEV, as in a real cross-device mv. ---- */

static char mc_shm_path[256];

static void
mc_shm_cleanup (void)
{
  if (!*mc_shm_path)
    return;
  char cmd[600];
  snprintf (cmd, sizeof cmd, "chmod -R u+rwx '%s' 2>/dev/null; rm -rf '%s'",
            mc_shm_path, mc_shm_path);
  if (system (cmd) != 0) { /* best effort */ }
  *mc_shm_path = '\0';
}

/* Create a fresh directory on the second file system and a symlink X -> it in
   the test's directory, so "X/name" is a cross-device path.  The directory is
   removed when the test process exits (pass or fail).  */
static void
mc_xdev (void)
{
  snprintf (mc_shm_path, sizeof mc_shm_path, "/dev/shm/mv-unit-%d",
            (int) getpid ());
  struct stat a, b;
  if (mkdir (mc_shm_path, 0700) != 0)
    {
      *mc_shm_path = '\0';
      SKIP ("no writable second file system (/dev/shm) for a cross-device move");
    }
  atexit (mc_shm_cleanup);
  if (stat (mc_shm_path, &a) != 0 || stat (".", &b) != 0 || a.st_dev == b.st_dev)
    SKIP ("/dev/shm is on the same file system as the test directory");
  mc_symlink (mc_shm_path, "X");
}

/* ---- output capture ---- */

static int mc_saved_err = -1;
static void
mc_cap_err (void)
{
  fflush (stderr);
  if (mc_saved_err < 0)
    mc_saved_err = dup (2);
  capture (stderr, "err.txt");
}
/* Read what was written to stderr and restore the real stderr.  */
static char const *
mc_err_text (void)
{
  fflush (stderr);
  char const *t = mc_slurp ("err.txt");
  if (mc_saved_err >= 0)
    {
      dup2 (mc_saved_err, 2);
      close (mc_saved_err);
      mc_saved_err = -1;
    }
  return t;
}
#define CAP_ERR() mc_cap_err ()
#define CAP_OUT() capture (stdout, "out.txt")
#define ERR_TEXT() mc_err_text ()
#define OUT_TEXT() (fflush (stdout), mc_slurp ("out.txt"))

#define CHECK_CONTAINS(hay, needle)                                          \
  do { char const *h_ = (hay), *n_ = (needle);                               \
       if (!strstr (h_, n_))                                                 \
         UNIT_FAIL ("\"%s\" does not contain \"%s\"", h_, n_); } while (0)

#define CHECK_MODE(path, mode) CHECK_INT (file_mode (path) & 07777, (mode))

#endif
