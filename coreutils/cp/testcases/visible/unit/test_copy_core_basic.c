/* copy() / copy_internal(): regular files, source errors, option validation,
   output (verbose/debug), special files.  */
#include "copy.c"
#include "unit.h"
#include "test_copy_core_util.h"

TEST (core_copy_regular_new_file)
{
  struct cp_options x; core_opts (&x);
  umask (022);
  write_file ("a", "hello\n", 0640);
  bool into_self = true, rs = true;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into_self, &rs));
  CHECK (!into_self);                     /* always cleared */
  CHECK (rs);                             /* untouched outside move mode */
  CHECK_STR (slurp ("b"), "hello\n");
  CHECK_INT (file_mode ("b") & 07777, 0640);
  CHECK (S_ISREG (file_mode ("b")));
  CHECK (!same_ino ("a", "b"));
  CHECK_INT (lst ("a").st_nlink, 1);
  /* top-level names recorded for the "into itself" diagnostic */
  CHECK_STR (top_level_src_name, "a");
  CHECK_STR (top_level_dst_name, "b");
  /* destination recorded in dest_info, source in src_info */
  struct stat sb = lst ("b");
  CHECK (seen_file (x.dest_info, "b", &sb));
  struct stat sa = lst ("a");
  CHECK (seen_file (x.src_info, "a", &sa));
}

TEST (core_copy_mode_honours_umask_not_preserve)
{
  struct cp_options x; core_opts (&x);
  umask (077);
  write_file ("a", "x", 0666);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_INT (file_mode ("b") & 07777, 0600);
}

TEST (core_copy_empty_file)
{
  struct cp_options x; core_opts (&x);
  write_file ("a", "", 0644);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_INT (lst ("b").st_size, 0);
}

TEST (core_copy_large_file_with_hole)
{
  struct cp_options x; core_opts (&x);
  int fd = open ("a", O_WRONLY | O_CREAT, 0644);
  CHECK (fd >= 0);
  CHECK_INT (pwrite (fd, "A", 1, 0), 1);
  CHECK_INT (pwrite (fd, "Z", 1, 4 * 1024 * 1024), 1);
  close (fd);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  struct stat sb = lst ("b");
  CHECK_INT (sb.st_size, 4 * 1024 * 1024 + 1);
  CHECK (sb.st_blocks * 512 < 1024 * 1024);   /* hole preserved (SPARSE_AUTO) */
  char c;
  fd = open ("b", O_RDONLY);
  CHECK_INT (pread (fd, &c, 1, 4 * 1024 * 1024), 1);
  CHECK_INT (c, 'Z');
  CHECK_INT (pread (fd, &c, 1, 4096), 1);
  CHECK_INT (c, 0);
  close (fd);
}

TEST (core_copy_missing_source)
{
  struct cp_options x; core_opts (&x);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("nope", "b", &x, &s));
  CHECK (!exists ("b"));
  CHECK_STR (ERR_TEXT (), "cp: cannot stat 'nope': No such file or directory\n");
}

TEST (core_copy_source_component_not_dir)
{
  struct cp_options x; core_opts (&x);
  write_file ("f", "x", 0644);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("f/x", "b", &x, &s));
  CHECK_STR (ERR_TEXT (), "cp: cannot stat 'f/x': Not a directory\n");
}

TEST (core_copy_source_name_too_long)
{
  struct cp_options x; core_opts (&x);
  char name[5000];
  memset (name, 'n', sizeof name - 1);
  name[sizeof name - 1] = '\0';
  CAP_ERR ();
  bool s;
  CHECK (!cp1 (name, "b", &x, &s));
  CHECK_CONTAINS (ERR_TEXT (), "File name too long");
}

TEST (core_copy_source_unreadable)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; core_opts (&x);
  write_file ("a", "secret", 0000);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "b", &x, &s));
  CHECK_CONTAINS (ERR_TEXT (), "cp: cannot open 'a' for reading: Permission denied");
  /* the hash entry for the failed copy is forgotten (un_backup path) */
  struct stat sa = lst ("a");
  CHECK (src_to_dest_lookup (sa.st_ino, sa.st_dev) == NULL);
}

TEST (core_copy_dest_dir_unwritable)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; core_opts (&x);
  write_file ("a", "x", 0644);
  make_dir ("d", 0555);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "d/b", &x, &s));
  CHECK (!exists ("d/b"));
  CHECK_CONTAINS (ERR_TEXT (), "cp: cannot create regular file 'd/b': Permission denied");
}

