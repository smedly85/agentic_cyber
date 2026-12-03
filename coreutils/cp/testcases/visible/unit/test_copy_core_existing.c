/* copy() / copy_internal(): existing destinations: overwrite, same-file
   detection, --update, -i, -n, --remove-destination, backups, just-created
   protection.  */
#include "copy.c"
#include "unit.h"
#include "test_copy_core_util.h"

TEST (core_exist_overwrite_keeps_inode_and_mode)
{
  struct cp_options x; core_opts (&x);
  write_file ("a", "new contents", 0644);
  write_file ("b", "old", 0600);
  ino_t ino = lst ("b").st_ino;
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "new contents");
  CHECK_INT (lst ("b").st_ino, ino);          /* truncated in place */
  CHECK_INT (file_mode ("b") & 07777, 0600);  /* existing mode kept */
}

TEST (core_exist_same_file_name)
{
  struct cp_options x; core_opts (&x);
  write_file ("a", "data", 0644);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "a", &x, &s));
  CHECK_STR (slurp ("a"), "data");
  CHECK_STR (ERR_TEXT (), "cp: 'a' and 'a' are the same file\n");
}

TEST (core_exist_same_file_hard_link)
{
  struct cp_options x; core_opts (&x);
  write_file ("a", "data", 0644);
  CHECK (link ("a", "b") == 0);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("a"), "data");
  CHECK_STR (ERR_TEXT (), "cp: 'a' and 'b' are the same file\n");
}

TEST (core_exist_same_file_dst_symlink_to_src)
{
  struct cp_options x; core_opts (&x);
  write_file ("a", "data", 0644);
  CHECK (symlink ("a", "b") == 0);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("a"), "data");
  CHECK_STR (ERR_TEXT (), "cp: 'a' and 'b' are the same file\n");
}

TEST (core_exist_same_file_remove_destination_symlink_ok)
{
  /* --remove-destination: dst symlink to src is replaced by a real copy. */
  struct cp_options x; core_opts (&x);
  x.unlink_dest_before_opening = true;
  x.verbose = true;
  write_file ("a", "data", 0644);
  CHECK (symlink ("a", "b") == 0);
  CAP_OUT ();
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK (S_ISREG (file_mode ("b")));
  CHECK_STR (slurp ("b"), "data");
  CHECK (!same_ino ("a", "b"));
  CHECK_STR (OUT_TEXT (), "removed 'b'\n'a' -> 'b'\n");
}

TEST (core_exist_same_file_hardlink_mode_returns_now)
{
  /* cp -l a b where b is already a hard link of a: nothing to do. */
  struct cp_options x; core_opts (&x);
  x.hard_link = true;
  write_file ("a", "data", 0644);
  CHECK (link ("a", "b") == 0);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK (same_ino ("a", "b"));
  CHECK_INT (lst ("a").st_nlink, 2);
}

TEST (core_exist_symlink_onto_symlink_same_name)
{
  /* -P: copying a symlink onto itself is the same file. */
  struct cp_options x; core_opts_r (&x);
  CHECK (symlink ("t", "s") == 0);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("s", "s", &x, &s));
  CHECK_STR (link_target ("s"), "t");
  CHECK_STR (ERR_TEXT (), "cp: 's' and 's' are the same file\n");
}

TEST (core_exist_symlink_onto_other_symlink)
{
  struct cp_options x; core_opts_r (&x);
  CHECK (symlink ("t1", "s1") == 0);
  CHECK (symlink ("t2", "s2") == 0);
  bool s;
  CHECK (cp1 ("s1", "s2", &x, &s));
  CHECK_STR (link_target ("s2"), "t1");
}

TEST (core_exist_update_none_skips)
{
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_NONE;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CAP_ERR ();
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "old");
  CHECK_STR (ERR_TEXT (), "");
}

TEST (core_exist_update_none_new_file_copied)
{
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_NONE;
  write_file ("a", "new", 0644);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "new");
}

TEST (core_exist_update_none_fail)
{
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_NONE_FAIL;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "old");
  CHECK_STR (ERR_TEXT (), "cp: not replacing 'b'\n");
}

