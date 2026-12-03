/* copy_reg, clone_file and create_hard_link (copy.c) under injected
   system-call results.  This file defines fstat, close, fchmod, unlinkat and
   ioctl itself; the test executable's definitions take precedence over
   libc's, so copy.o, force-link.o and gnulib call them.  Each one forwards
   to the kernel with syscall() unless a test arms a fault for a file whose
   name (from /proc/self/fd) ends in a given suffix.  This reaches error
   paths a normal user cannot trigger otherwise: fstat failing on a file
   that was just opened, close failing, fchmod failing on a file the user
   owns, a destination that disappears between open and unlink, and a
   successful FICLONE (tmpfs has no reflink).  */
#include "copy.c"
#include "unit.h"
#include "test_copy_ops_common.h"

#include <stdarg.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>

SIGNATURE (copy_reg, bool, char const *, char const *, int, char const *,
           const struct cp_options *, mode_t, mode_t, bool *, struct stat *);
SIGNATURE (clone_file, int, int, int);
SIGNATURE (create_hard_link, bool, char const *, int, char const *,
           char const *, int, char const *, bool, bool, bool);

/* ---- interposed system calls ---- */

static char const *fault_fstat_suffix;  /* fail fstat on this file */
static char const *fault_close_suffix;  /* close it, then report failure */
static char const *fault_fchmod_suffix; /* fail fchmod on this file */
static int fault_errno = EIO;
static int fault_fchmod_calls;          /* fchmod calls on the target */

/* unlinkat: 1 = remove the file, then report ENOENT (it "vanished");
   2 = forward, then clobber errno on success (allowed by POSIX).  */
static int fault_unlinkat_mode;
static int fault_unlinkat_calls;

/* ioctl (FICLONE): 0 = forward; 1 = report success without cloning;
   >1 = fail with that errno.  The descriptors' names are recorded.  */
static int fault_ficlone;
static char ficlone_dst[4096], ficlone_src[4096];
static int ficlone_calls;

static void
fd_name (int fd, char *buf, size_t size)
{
  char p[64];
  snprintf (p, sizeof p, "/proc/self/fd/%d", fd);
  ssize_t n = readlink (p, buf, size - 1);
  buf[n < 0 ? 0 : n] = '\0';
}

static bool
fd_is (int fd, char const *suffix)
{
  if (!suffix)
    return false;
  char buf[4096];
  fd_name (fd, buf, sizeof buf);
  size_t n = strlen (buf), s = strlen (suffix);
  return s <= n && strcmp (buf + n - s, suffix) == 0;
}

int
fstat (int fd, struct stat *st)
{
  if (fd_is (fd, fault_fstat_suffix))
    {
      errno = fault_errno;
      return -1;
    }
  long r = syscall (SYS_fstat, fd, st);
  return r < 0 ? -1 : 0;
}

int
close (int fd)
{
  bool fail = fd_is (fd, fault_close_suffix);
  long r = syscall (SYS_close, fd);
  if (fail && r == 0)
    {
      errno = fault_errno;
      return -1;
    }
  return r < 0 ? -1 : 0;
}

int
fchmod (int fd, mode_t mode)
{
  if (fd_is (fd, fault_fchmod_suffix))
    {
      fault_fchmod_calls++;
      errno = fault_errno;
      return -1;
    }
  return syscall (SYS_fchmod, fd, mode) < 0 ? -1 : 0;
}

int
unlinkat (int dirfd, char const *name, int flags)
{
  fault_unlinkat_calls++;
  long r = syscall (SYS_unlinkat, dirfd, name, flags);
  if (fault_unlinkat_mode == 1 && r == 0)
    {
      errno = ENOENT;
      return -1;
    }
  if (fault_unlinkat_mode == 2 && r == 0)
    errno = EBUSY;
  return r < 0 ? -1 : 0;
}

int
ioctl (int fd, unsigned long int req, ...)
{
  va_list ap;
  va_start (ap, req);
  long arg = va_arg (ap, long);
  va_end (ap);
#ifdef FICLONE
  if (req == FICLONE && fault_ficlone)
    {
      ficlone_calls++;
      fd_name (fd, ficlone_dst, sizeof ficlone_dst);
      fd_name ((int) arg, ficlone_src, sizeof ficlone_src);
      if (fault_ficlone == 1)
        return 0;
      errno = fault_ficlone;
      return -1;
    }
#endif
  return syscall (SYS_ioctl, fd, req, arg) < 0 ? -1 : 0;
}