TEST (core_copy_directory_without_recursive)
{
  struct cp_options x; core_opts (&x);
  make_dir ("d", 0755);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("d", "e", &x, &s));
  CHECK (!exists ("e"));
  CHECK_STR (ERR_TEXT (), "cp: -r not specified; omitting directory 'd'\n");
}

TEST (core_copy_directory_install_mode_message)
{
  struct cp_options x; core_opts (&x);
  x.install_mode = true;
  make_dir ("d", 0755);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("d", "e", &x, &s));
  CHECK_STR (ERR_TEXT (), "cp: omitting directory 'd'\n");
}

TEST (core_copy_dst_relname_with_dirfd)
{
  struct cp_options x; core_opts (&x);
  write_file ("a", "via fd", 0644);
  make_dir ("t", 0755);
  int dfd = open ("t", O_RDONLY | O_DIRECTORY);
  bool s, rs;
  CHECK (copy ("a", "t/b", dfd, "b", 0, &x, &s, &rs));
  CHECK_STR (slurp ("t/b"), "via fd");
  close (dfd);
}

TEST (core_copy_empty_relname_means_dot)
{
  /* An empty DST_RELNAME stands for the directory DST_DIRFD itself ("."). */
  struct cp_options x; core_opts (&x);
  write_file ("a", "x", 0644);
  make_dir ("t", 0755);
  int dfd = open ("t", O_RDONLY | O_DIRECTORY);
  char dn[] = "t";
  CAP_ERR ();
  bool s, rs;
  CHECK (!copy ("a", dn, dfd, dn + 1, 0, &x, &s, NULL));
  CHECK_STR (ERR_TEXT (), "cp: cannot overwrite directory 't' with non-directory 'a'\n");
  CHECK (S_ISDIR (file_mode ("t")));
  (void) rs;
  close (dfd);
}

TEST (core_copy_nonexistent_dst_positive_skips_stat)
{
  struct cp_options x; core_opts (&x);
  write_file ("a", "new", 0644);
  bool s, rs;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 1, &x, &s, &rs));
  CHECK_STR (slurp ("b"), "new");
}

TEST (core_copy_nonexistent_dst_negative_dangling_symlink)
{
  /* nonexistent_dst < 0 with a regular source: dst not stat'ed; a dangling
     symlink destination is then refused by copy_reg. */
  struct cp_options x; core_opts (&x);
  write_file ("a", "new", 0644);
  CHECK (symlink ("target", "b") == 0);
  CAP_ERR ();
  bool s, rs;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", -1, &x, &s, &rs));
  CHECK (!exists ("target"));
  CHECK_CONTAINS (ERR_TEXT (), "not writing through dangling symlink 'b'");
}

TEST (core_copy_dangling_dest_symlink_posix)
{
  struct cp_options x; core_opts (&x);
  x.open_dangling_dest_symlink = true;
  write_file ("a", "new", 0644);
  CHECK (symlink ("target", "b") == 0);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("target"), "new");
  CHECK_STR (link_target ("b"), "target");
}

TEST (core_copy_dst_stat_enotdir)
{
  struct cp_options x; core_opts (&x);
  write_file ("a", "x", 0644);
  write_file ("f", "x", 0644);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "f/b", &x, &s));
  CHECK_STR (ERR_TEXT (), "cp: cannot stat 'f/b': Not a directory\n");
}

TEST (core_copy_dst_symlink_loop_without_force)
{
  struct cp_options x; core_opts (&x);
  write_file ("a", "x", 0644);
  CHECK (symlink ("b", "b") == 0);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "b", &x, &s));
  CHECK_STR (link_target ("b"), "b");
  CHECK_STR (ERR_TEXT (), "cp: cannot stat 'b': Too many levels of symbolic links\n");
}

TEST (core_copy_dst_symlink_loop_with_force)
{
  /* cp -f: ELOOP is tolerated, the open fails, dst is unlinked and recreated. */
  struct cp_options x; core_opts (&x);
  x.unlink_dest_after_failed_open = true;
  write_file ("a", "x", 0644);
  CHECK (symlink ("b", "b") == 0);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK (S_ISREG (file_mode ("b")));
  CHECK_STR (slurp ("b"), "x");
}

TEST (core_copy_verbose_output)
{
  struct cp_options x; core_opts (&x);
  x.verbose = true;
  write_file ("a", "x", 0644);
  CAP_OUT ();
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (OUT_TEXT (), "'a' -> 'b'\n");
}

