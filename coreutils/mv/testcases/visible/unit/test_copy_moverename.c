/* copy.c in move mode on one file system, driven as GNU mv drives it: the
   renameat2 (RENAME_NOREPLACE) fast path, the EEXIST fall-back to a plain
   rename after the -n/-u/-i/-f decision (abandon_move), same-file and hard-link
   checks (same_file_ok), backups on move, --exchange (RENAME_EXCHANGE), a
   directory into itself or onto a non-directory, and how each failed rename is
   reported.  Options come from mc_opts (a copy of mv.c's cp_option_init).
   Cross-device moves are in test_copy_movexdev.c, injected faults in
   test_copy_movefault.c.  */
#include "copy.c"
#include "unit.h"
#include "test_movecopy_util.h"

SIGNATURE (copy, bool, char const *, char const *, int, char const *, int,
           const struct cp_options *, bool *, bool *);
SIGNATURE (copy_internal, bool, char const *, char const *, int, char const *,
           int, struct stat const *, struct dir_list *,
           const struct cp_options *, bool, bool *, bool *, bool *);
SIGNATURE (abandon_move, bool, const struct cp_options *, char const *, int,
           char const *, struct stat const *);
SIGNATURE (same_file_ok, bool, char const *, struct stat const *, int,
           char const *, struct stat const *, const struct cp_options *, bool *);
SIGNATURE (writable_destination, bool, int, char const *, mode_t);
SIGNATURE (overwrite_ok, bool, struct cp_options const *, char const *, int,
           char const *, struct stat const *);
SIGNATURE (source_is_dst_backup, bool, char const *, struct stat const *, int,
           char const *);
SIGNATURE (emit_verbose, void, char const *, char const *, char const *,
           char const *);
SIGNATURE (valid_options, void, const struct cp_options *);
SIGNATURE (cp_options_default, void, struct cp_options *);
SIGNATURE (dest_info_init, void, struct cp_options *);

/* ======================= plain renames ======================= */

TEST (mvr_rename_new_file)
{
  struct cp_options x; mc_opts (&x);
  x.verbose = true;
  write_file ("a", "data", 0640);
  ino_t ino = mc_lst ("a").st_ino;
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK (!into);
  CHECK (!exists ("a"));
  CHECK_INT (mc_lst ("b").st_ino, ino);
  CHECK_MODE ("b", 0640);
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'b'\n");
}

TEST (mvr_rename_keeps_times_and_special_bits)
{
  struct cp_options x; mc_opts (&x);
  umask (077);
  write_file ("a", "data", 0644);
  mc_chmod ("a", 06755);
  mc_set_times ("a", 11, 222, 33, 444);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  struct stat st = mc_lst ("b");
  CHECK_INT (st.st_mode & 07777, 06755);
  CHECK_INT (st.st_atim.tv_sec, 11);
  CHECK_INT (st.st_atim.tv_nsec, 222);
  CHECK_INT (st.st_mtim.tv_sec, 33);
  CHECK_INT (st.st_mtim.tv_nsec, 444);
}

