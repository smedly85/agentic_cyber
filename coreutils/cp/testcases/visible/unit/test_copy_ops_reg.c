/* copy_reg (copy.c): regular-file copy -- data, sizes, modes, existing and
   unwritable destinations, dangling symlinks, reflink, timestamps,
   ownership, sparse files, --debug output, error paths.  */
#include "copy.c"
#include "unit.h"
#include "test_copy_ops_common.h"

SIGNATURE (copy_reg, bool, char const *, char const *, int, char const *,
           const struct cp_options *, mode_t, mode_t, bool *, struct stat *);

/* Call copy_reg with SRC's current stat as src_sb, dst in the cwd.  */
static bool
reg (char const *src, char const *dst, struct cp_options const *x,
     mode_t dst_mode, mode_t omitted, bool *new_dst)
{
  struct stat sb = ops_stat (src);
  return copy_reg (src, dst, AT_FDCWD, dst, x, dst_mode, omitted, new_dst, &sb);
}

/* ---- basic data copy ---- */

TEST (copy_ops_reg_new_basic)
{
  struct cp_options x; ops_opts (&x);
  umask (022);
  write_file ("s", "hello\n", 0644);
  struct stat sb = ops_stat ("s");
  struct stat orig = sb;
  sb.st_size = 999;           /* stale fields: copy_reg refreshes *src_sb */
  sb.st_mtim.tv_sec = 1;
  ops_capture ();
  int probe = open ("s", O_RDONLY);      /* lowest free descriptor */
  close (probe);
  bool nd = true;
  CHECK (copy_reg ("s", "d", AT_FDCWD, "d", &x, 0644, 0, &nd, &sb));
  CHECK (nd);
  CHECK_INT (sb.st_size, 6);
  CHECK_INT (sb.st_ino, orig.st_ino);
  CHECK_INT (sb.st_mtim.tv_sec, orig.st_mtim.tv_sec);
  CHECK_STR (read_file ("d"), "hello\n");
  CHECK_STR (read_file ("s"), "hello\n");
  CHECK (S_ISREG (file_mode ("d")));
  CHECK_INT (PERM ("d"), 0644);
  CHECK (ops_lstat ("d").st_ino != orig.st_ino);
  CHECK_INT (ops_lstat ("d").st_nlink, 1);
  CHECK_STR (ops_grab ("out"), "");
  CHECK_STR (ops_grab ("err"), "");
  /* the source descriptor and the destination descriptor were closed */
  int fd = open ("s", O_RDONLY);
  CHECK_INT (fd, probe);
  close (fd);
}

TEST (copy_ops_reg_new_mode_masked_by_umask)
{
  struct cp_options x; ops_opts (&x);
  umask (027);
  write_file ("s", "x", 0777);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0777, 0, &nd));
  CHECK_INT (PERM ("d"), 0750);
}

TEST (copy_ops_reg_omitted_permissions_restored_after_copy)
{
  struct cp_options x; ops_opts (&x);
  umask (070);
  write_file ("s", "abc", 0755);
  bool nd = true;
  /* created as 0755 & ~007 & ~umask = 0700; omitted bits (007) not
     masked by the umask are added back: 0755 & ~070 = 0705.  */
  CHECK (reg ("s", "d", &x, 0755, 0007, &nd));
  CHECK_INT (PERM ("d"), 0705);
  CHECK_STR (read_file ("d"), "abc");
}

TEST (copy_ops_reg_omitted_permissions_all_masked)
{
  struct cp_options x; ops_opts (&x);
  umask (077);
  write_file ("s", "abc", 0755);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0755, 0077, &nd));
  CHECK_INT (PERM ("d"), 0700);
}

TEST (copy_ops_reg_empty_source)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "", 0644);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (exists ("d"));
  CHECK_INT (ops_lstat ("d").st_size, 0);
  CHECK_INT (ops_lstat ("d").st_blocks, 0);
}

TEST (copy_ops_reg_boundary_sizes)
{
  static size_t const sizes[] = { 1, 511, 512, 513, 4095, 4096, 4097,
                                  65535, 65536, 65537, 131071, 131072,
                                  131073, 262145, (1 << 20) + 3 };
  struct cp_options x; ops_opts (&x);
  for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++)
    {
      unlink ("d");
      ops_write_pattern ("s", sizes[i], 0644);
      bool nd = true;
      CHECK (reg ("s", "d", &x, 0644, 0, &nd));
      CHECK_INT (ops_lstat ("d").st_size, sizes[i]);
      if (!ops_same_content ("s", "d"))
        UNIT_FAIL ("content mismatch at size %zu", sizes[i]);
    }
}

TEST (copy_ops_reg_sparse_never_still_copies_data)
{
  struct cp_options x; ops_opts (&x);
  x.sparse_mode = SPARSE_NEVER;
  ops_write_pattern ("s", 200000, 0600);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0600, 0, &nd));
  CHECK (ops_same_content ("s", "d"));
}

/* ---- existing destination (new_dst == false) ---- */

TEST (copy_ops_reg_existing_dst_truncated_and_overwritten)
{
  struct cp_options x; ops_opts (&x);
  umask (022);
  write_file ("s", "new", 0755);
  write_file ("d", "much longer old content", 0600);
  ino_t ino = ops_lstat ("d").st_ino;
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0755, 0, &nd));
  CHECK (!nd);
  CHECK_STR (read_file ("d"), "new");
  CHECK_INT (ops_lstat ("d").st_ino, ino);     /* same inode, rewritten */
  CHECK_INT (PERM ("d"), 0600);                /* mode of existing file kept */
}