TEST (core_exist_update_none_dir_onto_dir_merges)
{
  /* -n does not skip directories: their contents are merged. */
  struct cp_options x; core_opts_r (&x);
  x.update = UPDATE_NONE;
  make_dir ("s", 0755);
  write_file ("s/new", "n", 0644);
  write_file ("s/old", "src", 0644);
  make_dir ("d", 0755);
  write_file ("d/old", "dst", 0644);
  bool s;
  CHECK (cp1 ("s", "d", &x, &s));
  CHECK_STR (slurp ("d/new"), "n");
  CHECK_STR (slurp ("d/old"), "dst");
}

TEST (core_exist_update_older_dst_newer_skips)
{
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_OLDER;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_time ("a", 1000);
  set_time ("b", 2000);
  bool s, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &s, &rs));
  CHECK_STR (slurp ("b"), "old");
  CHECK (rs);                       /* pretends the "rename" succeeded */
  /* the pair is remembered for hard-link tracking */
  struct stat sa = lst ("a");
  CHECK_STR (src_to_dest_lookup (sa.st_ino, sa.st_dev), "b");
}

TEST (core_exist_update_older_equal_times_skips)
{
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_OLDER;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_time ("a", 5000);
  set_time ("b", 5000);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "old");
}

TEST (core_exist_update_older_dst_older_copies)
{
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_OLDER;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_time ("a", 2000);
  set_time ("b", 1000);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "new");
}

TEST (core_exist_update_older_with_preserve_timestamps)
{
  /* preserve_timestamps -> UTIMECMP_TRUNCATE_SOURCE; tmpfs keeps
     nanoseconds, so a source newer by <1s is still newer and is copied. */
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_OLDER;
  x.preserve_timestamps = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  struct timespec ta[2] = { { 3000, 999999999 }, { 3000, 999999999 } };
  CHECK (utimensat (AT_FDCWD, "a", ta, 0) == 0);
  set_time ("b", 3000);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "new");
  CHECK_INT (lst ("b").st_mtim.tv_nsec, 999999999);
}

TEST (core_exist_update_older_debug)
{
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_OLDER;
  x.debug = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_time ("a", 1000);
  set_time ("b", 2000);
  CAP_OUT ();
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (OUT_TEXT (), "skipped 'b'\n");
}

TEST (core_exist_update_older_relinks_earlier_hardlink)
{
  /* With --preserve=links, a skipped (newer) dst whose source inode was
     already copied elsewhere is replaced by a hard link to that copy. */
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_OLDER;
  x.preserve_links = true;
  write_file ("a", "new", 0644);
  CHECK (link ("a", "a2") == 0);
  set_time ("a", 1000);
  make_dir ("d", 0755);
  bool s;
  CHECK (cp1 ("a", "d/a", &x, &s));                 /* new copy, remembered */
  write_file ("d/b", "newer separate", 0644);
  set_time ("d/b", 9000);
  CHECK (cp1 ("a2", "d/b", &x, &s));                /* skipped, but relinked */
  CHECK (same_ino ("d/a", "d/b"));
  CHECK_STR (slurp ("d/b"), "new");
}

TEST (core_exist_update_older_relink_fails)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_OLDER;
  x.preserve_links = true;
  write_file ("a", "new", 0644);
  CHECK (link ("a", "a2") == 0);
  set_time ("a", 1000);
  make_dir ("d", 0755);
  make_dir ("e", 0755);
  bool s;
  CHECK (cp1 ("a", "d/a", &x, &s));
  write_file ("e/b", "newer", 0644);
  set_time ("e/b", 9000);
  CHECK (chmod ("e", 0555) == 0);
  CAP_ERR ();
  CHECK (!cp1 ("a2", "e/b", &x, &s));
  CHECK_STR (slurp ("e/b"), "newer");
  CHECK_CONTAINS (ERR_TEXT (), "cp: cannot create hard link 'e/b' to 'd/a'");
}

TEST (core_exist_update_older_directory_not_skipped)
{
  struct cp_options x; core_opts_r (&x);
  x.update = UPDATE_OLDER;
  make_dir ("s", 0755);
  write_file ("s/f", "f", 0644);
  make_dir ("d", 0755);
  set_time ("s", 1000);
  set_time ("d", 9000);
  bool s;
  CHECK (cp1 ("s", "d", &x, &s));
  CHECK_STR (slurp ("d/f"), "f");
}