TEST (mvr_rename_symlink_itself)
{
  /* mv never follows a symlink operand: the link is renamed (even dangling). */
  struct cp_options x; mc_opts (&x);
  mc_symlink ("nowhere", "s");
  bool into, rs;
  CHECK (mc_copy ("s", "t", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (mc_link_target ("t"), "nowhere");
  CHECK (!exists ("s"));
}

TEST (mvr_rename_over_dangling_symlink)
{
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  mc_symlink ("nowhere", "b");
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK (S_ISREG (file_mode ("b")));
  CHECK_STR (mc_slurp ("b"), "A");
  CHECK (!exists ("nowhere"));
}

TEST (mvr_rename_over_symlink_to_source)
{
  /* The destination is a symlink to the source: allowed in move mode (the
     symlink itself is replaced, the data survives under the new name). */
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  mc_symlink ("a", "s");
  bool into, rs;
  CHECK (mc_copy ("a", "s", &x, &into, &rs));
  CHECK (rs);
  CHECK (S_ISREG (file_mode ("s")));
  CHECK_STR (mc_slurp ("s"), "A");
  CHECK (!exists ("a"));
}

TEST (mvr_rename_over_existing_file)
{
  struct cp_options x; mc_opts (&x);
  x.verbose = true;
  write_file ("a", "new", 0600);
  write_file ("b", "old", 0644);
  mc_link ("b", "b2");
  ino_t ino = mc_lst ("a").st_ino;
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_INT (mc_lst ("b").st_ino, ino);
  CHECK_STR (mc_slurp ("b2"), "old");       /* other link untouched */
  CHECK_INT (mc_lst ("b2").st_nlink, 1);
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'b'\n");
}

TEST (mvr_rename_into_directory_relname)
{
  /* mv a d/: main passes DEST "d/a" with dirfd of d and relname "a". */
  struct cp_options x; mc_opts (&x);
  x.verbose = true;
  make_dir ("d", 0755);
  write_file ("a", "A", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  CAP_OUT ();
  bool into, rs;
  char const *dst = "d/a";
  CHECK (copy ("a", dst, dfd, dst + 2, 0, &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (mc_slurp ("d/a"), "A");
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'd/a'\n");
}

TEST (mvr_rename_dest_dot_relname)
{
  /* An empty dst_relname stands for "." (copy_internal's drelname).  Moving
     onto "." of the target directory fails as rename(2) does. */
  struct cp_options x; mc_opts (&x);
  make_dir ("d", 0755);
  write_file ("a", "A", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CAP_ERR ();
  bool into, rs;
  CHECK (!copy ("a", "d/", dfd, "", 0, &x, &into, &rs));
  CHECK (!rs);
  CHECK_STR (ERR_TEXT (), "mv: cannot overwrite directory 'd/' with non-directory 'a'\n");
  CHECK (exists ("a"));
}

TEST (mvr_rename_directory_tree)
{
  struct cp_options x; mc_opts (&x);
  x.verbose = true;
  make_dir ("s", 0750);
  make_dir ("s/sub", 0700);
  write_file ("s/sub/f", "F", 0600);
  ino_t ino = mc_lst ("s").st_ino;
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("s", "t", &x, &into, &rs));
  CHECK (rs);
  CHECK (!into);
  CHECK_INT (mc_lst ("t").st_ino, ino);
  CHECK_STR (mc_slurp ("t/sub/f"), "F");
  CHECK_STR (OUT_TEXT (), "renamed 's' -> 't'\n");   /* no per-file lines */
}

TEST (mvr_rename_dir_over_empty_dir)
{
  struct cp_options x; mc_opts (&x);
  make_dir ("s", 0700);
  write_file ("s/f", "F", 0600);
  make_dir ("d", 0755);
  bool into, rs;
  CHECK (mc_copy ("s", "d", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (mc_slurp ("d/f"), "F");
  CHECK_MODE ("d", 0700);
}

TEST (mvr_rename_dir_over_nonempty_dir)
{
  /* RENAME_NOREPLACE gives EEXIST, the plain rename ENOTEMPTY: reported as
     "cannot overwrite" naming only the destination. */
  struct cp_options x; mc_opts (&x);
  make_dir ("s", 0700);
  make_dir ("d", 0755);
  write_file ("d/f", "F", 0600);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("s", "d", &x, &into, &rs));
  CHECK (!rs);
  CHECK (!into);
  CHECK_STR (ERR_TEXT (), "mv: cannot overwrite 'd': Directory not empty\n");
  CHECK (exists ("s"));
  CHECK (exists ("d/f"));
}

TEST (mvr_rename_preset_success_last_file)
{
  /* mv's main already did the rename (x.rename_errno == 0): copy() only
     reports it and never looks at the files. */
  struct cp_options x; mc_opts (&x);
  x.verbose = true;
  x.rename_errno = 0;
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("gone", "also-gone", &x, &into, &rs));
  CHECK (rs);
  CHECK (!into);
  CHECK_STR (OUT_TEXT (), "renamed 'gone' -> 'also-gone'\n");
}

TEST (mvr_rename_preset_success_not_last_records)
{
  /* Not the last file: the (already renamed) destination is stat'ed and, as a
     command-line argument, recorded so a later source cannot replace it. */
  struct cp_options x; mc_opts_multi (&x);
  x.rename_errno = 0;
  write_file ("b", "B", 0644);
  write_file ("c", "C", 0644);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  x.rename_errno = -1;
  CAP_ERR ();
  CHECK (!mc_copy ("c", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: will not overwrite just-created 'b' with 'c'\n");
}

TEST (mvr_rename_preset_success_dst_missing)
{
  struct cp_options x; mc_opts_multi (&x);
  x.rename_errno = 0;
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot stat 'b': No such file or directory\n");
}

TEST (mvr_missing_source)
{
  struct cp_options x; mc_opts (&x);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("nope", "b", &x, &into, &rs));
  CHECK (!rs);
  CHECK_STR (ERR_TEXT (), "mv: cannot stat 'nope': No such file or directory\n");
  CHECK (!exists ("b"));
}

TEST (mvr_same_source_twice_no_src_info)
{
  /* mv leaves src_info NULL, so 'mv a a d' is not "specified more than once":
     the second move simply finds no source. */
  struct cp_options x; mc_opts_multi (&x);
  make_dir ("d", 0755);
  write_file ("a", "A", 0644);
  bool into, rs;
  CHECK (mc_copy ("a", "d/a", &x, &into, &rs));
  CAP_ERR ();
  CHECK (!mc_copy ("a", "d/a", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot stat 'a': No such file or directory\n");
  CHECK_STR (mc_slurp ("d/a"), "A");
}

TEST (mvr_will_not_overwrite_just_moved)
{
  /* mv a/f b/f c: the second move would destroy the first. */
  struct cp_options x; mc_opts_multi (&x);
  make_dir ("a", 0755); make_dir ("b", 0755); make_dir ("c", 0755);
  write_file ("a/f", "A", 0644);
  write_file ("b/f", "B", 0644);
  bool into, rs;
  CHECK (mc_copy ("a/f", "c/f", &x, &into, &rs));
  CAP_ERR ();
  CHECK (!mc_copy ("b/f", "c/f", &x, &into, &rs));
  CHECK (!rs);
  CHECK_STR (ERR_TEXT (), "mv: will not overwrite just-created 'c/f' with 'b/f'\n");
  CHECK_STR (mc_slurp ("c/f"), "A");
  CHECK_STR (mc_slurp ("b/f"), "B");
}

TEST (mvr_just_moved_ok_with_numbered_backup)
{
  struct cp_options x; mc_opts_multi (&x);
  x.backup_type = numbered_backups;
  make_dir ("a", 0755); make_dir ("b", 0755); make_dir ("c", 0755);
  write_file ("a/f", "A", 0644);
  write_file ("b/f", "B", 0644);
  bool into, rs;
  CHECK (mc_copy ("a/f", "c/f", &x, &into, &rs));
  CHECK (mc_copy ("b/f", "c/f", &x, &into, &rs));
  CHECK_STR (mc_slurp ("c/f"), "B");
  CHECK_STR (mc_slurp ("c/f.~1~"), "A");
}

TEST (mvr_just_moved_dir_may_be_replaced)
{
  /* The just-created check is for non-directories only. */
  struct cp_options x; mc_opts_multi (&x);
  make_dir ("a", 0755); make_dir ("b", 0755); make_dir ("c", 0755);
  make_dir ("a/d", 0755);
  make_dir ("b/d", 0700);
  bool into, rs;
  CHECK (mc_copy ("a/d", "c/d", &x, &into, &rs));
  CHECK (mc_copy ("b/d", "c/d", &x, &into, &rs));
  CHECK_MODE ("c/d", 0700);
}

/* ================ type mismatches and a directory into itself ================ */

TEST (mvr_dir_onto_file)
{
  struct cp_options x; mc_opts (&x);
  make_dir ("a", 0755);
  write_file ("b", "B", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK (!rs);
  CHECK_STR (ERR_TEXT (), "mv: cannot overwrite non-directory 'b' with directory 'a'\n");
  CHECK (S_ISDIR (file_mode ("a")));
  CHECK_STR (mc_slurp ("b"), "B");
}

TEST (mvr_file_onto_dir)
{
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  make_dir ("b", 0755);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot overwrite directory 'b' with non-directory 'a'\n");
}

TEST (mvr_dir_onto_symlink_to_dir)
{
  /* mv uses lstat: a symlink to a directory is a non-directory. */
  struct cp_options x; mc_opts (&x);
  make_dir ("a", 0755);
  make_dir ("t", 0755);
  mc_symlink ("t", "b");
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot overwrite non-directory 'b' with directory 'a'\n");
}

TEST (mvr_dir_onto_file_with_backup)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  x.verbose = true;
  make_dir ("a", 0755);
  write_file ("b", "B", 0644);
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK (S_ISDIR (file_mode ("b")));
  CHECK_STR (mc_slurp ("b~"), "B");
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'b' (backup: 'b~')\n");
}

TEST (mvr_file_onto_dir_with_backup)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "A", 0644);
  make_dir ("b", 0755);
  write_file ("b/f", "F", 0644);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (mc_slurp ("b"), "A");
  CHECK_STR (mc_slurp ("b~/f"), "F");
}

TEST (mvr_dir_into_own_subdir)
{
  /* rename(2) fails with EINVAL: copy() reports it, sets *copy_into_self and
     returns true; mv's do_move turns that into failure without removing. */
  struct cp_options x; mc_opts (&x);
  make_dir ("d", 0755);
  write_file ("d/f", "F", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (mc_copy ("d", "d/sub", &x, &into, &rs));
  CHECK (into);
  CHECK (!rs);
  CHECK_STR (ERR_TEXT (), "mv: cannot move 'd' to a subdirectory of itself, 'd/sub'\n");
  CHECK (!exists ("d/sub"));
  CHECK_STR (mc_slurp ("d/f"), "F");
}

TEST (mvr_dir_into_own_subdir_do_move_fails)
{
  struct cp_options x; mc_opts (&x);
  make_dir ("d", 0755);
  make_dir ("d/e", 0755);
  CAP_ERR ();
  bool into = false, rs = true;
  CHECK (!mc_move_at ("d", "d/e/d", AT_FDCWD, "d/e/d", &x, &into, &rs));
  CHECK (into);
  CHECK_STR (ERR_TEXT (), "mv: cannot move 'd' to a subdirectory of itself, 'd/e/d'\n");
  CHECK (exists ("d/e"));
}

TEST (mvr_dir_onto_itself)
{
  struct cp_options x; mc_opts (&x);
  make_dir ("d", 0755);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("d", "d", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: 'd' and 'd' are the same file\n");
  CHECK (exists ("d"));
}

TEST (mvr_dot_source_busy)
{
  /* 'mv s/. e' (main makes the destination e/.): the rename of a "."
     component fails with EBUSY, reported naming both files. */
  struct cp_options x; mc_opts (&x);
  make_dir ("s", 0755);
  make_dir ("e", 0755);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("s/.", "e/.", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot move 's/.' to 'e/.': Device or resource busy\n");
}

TEST (mvr_dot_source_not_backed_up)
{
  /* With --backup, a source whose last component is "." or ".." never makes
     a backup of the destination. */
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  make_dir ("s", 0755);
  make_dir ("e", 0755);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("s/.", "e/.", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot move 's/.' to 'e/.': Device or resource busy\n");
  CHECK (!exists ("e~"));
  CHECK (!exists (".~"));
}

/* ======================= how failed renames are reported ======================= */

TEST (mvr_source_dir_unwritable)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  make_dir ("ro", 0755);
  write_file ("ro/a", "A", 0644);
  mc_chmod ("ro", 0555);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("ro/a", "b", &x, &into, &rs));
  CHECK (!rs);
  CHECK_STR (ERR_TEXT (), "mv: cannot move 'ro/a' to 'b': Permission denied\n");
  CHECK (exists ("ro/a"));
  CHECK (!exists ("b"));
}

TEST (mvr_dest_dir_unwritable_existing_dest)
{
  /* NOREPLACE fails with EACCES, the existing destination turns it into
     EEXIST, the plain rename fails with EACCES again. */
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  write_file ("a", "A", 0644);
  make_dir ("ro", 0755);
  write_file ("ro/b", "B", 0644);
  mc_chmod ("ro", 0555);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "ro/b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot move 'a' to 'ro/b': Permission denied\n");
  CHECK_STR (mc_slurp ("ro/b"), "B");
}

TEST_XFAIL (mvr_backup_then_rename_fails_restores_dest,
            "copy.c:2225-2262 (copy_internal): when the final rename fails (here EACCES from the source's read-only directory) after --backup already renamed the destination to its backup, the function returns false directly instead of 'goto un_backup', so the destination is left renamed to 'b~' and 'b' no longer exists; every other failure after the backup restores it via un_backup (copy.c:2761-2771)")
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.backup_type = simple_backups;
  make_dir ("ro", 0755);
  write_file ("ro/a", "A", 0644);
  mc_chmod ("ro", 0555);
  write_file ("b", "B", 0644);
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("ro/a", "b", &x, &into, &rs);
  CHECK_STR (ERR_TEXT (), "mv: cannot move 'ro/a' to 'b': Permission denied\n");
  CHECK (!ok);
  CHECK_STR (mc_slurp ("b"), "B");
  CHECK (!exists ("b~"));
}

TEST_GNU_PIN (mvr_backup_then_rename_fails_keeps_backup, "mvr_backup_then_rename_fails_restores_dest")
{
  /* What 9.11 does in the case above: the source's directory is read-only,
     so the move fails only after the destination was renamed to its backup,
     and that backup is not restored. */
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.backup_type = simple_backups;
  make_dir ("ro", 0755);
  write_file ("ro/a", "A", 0644);
  mc_chmod ("ro", 0555);
  write_file ("b", "B", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("ro/a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot move 'ro/a' to 'b': Permission denied\n");
  CHECK (!exists ("b"));
  CHECK_STR (mc_slurp ("b~"), "B");
  CHECK_STR (mc_slurp ("ro/a"), "A");
}

TEST (mvr_dest_parent_not_a_directory)
{
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  write_file ("f", "F", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "f/x", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot stat 'f/x': Not a directory\n");
}

TEST (mvr_dest_parent_missing)
{
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "no/x", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot move 'a' to 'no/x': No such file or directory\n");
  CHECK (exists ("a"));
}

/* ======================= same file ======================= */

TEST (mvr_same_file)
{
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "a", &x, &into, &rs));
  CHECK (!rs);
  CHECK_STR (ERR_TEXT (), "mv: 'a' and 'a' are the same file\n");
  CHECK_STR (mc_slurp ("a"), "A");
}

TEST (mvr_same_file_via_dot_path)
{
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "./a", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: 'a' and './a' are the same file\n");
}

TEST (mvr_hard_links_same_file)
{
  /* Two names of one inode: refused in move mode (rename would be a no-op). */
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  mc_link ("a", "b");
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: 'a' and 'b' are the same file\n");
  CHECK (exists ("a"));
  CHECK (mc_same_ino ("a", "b"));
}

TEST (mvr_hard_links_with_backup)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "A", 0644);
  mc_link ("a", "b");
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK (!exists ("a"));
  CHECK (mc_same_ino ("b", "b~"));
  CHECK_INT (mc_lst ("b").st_nlink, 2);
}

TEST (mvr_same_file_with_backup)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "A", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "a", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: 'a' and 'a' are the same file\n");
  CHECK (!exists ("a~"));
}

TEST (mvr_same_file_checked_before_update)
{
  /* -u: the same-file check comes first. */
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_OLDER;
  write_file ("a", "A", 0644);
  mc_link ("a", "b");
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: 'a' and 'b' are the same file\n");
}

TEST (mvr_same_file_not_checked_for_update_none)
{
  /* -n / --update=none: no same-file check, the move is simply skipped. */
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_NONE;
  write_file ("a", "A", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (mc_copy ("a", "a", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (ERR_TEXT (), "");
}

TEST (mvr_symlink_onto_its_referent)
{
  struct cp_options x; mc_opts (&x);
  write_file ("f", "F", 0644);
  mc_symlink ("f", "s");
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("s", "f", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: 's' and 'f' are the same file\n");
  CHECK_STR (mc_slurp ("f"), "F");
}

TEST (mvr_symlink_onto_other_link_of_referent)
{
  /* touch f; ln f l; ln -s f s; mv s l succeeds (f keeps the data). */
  struct cp_options x; mc_opts (&x);
  write_file ("f", "F", 0644);
  mc_link ("f", "l");
  mc_symlink ("f", "s");
  bool into, rs;
  CHECK (mc_copy ("s", "l", &x, &into, &rs));
  CHECK_STR (mc_link_target ("l"), "f");
  CHECK_STR (mc_slurp ("f"), "F");
}

TEST (mvr_symlink_onto_referent_with_two_links)
{
  /* ... but mv s f still fails: f is the very entry s resolves to. */
  struct cp_options x; mc_opts (&x);
  write_file ("f", "F", 0644);
  mc_link ("f", "l");
  mc_symlink ("f", "s");
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("s", "f", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: 's' and 'f' are the same file\n");
}

TEST (mvr_two_symlinks_to_one_file)
{
  struct cp_options x; mc_opts (&x);
  write_file ("f", "F", 0644);
  mc_symlink ("f", "s1");
  mc_symlink ("f", "s2");
  bool into, rs;
  CHECK (mc_copy ("s1", "s2", &x, &into, &rs));
  CHECK (!exists ("s1"));
  CHECK_STR (mc_link_target ("s2"), "f");
}

TEST (mvr_hardlinked_symlinks)
{
  struct cp_options x; mc_opts (&x);
  mc_symlink ("f", "s1");
  mc_link ("s1", "s2");
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("s1", "s2", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: 's1' and 's2' are the same file\n");
  CHECK (exists ("s1"));
}

TEST (mvr_hardlinked_symlinks_with_backup)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  mc_symlink ("f", "s1");
  mc_link ("s1", "s2");
  bool into, rs;
  CHECK (mc_copy ("s1", "s2", &x, &into, &rs));
  CHECK (!exists ("s1"));
  CHECK (mc_same_ino ("s2", "s2~"));
}

/* same_file_ok called directly with mv's options.  */

static bool
sfo (char const *s, char const *d, struct cp_options const *x, bool *now)
{
  struct stat ss = mc_lst (s), ds = mc_lst (d);
  *now = true;
  return same_file_ok (s, &ss, AT_FDCWD, d, &ds, x, now);
}

TEST (mvr_sfo_distinct_files)
{
  struct cp_options x; mc_opts (&x);
  write_file ("a", "", 0644);
  write_file ("b", "", 0644);
  bool now;
  CHECK (sfo ("a", "b", &x, &now));
  CHECK (!now);
}

TEST (mvr_sfo_distinct_hard_links)
{
  struct cp_options x; mc_opts (&x);
  write_file ("a", "", 0644);
  mc_link ("a", "b");
  bool now;
  CHECK (!sfo ("a", "b", &x, &now));
  CHECK (!now);
  x.move_mode = false;          /* cp (without unlink) would proceed further */
  CHECK (!sfo ("a", "b", &x, &now));
}

TEST (mvr_sfo_dst_symlink_ok)
{
  struct cp_options x; mc_opts (&x);
  write_file ("a", "", 0644);
  mc_symlink ("a", "s");
  bool now;
  CHECK (sfo ("a", "s", &x, &now));
  CHECK (!now);
}

TEST (mvr_sfo_hardlinked_symlinks)
{
  struct cp_options x; mc_opts (&x);
  mc_symlink ("t", "s1");
  mc_link ("s1", "s2");
  bool now;
  CHECK (!sfo ("s1", "s2", &x, &now));
  CHECK (now);                         /* return at once: rename is a no-op */
  x.backup_type = simple_backups;
  CHECK (sfo ("s1", "s2", &x, &now));
  CHECK (!now);
}

TEST (mvr_sfo_symlink_same_name)
{
  struct cp_options x; mc_opts (&x);
  mc_symlink ("t", "s");
  bool now;
  CHECK (!sfo ("s", "s", &x, &now));
  CHECK (!now);
}

TEST (mvr_sfo_symlink_onto_linked_referent)
{
  struct cp_options x; mc_opts (&x);
  write_file ("f", "", 0644);
  mc_link ("f", "l");
  mc_symlink ("f", "s");
  bool now;
  CHECK (sfo ("s", "l", &x, &now));
  CHECK (!sfo ("s", "f", &x, &now));
  /* A dangling source symlink cannot be canonicalized: falls through to
     the final checks, which find distinct files. */
  mc_symlink ("nowhere", "d");
  CHECK (sfo ("d", "l", &x, &now));
}

TEST (mvr_sfo_backup_distinct_links)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = numbered_backups;
  write_file ("a", "", 0644);
  mc_link ("a", "b");
  bool now;
  CHECK (sfo ("a", "b", &x, &now));
  CHECK (!sfo ("a", "a", &x, &now));
}

/* ======================= abandon_move: -n / -u / -i / -f ======================= */

static bool
abandon (struct cp_options const *x, char const *d)
{
  struct stat ds = mc_lst (d);
  return abandon_move (x, d, AT_FDCWD, d, &ds);
}

TEST (mvr_abandon_update_none)
{
  struct cp_options x; mc_opts (&x);
  write_file ("b", "", 0644);
  x.update = UPDATE_NONE;
  CHECK (abandon (&x, "b"));
  x.update = UPDATE_NONE_FAIL;
  CHECK (abandon (&x, "b"));
  x.update = UPDATE_ALL;
  CHECK (!abandon (&x, "b"));
  x.update = UPDATE_OLDER;            /* decided elsewhere */
  CHECK (!abandon (&x, "b"));
}

TEST (mvr_abandon_update_none_beats_interactive)
{
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_NONE;
  x.interactive = I_ASK_USER;
  write_file ("b", "", 0644);
  CAP_ERR ();
  CHECK (abandon (&x, "b"));
  CHECK_STR (ERR_TEXT (), "");                  /* no prompt */
}

TEST (mvr_abandon_ask_user_yes)
{
  struct cp_options x; mc_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("b", "", 0644);
  set_stdin ("y\n");
  CAP_ERR ();
  CHECK (!abandon (&x, "b"));
  CHECK_STR (ERR_TEXT (), "mv: overwrite 'b'? ");
}

TEST (mvr_abandon_ask_user_no)
{
  struct cp_options x; mc_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("b", "", 0644);
  set_stdin ("no\n");
  CAP_ERR ();
  CHECK (abandon (&x, "b"));
  CHECK_STR (ERR_TEXT (), "mv: overwrite 'b'? ");
}

TEST (mvr_abandon_ask_user_eof)
{
  struct cp_options x; mc_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("b", "", 0644);
  set_stdin ("");
  CAP_ERR ();
  CHECK (abandon (&x, "b"));
  CHECK_STR (ERR_TEXT (), "mv: overwrite 'b'? ");
}

TEST (mvr_abandon_ask_user_unwritable)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.interactive = I_ASK_USER;
  write_file ("b", "", 0444);
  set_stdin ("Yes\n");
  CAP_ERR ();
  CHECK (!abandon (&x, "b"));
  CHECK_STR (ERR_TEXT (), "mv: replace 'b', overriding mode 0444 (r--r--r--)? ");
}

TEST (mvr_abandon_ask_user_unwritable_special_bits)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.interactive = I_ASK_USER;
  write_file ("b", "", 0444);
  mc_chmod ("b", 05551);
  set_stdin ("n\n");
  CAP_ERR ();
  CHECK (abandon (&x, "b"));
  CHECK_STR (ERR_TEXT (), "mv: replace 'b', overriding mode 5551 (r-sr-x--t)? ");
}

TEST (mvr_abandon_ask_user_unwritable_dir)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.interactive = I_ASK_USER;
  make_dir ("b", 0555);
  set_stdin ("n\n");
  CAP_ERR ();
  CHECK (abandon (&x, "b"));
  CHECK_STR (ERR_TEXT (), "mv: replace 'b', overriding mode 0555 (r-xr-xr-x)? ");
}

TEST (mvr_abandon_ask_user_quotes_name)
{
  struct cp_options x; mc_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("it's", "", 0644);
  set_stdin ("n\n");
  CAP_ERR ();
  CHECK (abandon (&x, "it's"));
  CHECK_STR (ERR_TEXT (), "mv: overwrite \"it's\"? ");
}

TEST (mvr_abandon_unspecified_no_tty)
{
  /* Without -i and without a terminal, mv never prompts, even for an
     unwritable destination. */
  struct cp_options x; mc_opts (&x);
  write_file ("b", "", 0444);
  CAP_ERR ();
  CHECK (!abandon (&x, "b"));
  CHECK_STR (ERR_TEXT (), "");
}

TEST (mvr_abandon_tty_writable_no_prompt)
{
  struct cp_options x; mc_opts (&x);
  x.stdin_tty = true;
  write_file ("b", "", 0644);
  CAP_ERR ();
  CHECK (!abandon (&x, "b"));
  CHECK_STR (ERR_TEXT (), "");
}

TEST (mvr_abandon_tty_unwritable_prompts)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.stdin_tty = true;
  write_file ("b", "", 0400);
  set_stdin ("n\n");
  CAP_ERR ();
  CHECK (abandon (&x, "b"));
  CHECK_STR (ERR_TEXT (), "mv: replace 'b', overriding mode 0400 (r--------)? ");
  set_stdin ("y\n");
  CAP_ERR ();
  CHECK (!abandon (&x, "b"));
}

TEST (mvr_abandon_tty_symlink_never_prompts)
{
  struct cp_options x; mc_opts (&x);
  x.stdin_tty = true;
  mc_symlink ("nowhere", "b");
  CAP_ERR ();
  CHECK (!abandon (&x, "b"));
  CHECK_STR (ERR_TEXT (), "");
}

TEST (mvr_abandon_force_never_prompts)
{
  struct cp_options x; mc_opts (&x);
  x.stdin_tty = true;
  x.interactive = I_ALWAYS_YES;
  write_file ("b", "", 0444);
  CAP_ERR ();
  CHECK (!abandon (&x, "b"));
  CHECK_STR (ERR_TEXT (), "");
}

TEST (mvr_abandon_always_skip_is_left_to_main)
{
  /* -n becomes UPDATE_NONE in mv's main; I_ALWAYS_SKIP alone does not
     abandon the move. */
  struct cp_options x; mc_opts (&x);
  x.interactive = I_ALWAYS_SKIP;
  write_file ("b", "", 0644);
  CHECK (!abandon (&x, "b"));
}

TEST (mvr_abandon_requires_move_mode)
{
  struct cp_options x; mc_opts (&x);
  x.move_mode = false;
  write_file ("b", "", 0644);
  struct stat ds = mc_lst ("b");
  int fd = open ("/dev/null", O_WRONLY);
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      dup2 (fd, 2);
      abandon_move (&x, "b", AT_FDCWD, "b", &ds);
      UNIT_EXIT (0);
    }
  int w;
  waitpid (p, &w, 0);
  CHECK (WIFSIGNALED (w));
  CHECK_INT (WTERMSIG (w), SIGABRT);
}

TEST (mvr_writable_destination_cases)
{
  write_file ("w", "", 0644);
  write_file ("r", "", 0444);
  mc_symlink ("r", "s");
  CHECK (writable_destination (AT_FDCWD, "w", file_mode ("w")));
  CHECK (writable_destination (AT_FDCWD, "s", file_mode ("s")));
  if (geteuid () != 0)
    CHECK (!writable_destination (AT_FDCWD, "r", file_mode ("r")));
  else
    CHECK (writable_destination (AT_FDCWD, "r", file_mode ("r")));
}

TEST (mvr_overwrite_ok_move_wording)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  write_file ("b", "", 0600);
  mc_chmod ("b", 0);
  struct stat ds = mc_lst ("b");
  set_stdin ("y\n");
  CAP_ERR ();
  CHECK (overwrite_ok (&x, "b", AT_FDCWD, "b", &ds));
  CHECK_STR (ERR_TEXT (), "mv: replace 'b', overriding mode 0000 (---------)? ");
}

/* ============ the decisions through copy(): -n, -u, -i, -f, --debug ============ */

TEST (mvr_update_none_skips)
{
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_NONE;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CAP_OUT ();
  CAP_ERR ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (OUT_TEXT (), "");
  CHECK_STR (ERR_TEXT (), "");
  CHECK_STR (mc_slurp ("a"), "new");
  CHECK_STR (mc_slurp ("b"), "old");
}

TEST (mvr_update_none_debug_reports_skip)
{
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_NONE;
  x.debug = x.verbose = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (OUT_TEXT (), "skipped 'b'\n");
}

TEST (mvr_update_none_do_move_keeps_source)
{
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_NONE;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CHECK (mc_move ("a", "b", &x));
  CHECK_STR (mc_slurp ("a"), "new");
}

TEST (mvr_update_none_new_dest_moves)
{
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_NONE;
  write_file ("a", "new", 0644);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (mc_slurp ("b"), "new");
}

TEST (mvr_update_none_dir_onto_file_skipped)
{
  /* The type mismatch is never examined when the move is skipped. */
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_NONE;
  make_dir ("a", 0755);
  write_file ("b", "B", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "");
}

TEST (mvr_update_none_fail)
{
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_NONE_FAIL;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (ERR_TEXT (), "mv: not replacing 'b'\n");
  CHECK_STR (mc_slurp ("a"), "new");
  CHECK (!mc_move ("a", "b", &x));
  CHECK (exists ("a"));
}

TEST (mvr_update_none_fail_debug)
{
  /* The error replaces the --debug "skipped" line. */
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_NONE_FAIL;
  x.debug = x.verbose = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CAP_OUT ();
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (OUT_TEXT (), "");
  CHECK_STR (ERR_TEXT (), "mv: not replacing 'b'\n");
}

TEST (mvr_update_none_preset_eexist_no_stat)
{
  /* main's rename already said EEXIST: with -n nothing is stat'ed at all,
     so even a vanished source is "skipped". */
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_NONE;
  x.rename_errno = EEXIST;
  CAP_ERR ();
  bool into, rs;
  CHECK (mc_copy ("gone", "gone2", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (ERR_TEXT (), "");
}

TEST (mvr_update_older_dest_newer_skips)
{
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_OLDER;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  mc_set_time ("a", 1000);
  mc_set_time ("b", 2000);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (mc_slurp ("a"), "new");
  CHECK_STR (mc_slurp ("b"), "old");
}

TEST (mvr_update_older_same_time_skips)
{
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_OLDER;
  x.debug = x.verbose = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  mc_set_times ("a", 5, 0, 1000, 7);
  mc_set_times ("b", 9, 0, 1000, 7);
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (OUT_TEXT (), "skipped 'b'\n");
  CHECK_STR (mc_slurp ("b"), "old");
}

TEST (mvr_update_older_dest_older_by_1ns_moves)
{
  /* Same file system: no timestamp truncation, nanoseconds count. */
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_OLDER;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  mc_set_times ("a", 0, 0, 1000, 8);
  mc_set_times ("b", 0, 0, 1000, 7);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK (!exists ("a"));
  CHECK_STR (mc_slurp ("b"), "new");
}

TEST (mvr_update_older_directories_always_move)
{
  /* -u compares only non-directories. */
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_OLDER;
  make_dir ("a", 0700);
  make_dir ("b", 0755);
  mc_set_time ("a", 1000);
  mc_set_time ("b", 2000);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (!exists ("a"));
  CHECK_MODE ("b", 0700);
}

TEST (mvr_update_older_symlink_dest)
{
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_OLDER;
  mc_symlink ("t1", "a");
  mc_symlink ("t2", "b");
  mc_set_time ("a", 1000);
  mc_set_time ("b", 2000);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (mc_link_target ("b"), "t2");      /* the link's own time counts */
  mc_set_time ("a", 3000);
  mc_opts (&x);                                /* a new mv invocation */
  x.update = UPDATE_OLDER;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (mc_link_target ("b"), "t1");
}

TEST (mvr_interactive_yes_renames)
{
  struct cp_options x; mc_opts (&x);
  x.interactive = I_ASK_USER;
  x.verbose = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  ino_t ino = mc_lst ("a").st_ino;
  set_stdin ("y\n");
  CAP_ERR ();
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_INT (mc_lst ("b").st_ino, ino);
  CHECK_STR (ERR_TEXT (), "mv: overwrite 'b'? ");
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'b'\n");
}

TEST (mvr_interactive_no_keeps_both)
{
  struct cp_options x; mc_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_stdin ("n\n");
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);                         /* so mv does not remove the source */
  CHECK_STR (ERR_TEXT (), "mv: overwrite 'b'? ");
  CHECK_STR (mc_slurp ("a"), "new");
  CHECK_STR (mc_slurp ("b"), "old");
}

TEST (mvr_interactive_no_prompt_for_new_dest)
{
  struct cp_options x; mc_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("a", "new", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "");
}

TEST (mvr_interactive_prompts_for_directory)
{
  /* Unlike cp, mv also asks before replacing a directory. */
  struct cp_options x; mc_opts (&x);
  x.interactive = I_ASK_USER;
  make_dir ("a", 0755);
  make_dir ("b", 0755);
  set_stdin ("n\n");
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: overwrite 'b'? ");
  CHECK (exists ("a"));
}

TEST (mvr_interactive_yes_then_type_mismatch)
{
  /* The prompt comes before the directory/non-directory check. */
  struct cp_options x; mc_opts (&x);
  x.interactive = I_ASK_USER;
  make_dir ("a", 0755);
  write_file ("b", "B", 0644);
  set_stdin ("y\n");
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: overwrite 'b'? mv: cannot overwrite non-directory 'b' with directory 'a'\n");
}

TEST (mvr_tty_unwritable_no_keeps)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.stdin_tty = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0444);
  set_stdin ("n\n");
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (ERR_TEXT (), "mv: replace 'b', overriding mode 0444 (r--r--r--)? ");
  CHECK_STR (mc_slurp ("b"), "old");
}