TEST (copy_ops_reg_existing_dst_attributes_only_keeps_data)
{
  struct cp_options x; ops_opts (&x);
  x.data_copy_required = false;
  write_file ("s", "new", 0644);
  write_file ("d", "old content", 0644);
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (!nd);
  CHECK_STR (read_file ("d"), "old content");
}

TEST (copy_ops_reg_attributes_only_new_dst_is_empty)
{
  struct cp_options x; ops_opts (&x);
  x.data_copy_required = false;
  x.reflink_mode = REFLINK_ALWAYS;   /* --attributes-only overrides --reflink */
  x.debug = true;                    /* no debug line without data copy */
  write_file ("s", "data", 0644);
  ops_capture ();
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (exists ("d"));
  CHECK_INT (ops_lstat ("d").st_size, 0);
  CHECK_STR (ops_grab ("out"), "");
  CHECK_STR (ops_grab ("err"), "");
  CHECK_INT (copy_debug.reflink, COPY_DEBUG_UNKNOWN);
}

TEST (copy_ops_reg_missing_dst_sets_new_dst)
{
  struct cp_options x; ops_opts (&x);
  umask (022);
  write_file ("s", "abc", 0644);
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0640, 0, &nd));
  CHECK (nd);
  CHECK_STR (read_file ("d"), "abc");
  CHECK_INT (PERM ("d"), 0640);
}

TEST (copy_ops_reg_existing_dst_unwritable_fails)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; ops_opts (&x);
  write_file ("s", "new", 0644);
  write_file ("d", "old", 0444);
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (!nd);
  CHECK_STR (read_file ("d"), "old");
  CHECK_INT (PERM ("d"), 0444);
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create regular file 'd': Permission denied\n");
  CHECK_STR (ops_grab ("out"), "");
}

TEST (copy_ops_reg_existing_dst_unwritable_force_replaces)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; ops_opts (&x);
  x.unlink_dest_after_failed_open = true;
  umask (022);
  write_file ("s", "new", 0644);
  write_file ("d", "old", 0444);
  ops_link ("d", "d.keep");
  ino_t ino = ops_lstat ("d").st_ino;
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0664, 0, &nd));
  CHECK (nd);
  CHECK_STR (read_file ("d"), "new");
  CHECK (ops_lstat ("d").st_ino != ino);
  CHECK_INT (PERM ("d"), 0644);
  CHECK_STR (read_file ("d.keep"), "old");     /* old inode untouched */
  CHECK_INT (ops_lstat ("d.keep").st_nlink, 1);
  CHECK_STR (ops_grab ("out"), "");
  CHECK_STR (ops_grab ("err"), "");
}

TEST (copy_ops_reg_force_verbose_reports_removal)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; ops_opts (&x);
  x.unlink_dest_after_failed_open = true;
  x.verbose = true;
  write_file ("s", "new", 0644);
  write_file ("d e", "old", 0444);
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d e", &x, 0644, 0, &nd));
  CHECK_STR (read_file ("d e"), "new");
  CHECK_STR (ops_grab ("out"), "removed 'd e'\n");
  CHECK_STR (ops_grab ("err"), "");
}

TEST (copy_ops_reg_force_unlink_fails)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; ops_opts (&x);
  x.unlink_dest_after_failed_open = true;
  x.verbose = true;
  write_file ("s", "new", 0644);
  make_dir ("ro", 0755);
  write_file ("ro/d", "old", 0444);
  chmod ("ro", 0555);
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "ro/d", &x, 0644, 0, &nd));
  CHECK (!nd);
  CHECK_STR (read_file ("ro/d"), "old");
  CHECK_STR (ops_grab ("err"), "cp: cannot remove 'ro/d': Permission denied\n");
  CHECK_STR (ops_grab ("out"), "");
}

TEST (copy_ops_reg_existing_dst_is_directory)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "new", 0644);
  make_dir ("d", 0755);
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create regular file 'd': Is a directory\n");
}

TEST (copy_ops_reg_force_dst_is_directory_cannot_remove)
{
  struct cp_options x; ops_opts (&x);
  x.unlink_dest_after_failed_open = true;
  write_file ("s", "new", 0644);
  make_dir ("d", 0755);
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_STR (ops_grab ("err"), "cp: cannot remove 'd': Is a directory\n");
}

TEST (copy_ops_reg_force_dst_vanished_is_created)
{
  /* unlink_dest_after_failed_open with ENOENT from open: no unlink. */
  struct cp_options x; ops_opts (&x);
  x.unlink_dest_after_failed_open = true;
  x.verbose = true;
  write_file ("s", "new", 0644);
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (nd);
  CHECK_STR (read_file ("d"), "new");
  CHECK_STR (ops_grab ("out"), "");
}

TEST (copy_ops_reg_existing_dev_full_write_error)
{
  struct cp_options x; ops_opts (&x);
  if (access ("/dev/full", W_OK) != 0)
    SKIP ("/dev/full not writable here");
  write_file ("s", "some data", 0644);
  ops_capture ();
  bool nd = false;
  struct stat sb = ops_stat ("s");
  CHECK (!copy_reg ("s", "/dev/full", AT_FDCWD, "/dev/full", &x, 0644, 0,
                    &nd, &sb));
  CHECK (!nd);
  CHECK_STR (ops_grab ("err"),
             "cp: error writing '/dev/full': No space left on device\n");
}