TEST (core_exist_interactive_yes)
{
  struct cp_options x; core_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_stdin ("y\n");
  CAP_ERR ();
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "new");
  CHECK_STR (ERR_TEXT (), "cp: overwrite 'b'? ");
}

TEST (core_exist_interactive_no)
{
  struct cp_options x; core_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_stdin ("n\n");
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "b", &x, &s));       /* declined -> return_val false */
  CHECK_STR (slurp ("b"), "old");
  CHECK_STR (ERR_TEXT (), "cp: overwrite 'b'? ");
}

TEST (core_exist_interactive_eof_is_no)
{
  struct cp_options x; core_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_stdin ("");
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "old");
}

TEST (core_exist_interactive_unwritable_prompt)
{
  struct cp_options x; core_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0444);
  if (geteuid () == 0)
    SKIP ("root can write any file");
  set_stdin ("n\n");
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "b", &x, &s));
  CHECK_STR (ERR_TEXT (), "cp: unwritable 'b' (mode 0444, r--r--r--); try anyway? ");
}

TEST (core_exist_interactive_unwritable_force_prompt)
{
  /* -i -f: the prompt wording changes, "yes" replaces the file. */
  struct cp_options x; core_opts (&x);
  x.interactive = I_ASK_USER;
  x.unlink_dest_after_failed_open = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0444);
  if (geteuid () == 0)
    SKIP ("root can write any file");
  set_stdin ("yes\n");
  CAP_ERR ();
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "new");
  CHECK_STR (ERR_TEXT (), "cp: replace 'b', overriding mode 0444 (r--r--r--)? ");
}

TEST (core_exist_interactive_new_file_no_prompt)
{
  struct cp_options x; core_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("a", "new", 0644);
  set_stdin ("n\n");
  CAP_ERR ();
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "new");
  CHECK_STR (ERR_TEXT (), "");
}

TEST (core_exist_interactive_directory_no_prompt)
{
  struct cp_options x; core_opts_r (&x);
  x.interactive = I_ASK_USER;
  make_dir ("s", 0755);
  make_dir ("d", 0755);
  set_stdin ("n\n");
  CAP_ERR ();
  bool s;
  CHECK (cp1 ("s", "d", &x, &s));
  CHECK_STR (ERR_TEXT (), "");
}

TEST (core_exist_dir_onto_file)
{
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  write_file ("d", "file", 0644);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("s", "d", &x, &s));
  CHECK_STR (slurp ("d"), "file");
  CHECK_STR (ERR_TEXT (), "cp: cannot overwrite non-directory 'd' with directory 's'\n");
}

TEST (core_exist_file_onto_dir)
{
  struct cp_options x; core_opts (&x);
  write_file ("a", "f", 0644);
  make_dir ("d", 0755);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "d", &x, &s));
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_STR (ERR_TEXT (), "cp: cannot overwrite directory 'd' with non-directory 'a'\n");
}

TEST (core_exist_dir_onto_file_with_backup)
{
  struct cp_options x; core_opts_r (&x);
  x.backup_type = simple_backups;
  make_dir ("s", 0755);
  write_file ("s/f", "in", 0644);
  write_file ("d", "file", 0644);
  bool s;
  CHECK (cp1 ("s", "d", &x, &s));
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_STR (slurp ("d/f"), "in");
  CHECK_STR (slurp ("d~"), "file");
}

TEST (core_exist_will_not_overwrite_just_created)
{
  struct cp_options x; core_opts (&x);
  make_dir ("a", 0755);
  make_dir ("b", 0755);
  make_dir ("c", 0755);
  write_file ("a/f", "A", 0644);
  write_file ("b/f", "B", 0644);
  bool s;
  CHECK (cp1 ("a/f", "c/f", &x, &s));
  CAP_ERR ();
  CHECK (!cp1 ("b/f", "c/f", &x, &s));
  CHECK_STR (slurp ("c/f"), "A");
  CHECK_STR (ERR_TEXT (), "cp: will not overwrite just-created 'c/f' with 'b/f'\n");
}

TEST (core_exist_just_created_numbered_backup_ok)
{
  struct cp_options x; core_opts (&x);
  x.backup_type = numbered_backups;
  make_dir ("a", 0755);
  make_dir ("b", 0755);
  make_dir ("c", 0755);
  write_file ("a/f", "A", 0644);
  write_file ("b/f", "B", 0644);
  bool s;
  CHECK (cp1 ("a/f", "c/f", &x, &s));
  CHECK (cp1 ("b/f", "c/f", &x, &s));
  CHECK_STR (slurp ("c/f"), "B");
  CHECK_STR (slurp ("c/f.~1~"), "A");
}