TEST (mvr_tty_unwritable_yes_replaces)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.stdin_tty = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0444);
  set_stdin ("y\n");
  CAP_ERR ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (mc_slurp ("b"), "new");
  CHECK_MODE ("b", 0644);
}

TEST (mvr_force_replaces_unwritable_without_prompt)
{
  struct cp_options x; mc_opts (&x);
  x.stdin_tty = true;
  x.interactive = I_ALWAYS_YES;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0444);
  CAP_ERR ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "");
  CHECK_STR (mc_slurp ("b"), "new");
}

/* ======================= backups on move ======================= */

TEST (mvr_backup_simple)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  x.verbose = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0600);
  ino_t old = mc_lst ("b").st_ino;
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (mc_slurp ("b"), "new");
  CHECK_INT (mc_lst ("b~").st_ino, old);     /* the backup is a rename */
  CHECK_MODE ("b~", 0600);
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'b' (backup: 'b~')\n");
}

TEST (mvr_backup_simple_replaces_old_backup)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  write_file ("b~", "older", 0644);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (mc_slurp ("b~"), "old");
}

TEST (mvr_backup_suffix)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  set_simple_backup_suffix (".bak");
  x.verbose = true;
  make_dir ("d", 0755);
  write_file ("a", "new", 0644);
  write_file ("d/a", "old", 0644);
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "d/a", &x, &into, &rs));
  CHECK_STR (mc_slurp ("d/a.bak"), "old");
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'd/a' (backup: 'd/a.bak')\n");
}