/* ---- new destination creation failures ---- */

TEST (copy_ops_reg_new_dst_already_exists)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "new", 0644);
  write_file ("d", "old", 0644);
  ops_capture ();
  bool nd = true;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (read_file ("d"), "old");
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create regular file 'd': File exists\n");
}

TEST (copy_ops_reg_new_dst_missing_parent)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "new", 0644);
  ops_capture ();
  bool nd = true;
  CHECK (!reg ("s", "nodir/d", &x, 0644, 0, &nd));
  CHECK (!exists ("nodir"));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create regular file 'nodir/d': No such file or directory\n");
}

TEST (copy_ops_reg_new_dst_parent_not_dir)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "new", 0644);
  write_file ("f", "", 0644);
  ops_capture ();
  bool nd = true;
  CHECK (!reg ("s", "f/d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create regular file 'f/d': Not a directory\n");
}

TEST (copy_ops_reg_new_dst_unwritable_parent)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; ops_opts (&x);
  write_file ("s", "new", 0644);
  make_dir ("ro", 0555);
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "ro/d", &x, 0644, 0, &nd));
  CHECK (nd);                     /* open said ENOENT first */
  CHECK (!exists ("ro/d"));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create regular file 'ro/d': Permission denied\n");
}

TEST (copy_ops_reg_name_too_long)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "new", 0644);
  char name[300];
  memset (name, 'n', 299);
  name[299] = '\0';
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", name, &x, 0644, 0, &nd));
  char *err = ops_grab ("err");
  CHECK (strstr (err, "cp: cannot create regular file '") == err);
  CHECK (strstr (err, "': File name too long\n") != NULL);
}

TEST (copy_ops_reg_trailing_slash_reports_enotdir)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "new", 0644);
  ops_capture ();
  bool nd = true;
  CHECK (!reg ("s", "x/", &x, 0644, 0, &nd));
  CHECK (!exists ("x"));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create regular file 'x/': Not a directory\n");
}

TEST (copy_ops_reg_trailing_slash_only_in_relname_keeps_eisdir)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "new", 0644);
  struct stat sb = ops_stat ("s");
  ops_capture ();
  bool nd = true;
  CHECK (!copy_reg ("s", "x", AT_FDCWD, "x/", &x, 0644, 0, &nd, &sb));
  CHECK (!exists ("x"));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create regular file 'x': Is a directory\n");
}

/* ---- dangling destination symlinks ---- */

TEST (copy_ops_reg_dangling_symlink_refused_new_dst)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "new", 0644);
  ops_symlink ("target", "d");
  ops_capture ();
  bool nd = true;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (!exists ("target"));
  CHECK (S_ISLNK (file_mode ("d")));
  CHECK_STR (ops_grab ("err"),
             "cp: not writing through dangling symlink 'd'\n");
}

TEST (copy_ops_reg_dangling_symlink_refused_existing_dst)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "new", 0644);
  ops_symlink ("target", "d");
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (nd);
  CHECK (!exists ("target"));
  CHECK_STR (ops_grab ("err"),
             "cp: not writing through dangling symlink 'd'\n");
}

TEST (copy_ops_reg_dangling_symlink_posixly_correct_writes_through)
{
  struct cp_options x; ops_opts (&x);
  x.open_dangling_dest_symlink = true;
  umask (022);
  write_file ("s", "new", 0644);
  ops_symlink ("target", "d");
  ops_capture ();
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0640, 0, &nd));
  CHECK (S_ISLNK (file_mode ("d")));
  CHECK_STR (read_file ("target"), "new");
  CHECK_INT (PERM ("target"), 0640);
  CHECK_STR (ops_grab ("err"), "");
}

TEST (copy_ops_reg_dangling_symlink_move_mode_eexist)
{
  struct cp_options x; ops_opts (&x);
  x.move_mode = true;
  write_file ("s", "new", 0644);
  ops_symlink ("target", "d");
  ops_capture ();
  bool nd = true;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (!exists ("target"));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create regular file 'd': File exists\n");
}

TEST (copy_ops_reg_existing_symlink_to_file_written_through)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "new", 0644);
  write_file ("target", "old old", 0600);
  ops_symlink ("target", "d");
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (!nd);
  CHECK (S_ISLNK (file_mode ("d")));
  CHECK_STR (read_file ("target"), "new");
}

/* ---- source errors ---- */

TEST (copy_ops_reg_source_missing)
{
  struct cp_options x; ops_opts (&x);
  struct stat sb = { 0 };
  ops_capture ();
  bool nd = true;
  CHECK (!copy_reg ("nosuch", "d", AT_FDCWD, "d", &x, 0644, 0, &nd, &sb));
  CHECK (nd);
  CHECK (!exists ("d"));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot open 'nosuch' for reading: No such file or directory\n");
}

TEST (copy_ops_reg_source_unreadable)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; ops_opts (&x);
  write_file ("s", "secret", 0000);
  ops_capture ();
  bool nd = true;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (!exists ("d"));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot open 's' for reading: Permission denied\n");
}

