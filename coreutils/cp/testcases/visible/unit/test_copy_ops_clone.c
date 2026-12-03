/* clone_file, handle_clone_fail and copy_attr (copy.c).  */
#include "copy.c"
#include "unit.h"
#include "test_copy_ops_common.h"

SIGNATURE (clone_file, int, int, int);
SIGNATURE (handle_clone_fail, bool, int, char const *, char const *,
           char const *, int, bool, enum Reflink_type);
SIGNATURE (copy_attr, bool, char const *, int, char const *, int,
           struct cp_options const *);

/* ---- clone_file: FICLONE ioctl; tmpfs does not support it ---- */

TEST (copy_ops_clone_file_unsupported_on_tmpfs)
{
  write_file ("s", "source data", 0644);
  write_file ("d", "", 0644);
  int s = open ("s", O_RDONLY), d = open ("d", O_WRONLY);
  CHECK (s >= 0 && d >= 0);
  CHECK_INT (lseek (s, 3, SEEK_SET), 3);
  errno = 0;
  CHECK_INT (clone_file (d, s), -1);
  CHECK_ERRNO (EOPNOTSUPP);
  /* nothing changed: no data, offsets untouched */
  CHECK_INT (lseek (s, 0, SEEK_CUR), 3);
  CHECK_INT (lseek (d, 0, SEEK_CUR), 0);
  close (s); close (d);
  CHECK_INT (ops_lstat ("d").st_size, 0);
  CHECK_STR (read_file ("s"), "source data");
}

TEST (copy_ops_clone_file_same_fd)
{
  write_file ("f", "abc", 0644);
  int fd = open ("f", O_RDWR);
  errno = 0;
  CHECK_INT (clone_file (fd, fd), -1);
  CHECK_ERRNO (EOPNOTSUPP);
  close (fd);
  CHECK_STR (read_file ("f"), "abc");
}

TEST (copy_ops_clone_file_bad_descriptors)
{
  write_file ("s", "abc", 0644);
  int s = open ("s", O_RDONLY);
  errno = 0;
  CHECK_INT (clone_file (-1, s), -1);
  CHECK_ERRNO (EBADF);
  int d = open ("d", O_WRONLY | O_CREAT, 0644);
  errno = 0;
  CHECK_INT (clone_file (d, -1), -1);
  CHECK_ERRNO (EBADF);
  errno = 0;
  CHECK_INT (clone_file (d, 9999), -1);
  CHECK_ERRNO (EBADF);
  close (s); close (d);
}

TEST (copy_ops_clone_file_wrong_access_modes)
{
  write_file ("s", "abc", 0644);
  write_file ("d", "", 0644);
  int s = open ("s", O_RDONLY);
  int d_ro = open ("d", O_RDONLY);
  errno = 0;
  CHECK_INT (clone_file (d_ro, s), -1);       /* destination not writable */
  CHECK_ERRNO (EBADF);
  int s_wo = open ("s", O_WRONLY);
  int d = open ("d", O_WRONLY);
  errno = 0;
  CHECK_INT (clone_file (d, s_wo), -1);       /* source not readable */
  CHECK_ERRNO (EBADF);
  close (s); close (d_ro); close (s_wo); close (d);
  CHECK_STR (read_file ("s"), "abc");
}

TEST (copy_ops_clone_file_source_directory)
{
  make_dir ("dir", 0755);
  int s = open ("dir", O_RDONLY | O_DIRECTORY);
  int d = open ("d", O_WRONLY | O_CREAT, 0644);
  errno = 0;
  CHECK_INT (clone_file (d, s), -1);
  CHECK_ERRNO (EISDIR);
  close (s); close (d);
}

TEST (copy_ops_clone_file_cross_device)
{
  int s = open ("/proc/self/status", O_RDONLY);
  if (s < 0)
    SKIP ("no /proc");
  int d = open ("d", O_WRONLY | O_CREAT, 0644);
  errno = 0;
  CHECK_INT (clone_file (d, s), -1);
  CHECK_ERRNO (EXDEV);
  close (s); close (d);
  CHECK_INT (ops_lstat ("d").st_size, 0);
}

TEST (copy_ops_clone_file_pipe_destination)
{
  write_file ("s", "abc", 0644);
  int s = open ("s", O_RDONLY);
  int p[2];
  CHECK_INT (pipe (p), 0);
  errno = 0;
  CHECK_INT (clone_file (p[1], s), -1);
  CHECK_ERRNO (EXDEV);
  close (p[0]); close (p[1]); close (s);
}

/* ---- handle_clone_fail ---- */

/* Call handle_clone_fail with errno set to ERR, stderr captured.  */
static bool
hcf (int err, char const *dst, int fd, bool new_dst, enum Reflink_type mode)
{
  errno = err;
  return handle_clone_fail (AT_FDCWD, dst, "src", dst, fd, new_dst, mode);
}