TEST (mvr_backup_relname_in_target_dir)
{
  /* The backup name printed is the destination's directory prefix plus the
     backup's relative name. */
  struct cp_options x; mc_opts (&x);
  x.backup_type = numbered_backups;
  x.verbose = true;
  make_dir ("d", 0755);
  write_file ("a", "new", 0644);
  write_file ("d/a", "old", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  char const *dst = "d/a";
  CAP_OUT ();
  bool into, rs;
  CHECK (copy ("a", dst, dfd, dst + 2, 0, &x, &into, &rs));
  CHECK_STR (mc_slurp ("d/a.~1~"), "old");
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'd/a' (backup: 'd/a.~1~')\n");
}

TEST (mvr_backup_numbered_sequence)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = numbered_backups;
  write_file ("b", "0", 0644);
  write_file ("a", "1", 0644);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  write_file ("a", "2", 0644);
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (mc_slurp ("b"), "2");
  CHECK_STR (mc_slurp ("b.~1~"), "0");
  CHECK_STR (mc_slurp ("b.~2~"), "1");
}

TEST (mvr_backup_existing_numbered)
{
  /* --backup=existing: simple until a numbered backup exists. */
  struct cp_options x; mc_opts (&x);
  x.backup_type = numbered_existing_backups;
  write_file ("a", "1", 0644);
  write_file ("b", "0", 0644);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (mc_slurp ("b~"), "0");
  write_file ("c", "C", 0644);
  write_file ("c.~4~", "4", 0644);
  write_file ("a", "2", 0644);
  CHECK (mc_copy ("a", "c", &x, &into, &rs));
  CHECK_STR (mc_slurp ("c.~5~"), "C");
}