TEST (copy_ops_reg_source_symlink_not_followed_with_deref_never)
{
  struct cp_options x; ops_opts (&x);
  write_file ("f", "data", 0644);
  ops_symlink ("f", "s");
  ops_capture ();
  bool nd = true;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (!exists ("d"));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot open 's' for reading: Too many levels of symbolic links\n");
}

TEST (copy_ops_reg_source_symlink_followed_with_deref)
{
  struct cp_options x; ops_opts (&x);
  x.dereference = DEREF_ALWAYS;
  write_file ("f", "data", 0644);
  ops_symlink ("f", "s");
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (S_ISREG (file_mode ("d")));
  CHECK_STR (read_file ("d"), "data");
  x.dereference = DEREF_COMMAND_LINE_ARGUMENTS;
  unlink ("d");
  nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (read_file ("d"), "data");
}

TEST (copy_ops_reg_source_replaced_while_copying)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "data", 0644);
  write_file ("other", "x", 0644);
  struct stat sb = ops_stat ("other");
  ino_t other_ino = sb.st_ino;
  ops_capture ();
  bool nd = true;
  CHECK (!copy_reg ("s", "d", AT_FDCWD, "d", &x, 0644, 0, &nd, &sb));
  CHECK (!exists ("d"));
  CHECK_INT (sb.st_ino, other_ino);           /* not refreshed */
  CHECK_STR (ops_grab ("err"),
             "cp: skipping file 's', as it was replaced while being copied\n");
}

TEST (copy_ops_reg_source_is_directory_read_error)
{
  struct cp_options x; ops_opts (&x);
  make_dir ("dir", 0755);
  ops_capture ();
  bool nd = true;
  CHECK (!reg ("dir", "d", &x, 0644, 0, &nd));
  CHECK (exists ("d"));                       /* created before the read */
  CHECK_INT (ops_lstat ("d").st_size, 0);
  CHECK_STR (ops_grab ("err"), "cp: error copying 'dir' to 'd': Is a directory\n");
}