TEST (core_copy_same_source_twice_warns)
{
  struct cp_options x; core_opts (&x);
  write_file ("a", "x", 0644);
  make_dir ("d", 0755);
  bool s;
  CHECK (cp1 ("a", "d/a", &x, &s));
  CHECK (unlink ("d/a") == 0);
  CAP_ERR ();
  CHECK (cp1 ("./a", "d/a", &x, &s));       /* warns, returns true, no copy */
  CHECK (!exists ("d/a"));
  CHECK_STR (ERR_TEXT (), "cp: warning: source file './a' specified more than once\n");
}

TEST (core_copy_same_source_twice_with_backup_copies)
{
  struct cp_options x; core_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "x", 0644);
  make_dir ("d", 0755);
  bool s;
  CHECK (cp1 ("a", "d/a", &x, &s));
  CHECK (unlink ("d/a") == 0);
  CHECK (cp1 ("a", "d/a", &x, &s));
  CHECK_STR (slurp ("d/a"), "x");
}

TEST (core_copy_src_info_null_disables_duplicate_check)
{
  struct cp_options x; core_opts (&x);
  x.src_info = NULL;
  x.dest_info = NULL;
  write_file ("a", "x", 0644);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK (cp1 ("a", "c", &x, &s));
  CHECK_STR (slurp ("c"), "x");
}

TEST (core_copy_invalid_options_abort)
{
  /* valid_options: hard_link && symbolic_link is rejected via affirm(). */
  struct cp_options x; core_opts (&x);
  x.hard_link = x.symbolic_link = true;
  write_file ("a", "x", 0644);
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      int fd = open ("/dev/null", O_WRONLY);
      dup2 (fd, 2);
      bool s;
      cp1 ("a", "b", &x, &s);
      UNIT_EXIT (0);
    }
  int w;
  waitpid (p, &w, 0);
  CHECK (!(WIFEXITED (w) && WEXITSTATUS (w) == 0));
  CHECK (!exists ("b"));
}

TEST (core_copy_invalid_backup_type_abort)
{
  struct cp_options x; core_opts (&x);
  x.sparse_mode = SPARSE_UNUSED;
  write_file ("a", "x", 0644);
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      int fd = open ("/dev/null", O_WRONLY);
      dup2 (fd, 2);
      bool s;
      cp1 ("a", "b", &x, &s);
      UNIT_EXIT (0);
    }
  int w;
  waitpid (p, &w, 0);
  CHECK (!(WIFEXITED (w) && WEXITSTATUS (w) == 0));
  CHECK (!exists ("b"));
}

TEST (core_copy_fifo_recursive)
{
  struct cp_options x; core_opts_r (&x);
  umask (022);
  CHECK (mkfifo ("p", 0640) == 0);
  bool s;
  CHECK (cp1 ("p", "q", &x, &s));
  CHECK (S_ISFIFO (file_mode ("q")));
  CHECK_INT (file_mode ("q") & 07777, 0640);
}

TEST (core_copy_fifo_preserve_timestamps)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_timestamps = true;
  CHECK (mkfifo ("p", 0644) == 0);
  set_time ("p", 1000000);
  bool s;
  CHECK (cp1 ("p", "q", &x, &s));
  CHECK_INT (lst ("q").st_mtime, 1000000);
  CHECK_INT (lst ("q").st_atime, 1000000);
}

TEST (core_copy_fifo_omitted_permissions_restored)
{
  /* With preserve_ownership, group/other bits are omitted at mknod time and
     restored afterwards (umask 0). */
  struct cp_options x; core_opts_r (&x);
  x.preserve_ownership = true;
  umask (0);
  CHECK (mkfifo ("p", 0666) == 0);
  CHECK (chmod ("p", 0666) == 0);
  bool s;
  CHECK (cp1 ("p", "q", &x, &s));
  CHECK_INT (file_mode ("q") & 07777, 0666);
  CHECK_INT (lst ("q").st_uid, getuid ());
}

TEST (core_copy_fifo_umask_masks_restored_bits)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_ownership = true;
  umask (077);
  CHECK (mkfifo ("p", 0666) == 0);
  CHECK (chmod ("p", 0666) == 0);
  bool s;
  CHECK (cp1 ("p", "q", &x, &s));
  CHECK_INT (file_mode ("q") & 07777, 0600);
}

TEST (core_copy_fifo_cannot_create)
{
  struct cp_options x; core_opts_r (&x);
  CHECK (mkfifo ("p", 0644) == 0);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("p", "nodir/q", &x, &s));
  CHECK_STR (ERR_TEXT (), "cp: cannot create fifo 'nodir/q': No such file or directory\n");
}