TEST (core_exist_just_created_not_command_line)
{
  /* The protection only applies to command-line arguments. */
  struct cp_options x; core_opts (&x);
  make_dir ("a", 0755);
  make_dir ("b", 0755);
  make_dir ("c", 0755);
  write_file ("a/f", "A", 0644);
  write_file ("b/f", "B", 0644);
  bool s;
  CHECK (cp1 ("a/f", "c/f", &x, &s));
  bool first = false, into = true, rs;
  CHECK (copy_internal ("b/f", "c/f", AT_FDCWD, "c/f", 0, NULL, NULL, &x,
                        false, &first, &into, &rs));
  CHECK (!into);
  CHECK_STR (slurp ("c/f"), "B");
}

TEST (core_exist_through_just_created_symlink)
{
  struct cp_options x; core_opts (&x);
  CHECK (symlink ("nowhere", "s") == 0);
  bool s;
  CHECK (cp1 ("s", "link", &x, &s));          /* -P copies the symlink */
  CHECK_STR (link_target ("link"), "nowhere");
  write_file ("f", "data", 0644);
  CAP_ERR ();
  CHECK (!cp1 ("f", "link", &x, &s));
  CHECK (!exists ("nowhere"));
  CHECK_STR (ERR_TEXT (), "cp: will not copy 'f' through just-created symlink 'link'\n");
}

TEST (core_exist_just_created_symlink_lstat_dst)
{
  /* -P with a non-regular source lstat()s dst: a just-created symlink dst
     is caught by the "just-created" check before the symlink check. */
  struct cp_options x; core_opts_r (&x);
  x.data_copy_required = false;        /* avoid the -P unlink of dst */
  write_file ("t", "t", 0644);
  CHECK (symlink ("t", "s") == 0);
  make_dir ("d", 0755);
  bool s;
  CHECK (cp1 ("s", "d/l", &x, &s));
  CHECK (mkfifo ("p", 0644) == 0);
  CAP_ERR ();
  CHECK (!cp1 ("p", "d/l", &x, &s));
  CHECK_STR (link_target ("d/l"), "t");
  CHECK_STR (ERR_TEXT (), "cp: will not overwrite just-created 'd/l' with 'p'\n");
}

TEST (core_exist_fifo_onto_old_symlink_attr_only)
{
  /* Pre-existing symlink dst (lstat'ed, not just created) and no unlink
     (attributes only): mknod fails with EEXIST. */
  struct cp_options x; core_opts_r (&x);
  x.data_copy_required = false;
  CHECK (symlink ("t", "l") == 0);
  CHECK (mkfifo ("p", 0644) == 0);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("p", "l", &x, &s));
  CHECK_STR (link_target ("l"), "t");
  CHECK_STR (ERR_TEXT (), "cp: cannot create fifo 'l': File exists\n");
}

TEST (core_exist_remove_destination)
{
  struct cp_options x; core_opts (&x);
  x.unlink_dest_before_opening = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0600);
  CHECK (link ("b", "b2") == 0);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "new");
  CHECK_STR (slurp ("b2"), "old");              /* other link untouched */
  CHECK (!same_ino ("b", "b2"));
  CHECK_INT (file_mode ("b") & 0777, 0644 & ~ cached_umask ());
}

TEST (core_exist_remove_destination_fails)
{
  struct cp_options x; core_opts (&x);
  x.unlink_dest_before_opening = true;
  write_file ("a", "new", 0644);
  make_dir ("d", 0755);
  write_file ("d/b", "old", 0644);
  CHECK (chmod ("d", 0555) == 0);
  if (geteuid () == 0)
    SKIP ("root ignores directory permissions");
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "d/b", &x, &s));
  CHECK_STR (slurp ("d/b"), "old");
  CHECK_STR (ERR_TEXT (), "cp: cannot remove 'd/b': Permission denied\n");
}

TEST (core_exist_preserve_links_multilinked_dst_unlinked)
{
  /* --preserve=links and dst with st_nlink > 1: dst is unlinked first so
     the other name keeps the old data. */
  struct cp_options x; core_opts (&x);
  x.preserve_links = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CHECK (link ("b", "b2") == 0);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "new");
  CHECK_STR (slurp ("b2"), "old");
}