TEST (mvr_backup_not_made_for_new_dest)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  x.verbose = true;
  write_file ("a", "new", 0644);
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (!exists ("b~"));
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'b'\n");
}

TEST (mvr_backup_directory)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  make_dir ("s", 0755);
  write_file ("s/f", "new", 0644);
  make_dir ("d", 0755);
  write_file ("d/f", "old", 0644);
  bool into, rs;
  CHECK (mc_copy ("s", "d", &x, &into, &rs));
  CHECK_STR (mc_slurp ("d/f"), "new");
  CHECK_STR (mc_slurp ("d~/f"), "old");
}

TEST (mvr_backup_source_is_backup)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "", 0644);
  write_file ("a~", "A", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a~", "a", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: backing up 'a' might destroy source;  'a~' not moved\n");
  CHECK_STR (mc_slurp ("a~"), "A");
  CHECK_STR (mc_slurp ("a"), "");
}

TEST (mvr_backup_source_is_backup_custom_suffix)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = numbered_existing_backups;   /* no numbered ones: simple */
  set_simple_backup_suffix (".old");
  write_file ("a", "", 0644);
  write_file ("a.old", "A", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a.old", "a", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: backing up 'a' might destroy source;  'a.old' not moved\n");
}

TEST (mvr_backup_numbered_source_backup_ok)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = numbered_backups;
  write_file ("a", "", 0644);
  write_file ("a~", "A", 0644);
  bool into, rs;
  CHECK (mc_copy ("a~", "a", &x, &into, &rs));
  CHECK_STR (mc_slurp ("a"), "A");
  CHECK_STR (mc_slurp ("a.~1~"), "");
}