TEST (core_copy_fifo_onto_existing_replaces)
{
  /* -P with a non-regular source unlinks the existing destination first. */
  struct cp_options x; core_opts_r (&x);
  x.verbose = true;
  CHECK (mkfifo ("p", 0644) == 0);
  write_file ("q", "old", 0644);
  CAP_OUT ();
  bool s;
  CHECK (cp1 ("p", "q", &x, &s));
  CHECK (S_ISFIFO (file_mode ("q")));
  CHECK_STR (OUT_TEXT (), "removed 'q'\n'p' -> 'q'\n");
}

TEST (core_copy_socket)
{
  struct cp_options x; core_opts_r (&x);
  umask (0);
  make_socket ("sk");
  CHECK (chmod ("sk", 0751) == 0);
  bool s;
  CHECK (cp1 ("sk", "sk2", &x, &s));
  CHECK (S_ISSOCK (file_mode ("sk2")));
  CHECK_INT (file_mode ("sk2") & 07777, 0751);
}

TEST (core_copy_socket_explicit_no_preserve_mode)
{
  /* sockets use S_IRWXUGO as default permissions with --no-preserve=mode */
  struct cp_options x; core_opts_r (&x);
  x.explicit_no_preserve_mode = true;
  umask (022);
  cached_umask ();
  make_socket ("sk");
  CHECK (chmod ("sk", 0600) == 0);
  bool s;
  CHECK (cp1 ("sk", "sk2", &x, &s));
  CHECK_INT (file_mode ("sk2") & 07777, 0755);
}

TEST (core_copy_char_device_needs_privilege)
{
  struct cp_options x; core_opts_r (&x);
  if (geteuid () == 0)
    SKIP ("root can mknod character devices");
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("/dev/null", "nul", &x, &s));
  CHECK (!exists ("nul"));
  CHECK_STR (ERR_TEXT (), "cp: cannot create special file 'nul': Operation not permitted\n");
}

TEST (core_copy_char_device_as_regular)
{
  /* Without -R, special files are read as regular files. */
  struct cp_options x; core_opts (&x);
  bool s;
  CHECK (cp1 ("/dev/null", "nul", &x, &s));
  CHECK (S_ISREG (file_mode ("nul")));
  CHECK_INT (lst ("nul").st_size, 0);
}

TEST (core_copy_debug_skipped_message)
{
  struct cp_options x; core_opts (&x);
  x.debug = true;
  x.update = UPDATE_NONE;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CAP_OUT ();
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "old");
  CHECK_STR (OUT_TEXT (), "skipped 'b'\n");
}

TEST (core_copy_preserve_context_required_fails)
{
  /* --preserve=context without SELinux: getting the source context fails
     and, with require_preserve_context, copy fails before creating dst. */
  struct cp_options x; core_opts (&x);
  x.preserve_security_context = true;
  x.require_preserve_context = true;
  write_file ("a", "x", 0644);
  if (is_selinux_enabled () > 0)
    SKIP ("SELinux enabled: contexts are available");
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "b", &x, &s));
  CHECK (!exists ("b"));
  CHECK_CONTAINS (ERR_TEXT (), "cp: failed to get security context of 'a'");
}

TEST (core_copy_preserve_xattr_without_xattr_support)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_xattr = x.require_preserve_xattr = true;
  CHECK (mkfifo ("p", 0644) == 0);
  bool s;
  CHECK (cp1 ("p", "q", &x, &s));
  CHECK (S_ISFIFO (file_mode ("q")));
}

TEST (core_copy_set_mode_install)
{
  /* install(1)-style set_mode on a non-regular file goes through xset_acl. */
  struct cp_options x; core_opts_r (&x);
  x.set_mode = true;
  x.mode = 0604;
  CHECK (mkfifo ("p", 0600) == 0);
  bool s;
  CHECK (cp1 ("p", "q", &x, &s));
  CHECK_INT (file_mode ("q") & 07777, 0604);
}

TEST (core_copy_attributes_only_existing)
{
  /* --attributes-only (data_copy_required = false) with -p on an existing
     file: content stays, mode and times copied. */
  struct cp_options x; core_opts (&x);
  x.data_copy_required = false;
  x.preserve_mode = x.preserve_timestamps = true;
  write_file ("a", "source", 0604);
  set_time ("a", 2000000);
  write_file ("b", "keep", 0644);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "keep");
  CHECK_INT (file_mode ("b") & 07777, 0604);
  CHECK_INT (lst ("b").st_mtime, 2000000);
}