TEST (copy_ops_reg_source_fifo)
{
  struct cp_options x; ops_opts (&x);
  if (mkfifo ("fifo", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  fflush (NULL);
  pid_t pid = fork ();
  if (pid == 0)
    {
      int fd = open ("fifo", O_WRONLY);
      ssize_t n = write (fd, "through a pipe", 14);
      _exit (n == 14 ? 0 : 1);
    }
  bool nd = true;
  CHECK (reg ("fifo", "d", &x, 0644, 0, &nd));
  int st; waitpid (pid, &st, 0);
  CHECK (WIFEXITED (st) && WEXITSTATUS (st) == 0);
  CHECK (S_ISREG (file_mode ("d")));
  CHECK_STR (read_file ("d"), "through a pipe");
}

/* ---- dst_dirfd + relative name ---- */

TEST (copy_ops_reg_uses_dirfd_and_relname)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; ops_opts (&x);
  umask (022);
  write_file ("s", "in dir", 0644);
  make_dir ("odir", 0755);
  int dfd = open ("odir", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  struct stat sb = ops_stat ("s");
  bool nd = true;
  CHECK (copy_reg ("s", "odir/d", dfd, "d", &x, 0644, 0, &nd, &sb));
  CHECK_STR (read_file ("odir/d"), "in dir");
  CHECK (!exists ("d"));
  /* error messages name dst_name, not the relative name */
  write_file ("odir/ro", "old", 0444);
  ops_capture ();
  nd = false;
  sb = ops_stat ("s");
  CHECK (!copy_reg ("s", "odir/ro", dfd, "ro", &x, 0644, 0, &nd, &sb));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create regular file 'odir/ro': Permission denied\n");
  /* unlink through the dirfd */
  x.unlink_dest_after_failed_open = true;
  nd = false;
  sb = ops_stat ("s");
  CHECK (copy_reg ("s", "odir/ro", dfd, "ro", &x, 0644, 0, &nd, &sb));
  CHECK_STR (read_file ("odir/ro"), "in dir");
  close (dfd);
}

/* ---- reflink ---- */

TEST (copy_ops_reg_reflink_auto_falls_back)
{
  struct cp_options x; ops_opts (&x);
  x.reflink_mode = REFLINK_AUTO;
  ops_write_pattern ("s", 10000, 0644);
  ops_capture ();
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (ops_same_content ("s", "d"));
  /* tmpfs has no FICLONE: recorded as unsupported, silently */
  CHECK_INT (copy_debug.reflink, COPY_DEBUG_UNSUPPORTED);
  CHECK_STR (ops_grab ("err"), "");
  CHECK_STR (ops_grab ("out"), "");
}

TEST (copy_ops_reg_reflink_never_debug_output)
{
  struct cp_options x; ops_opts (&x);
  x.reflink_mode = REFLINK_NEVER;
  x.debug = true;
  write_file ("s", "abc", 0644);
  ops_capture ();
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_INT (copy_debug.reflink, COPY_DEBUG_NO);
  char *out = ops_grab ("out");
  CHECK (strncmp (out, "copy offload: ", 14) == 0);
  CHECK (strstr (out, ", reflink: no, sparse detection: ") != NULL);
  CHECK (out[strlen (out) - 1] == '\n');
  CHECK (strchr (out, '\n') == out + strlen (out) - 1);   /* one line */
  CHECK_STR (read_file ("d"), "abc");
}

TEST (copy_ops_reg_reflink_auto_debug_output)
{
  struct cp_options x; ops_opts (&x);
  x.debug = true;
  write_file ("s", "abc", 0644);
  ops_capture ();
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  char *out = ops_grab ("out");
  CHECK (strstr (out, ", reflink: unsupported, sparse detection: ") != NULL);
}

TEST (copy_ops_reg_reflink_always_new_dst_removed)
{
  struct cp_options x; ops_opts (&x);
  x.reflink_mode = REFLINK_ALWAYS;
  write_file ("s", "abc", 0644);
  ops_capture ();
  bool nd = true;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (!exists ("d"));
  CHECK_INT (copy_debug.reflink, COPY_DEBUG_UNSUPPORTED);
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'd' from 's': Operation not supported\n");
}

TEST (copy_ops_reg_reflink_always_existing_dst_kept_truncated)
{
  /* GNU behaviour: the existing destination was opened with O_TRUNC
     before the clone attempt; it is not removed (not new) and is left
     empty.  */
  struct cp_options x; ops_opts (&x);
  x.reflink_mode = REFLINK_ALWAYS;
  write_file ("s", "abc", 0644);
  write_file ("d", "old data", 0644);
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (exists ("d"));
  CHECK_INT (ops_lstat ("d").st_size, 0);
  CHECK_STR (ops_grab ("err"),
             "cp: failed to clone 'd' from 's': Operation not supported\n");
}

/* ---- timestamps ---- */

TEST (copy_ops_reg_preserve_timestamps)
{
  struct cp_options x; ops_opts (&x);
  x.preserve_timestamps = true;
  write_file ("s", "abc", 0644);
  ops_set_times ("s", 500000000, 111, 1000000000, 123456789);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  struct stat d = ops_lstat ("d");
  CHECK_INT (d.st_mtim.tv_sec, 1000000000);
  CHECK_INT (d.st_mtim.tv_nsec, 123456789);
  /* atime is taken from the refreshed src_sb (the copy read the source,
     which may update its atime under relatime), so compare with it */
  struct stat s = ops_lstat ("s");
  CHECK (d.st_atim.tv_sec == 500000000 || d.st_atim.tv_sec == s.st_atim.tv_sec);
}

TEST (copy_ops_reg_preserve_timestamps_existing_dst)
{
  struct cp_options x; ops_opts (&x);
  x.preserve_timestamps = true;
  write_file ("s", "abc", 0644);
  write_file ("d", "zzzzzz", 0644);
  ops_set_times ("s", 700000000, 0, 800000000, 42);
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_INT (ops_lstat ("d").st_mtim.tv_sec, 800000000);
  CHECK_INT (ops_lstat ("d").st_mtim.tv_nsec, 42);
  CHECK_STR (read_file ("d"), "abc");
}

TEST (copy_ops_reg_no_preserve_timestamps_is_now)
{
  struct cp_options x; ops_opts (&x);
  write_file ("s", "abc", 0644);
  ops_set_times ("s", 500000000, 0, 1000000000, 0);
  time_t before = time (NULL);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (ops_lstat ("d").st_mtim.tv_sec >= before - 2);
}

/* ---- mode handling ---- */

TEST (copy_ops_reg_preserve_mode_ignores_umask)
{
  struct cp_options x; ops_opts (&x);
  x.preserve_mode = true;
  umask (077);
  write_file ("s", "abc", 0751);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0751, 0, &nd));
  CHECK_INT (PERM ("d"), 0751);
  /* existing destination gets the source mode too */
  write_file ("e", "old", 0600);
  nd = false;
  CHECK (reg ("s", "e", &x, 0751, 0, &nd));
  CHECK_INT (PERM ("e"), 0751);
}

TEST (copy_ops_reg_move_mode_copies_mode)
{
  struct cp_options x; ops_opts (&x);
  x.move_mode = true;
  umask (077);
  write_file ("s", "abc", 0754);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0754, 0, &nd));
  CHECK_INT (PERM ("d"), 0754);
}

TEST (copy_ops_reg_set_mode_exact)
{
  struct cp_options x; ops_opts (&x);
  x.set_mode = true;
  x.mode = 0604;
  umask (077);
  write_file ("s", "abc", 0777);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0777, 0, &nd));
  CHECK_INT (PERM ("d"), 0604);
  write_file ("e", "old", 0700);
  nd = false;
  CHECK (reg ("s", "e", &x, 0777, 0, &nd));
  CHECK_INT (PERM ("e"), 0604);
}

TEST (copy_ops_reg_explicit_no_preserve_mode)
{
  struct cp_options x; ops_opts (&x);
  x.explicit_no_preserve_mode = true;
  umask (022);
  write_file ("s", "abc", 0755);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0755, 0, &nd));
  CHECK_INT (PERM ("d"), 0644);        /* 0666 & ~umask */
  /* existing destination: mode untouched */
  write_file ("e", "old", 0700);
  nd = false;
  CHECK (reg ("s", "e", &x, 0755, 0, &nd));
  CHECK_INT (PERM ("e"), 0700);
  CHECK_STR (read_file ("e"), "abc");
}

/* ---- ownership ---- */

TEST (copy_ops_reg_preserve_ownership_same_owner)
{
  struct cp_options x; ops_opts (&x);
  x.preserve_ownership = true;
  x.require_preserve = true;
  write_file ("s", "abc", 0644);
  ops_capture ();
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_INT (ops_lstat ("d").st_uid, getuid ());
  CHECK_INT (ops_lstat ("d").st_gid, getgid ());
  CHECK_STR (ops_grab ("err"), "");
}