TEST (mvr_source_is_dst_backup_direct)
{
  write_file ("a", "", 0644);
  write_file ("a~", "A", 0644);
  write_file ("c~", "C", 0644);
  set_simple_backup_suffix (NULL);
  struct stat s = mc_lst ("a~"), c = mc_lst ("c~");
  CHECK (source_is_dst_backup ("a~", &s, AT_FDCWD, "a"));
  CHECK (!source_is_dst_backup ("c~", &c, AT_FDCWD, "a"));
  CHECK (!source_is_dst_backup ("a~", &s, AT_FDCWD, "zz"));   /* no a~ for zz */
  CHECK (!source_is_dst_backup ("a", &s, AT_FDCWD, "a"));     /* name mismatch */
}

TEST (mvr_backup_cannot_backup)
{
  /* The destination's directory is read-only: the rename fails with EACCES,
     the existing destination turns that into EEXIST, and the backup rename
     then fails. */
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.backup_type = simple_backups;
  write_file ("a", "A", 0644);
  make_dir ("ro", 0755);
  write_file ("ro/b", "B", 0644);
  mc_chmod ("ro", 0555);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "ro/b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot backup 'ro/b': Permission denied\n");
  CHECK_STR (mc_slurp ("ro/b"), "B");
  CHECK (exists ("a"));
}

TEST (mvr_backup_numbered_unreadable_dir_unused_guess)
{
  /* The directory cannot be listed, so the numbered backup name is guessed
     (.~1~); it is unused, so the backup succeeds. */
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.backup_type = numbered_backups;
  make_dir ("d", 0755);
  write_file ("d/f", "old", 0644);
  write_file ("a", "new", 0644);
  mc_chmod ("d", 0300);
  bool into, rs;
  bool ok = mc_copy ("a", "d/f", &x, &into, &rs);
  mc_chmod ("d", 0755);
  CHECK (ok);
  CHECK_STR (mc_slurp ("d/f"), "new");
  CHECK_STR (mc_slurp ("d/f.~1~"), "old");
}

TEST_XFAIL (mvr_backup_numbered_unreadable_dir_loops,
            "gnulib lib/backupfile.c:337-387 (backupfile_internal in the coreutils 9.11 release, reached from copy.c:1942 backup_file_rename): when the directory cannot be read and the guessed numbered backup name already exists, renameatu fails with EEXIST while 'extended' stays true, so the loop retries the same name forever; mv --backup=numbered hangs instead of 'cannot backup' (NEWS of later coreutils: bug introduced in 8.28, fixed upstream)")
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.backup_type = numbered_backups;
  make_dir ("d", 0755);
  write_file ("d/f", "old", 0644);
  write_file ("d/f.~1~", "older", 0644);
  write_file ("a", "new", 0644);
  mc_chmod ("d", 0300);
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      alarm (3);
      mc_cap_err ();
      bool into, rs;
      bool ok = mc_copy ("a", "d/f", &x, &into, &rs);
      UNIT_EXIT (ok ? 1 : 0);
    }
  int w;
  waitpid (p, &w, 0);
  mc_chmod ("d", 0755);
  CHECK (WIFEXITED (w));               /* not killed by the alarm */
  CHECK_INT (WEXITSTATUS (w), 0);
  CHECK_STR (mc_slurp ("err.txt"), "mv: cannot backup 'd/f': File exists\n");
  CHECK_STR (mc_slurp ("d/f"), "old");
  CHECK_STR (mc_slurp ("d/f.~1~"), "older");
}

/* ======================= --exchange (RENAME_EXCHANGE) ======================= */