TEST (copy_ops_hcf_auto_unsupported_is_silent_fallback)
{
  write_file ("d", "", 0644);
  copy_debug.reflink = COPY_DEBUG_UNKNOWN;
  ops_capture ();
  CHECK (hcf (EOPNOTSUPP, "d", -1, true, REFLINK_AUTO));
  CHECK_STR (ops_grab ("err"), "");
  CHECK (exists ("d"));
  CHECK_INT (copy_debug.reflink, COPY_DEBUG_UNSUPPORTED);
}

TEST (copy_ops_hcf_auto_odd_errnos_not_terminal)
{
  static int const errs[] = { EOPNOTSUPP, EXDEV, EINVAL, EBADF, EISDIR,
                              ENOTTY, EPERM, ETXTBSY };
  write_file ("d", "", 0644);
  ops_capture ();
  for (size_t i = 0; i < sizeof errs / sizeof *errs; i++)
    {
      copy_debug.reflink = COPY_DEBUG_YES;
      CHECK (hcf (errs[i], "d", -1, true, REFLINK_AUTO));
      CHECK_INT (copy_debug.reflink, COPY_DEBUG_UNSUPPORTED);
    }
  CHECK_STR (ops_grab ("err"), "");
  CHECK (exists ("d"));
}

TEST (copy_ops_hcf_auto_terminal_errors_reported)
{
  static struct { int err; char const *msg; } const cases[] = {
    { EIO, "cp: failed to clone 'd' from 'src': Input/output error\n" },
    { ENOMEM, "cp: failed to clone 'd' from 'src': Cannot allocate memory\n" },
    { ENOSPC, "cp: failed to clone 'd' from 'src': No space left on device\n" },
    { EDQUOT, "cp: failed to clone 'd' from 'src': Disk quota exceeded\n" },
  };
  write_file ("d", "", 0644);
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
    {
      copy_debug.reflink = COPY_DEBUG_UNKNOWN;
      ops_capture ();
      CHECK (!hcf (cases[i].err, "d", -1, true, REFLINK_AUTO));
      CHECK_STR (ops_grab ("err"), cases[i].msg);
      CHECK_INT (copy_debug.reflink, COPY_DEBUG_UNKNOWN);  /* untouched */
      CHECK (exists ("d"));      /* REFLINK_AUTO never removes the dest */
    }
}

TEST (copy_ops_hcf_never_mode_behaves_like_auto)
{
  write_file ("d", "", 0644);
  ops_capture ();
  CHECK (hcf (EOPNOTSUPP, "d", -1, true, REFLINK_NEVER));
  CHECK (exists ("d"));
  CHECK_STR (ops_grab ("err"), "");
  ops_capture ();
  CHECK (!hcf (EIO, "d", -1, true, REFLINK_NEVER));
  CHECK (exists ("d"));
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'd' from 'src': Input/output error\n");
}

TEST (copy_ops_hcf_always_unsupported_new_dst_removed)
{
  write_file ("d", "", 0644);
  int fd = open ("d", O_WRONLY);
  copy_debug.reflink = COPY_DEBUG_UNKNOWN;
  ops_capture ();
  CHECK (!hcf (EOPNOTSUPP, "d", fd, true, REFLINK_ALWAYS));
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'd' from 'src': Operation not supported\n");
  CHECK (!exists ("d"));
  CHECK_INT (copy_debug.reflink, COPY_DEBUG_UNSUPPORTED);
  close (fd);
}

TEST (copy_ops_hcf_always_unsupported_nonempty_new_dst_still_removed)
{
  /* For a non-terminal error the size is not even checked. */
  write_file ("d", "partial", 0644);
  int fd = open ("d", O_WRONLY);
  ops_capture ();
  CHECK (!hcf (EXDEV, "d", fd, true, REFLINK_ALWAYS));
  CHECK (!exists ("d"));
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'd' from 'src': Invalid cross-device link\n");
  close (fd);
}

TEST (copy_ops_hcf_always_terminal_empty_new_dst_removed)
{
  write_file ("d", "", 0644);
  int fd = open ("d", O_WRONLY);
  copy_debug.reflink = COPY_DEBUG_YES;
  ops_capture ();
  CHECK (!hcf (EIO, "d", fd, true, REFLINK_ALWAYS));
  CHECK (!exists ("d"));
  CHECK_INT (copy_debug.reflink, COPY_DEBUG_YES);
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'd' from 'src': Input/output error\n");
  close (fd);
}

TEST (copy_ops_hcf_always_terminal_nonempty_new_dst_kept)
{
  write_file ("d", "partially cloned", 0644);
  int fd = open ("d", O_WRONLY);
  CHECK_INT (lseek (fd, 2, SEEK_SET), 2);
  ops_capture ();
  CHECK (!hcf (ENOSPC, "d", fd, true, REFLINK_ALWAYS));
  CHECK (exists ("d"));
  CHECK_STR (read_file ("d"), "partially cloned");
  /* lseek (SEEK_END) moved the descriptor's offset to the end */
  CHECK_INT (lseek (fd, 0, SEEK_CUR), 16);
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'd' from 'src': No space left on device\n");
  close (fd);
}