TEST (copy_ops_reg_preserve_ownership_foreign_owner_unprivileged)
{
  struct cp_options x; ops_opts (&x);
  if (geteuid () == 0)
    SKIP ("needs a non-root user");
  struct stat ps;
  if (stat ("/etc/passwd", &ps) != 0 || ps.st_uid == geteuid ())
    SKIP ("/etc/passwd not owned by another user");
  x.preserve_ownership = true;
  x.require_preserve = true;
  ops_capture ();
  bool nd = true;
  CHECK (reg ("/etc/passwd", "d", &x, 0644, 0, &nd));
  CHECK (ops_same_content ("/etc/passwd", "d"));
  CHECK_INT (ops_lstat ("d").st_uid, geteuid ());     /* chown failed, OK */
  CHECK_STR (ops_grab ("err"), "");
}

TEST (copy_ops_reg_preserve_ownership_failure_strips_setuid)
{
  struct cp_options x; ops_opts (&x);
  if (geteuid () == 0)
    SKIP ("needs a non-root user");
  char const *src = "/usr/bin/su";
  struct stat ss;
  if (stat (src, &ss) != 0 || !(ss.st_mode & S_ISUID) || ss.st_uid == geteuid ()
      || access (src, R_OK) != 0)
    SKIP ("no readable foreign setuid file at %s", src);
  x.preserve_mode = true;
  x.preserve_ownership = true;
  bool nd = true;
  CHECK (reg (src, "d", &x, ss.st_mode & 07777, 0, &nd));
  CHECK_INT (PERM ("d"), ss.st_mode & 0777);          /* S_ISUID dropped */
  CHECK (ops_same_content (src, "d"));
  /* without -p ownership, the setuid bit is copied (we own the copy) */
  x.preserve_ownership = false;
  nd = true;
  CHECK (reg (src, "e", &x, ss.st_mode & 07777, 0, &nd));
  CHECK (PERM ("e") & S_ISUID);
}

TEST (copy_ops_reg_preserve_ownership_privileged_failure_required)
{
  struct cp_options x; ops_opts (&x);
  if (geteuid () == 0)
    SKIP ("needs a non-root user");
  struct stat ps;
  if (stat ("/etc/passwd", &ps) != 0 || ps.st_uid == geteuid ())
    SKIP ("/etc/passwd not owned by another user");
  x.preserve_ownership = true;
  x.chown_privileges = true;       /* claims privilege: failure is an error */
  x.require_preserve = true;
  ops_capture ();
  bool nd = true;
  CHECK (!reg ("/etc/passwd", "d", &x, 0644, 0, &nd));
  CHECK (exists ("d"));
  CHECK (ops_same_content ("/etc/passwd", "d"));
  CHECK_STR (ops_grab ("err"),
             "cp: failed to preserve ownership for 'd': Operation not permitted\n");
}