TEST (mvr_exchange_files)
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  x.verbose = true;
  write_file ("a", "A", 0600);
  write_file ("b", "B", 0644);
  ino_t ia = mc_lst ("a").st_ino, ib = mc_lst ("b").st_ino;
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK (!into);
  CHECK_STR (mc_slurp ("a"), "B");
  CHECK_STR (mc_slurp ("b"), "A");
  CHECK_INT (mc_lst ("a").st_ino, ib);
  CHECK_INT (mc_lst ("b").st_ino, ia);
  CHECK_STR (OUT_TEXT (), "exchanged 'a' <-> 'b'\n");
}

TEST (mvr_exchange_do_move_keeps_both)
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  CHECK (mc_move ("a", "b", &x));
  CHECK_STR (mc_slurp ("a"), "B");
  CHECK_STR (mc_slurp ("b"), "A");
}

TEST (mvr_exchange_file_and_dir)
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  make_dir ("b", 0700);
  write_file ("b/f", "F", 0644);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (mc_slurp ("a/f"), "F");
  CHECK_STR (mc_slurp ("b"), "A");
}

TEST (mvr_exchange_nonempty_dirs)
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  make_dir ("a", 0755);
  make_dir ("b", 0755);
  write_file ("a/1", "1", 0644);
  write_file ("b/2", "2", 0644);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (exists ("a/2"));
  CHECK (exists ("b/1"));
}

TEST (mvr_exchange_just_moved_not_checked)
{
  /* --exchange skips the "just-created" check: nothing is lost. */
  struct cp_options x; mc_opts_multi (&x);
  x.exchange = true;
  make_dir ("a", 0755); make_dir ("b", 0755); make_dir ("c", 0755);
  write_file ("a/f", "A", 0644);
  write_file ("b/f", "B", 0644);
  write_file ("c/f", "C", 0644);
  bool into, rs;
  CHECK (mc_copy ("a/f", "c/f", &x, &into, &rs));
  CHECK (mc_copy ("b/f", "c/f", &x, &into, &rs));
  CHECK_STR (mc_slurp ("c/f"), "B");
  CHECK_STR (mc_slurp ("b/f"), "A");
  CHECK_STR (mc_slurp ("a/f"), "C");
}

TEST (mvr_exchange_same_file)
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "a", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: 'a' and 'a' are the same file\n");
}

TEST (mvr_exchange_update_none_skips)
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  x.update = UPDATE_NONE;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (mc_slurp ("a"), "A");
  CHECK_STR (mc_slurp ("b"), "B");
}

TEST (mvr_exchange_update_older)
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  x.update = UPDATE_OLDER;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  mc_set_time ("a", 100);
  mc_set_time ("b", 200);
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (mc_slurp ("b"), "B");             /* b is newer: skipped */
  mc_set_time ("a", 300);
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (mc_slurp ("b"), "A");
}

TEST (mvr_exchange_interactive_no)
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  x.interactive = I_ASK_USER;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  set_stdin ("n\n");
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (ERR_TEXT (), "mv: overwrite 'b'? ");
  CHECK_STR (mc_slurp ("b"), "B");
}

TEST (mvr_exchange_dir_with_own_subdir)
{
  /* Exchanging a directory with its own subdirectory: renameat2 fails with
     EINVAL, which gnulib's renameatu cannot tell from "flag unsupported" and
     maps to ENOTSUP for RENAME_EXCHANGE, so mv reports "Operation not
     supported" (not the subdirectory diagnostic). */
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  make_dir ("d", 0755);
  make_dir ("d/s", 0755);
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("d", "d/s", &x, &into, &rs);
  CHECK_STR (ERR_TEXT (), "mv: cannot exchange 'd' and 'd/s': Operation not supported\n");
  CHECK (!ok);
  CHECK (!into);
  CHECK (exists ("d/s"));
}

TEST (mvr_exchange_unwritable_dir)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.exchange = true;
  write_file ("a", "A", 0644);
  make_dir ("ro", 0755);
  write_file ("ro/b", "B", 0644);
  mc_chmod ("ro", 0555);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "ro/b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot exchange 'a' and 'ro/b': Permission denied\n");
}

TEST (mvr_exchange_missing_source)
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  write_file ("b", "B", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot stat 'a': No such file or directory\n");
}

TEST_XFAIL (mvr_exchange_missing_dest,
            "copy.c:1755-1756 (copy_internal): with --exchange the destination's ENOENT only sets new_dst; rename_errno stays -1, so the RENAME_EXCHANGE rename at copy.c:2148 is never tried and copy.c:2239 reports error (0, -1, ...): \"mv: cannot exchange 'a' and 'b': Unknown error -1\" instead of ENOENT (fixed upstream by setting rename_errno = ENOENT there)")
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("a", "b", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK (exists ("a"));
  CHECK (!exists ("b"));
  CHECK_STR (err, "mv: cannot exchange 'a' and 'b': No such file or directory\n");
}

TEST_GNU_PIN (mvr_exchange_missing_dest_current_message, "mvr_exchange_missing_dest")
{
  /* What 9.11 prints today for the case above (the source is kept). */
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: cannot exchange 'a' and 'b': Unknown error -1\n");
  CHECK (exists ("a"));
}

/* ======================= valid_options as mv calls copy() ======================= */

TEST (mvr_mv_options_are_valid)
{
  struct cp_options x; mc_opts (&x);
  valid_options (&x);                     /* does not abort */
  CHECK_INT (x.rename_errno, -1);         /* cp_options_default */
  CHECK (x.move_mode);
  CHECK (!x.hard_link && !x.symbolic_link);
  CHECK_INT (x.chown_privileges, geteuid () == 0);
  CHECK_INT (x.owner_privileges, geteuid () == 0);
}

TEST (mvr_emit_verbose_move_formats)
{
  CAP_OUT ();
  emit_verbose ("renamed %s -> %s", "a b", "c", NULL);
  emit_verbose ("exchanged %s <-> %s", "a", "b\nc", NULL);
  emit_verbose ("copied %s -> %s", "x", "y", "y~");
  CHECK_STR (OUT_TEXT (), "renamed 'a b' -> 'c'\n"
                          "exchanged 'a' <-> 'b'$'\\n''c'\n"
                          "copied 'x' -> 'y' (backup: 'y~')\n");
}

/* ============ added by independent verification (mutation testing) ============ */