/* ---- helpers ---- */

static bool
reg (char const *src, char const *dst, struct cp_options const *x,
     mode_t dst_mode, mode_t omitted, bool *new_dst)
{
  struct stat sb = ops_stat (src);
  return copy_reg (src, dst, AT_FDCWD, dst, x, dst_mode, omitted, new_dst, &sb);
}

/* The lowest free descriptor: unchanged after a call means no fd leaked.  */
static int
next_fd (void)
{
  int fd = dup (0);
  syscall (SYS_close, fd);
  return fd;
}

/* ---- fstat failures ---- */

TEST (copy_ops_fault_reg_fstat_source_fails)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "data", 0644);
  fault_fstat_suffix = "/s";
  ops_capture ();
  int fd0 = next_fd ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("err"), "cp: cannot fstat 's': Input/output error\n");
  CHECK_STR (ops_grab ("out"), "");
  CHECK (!nd);                       /* untouched: failed before dst logic */
  CHECK (!exists ("d"));
  CHECK_INT (next_fd (), fd0);       /* source descriptor closed */
}

TEST (copy_ops_fault_reg_fstat_destination_fails)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "data", 0644);
  fault_fstat_suffix = "/d";
  ops_capture ();
  int fd0 = next_fd ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0600, 0, &nd));
  CHECK_STR (ops_grab ("err"), "cp: cannot fstat 'd': Input/output error\n");
  CHECK (nd);                        /* the destination was created */
  CHECK (exists ("d"));
  CHECK_INT (ops_lstat ("d").st_size, 0);   /* no data copied */
  CHECK_INT (next_fd (), fd0);       /* both descriptors closed */
}

TEST (copy_ops_fault_reg_fstat_destination_skipped_without_data_copy)
{
  /* --attributes-only with no ownership to preserve does not fstat dst.  */
  struct cp_options x; ops_opts (&x);
  x.data_copy_required = false;
  write_file ("s", "data", 0644);
  write_file ("d", "old!", 0644);
  fault_fstat_suffix = "/d";
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("err"), "");
  CHECK (!nd);
  CHECK_STR (read_file ("d"), "old!");
}

TEST (copy_ops_fault_reg_fstat_destination_needed_for_ownership)
{
  /* --attributes-only with --preserve=ownership does fstat dst.  */
  struct cp_options x; ops_opts (&x);
  x.data_copy_required = false;
  x.preserve_ownership = true;
  write_file ("s", "data", 0644);
  write_file ("d", "old!", 0644);
  fault_fstat_suffix = "/d";
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("err"), "cp: cannot fstat 'd': Input/output error\n");
  CHECK_STR (read_file ("d"), "old!");
}

/* ---- close failures ---- */

TEST (copy_ops_fault_reg_close_destination_fails)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "payload", 0644);
  fault_close_suffix = "/d";
  ops_capture ();
  int fd0 = next_fd ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("err"), "cp: failed to close 'd': Input/output error\n");
  CHECK_STR (ops_grab ("out"), "");
  CHECK (nd);
  CHECK_STR (read_file ("d"), "payload");   /* data was written first */
  CHECK_INT (next_fd (), fd0);
}

TEST (copy_ops_fault_reg_close_source_fails)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "payload", 0644);
  fault_close_suffix = "/s";
  ops_capture ();
  int fd0 = next_fd ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("err"), "cp: failed to close 's': Input/output error\n");
  CHECK (nd);
  CHECK_STR (read_file ("d"), "payload");
  CHECK_INT (next_fd (), fd0);
}

TEST (copy_ops_fault_reg_close_source_fails_after_open_error)
{
  /* The source is still closed (and its failure reported) when the
     destination cannot be created.  */
  struct cp_options x; ops_opts (&x);
  write_file ("s", "payload", 0644);
  fault_close_suffix = "/s";
  ops_capture ();
  bool nd = true;
  CHECK (!reg ("s", "nodir/d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create regular file 'nodir/d': No such file or directory\n"
             "cp: failed to close 's': Input/output error\n");
}

TEST (copy_ops_fault_reg_descriptors_closed_on_success_and_error)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "payload", 0644);
  ops_capture ();
  int fd0 = next_fd ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_INT (next_fd (), fd0);
  nd = true;                          /* d exists: O_EXCL fails */
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_INT (next_fd (), fd0);
  make_dir ("dir", 0755);             /* read error mid-copy */
  nd = false;
  CHECK (!reg ("dir", "e", &x, 0644, 0, &nd));
  CHECK_INT (next_fd (), fd0);
  ops_grab ("err");
}