TEST (copy_ops_reg_preserve_ownership_privileged_failure_not_required)
{
  struct cp_options x; ops_opts (&x);
  if (geteuid () == 0)
    SKIP ("needs a non-root user");
  struct stat ps;
  if (stat ("/etc/passwd", &ps) != 0 || ps.st_uid == geteuid ())
    SKIP ("/etc/passwd not owned by another user");
  x.preserve_ownership = true;
  x.chown_privileges = true;
  x.require_preserve = false;
  ops_capture ();
  bool nd = true;
  CHECK (reg ("/etc/passwd", "d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("err"),
             "cp: failed to preserve ownership for 'd': Operation not permitted\n");
}

/* ---- sparse files ---- */

static void
make_sparse (char const *path, off_t hole_end)
{
  int fd = open (path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK (fd >= 0);
  CHECK_INT (pwrite (fd, "A", 1, 0), 1);
  CHECK_INT (pwrite (fd, "B", 1, hole_end), 1);
  close (fd);
}

static char
byte_at (char const *path, off_t off)
{
  int fd = open (path, O_RDONLY);
  char c = '?';
  if (pread (fd, &c, 1, off) != 1)
    c = '?';
  close (fd);
  return c;
}

TEST (copy_ops_reg_sparse_auto_keeps_holes)
{
  struct cp_options x; ops_opts (&x);
  off_t end = 4 << 20;
  make_sparse ("s", end);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  struct stat d = ops_lstat ("d");
  CHECK_INT (d.st_size, end + 1);
  CHECK (d.st_blocks * 512 < (1 << 20));
  CHECK_INT (byte_at ("d", 0), 'A');
  CHECK_INT (byte_at ("d", end), 'B');
  CHECK_INT (byte_at ("d", end / 2), 0);
  int fd = open ("d", O_RDONLY);
  off_t hole = lseek (fd, 0, SEEK_HOLE);
  CHECK (hole > 0 && hole < end);
  close (fd);
}

TEST (copy_ops_reg_sparse_never_fills_holes)
{
  struct cp_options x; ops_opts (&x);
  x.sparse_mode = SPARSE_NEVER;
  off_t end = 1 << 20;
  make_sparse ("s", end);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  struct stat d = ops_lstat ("d");
  CHECK_INT (d.st_size, end + 1);
  CHECK (d.st_blocks * 512 >= end);
  int fd = open ("d", O_RDONLY);
  CHECK_INT (lseek (fd, 0, SEEK_HOLE), end + 1);   /* no hole before EOF */
  close (fd);
  CHECK (ops_same_content ("s", "d"));
}

TEST (copy_ops_reg_sparse_always_punches_zero_runs)
{
  struct cp_options x; ops_opts (&x);
  x.sparse_mode = SPARSE_ALWAYS;
  size_t len = 2 << 20;
  char *buf = calloc (len + 1, 1);
  buf[len] = 'X';
  int fd = open ("s", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK_INT (write (fd, buf, len + 1), len + 1);
  close (fd);
  free (buf);
  CHECK (ops_lstat ("s").st_blocks * 512 >= (off_t) len);   /* not sparse */
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_INT (ops_lstat ("d").st_size, len + 1);
  CHECK (ops_lstat ("d").st_blocks * 512 < (1 << 20));
  CHECK_INT (byte_at ("d", len), 'X');
  CHECK (ops_same_content ("s", "d"));
}

TEST (copy_ops_reg_sparse_auto_dense_zeros_not_punched)
{
  struct cp_options x; ops_opts (&x);
  size_t len = 1 << 20;
  char *buf = calloc (len, 1);
  int fd = open ("s", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK_INT (write (fd, buf, len), len);
  close (fd);
  free (buf);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_INT (ops_lstat ("d").st_size, len);
  CHECK (ops_lstat ("d").st_blocks * 512 >= (off_t) len);
}

TEST (copy_ops_reg_sparse_trailing_hole)
{
  struct cp_options x; ops_opts (&x);
  int fd = open ("s", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK_INT (write (fd, "A", 1), 1);
  CHECK_INT (ftruncate (fd, 3 << 20), 0);
  close (fd);
  bool nd = true;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_INT (ops_lstat ("d").st_size, 3 << 20);
  CHECK (ops_lstat ("d").st_blocks * 512 < (1 << 20));
  CHECK_INT (byte_at ("d", 0), 'A');
  CHECK (ops_same_content ("s", "d"));
}

TEST (copy_ops_reg_sparse_into_existing_larger_dst)
{
  struct cp_options x; ops_opts (&x);
  off_t end = 2 << 20;
  make_sparse ("s", end);
  ops_write_pattern ("d", 3 << 20, 0644);
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_INT (ops_lstat ("d").st_size, end + 1);
  CHECK (ops_same_content ("s", "d"));
}

/* ---- SELinux context options (this build has no SELinux: every
   context operation fails with ENOTSUP) ---- */

TEST (copy_ops_reg_preserve_context_existing_dst_required_fails)
{
  struct cp_options x; ops_opts (&x);
  x.preserve_security_context = true;
  x.require_preserve_context = true;
  write_file ("s", "new", 0644);
  write_file ("d", "old data", 0644);
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (!nd);
  CHECK_INT (ops_lstat ("d").st_size, 0);   /* already opened with O_TRUNC */
  CHECK_STR (ops_grab ("err"),
             "cp: failed to set the security context of 'd': Operation not supported\n");
}

TEST (copy_ops_reg_preserve_context_existing_dst_not_required)
{
  struct cp_options x; ops_opts (&x);
  x.preserve_security_context = true;      /* like cp -a: ENOTSUP is quiet */
  write_file ("s", "new", 0644);
  write_file ("d", "old data", 0644);
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (read_file ("d"), "new");
  CHECK_STR (ops_grab ("err"), "");
}

TEST (copy_ops_reg_preserve_context_attributes_only_warns)
{
  struct cp_options x; ops_opts (&x);
  x.preserve_security_context = true;
  x.data_copy_required = false;            /* all errors are reported */
  write_file ("s", "new", 0644);
  write_file ("d", "old data", 0644);
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (read_file ("d"), "old data");
  CHECK_STR (ops_grab ("err"),
             "cp: failed to set the security context of 'd': Operation not supported\n");
}

static struct selabel_handle *
dummy_handle (void)
{
  static char dummy;
  return (struct selabel_handle *) &dummy;
}

TEST (copy_ops_reg_set_context_existing_and_new_dst)
{
  struct cp_options x; ops_opts (&x);
  x.set_security_context = dummy_handle ();   /* -Z */
  write_file ("s", "new", 0644);
  write_file ("d", "old data", 0644);
  ops_capture ();
  bool nd = false;
  CHECK (reg ("s", "d", &x, 0644, 0, &nd));   /* existing dst */
  CHECK_STR (read_file ("d"), "new");
  nd = false;
  CHECK (reg ("s", "e", &x, 0644, 0, &nd));   /* ENOENT -> new dst */
  CHECK (nd);
  CHECK_STR (read_file ("e"), "new");
  CHECK_STR (ops_grab ("err"), "");
}

TEST (copy_ops_reg_set_context_process_ctx_failure)
{
  /* Both context options with require_preserve_context and a missing
     destination: set_process_security_ctx fails before creating it.  */
  struct cp_options x; ops_opts (&x);
  x.set_security_context = dummy_handle ();
  x.preserve_security_context = true;
  x.require_preserve_context = true;
  write_file ("s", "new", 0644);
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK (!nd);
  CHECK (!exists ("d"));
  CHECK_STR (ops_grab ("err"),
             "cp: failed to get security context of 's': Operation not supported\n");
}

/* ---- attribute failures on a destination we do not own: /dev/null ---- */

static void
need_foreign_dev_null (void)
{
  struct stat st;
  if (geteuid () == 0)
    SKIP ("needs a non-root user");
  if (stat ("/dev/null", &st) != 0 || st.st_uid == geteuid ()
      || access ("/dev/null", W_OK) != 0)
    SKIP ("/dev/null not a writable, foreign-owned file here");
}

static bool
reg_to_dev_null (struct cp_options const *x)
{
  struct stat sb = ops_stat ("s");
  bool nd = false;
  bool r = copy_reg ("s", "/dev/null", AT_FDCWD, "/dev/null", x, 0644, 0,
                     &nd, &sb);
  CHECK (!nd);
  return r;
}

TEST (copy_ops_reg_preserve_times_failure_required)
{
  need_foreign_dev_null ();
  struct cp_options x; ops_opts (&x);
  x.preserve_timestamps = true;
  x.require_preserve = true;
  write_file ("s", "data", 0644);
  ops_set_times ("s", 1000, 0, 2000, 0);
  ops_capture ();
  CHECK (!reg_to_dev_null (&x));
  CHECK_STR (ops_grab ("err"),
             "cp: preserving times for '/dev/null': Operation not permitted\n");
  CHECK (ops_stat ("/dev/null").st_mtim.tv_sec != 2000);
}

TEST (copy_ops_reg_preserve_times_failure_not_required)
{
  need_foreign_dev_null ();
  struct cp_options x; ops_opts (&x);
  x.preserve_timestamps = true;
  write_file ("s", "data", 0644);
  ops_set_times ("s", 1000, 0, 2000, 0);
  ops_capture ();
  CHECK (reg_to_dev_null (&x));
  CHECK_STR (ops_grab ("err"),
             "cp: preserving times for '/dev/null': Operation not permitted\n");
}

TEST (copy_ops_reg_preserve_mode_failure)
{
  need_foreign_dev_null ();
  struct cp_options x; ops_opts (&x);
  x.preserve_mode = true;
  x.require_preserve = true;
  write_file ("s", "data", 0600);
  mode_t before = file_mode ("/dev/null");
  ops_capture ();
  CHECK (!reg_to_dev_null (&x));
  CHECK_STR (ops_grab ("err"),
             "cp: preserving permissions for '/dev/null': Operation not permitted\n");
  CHECK_INT (file_mode ("/dev/null"), before);
  /* not required (mv): reported, but success */
  x.require_preserve = false;
  ops_capture ();
  CHECK (reg_to_dev_null (&x));
  CHECK_STR (ops_grab ("err"),
             "cp: preserving permissions for '/dev/null': Operation not permitted\n");
}

TEST (copy_ops_reg_set_mode_failure)
{
  need_foreign_dev_null ();
  struct cp_options x; ops_opts (&x);
  x.set_mode = true;
  x.mode = 0600;
  write_file ("s", "data", 0644);
  ops_capture ();
  CHECK (!reg_to_dev_null (&x));          /* --mode failure always fails */
  CHECK_STR (ops_grab ("err"),
             "cp: setting permissions for '/dev/null': Operation not permitted\n");
}

TEST (copy_ops_reg_preserve_ownership_clearing_permissions_fails)
{
  /* Existing foreign-owned dst with -p: the restrictive temporary mode
     cannot be set; unprivileged, that is silent, and fatal only with
     require_preserve.  */
  need_foreign_dev_null ();
  struct cp_options x; ops_opts (&x);
  x.preserve_ownership = true;
  x.preserve_mode = true;
  x.require_preserve = true;
  write_file ("s", "data", 0600);
  ops_capture ();
  CHECK (!reg_to_dev_null (&x));
  CHECK_STR (ops_grab ("err"), "");
}

/* ---- creation mode when the copy fails midway (verifier additions) ---- */

TEST (copy_ops_reg_omitted_permissions_left_off_when_copy_fails)
{
  /* The file is created with DST_MODE & ~OMITTED_PERMISSIONS; the omitted
     bits are added only after a successful copy, so a read error leaves
     them off.  */
  struct cp_options x; ops_opts (&x);
  umask (022);
  make_dir ("dir", 0755);
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("dir", "d", &x, 0755, 0055, &nd));
  CHECK (nd);
  CHECK_INT (PERM ("d"), 0700);
  CHECK_STR (ops_grab ("err"), "cp: error copying 'dir' to 'd': Is a directory\n");
}

TEST (copy_ops_reg_force_does_not_unlink_dangling_symlink)
{
  /* cp -f onto a dangling symlink: open fails with ENOENT, which does not
     trigger the unlink; the O_EXCL create then refuses the symlink.  */
  struct cp_options x; ops_opts (&x);
  x.unlink_dest_after_failed_open = true;
  x.verbose = true;
  write_file ("s", "new", 0644);
  ops_symlink ("target", "d");
  ops_capture ();
  bool nd = false;
  CHECK (!reg ("s", "d", &x, 0644, 0, &nd));
  CHECK_STR (ops_grab ("out"), "");            /* no "removed 'd'" */
  CHECK_STR (ops_grab ("err"),
             "cp: not writing through dangling symlink 'd'\n");
  CHECK (S_ISLNK (file_mode ("d")));
  CHECK (!exists ("target"));
  CHECK (nd);
}