TEST (mvr_rename_into_dir_not_last_records_dest)
{
  /* mv a e/a d/: after the NOREPLACE rename of a succeeds and more files
     follow, copy_internal stats the destination through dst_dirfd+relname
     (copy.c:1661-1675) and records it (copy.c:2183), so the later source of
     the same name is refused and the first one is kept. */
  struct cp_options x; mc_opts_multi (&x);
  make_dir ("d", 0755);
  make_dir ("e", 0755);
  write_file ("a", "A", 0644);
  write_file ("e/a", "E", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  CAP_ERR ();
  bool into, rs;
  CHECK (copy ("a", "d/a", dfd, "a", 0, &x, &into, &rs));
  CHECK (rs);
  x.last_file = true;
  CHECK (!copy ("e/a", "d/a", dfd, "a", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (),
             "mv: will not overwrite just-created 'd/a' with 'e/a'\n");
  CHECK_STR (mc_slurp ("d/a"), "A");
  CHECK_STR (mc_slurp ("e/a"), "E");
}

TEST (mvr_tty_writable_dest_in_dir_no_prompt)
{
  /* writable_destination asks faccessat about dst_dirfd+relname: a writable
     d/b is replaced silently even though the working directory holds an
     unrelated read-only "b". */
  struct cp_options x; mc_opts (&x);
  x.stdin_tty = true;
  make_dir ("d", 0755);
  write_file ("a", "A", 0644);
  write_file ("d/b", "B", 0644);
  write_file ("b", "", 0444);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  set_stdin ("n\n");
  CAP_ERR ();
  bool into, rs;
  CHECK (copy ("a", "d/b", dfd, "b", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "");
  CHECK (rs);
  CHECK_STR (mc_slurp ("d/b"), "A");
}

TEST (mvr_tty_unwritable_dest_in_dir_prompts)
{
  /* ... and the reverse: d/b read-only, a writable "b" in the working
     directory; the prompt names the full destination 'd/b'. */
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  x.stdin_tty = true;
  make_dir ("d", 0755);
  write_file ("a", "A", 0644);
  write_file ("d/b", "B", 0444);
  write_file ("b", "", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  set_stdin ("n\n");
  CAP_ERR ();
  bool into, rs;
  CHECK (!copy ("a", "d/b", dfd, "b", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (),
             "mv: replace 'd/b', overriding mode 0444 (r--r--r--)? ");
  CHECK (rs);
  CHECK_STR (mc_slurp ("d/b"), "B");
  CHECK_STR (mc_slurp ("a"), "A");
}

TEST (mvr_interactive_prompt_names_full_dest)
{
  /* mv -i a d/: overwrite_ok prints DST_NAME ('d/b'), not the relname. */
  struct cp_options x; mc_opts (&x);
  x.interactive = I_ASK_USER;
  make_dir ("d", 0755);
  write_file ("a", "A", 0644);
  write_file ("d/b", "B", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  set_stdin ("n\n");
  CAP_ERR ();
  bool into, rs;
  CHECK (!copy ("a", "d/b", dfd, "b", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: overwrite 'd/b'? ");
  CHECK_STR (mc_slurp ("d/b"), "B");
  set_stdin ("y\n");
  CAP_ERR ();
  CHECK (copy ("a", "d/b", dfd, "b", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: overwrite 'd/b'? ");
  CHECK_STR (mc_slurp ("d/b"), "A");
}

TEST (mvr_backup_source_is_backup_in_subdir)
{
  /* mv --backup=simple sub/b~ sub/b: source_is_dst_backup compares the last
     components ("b~" vs "b" + "~"), so the move is refused although
     dst_relname is "sub/b"; nothing is renamed. */
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  make_dir ("sub", 0755);
  write_file ("sub/b", "B", 0644);
  write_file ("sub/b~", "OLD", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!mc_copy ("sub/b~", "sub/b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "mv: backing up 'sub/b' might destroy source;  "
                          "'sub/b~' not moved\n");
  CHECK_STR (mc_slurp ("sub/b"), "B");
  CHECK_STR (mc_slurp ("sub/b~"), "OLD");
}

TEST (mvr_source_is_dst_backup_each_condition)
{
  /* Every conjunct of source_is_dst_backup (copy.c:1587-1606) matters:
     same length, same prefix, the suffix itself, an existing DST~ and the
     same inode as DST~; DST~ is looked up relative to DST_DIRFD. */
  set_simple_backup_suffix (NULL);
  write_file ("a~", "A", 0644);
  mc_link ("a~", "c~");                 /* same inode as a~, other prefix */
  mc_link ("a~", "aX");                 /* same inode, other suffix */
  make_dir ("d", 0755);
  write_file ("d/a~", "D", 0644);
  struct stat s = mc_lst ("a~"), d = mc_lst ("d/a~");
  CHECK (source_is_dst_backup ("a~", &s, AT_FDCWD, "a"));
  CHECK (!source_is_dst_backup ("c~", &s, AT_FDCWD, "a"));
  CHECK (!source_is_dst_backup ("aX", &s, AT_FDCWD, "a"));
  CHECK (!source_is_dst_backup ("a~", &d, AT_FDCWD, "a"));  /* a~ is another file */
  CHECK (!source_is_dst_backup ("b~", &s, AT_FDCWD, "b"));  /* no b~ at all */
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  CHECK (source_is_dst_backup ("a~", &d, dfd, "a"));
  CHECK (!source_is_dst_backup ("a~", &s, dfd, "a"));
  CHECK (source_is_dst_backup ("a~", &d, AT_FDCWD, "d/a"));
  set_simple_backup_suffix (".orig");
  write_file ("e.orig", "", 0644);
  struct stat e = mc_lst ("e.orig");
  CHECK (source_is_dst_backup ("e.orig", &e, AT_FDCWD, "e"));
  CHECK (!source_is_dst_backup ("e.orig", &e, AT_FDCWD, "f"));
}

TEST (mvr_symlink_onto_unrelated_file)
{
  /* mv s f, s -> g and f an unrelated regular file with one link:
     same_file_ok's last check (copy.c:1381-1393) finds distinct files and the
     symlink replaces f. */
  struct cp_options x; mc_opts (&x);
  write_file ("g", "G", 0644);
  write_file ("f", "F", 0644);
  mc_symlink ("g", "s");
  bool into, rs;
  CHECK (mc_copy ("s", "f", &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (mc_link_target ("f"), "g");
  CHECK (!exists ("s"));
  write_file ("h", "H", 0644);
  mc_symlink ("h", "t");
  bool ret = true;
  struct stat ss = mc_lst ("t"), fs = mc_lst ("g");
  CHECK (same_file_ok ("t", &ss, AT_FDCWD, "g", &fs, &x, &ret));
  CHECK (!ret);
}

TEST (mvr_update_older_skip_then_rename_other_link)
{
  /* mv -u a b d/ with a and b hard links: a is skipped (d/a is newer) and its
     inode is remembered (copy.c:1806); b's NOREPLACE rename then succeeds,
     and because rename_errno == 0 no earlier copy is looked up (copy.c:2052),
     so d/b keeps b's inode instead of becoming a link to d/a.  b is not the
     last file, so its destination is statted (copy.c:1661) and has two links. */
  struct cp_options x; mc_opts_multi (&x);
  x.update = UPDATE_OLDER;
  write_file ("a", "L", 0644);
  mc_link ("a", "b");
  mc_set_time ("a", 1000);
  make_dir ("d", 0755);
  write_file ("d/a", "newer", 0644);
  mc_set_time ("d/a", 2000);
  CHECK (mc_move ("a", "d/a", &x));
  CHECK_STR (mc_slurp ("a"), "L");
  CHECK_STR (mc_slurp ("d/a"), "newer");
  CHECK (mc_move ("b", "d/b", &x));      /* not the last file: d/b is statted */
  CHECK_STR (mc_slurp ("d/b"), "L");
  CHECK (mc_same_ino ("a", "d/b"));
  CHECK (!mc_same_ino ("d/a", "d/b"));
}

/* copy() with options that fail valid_options: the affirm aborts before
   anything is renamed. */
static void
expect_copy_aborts (struct cp_options const *x)
{
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      int fd = open ("/dev/null", O_WRONLY);
      dup2 (fd, 2);
      bool into, rs;
      copy ("a", "b", AT_FDCWD, "b", 0, x, &into, &rs);
      UNIT_EXIT (0);
    }
  int w;
  waitpid (p, &w, 0);
  if (!WIFSIGNALED (w) || WTERMSIG (w) != SIGABRT)
    UNIT_FAIL ("copy with invalid options: %s %d, expected SIGABRT",
               WIFSIGNALED (w) ? "signal" : "exit",
               WIFSIGNALED (w) ? WTERMSIG (w) : WEXITSTATUS (w));
  CHECK (exists ("a"));
  CHECK (!exists ("b"));
}

TEST (mvr_invalid_options_abort)
{
  write_file ("a", "A", 0644);
  struct cp_options x;
  mc_opts (&x);
  x.backup_type = (enum backup_type) (numbered_backups + 1);
  expect_copy_aborts (&x);
  mc_opts (&x);
  x.sparse_mode = (enum Sparse_type) 99;
  expect_copy_aborts (&x);
  mc_opts (&x);
  x.reflink_mode = (enum Reflink_type) 99;
  expect_copy_aborts (&x);
  mc_opts (&x);
  x.hard_link = x.symbolic_link = true;
  expect_copy_aborts (&x);
  mc_opts (&x);
  x.reflink_mode = REFLINK_ALWAYS;
  x.sparse_mode = SPARSE_NEVER;
  expect_copy_aborts (&x);
}