/* ---- chmod failures ---- */

TEST (copy_ops_fault_reg_omitted_permissions_chmod_fails)
{
  struct cp_options x; ops_opts (&x);
  umask (022);
  write_file ("s", "data", 0755);
  fault_fchmod_suffix = "/d";
  fault_errno = EPERM;
  ops_capture ();
  bool nd = false;
  /* Created 0700 & ~umask; restoring 0755 fails but is not required. */
  CHECK (reg ("s", "d", &x, 0755, 0055, &nd));
  CHECK_STR (ops_grab ("err"),
             "cp: preserving permissions for 'd': Operation not permitted\n");
  CHECK_INT (fault_fchmod_calls, 1);
  CHECK_INT (PERM ("d"), 0700);
  CHECK_STR (read_file ("d"), "data");
}

TEST (copy_ops_fault_reg_omitted_permissions_chmod_fails_required)
{
  struct cp_options x; ops_opts (&x);
  x.require_preserve = true;
  umask (022);
  write_file ("s", "data", 0755);
  fault_fchmod_suffix = "/d";
  fault_errno = EPERM;
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0755, 0055, &nd));
  CHECK_STR (ops_grab ("err"),
             "cp: preserving permissions for 'd': Operation not permitted\n");
  CHECK_INT (PERM ("d"), 0700);
}

TEST (copy_ops_fault_reg_omitted_permissions_all_masked_no_chmod)
{
  /* Omitted bits all in the umask: no chmod is attempted at all.  */
  struct cp_options x; ops_opts (&x);
  umask (077);
  write_file ("s", "data", 0755);
  fault_fchmod_suffix = "/d";
  fault_errno = EPERM;
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0755, 0055, &nd));
  CHECK_STR (ops_grab ("err"), "");
  CHECK_INT (fault_fchmod_calls, 0);
  CHECK_INT (PERM ("d"), 0700);
}

TEST (copy_ops_fault_reg_no_preserve_mode_chmod_fails)
{
  struct cp_options x; ops_opts (&x);
  x.explicit_no_preserve_mode = true;
  umask (022);
  write_file ("s", "data", 0600);
  fault_fchmod_suffix = "/d";
  fault_errno = EPERM;
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0600, 0, &nd));
  CHECK_STR (ops_grab ("err"),
             "cp: setting permissions for 'd': Operation not permitted\n");
  CHECK (fault_fchmod_calls >= 1);
  CHECK_INT (PERM ("d"), 0600);       /* stays as created */
  CHECK_STR (read_file ("d"), "data");
}

/* ---- destination vanishing between open and unlink (cp -f) ---- */

TEST (copy_ops_fault_reg_force_unlink_reports_enoent)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  /* open fails with EACCES, and by the time cp unlinks it the file is
     gone (ENOENT): that is not an error, and cp creates the file.  */
  struct cp_options x; ops_opts (&x);
  x.unlink_dest_after_failed_open = true;
  x.verbose = true;
  write_file ("s", "new", 0644);
  write_file ("d", "old", 0444);
  struct stat old = ops_lstat ("d");
  fault_unlinkat_mode = 1;
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("out"), "");       /* no "removed" message */
  CHECK_STR (ops_grab ("err"), "");
  CHECK (nd);
  CHECK_INT (fault_unlinkat_calls, 1);
  CHECK_STR (read_file ("d"), "new");
  CHECK_INT (PERM ("d"), 0644);
  (void) old;
}

/* ---- FICLONE success / failure (simulated) ---- */

TEST (copy_ops_fault_reg_clone_success_skips_data_copy)
{
  struct cp_options x; ops_opts (&x);
  x.reflink_mode = REFLINK_AUTO;
  x.debug = true;
  write_file ("s", "contents", 0644);
  fault_ficlone = 1;
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("out"),
             "copy offload: unknown, reflink: yes, sparse detection: unknown\n");
  CHECK_STR (ops_grab ("err"), "");
  CHECK_INT (ficlone_calls, 1);
  /* ioctl (dest_fd, FICLONE, src_fd).  */
  size_t n = strlen (ficlone_dst);
  CHECK (n >= 2 && strcmp (ficlone_dst + n - 2, "/d") == 0);
  n = strlen (ficlone_src);
  CHECK (n >= 2 && strcmp (ficlone_src + n - 2, "/s") == 0);
  CHECK (nd);
  CHECK_INT (ops_lstat ("d").st_size, 0);  /* the fake clone copied nothing */
  CHECK_INT (PERM ("d"), 0644 & ~ cached_umask ());
}