TEST (core_exist_preserve_links_attributes_only_no_unlink)
{
  struct cp_options x; core_opts (&x);
  x.preserve_links = true;
  x.data_copy_required = false;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CHECK (link ("b", "b2") == 0);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK (same_ino ("b", "b2"));
  CHECK_STR (slurp ("b"), "old");
}

TEST (core_exist_backup_simple)
{
  struct cp_options x; core_opts (&x);
  x.backup_type = simple_backups;
  x.verbose = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0600);
  ino_t old = lst ("b").st_ino;
  CAP_OUT ();
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "new");
  CHECK_STR (slurp ("b~"), "old");
  CHECK_INT (lst ("b~").st_ino, old);
  CHECK_INT (file_mode ("b") & 0777, 0644 & ~ cached_umask ());
  CHECK_STR (OUT_TEXT (), "'a' -> 'b' (backup: 'b~')\n");
}

TEST (core_exist_backup_numbered_twice)
{
  struct cp_options x; core_opts (&x);
  x.backup_type = numbered_backups;
  write_file ("a", "1", 0644);
  write_file ("b", "0", 0644);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  x.dest_info = NULL;
  x.src_info = NULL;
  write_file ("a", "2", 0644);
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b.~1~"), "0");
  CHECK_STR (slurp ("b.~2~"), "1");
  CHECK_STR (slurp ("b"), "2");
}

TEST (core_exist_backup_existing_numbered)
{
  struct cp_options x; core_opts (&x);
  x.backup_type = numbered_existing_backups;
  write_file ("a", "1", 0644);
  write_file ("b", "0", 0644);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b~"), "0");    /* no numbered backups yet -> simple */
}

TEST (core_exist_backup_with_dirfd_prefix)
{
  struct cp_options x; core_opts (&x);
  x.backup_type = simple_backups;
  x.verbose = true;
  make_dir ("t", 0755);
  write_file ("a", "new", 0644);
  write_file ("t/b", "old", 0644);
  int dfd = open ("t", O_RDONLY | O_DIRECTORY);
  char dn[] = "t/b";
  CAP_OUT ();
  bool s, rs;
  CHECK (copy ("a", dn, dfd, dn + 2, 0, &x, &s, &rs));
  CHECK_STR (slurp ("t/b~"), "old");
  CHECK_STR (OUT_TEXT (), "'a' -> 't/b' (backup: 't/b~')\n");
  close (dfd);
}

TEST (core_exist_backup_nonexistent_dst)
{
  struct cp_options x; core_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "new", 0644);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK (!exists ("b~"));
  CHECK_STR (slurp ("b"), "new");
}

TEST (core_exist_backup_source_is_backup)
{
  struct cp_options x; core_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "", 0644);
  write_file ("a~", "A", 0644);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a~", "a", &x, &s));
  CHECK_STR (slurp ("a~"), "A");
  CHECK_STR (slurp ("a"), "");
  CHECK_STR (ERR_TEXT (), "cp: backing up 'a' might destroy source;  'a~' not copied\n");
}

TEST (core_exist_backup_source_named_like_backup_but_different)
{
  /* srcbase == dstbase + "~" but dst~ is a different inode: fine. */
  struct cp_options x; core_opts (&x);
  x.backup_type = simple_backups;
  make_dir ("s", 0755);
  write_file ("s/a~", "src", 0644);
  write_file ("a", "dst", 0644);
  write_file ("a~", "other", 0644);
  bool s;
  CHECK (cp1 ("s/a~", "a", &x, &s));
  CHECK_STR (slurp ("a"), "src");
  CHECK_STR (slurp ("a~"), "dst");
}

TEST (core_exist_backup_numbered_source_is_backup_allowed)
{
  struct cp_options x; core_opts (&x);
  x.backup_type = numbered_backups;
  write_file ("a", "", 0644);
  write_file ("a~", "A", 0644);
  bool s;
  CHECK (cp1 ("a~", "a", &x, &s));
  CHECK_STR (slurp ("a"), "A");
  CHECK_STR (slurp ("a.~1~"), "");
}