TEST (copy_ops_hcf_always_terminal_without_descriptor_kept)
{
  /* dest_desc == -1 (the fclonefileat case): lseek fails, so keep it. */
  write_file ("d", "", 0644);
  ops_capture ();
  CHECK (!hcf (EIO, "d", -1, true, REFLINK_ALWAYS));
  CHECK (exists ("d"));
  ops_grab ("err");
}

TEST (copy_ops_hcf_always_existing_dst_kept)
{
  write_file ("d", "", 0644);
  int fd = open ("d", O_WRONLY);
  copy_debug.reflink = COPY_DEBUG_UNKNOWN;
  ops_capture ();
  CHECK (!hcf (EOPNOTSUPP, "d", fd, false, REFLINK_ALWAYS));
  CHECK (exists ("d"));
  CHECK_INT (copy_debug.reflink, COPY_DEBUG_UNSUPPORTED);
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'd' from 'src': Operation not supported\n");
  close (fd);
}

TEST (copy_ops_hcf_always_dst_already_gone_is_quiet)
{
  ops_capture ();
  CHECK (!hcf (EOPNOTSUPP, "gone", -1, true, REFLINK_ALWAYS));
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'gone' from 'src': Operation not supported\n");
}

TEST (copy_ops_hcf_always_cannot_remove_dst)
{
  make_dir ("d", 0755);                    /* unlinkat (..., 0) -> EISDIR */
  ops_capture ();
  CHECK (!hcf (EOPNOTSUPP, "d", -1, true, REFLINK_ALWAYS));
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'd' from 'src': Operation not supported\n"
             "cp: cannot remove 'd': Is a directory\n");
}

TEST (copy_ops_hcf_always_cannot_remove_dst_permission)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  make_dir ("ro", 0755);
  write_file ("ro/d", "", 0644);
  chmod ("ro", 0555);
  ops_capture ();
  CHECK (!hcf (EOPNOTSUPP, "ro/d", -1, true, REFLINK_ALWAYS));
  CHECK (exists ("ro/d"));
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'ro/d' from 'src': Operation not supported\n"
             "cp: cannot remove 'ro/d': Permission denied\n");
}

TEST (copy_ops_hcf_uses_dirfd_and_relname)
{
  make_dir ("sub", 0755);
  write_file ("sub/d", "", 0644);
  write_file ("d", "", 0644);              /* must not be touched */
  int dfd = open ("sub", O_RDONLY | O_DIRECTORY);
  ops_capture ();
  errno = EOPNOTSUPP;
  CHECK (!handle_clone_fail (dfd, "d", "s s", "sub/d", -1, true,
                             REFLINK_ALWAYS));
  CHECK (!exists ("sub/d"));
  CHECK (exists ("d"));
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'sub/d' from 's s': Operation not supported\n");
  close (dfd);
}

/* ---- copy_attr: built without xattr support (USE_XATTR unset) ---- */

TEST (copy_ops_copy_attr_without_xattr_support_is_noop_success)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "src", 0640);
  write_file ("d", "dst", 0600);
  ops_set_times ("d", 100, 0, 200, 0);
  struct stat before = ops_lstat ("d");
  int s = open ("s", O_RDONLY), d = open ("d", O_WRONLY);
  ops_capture ();
  errno = 1234;
  CHECK (copy_attr ("s", s, "d", d, &x));            /* by descriptor */
  CHECK_INT (errno, 1234);
  CHECK (copy_attr ("s", -1, "d", -1, &x));          /* by name */
  x.require_preserve_xattr = true;
  x.preserve_xattr = true;
  x.data_copy_required = false;
  CHECK (copy_attr ("nosuch", -1, "nodir/x", -1, &x));
  x.reduce_diagnostics = true;
  CHECK (copy_attr ("s", s, "d", -1, &x));
  CHECK_INT (errno, 1234);
  CHECK_STR (ops_grab ("err"), "");
  CHECK_STR (ops_grab ("out"), "");
  struct stat after = ops_lstat ("d");
  CHECK_INT (after.st_mode, before.st_mode);
  CHECK_INT (after.st_mtim.tv_sec, 200);
  CHECK_INT (after.st_size, 3);
  CHECK_STR (read_file ("d"), "dst");
  CHECK (!exists ("nodir"));
  CHECK_INT (lseek (s, 0, SEEK_CUR), 0);
  close (s); close (d);
}

TEST (copy_ops_copy_reg_preserve_xattr_without_support)
{
  /* copy_reg masks preserve_xattr with USE_XATTR, so --preserve=xattr
     is accepted and the copy succeeds.  */
  struct cp_options x; ops_opts (&x);
  x.preserve_xattr = true;
  x.require_preserve_xattr = true;
  umask (022);
  write_file ("s", "abc", 0444);
  struct stat sb = ops_stat ("s");
  bool nd = true;
  CHECK (copy_reg ("s", "d", AT_FDCWD, "d", &x, 0444, 0, &nd, &sb));
  CHECK_INT (PERM ("d"), 0444);     /* no temporary u+w left behind */
  CHECK_STR (read_file ("d"), "abc");
}