TEST (copy_ops_fault_reg_clone_success_always_existing_dst)
{
  struct cp_options x; ops_opts (&x);
  x.reflink_mode = REFLINK_ALWAYS;
  write_file ("s", "contents", 0644);
  write_file ("d", "previous data", 0600);
  fault_ficlone = 1;
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("err"), "");
  CHECK (!nd);
  CHECK_INT (ops_lstat ("d").st_size, 0);  /* opened with O_TRUNC */
  CHECK_INT (PERM ("d"), 0600);            /* existing mode kept */
}

TEST (copy_ops_fault_reg_clone_not_tried_for_attributes_only)
{
  struct cp_options x; ops_opts (&x);
  x.reflink_mode = REFLINK_ALWAYS;
  x.data_copy_required = false;
  write_file ("s", "contents", 0644);
  fault_ficlone = 1;
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_INT (ficlone_calls, 0);
  CHECK_STR (ops_grab ("err"), "");
}

TEST (copy_ops_fault_reg_clone_not_tried_for_reflink_never)
{
  struct cp_options x; ops_opts (&x);
  x.reflink_mode = REFLINK_NEVER;
  write_file ("s", "contents", 0644);
  fault_ficlone = 1;
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_INT (ficlone_calls, 0);
  CHECK_STR (read_file ("d"), "contents");
  ops_grab ("err");
}

TEST (copy_ops_fault_reg_clone_terminal_error_auto)
{
  /* ENOSPC from FICLONE is reported even in auto mode; the partially
     created destination is kept (only --reflink=always removes it).  */
  struct cp_options x; ops_opts (&x);
  x.reflink_mode = REFLINK_AUTO;
  x.debug = true;
  write_file ("s", "contents", 0644);
  fault_ficlone = ENOSPC;
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'd' from 's': No space left on device\n");
  CHECK_STR (ops_grab ("out"),
             "copy offload: unknown, reflink: unknown, sparse detection: unknown\n");
  CHECK (exists ("d"));
  CHECK_INT (ops_lstat ("d").st_size, 0);
}

TEST (copy_ops_fault_reg_clone_terminal_error_always_empty_removed)
{
  struct cp_options x; ops_opts (&x);
  x.reflink_mode = REFLINK_ALWAYS;
  write_file ("s", "contents", 0644);
  fault_ficlone = EIO;
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'd' from 's': Input/output error\n");
  CHECK (!exists ("d"));
}

TEST (copy_ops_fault_clone_file_forwards_descriptors)
{
  write_file ("s", "x", 0644);
  int sfd = open ("s", O_RDONLY);
  int dfd = open ("d", O_WRONLY | O_CREAT, 0644);
  fault_ficlone = 1;
  CHECK_INT (clone_file (dfd, sfd), 0);
  size_t n = strlen (ficlone_dst);
  CHECK (n >= 2 && strcmp (ficlone_dst + n - 2, "/d") == 0);
  n = strlen (ficlone_src);
  CHECK (n >= 2 && strcmp (ficlone_src + n - 2, "/s") == 0);
  fault_ficlone = EXDEV;
  errno = 0;
  CHECK_INT (clone_file (dfd, sfd), -1);
  CHECK_ERRNO (EXDEV);
}

/* ---- create_hard_link reports force_linkat's error, not errno ---- */

TEST (copy_ops_fault_link_error_uses_returned_errno)
{
  /* With replace, force_linkat links a temporary name, rename fails
     (EISDIR), then unlinks the temporary; that unlink is allowed to
     change errno, so the diagnostic must use the returned error.  */
  write_file ("s", "data", 0644);
  make_dir ("d", 0755);
  fault_unlinkat_mode = 2;
  ops_capture ();
  CHECK (!create_hard_link ("s", AT_FDCWD, "s", "d", AT_FDCWD, "d",
                            true, true, false));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link 'd' to 's': Is a directory\n");
  CHECK_STR (ops_grab ("out"), "");
  CHECK_INT (ops_lstat ("s").st_nlink, 1);   /* temporary link removed */
}