TEST (core_exist_backup_fails)
{
  struct cp_options x; core_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "new", 0644);
  make_dir ("d", 0755);
  write_file ("d/b", "old", 0644);
  CHECK (chmod ("d", 0555) == 0);
  if (geteuid () == 0)
    SKIP ("root ignores directory permissions");
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "d/b", &x, &s));
  CHECK_STR (slurp ("d/b"), "old");
  CHECK_STR (ERR_TEXT (), "cp: cannot backup 'd/b': Permission denied\n");
}

TEST (core_exist_backup_restored_on_failure)
{
  /* Copy fails after the backup was made: the backup is renamed back. */
  struct cp_options x; core_opts (&x);
  x.backup_type = simple_backups;
  x.verbose = true;
  write_file ("a", "new", 0000);
  write_file ("b", "old", 0644);
  if (geteuid () == 0)
    SKIP ("root can read mode-000 files");
  CAP_OUT ();
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "old");
  CHECK (!exists ("b~"));
  CHECK_STR (OUT_TEXT (), "'a' -> 'b' (backup: 'b~')\n'b~' -> 'b' (unbackup)\n");
  CHECK_CONTAINS (ERR_TEXT (), "cannot open 'a' for reading");
}

TEST (core_exist_backup_dot_source_no_backup)
{
  /* Source whose last component is "." is never backed up: dir merge. */
  struct cp_options x; core_opts_r (&x);
  x.backup_type = simple_backups;
  make_dir ("s", 0755);
  write_file ("s/f", "f", 0644);
  make_dir ("d", 0755);
  bool s;
  CHECK (cp1 ("s/.", "d", &x, &s));
  CHECK_STR (slurp ("d/f"), "f");
  CHECK (!exists ("d~"));
}

TEST (core_exist_backup_dir_in_copy_mode_not_backed_up)
{
  struct cp_options x; core_opts_r (&x);
  x.backup_type = simple_backups;
  make_dir ("s", 0755);
  write_file ("s/f", "new", 0644);
  make_dir ("d", 0755);
  write_file ("d/f", "old", 0644);
  bool s;
  CHECK (cp1 ("s", "d", &x, &s));
  CHECK (!exists ("d~"));
  CHECK_STR (slurp ("d/f"), "new");
  CHECK_STR (slurp ("d/f~"), "old");
}

TEST (core_exist_backup_same_name_symlinks)
{
  /* -P -b, src and dst distinct symlinks: ok (backup made). */
  struct cp_options x; core_opts_r (&x);
  x.backup_type = simple_backups;
  CHECK (symlink ("t1", "s1") == 0);
  CHECK (symlink ("t2", "s2") == 0);
  bool s;
  CHECK (cp1 ("s1", "s2", &x, &s));
  CHECK_STR (link_target ("s2"), "t1");
  CHECK_STR (link_target ("s2~"), "t2");
}

TEST (core_exist_backup_same_file_same_name)
{
  /* cp -b a a: backing up would rename the source itself. */
  struct cp_options x; core_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "data", 0644);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("a", "a", &x, &s));
  CHECK_STR (slurp ("a"), "data");
  CHECK (!exists ("a~"));
  CHECK_STR (ERR_TEXT (), "cp: 'a' and 'a' are the same file\n");
}

TEST (core_exist_backup_hard_link_same_file)
{
  /* cp -b a b where b is a hard link to a: allowed, b becomes a copy. */
  struct cp_options x; core_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "data", 0644);
  CHECK (link ("a", "b") == 0);
  bool s;
  CHECK (cp1 ("a", "b", &x, &s));
  CHECK_STR (slurp ("b"), "data");
  CHECK (!same_ino ("a", "b"));
  CHECK (same_ino ("a", "b~"));
}

TEST (core_exist_backup_deref_src_symlink_dst_target)
{
  /* cp -L -b s f where s -> f: backing up f would dangle s. */
  struct cp_options x; core_opts (&x);
  x.backup_type = simple_backups;
  x.dereference = DEREF_ALWAYS;
  write_file ("f", "data", 0644);
  CHECK (symlink ("f", "s") == 0);
  CAP_ERR ();
  bool s;
  CHECK (!cp1 ("s", "f", &x, &s));
  CHECK_STR (slurp ("f"), "data");
  CHECK_STR (ERR_TEXT (), "cp: 's' and 'f' are the same file\n");
}
