/* copy.c and copy-file-data.c in move mode across file systems, driven as GNU
   mv drives them.  "X" is a symlink to a fresh directory on /dev/shm (another
   tmpfs), so renaming between "X/..." and the test directory fails with EXDEV
   for real: copy() then removes an existing destination, copies the file or
   tree with every attribute mv preserves, and leaves the source for mv's
   do_move (mc_move here) to remove with rm().  Each test checks the result
   of copy() itself and, where it matters, the whole move including removal.  */
#include "copy.c"
#include "unit.h"
#include "test_movecopy_util.h"

SIGNATURE (copy, bool, char const *, char const *, int, char const *, int,
           const struct cp_options *, bool *, bool *);
SIGNATURE (copy_internal, bool, char const *, char const *, int, char const *,
           int, struct stat const *, struct dir_list *,
           const struct cp_options *, bool, bool *, bool *, bool *);
SIGNATURE (copy_reg, bool, char const *, char const *, int, char const *,
           const struct cp_options *, mode_t, mode_t, bool *, struct stat *);
SIGNATURE (copy_dir, bool, char const *, char const *, int, char const *, bool,
           const struct stat *, struct dir_list *, const struct cp_options *,
           bool *, bool *);
SIGNATURE (set_owner, int, const struct cp_options *, char const *, int,
           char const *, int, struct stat const *, bool, struct stat const *);
SIGNATURE (copy_attr, bool, char const *, int, char const *, int,
           struct cp_options const *);
SIGNATURE (emit_debug, void, const struct cp_options *);
SIGNATURE (create_hard_link, bool, char const *, int, char const *,
           char const *, int, char const *, bool, bool, bool);

static void
fill (char const *p, size_t n, mode_t mode)
{
  int fd = open (p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", p, strerror (errno));
  char buf[8192];
  for (size_t off = 0; off < n; )
    {
      size_t k = n - off < sizeof buf ? n - off : sizeof buf;
      for (size_t i = 0; i < k; i++)
        buf[i] = (char) ((off + i) * 131 + (off + i) / 4099);
      if (write (fd, buf, k) != (ssize_t) k)
        UNIT_FAIL ("write %s", p);
      off += k;
    }
  close (fd);
  mc_chmod (p, mode);
}

static bool
same_contents (char const *a, char const *b)
{
  int fa = open (a, O_RDONLY), fb = open (b, O_RDONLY);
  if (fa < 0 || fb < 0)
    return false;
  char x[8192], y[8192];
  for (;;)
    {
      ssize_t n = read (fa, x, sizeof x), m = read (fb, y, sizeof y);
      if (n != m || n < 0 || memcmp (x, y, n) != 0)
        return close (fa), close (fb), false;
      if (n == 0)
        return close (fa), close (fb), true;
    }
}

/* ======================= regular files ======================= */

TEST (mvx_copy_file_leaves_source_for_mv)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.verbose = true;
  write_file ("a", "data", 0640);
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "X/a", &x, &into, &rs));
  CHECK (!rs);                    /* not a rename: do_move must remove 'a' */
  CHECK (!into);
  CHECK (exists ("a"));
  CHECK_STR (mc_slurp ("X/a"), "data");
  CHECK (mc_lst ("X/a").st_dev != mc_lst ("a").st_dev);
  CHECK_STR (OUT_TEXT (), "copied 'a' -> 'X/a'\n");
}

TEST (mvx_move_file_removes_source)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.verbose = true;
  write_file ("a", "data", 0640);
  CAP_OUT ();
  CHECK (mc_move ("a", "X/a", &x));
  CHECK (!exists ("a"));
  CHECK_STR (mc_slurp ("X/a"), "data");
  CHECK_STR (OUT_TEXT (), "copied 'a' -> 'X/a'\nremoved 'a'\n");
}

TEST (mvx_move_file_back)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  write_file ("X/a", "data", 0604);
  CHECK (mc_move ("X/a", "b", &x));
  CHECK (!exists ("X/a"));
  CHECK_STR (mc_slurp ("b"), "data");
  CHECK_MODE ("b", 0604);
}

TEST (mvx_preserves_mode_times_and_gets_new_inode)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  umask (077);                     /* mv's copies ignore the umask */
  write_file ("a", "data", 0600);
  mc_chmod ("a", 0754);
  mc_set_times ("a", 1234, 567891, 2345, 678912);
  ino_t ino = mc_lst ("a").st_ino;
  CHECK (mc_move ("a", "X/a", &x));
  struct stat st = mc_lst ("X/a");
  CHECK_INT (st.st_mode & 07777, 0754);
  CHECK_INT (st.st_atim.tv_sec, 1234);
  CHECK_INT (st.st_atim.tv_nsec, 567891);
  CHECK_INT (st.st_mtim.tv_sec, 2345);
  CHECK_INT (st.st_mtim.tv_nsec, 678912);
  CHECK_INT (st.st_nlink, 1);
  CHECK_INT (st.st_uid, geteuid ());
  CHECK_INT (st.st_gid, getegid ());
  CHECK (st.st_ino != ino || st.st_dev != mc_lst (".").st_dev);
}

TEST (mvx_preserves_setuid_setgid_sticky_bits)
{
  /* The copy is owned by the same user and group, so set_owner succeeds and
     the special bits survive. */
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  write_file ("a", "x", 0755);
  mc_chmod ("a", 07755);
  CHECK (mc_move ("a", "X/a", &x));
  CHECK_MODE ("X/a", 07755);
}

TEST (mvx_preserves_mode_zero_unwritable_file)
{
  /* A read-only (0444) file is copied (created writable, then chmodded). */
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  write_file ("a", "ro", 0444);
  CHECK (mc_move ("a", "X/a", &x));
  CHECK_MODE ("X/a", 0444);
  CHECK_STR (mc_slurp ("X/a"), "ro");
}

TEST (mvx_preserves_group)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  gid_t groups[64];
  int n = getgroups (64, groups);
  gid_t other = (gid_t) -1;
  for (int i = 0; i < n; i++)
    if (groups[i] != getegid ())
      other = groups[i];
  if (other == (gid_t) -1)
    SKIP ("needs a supplementary group to change a file's group");
  write_file ("a", "x", 0640);
  CHECK (chown ("a", -1, other) == 0);
  CHECK (mc_move ("a", "X/a", &x));
  CHECK_INT (mc_lst ("X/a").st_gid, other);
}

TEST (mvx_empty_file)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  write_file ("a", "", 0644);
  CHECK (mc_move ("a", "X/a", &x));
  CHECK_INT (mc_lst ("X/a").st_size, 0);
}

TEST (mvx_large_file)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  fill ("a", 3 * 1024 * 1024 + 17, 0644);
  fill ("ref", 3 * 1024 * 1024 + 17, 0644);
  CHECK (mc_move ("a", "X/a", &x));
  CHECK (same_contents ("X/a", "ref"));
}

TEST (mvx_sparse_file_keeps_holes)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  int fd = open ("a", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK (fd >= 0);
  CHECK (pwrite (fd, "head", 4, 0) == 4);
  CHECK (pwrite (fd, "tail", 4, 4 * 1024 * 1024) == 4);
  close (fd);
  struct stat ss = mc_lst ("a");
  CHECK (mc_move ("a", "X/a", &x));
  struct stat ds = mc_lst ("X/a");
  CHECK_INT (ds.st_size, ss.st_size);
  CHECK (ds.st_blocks <= ss.st_blocks);
  CHECK (ds.st_blocks < 1024);              /* far below the 4 MiB size */
  char buf[5] = { 0 };
  fd = open ("X/a", O_RDONLY);
  CHECK (pread (fd, buf, 4, 4 * 1024 * 1024) == 4);
  CHECK_STR (buf, "tail");
  CHECK (pread (fd, buf, 4, 1024 * 1024) == 4);
  CHECK (memcmp (buf, "\0\0\0\0", 4) == 0);
  close (fd);
}

TEST (mvx_fully_sparse_file)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  int fd = open ("a", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK (fd >= 0 && ftruncate (fd, 1 << 20) == 0);
  close (fd);
  CHECK (mc_move ("a", "X/a", &x));
  CHECK_INT (mc_lst ("X/a").st_size, 1 << 20);
  CHECK_INT (mc_lst ("X/a").st_blocks, 0);
}

TEST (mvx_debug_reports_copy_method)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.debug = x.verbose = true;
  write_file ("a", "data", 0644);
  CAP_OUT ();
  CHECK (mc_move ("a", "X/a", &x));
  char const *out = OUT_TEXT ();
  CHECK (strncmp (out, "copied 'a' -> 'X/a'\ncopy offload: ", 34) == 0);
  CHECK_CONTAINS (out, ", reflink: ");
  CHECK_CONTAINS (out, ", sparse detection: ");
  CHECK_CONTAINS (out, "\nremoved 'a'\n");
}

TEST (mvx_unreadable_source_fails_and_keeps_it)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_xdev ();
  write_file ("a", "secret", 0200);
  CAP_ERR ();
  bool ok = mc_move ("a", "X/a", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot open 'a' for reading: Permission denied\n");
  CHECK (exists ("a"));
  CHECK (!exists ("X/a"));
}

TEST (mvx_unreadable_source_existing_dest_is_lost)
{
  /* Characterizes GNU: a cross-device move first removes the destination
     ("as if it were really using the rename syscall"), so when the copy then
     fails the old destination is gone. */
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_xdev ();
  write_file ("a", "secret", 0200);
  write_file ("X/a", "old", 0644);
  CAP_ERR ();
  bool ok = mc_move ("a", "X/a", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot open 'a' for reading: Permission denied\n");
  CHECK (!exists ("X/a"));
  CHECK (exists ("a"));
}

TEST (mvx_unreadable_source_with_backup_unbackup)
{
  /* With --backup the destination was renamed aside instead, and the failed
     copy renames it back (un_backup). */
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_xdev ();
  x.backup_type = simple_backups;
  x.verbose = true;
  write_file ("a", "secret", 0200);
  write_file ("X/a", "old", 0644);
  CAP_OUT ();
  CAP_ERR ();
  bool ok = mc_move ("a", "X/a", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot open 'a' for reading: Permission denied\n");
  CHECK_STR (OUT_TEXT (), "copied 'a' -> 'X/a' (backup: 'X/a~')\n'X/a~' -> 'X/a' (unbackup)\n");
  CHECK_STR (mc_slurp ("X/a"), "old");
  CHECK (!exists ("X/a~"));
}

TEST (mvx_dest_dir_unwritable)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_xdev ();
  write_file ("X/a", "A", 0644);
  make_dir ("ro", 0555);
  CAP_ERR ();
  bool ok = mc_move ("X/a", "ro/a", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot create regular file 'ro/a': Permission denied\n");
  CHECK (exists ("X/a"));
}

TEST (mvx_source_removal_fails)
{
  /* The copy succeeds, but the source's directory is read-only: rm() fails
     and mv fails, leaving both files. */
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_xdev ();
  make_dir ("X/ro", 0755);
  write_file ("X/ro/a", "A", 0644);
  mc_chmod ("X/ro", 0555);
  CAP_ERR ();
  bool ok = mc_move ("X/ro/a", "b", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot remove 'X/ro/a': Permission denied\n");
  CHECK_STR (mc_slurp ("b"), "A");
  CHECK (exists ("X/ro/a"));
}

/* ======================= existing destinations ======================= */

TEST (mvx_replaces_existing_file_unlinking_first)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  write_file ("X/a", "new", 0600);
  write_file ("b", "old", 0644);
  mc_link ("b", "b2");
  CHECK (mc_move ("X/a", "b", &x));
  CHECK_STR (mc_slurp ("b"), "new");
  CHECK_MODE ("b", 0600);
  CHECK_STR (mc_slurp ("b2"), "old");     /* the other link is untouched */
  CHECK (!mc_same_ino ("b", "b2"));
}

TEST (mvx_replaces_symlink_not_its_referent)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  write_file ("X/a", "new", 0644);
  write_file ("t", "target", 0644);
  mc_symlink ("t", "b");
  CHECK (mc_move ("X/a", "b", &x));
  CHECK (S_ISREG (file_mode ("b")));
  CHECK_STR (mc_slurp ("b"), "new");
  CHECK_STR (mc_slurp ("t"), "target");
}

TEST (mvx_replaces_empty_directory)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  make_dir ("X/s", 0750);
  write_file ("X/s/f", "F", 0644);
  make_dir ("d", 0700);
  CHECK (mc_move ("X/s", "d", &x));
  CHECK_STR (mc_slurp ("d/f"), "F");
  CHECK_MODE ("d", 0750);
  CHECK (!exists ("X/s"));
}

TEST (mvx_nonempty_directory_cannot_be_removed)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  make_dir ("X/s", 0755);
  write_file ("X/s/f", "F", 0644);
  make_dir ("d", 0755);
  write_file ("d/g", "G", 0644);
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("X/s", "d", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK (!rs);
  CHECK_STR (err, "mv: inter-device move failed: 'X/s' to 'd'; unable to remove target: Directory not empty\n");
  CHECK (exists ("X/s/f"));
  CHECK (exists ("d/g"));
  CHECK (!exists ("d/f"));
}

TEST (mvx_existing_dest_in_unwritable_dir)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_xdev ();
  write_file ("X/a", "A", 0644);
  make_dir ("ro", 0755);
  write_file ("ro/a", "old", 0644);
  mc_chmod ("ro", 0555);
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("X/a", "ro/a", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: inter-device move failed: 'X/a' to 'ro/a'; unable to remove target: Permission denied\n");
  CHECK_STR (mc_slurp ("ro/a"), "old");
}

TEST (mvx_backup_then_copy)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.backup_type = simple_backups;
  x.verbose = true;
  write_file ("a", "new", 0644);
  write_file ("X/a", "old", 0600);
  CAP_OUT ();
  CHECK (mc_move ("a", "X/a", &x));
  CHECK_STR (mc_slurp ("X/a"), "new");
  CHECK_STR (mc_slurp ("X/a~"), "old");
  CHECK_MODE ("X/a~", 0600);
  CHECK_STR (OUT_TEXT (), "copied 'a' -> 'X/a' (backup: 'X/a~')\nremoved 'a'\n");
}

TEST (mvx_backup_directory_then_copy)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.backup_type = numbered_backups;
  make_dir ("s", 0755);
  write_file ("s/f", "new", 0644);
  make_dir ("X/s", 0755);
  write_file ("X/s/g", "old", 0644);
  CHECK (mc_move ("s", "X/s", &x));
  CHECK_STR (mc_slurp ("X/s/f"), "new");
  CHECK (!exists ("X/s/g"));
  CHECK_STR (mc_slurp ("X/s.~1~/g"), "old");
}

TEST (mvx_no_copy)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.no_copy = true;
  write_file ("a", "A", 0644);
  write_file ("X/a", "old", 0644);
  CAP_ERR ();
  bool ok = mc_move ("a", "X/a", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot move 'a' to 'X/a': Invalid cross-device link\n");
  CHECK_STR (mc_slurp ("X/a"), "old");
  CHECK (exists ("a"));
}

TEST (mvx_no_copy_new_dest)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.no_copy = true;
  make_dir ("d", 0755);
  CAP_ERR ();
  bool ok = mc_move ("d", "X/d", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot move 'd' to 'X/d': Invalid cross-device link\n");
  CHECK (!exists ("X/d"));
}

TEST (mvx_exchange_fails)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.exchange = true;
  write_file ("a", "A", 0644);
  write_file ("X/b", "B", 0644);
  CAP_ERR ();
  bool ok = mc_move ("a", "X/b", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot exchange 'a' and 'X/b': Invalid cross-device link\n");
  CHECK_STR (mc_slurp ("a"), "A");
  CHECK_STR (mc_slurp ("X/b"), "B");
}

TEST (mvx_update_none_skips)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.update = UPDATE_NONE;
  write_file ("a", "new", 0644);
  write_file ("X/a", "old", 0644);
  bool into, rs;
  CHECK (mc_copy ("a", "X/a", &x, &into, &rs));
  CHECK (rs);
  CHECK (mc_move ("a", "X/a", &x));
  CHECK_STR (mc_slurp ("a"), "new");
  CHECK_STR (mc_slurp ("X/a"), "old");
}

TEST (mvx_update_older)
{
  /* Across file systems -u allows for timestamp truncation of the source
     (UTIMECMP_TRUNCATE_SOURCE); both are tmpfs, so nanoseconds still count. */
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.update = UPDATE_OLDER;
  write_file ("a", "new", 0644);
  write_file ("X/a", "old", 0644);
  mc_set_times ("a", 0, 0, 500, 1);
  mc_set_times ("X/a", 0, 0, 500, 2);
  CHECK (mc_move ("a", "X/a", &x));
  CHECK_STR (mc_slurp ("X/a"), "old");
  CHECK (exists ("a"));
  mc_set_times ("a", 0, 0, 500, 3);
  mc_opts (&x);
  x.update = UPDATE_OLDER;
  CHECK (mc_move ("a", "X/a", &x));
  CHECK_STR (mc_slurp ("X/a"), "new");
  CHECK (!exists ("a"));
  CHECK_INT (mc_lst ("X/a").st_mtim.tv_nsec, 3);
}

TEST (mvx_update_older_skip_links_earlier_copy)
{
  /* Characterizes GNU (copy.c:1813-1825, "we currently replace DST_NAME
     unconditionally"): mv -u X/a X/a2 d, where X/a and X/a2 are hard links
     and d/a2 is newer.  X/a is copied to d/a; X/a2 is skipped by -u, but
     because its inode was copied already, d/a2 is replaced by a hard link to
     d/a anyway, and the source X/a2 is kept. */
  struct cp_options x; mc_opts_multi (&x);
  mc_xdev ();
  x.update = UPDATE_OLDER;
  write_file ("X/a", "src", 0644);
  mc_link ("X/a", "X/a2");
  mc_set_time ("X/a", 1000);
  make_dir ("d", 0755);
  write_file ("d/a2", "newer", 0644);
  mc_set_time ("d/a2", 2000);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  char const *d1 = "d/a", *d2 = "d/a2";
  bool into, rs;
  CHECK (mc_move_at ("X/a", d1, dfd, d1 + 2, &x, &into, &rs));
  CHECK (!rs);
  x.last_file = true;
  CHECK (mc_move_at ("X/a2", d2, dfd, d2 + 2, &x, &into, &rs));
  CHECK (rs);
  CHECK (exists ("X/a2"));
  CHECK (mc_same_ino ("d/a", "d/a2"));
  CHECK_STR (mc_slurp ("d/a2"), "src");
}

/* ======================= other file types ======================= */

TEST (mvx_symlink)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.verbose = true;
  mc_symlink ("../some/where", "s");
  mc_set_times ("s", 10, 20, 30, 40);
  CAP_OUT ();
  CHECK (mc_move ("s", "X/s", &x));
  CHECK_STR (mc_link_target ("X/s"), "../some/where");
  struct stat st = mc_lst ("X/s");
  CHECK_INT (st.st_mtim.tv_sec, 30);
  CHECK_INT (st.st_mtim.tv_nsec, 40);
  CHECK (!exists ("s"));
  CHECK_STR (OUT_TEXT (), "copied 's' -> 'X/s'\nremoved 's'\n");
}

TEST (mvx_symlink_onto_existing_symlink)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  mc_symlink ("new", "s");
  mc_symlink ("old", "X/s");
  CHECK (mc_move ("s", "X/s", &x));
  CHECK_STR (mc_link_target ("X/s"), "new");
}

TEST (mvx_fifo)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  umask (077);
  mc_fifo ("p", 0664);
  mc_set_time ("p", 4242);
  CHECK (mc_move ("p", "X/p", &x));
  CHECK (S_ISFIFO (file_mode ("X/p")));
  CHECK_MODE ("X/p", 0664);
  CHECK_INT (mc_lst ("X/p").st_mtime, 4242);
  CHECK (!exists ("p"));
}

TEST (mvx_socket)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  mc_socket ("sock");
  mc_chmod ("sock", 0751);
  CHECK (mc_move ("sock", "X/sock", &x));
  CHECK (S_ISSOCK (file_mode ("X/sock")));
  CHECK_MODE ("X/sock", 0751);
}

TEST (mvx_fifo_onto_existing_fifo)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  mc_fifo ("p", 0600);
  mc_fifo ("X/p", 0644);
  CHECK (mc_move ("p", "X/p", &x));
  CHECK_MODE ("X/p", 0600);
}

/* ======================= directories ======================= */

TEST (mvx_directory_verbose)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.verbose = true;
  make_dir ("d", 0755);
  write_file ("d/f", "F", 0644);
  CAP_OUT ();
  CHECK (mc_move ("d", "X/d", &x));
  CHECK_STR (OUT_TEXT (), "created directory 'X/d'\ncopied 'd/f' -> 'X/d/f'\n"
                          "removed 'd/f'\nremoved directory 'd'\n");
  CHECK (!exists ("d"));
  CHECK_STR (mc_slurp ("X/d/f"), "F");
}

TEST (mvx_directory_tree_all_types)
{
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  umask (077);
  make_dir ("d", 01775);
  make_dir ("d/sub", 0751);
  make_dir ("d/sub/empty", 0700);
  write_file ("d/f", "F", 0664);
  write_file ("d/sub/g", "G", 0640);
  mc_chmod ("d/sub/g", 02750);
  mc_link ("d/f", "d/sub/f-link");
  mc_symlink ("../f", "d/sub/sym");
  mc_symlink ("missing", "d/dangling");
  mc_fifo ("d/sub/fifo", 0620);
  mc_socket ("d/sock");
  mc_set_time ("d/sub", 7777);
  mc_set_time ("d", 8888);
  CHECK (mc_move ("d", "X/d", &x));
  CHECK (!exists ("d"));
  CHECK_MODE ("X/d", 01775);
  CHECK_MODE ("X/d/sub", 0751);
  CHECK_MODE ("X/d/sub/empty", 0700);
  CHECK_MODE ("X/d/f", 0664);
  CHECK_MODE ("X/d/sub/g", 02750);
  CHECK (mc_same_ino ("X/d/f", "X/d/sub/f-link"));
  CHECK_INT (mc_lst ("X/d/f").st_nlink, 2);
  CHECK_STR (mc_link_target ("X/d/sub/sym"), "../f");
  CHECK_STR (mc_slurp ("X/d/sub/sym"), "F");
  CHECK_STR (mc_link_target ("X/d/dangling"), "missing");
  CHECK (S_ISFIFO (file_mode ("X/d/sub/fifo")));
  CHECK_MODE ("X/d/sub/fifo", 0620);
  CHECK (S_ISSOCK (file_mode ("X/d/sock")));
  CHECK_INT (mc_lst ("X/d/sub").st_mtime, 7777);
  CHECK_INT (mc_lst ("X/d").st_mtime, 8888);
}

TEST (mvx_directory_without_owner_write)
{
  /* A 0555 directory is created u+rwx so its contents can be copied, then
     its mode is restored; the source's files cannot then be removed. */
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_xdev ();
  make_dir ("d", 0755);
  write_file ("d/f", "F", 0644);
  mc_chmod ("d", 0555);
  bool into, rs;
  CHECK (mc_copy ("d", "X/d", &x, &into, &rs));
  CHECK (!rs);
  CHECK_MODE ("X/d", 0555);
  CHECK_STR (mc_slurp ("X/d/f"), "F");
  mc_opts (&x);
  CAP_ERR ();
  bool ok = mc_move ("d", "X/e", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot remove 'd/f': Permission denied\n");
  CHECK_STR (mc_slurp ("X/e/f"), "F");
  mc_chmod ("d", 0755);
}

TEST (mvx_unreadable_file_in_tree_fails_keeps_source)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_xdev ();
  make_dir ("d", 0755);
  write_file ("d/ok", "OK", 0644);
  write_file ("d/no", "NO", 0200);
  CAP_ERR ();
  bool ok = mc_move ("d", "X/d", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot open 'd/no' for reading: Permission denied\n");
  CHECK_STR (mc_slurp ("X/d/ok"), "OK");
  CHECK (!exists ("X/d/no"));
  CHECK (exists ("d/ok"));             /* nothing removed after a failure */
}

TEST (mvx_unreadable_directory)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_xdev ();
  make_dir ("d", 0755);
  write_file ("d/f", "F", 0644);
  mc_chmod ("d", 0311);
  CAP_ERR ();
  bool ok = mc_move ("d", "X/d", &x);
  char const *err = ERR_TEXT ();
  mc_chmod ("d", 0755);
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot access 'd': Permission denied\n");
  CHECK (S_ISDIR (file_mode ("X/d")));
  CHECK (exists ("d/f"));
}

TEST (mvx_hard_links_across_arguments)
{
  /* mv X/a X/b d: two names of one inode, moved by separate copy() calls
     with the first source removed in between, stay hard links. */
  struct cp_options x; mc_opts_multi (&x);
  mc_xdev ();
  write_file ("X/a", "L", 0644);
  mc_link ("X/a", "X/b");
  make_dir ("d", 0755);
  CHECK (mc_move ("X/a", "d/a", &x));
  CHECK_INT (mc_lst ("X/b").st_nlink, 1);
  x.last_file = true;
  CHECK (mc_move ("X/b", "d/b", &x));
  CHECK (mc_same_ino ("d/a", "d/b"));
  CHECK_INT (mc_lst ("d/a").st_nlink, 2);
  CHECK (!exists ("X/b"));
}

TEST (mvx_hard_links_across_arguments_verbose)
{
  /* Characterizes GNU: the second name becomes a hard link to the first copy
     (copy.c:2136-2141) and returns before any "copied" line, so mv -v prints
     nothing for d/b but its source removal. */
  struct cp_options x; mc_opts_multi (&x);
  mc_xdev ();
  x.verbose = true;
  write_file ("X/a", "L", 0644);
  mc_link ("X/a", "X/b");
  make_dir ("d", 0755);
  CAP_OUT ();
  CHECK (mc_move ("X/a", "d/a", &x));
  x.last_file = true;
  CHECK (mc_move ("X/b", "d/b", &x));
  CHECK_STR (OUT_TEXT (), "copied 'X/a' -> 'd/a'\nremoved 'X/a'\n"
                          "removed 'X/b'\n");
  CHECK (mc_same_ino ("d/a", "d/b"));
}

TEST (mvx_directory_twice_warns)
{
  /* mv X/s X/s d (main passes the same source twice): the second copy finds
     the directory it just created and keeps the source. */
  struct cp_options x; mc_opts_multi (&x);
  mc_xdev ();
  make_dir ("X/s", 0755);
  make_dir ("d", 0755);
  bool into, rs;
  CHECK (mc_copy ("X/s", "d/s", &x, &into, &rs));
  CHECK (!rs);
  CAP_ERR ();
  bool ok = mc_copy ("X/s", "d/s", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (ok);
  CHECK (rs);
  CHECK_STR (err, "mv: warning: source directory 'X/s' specified more than once\n");
}

TEST (mvx_preset_exdev_from_main)
{
  /* mv a X/b with two operands: main's own renameatu fails with EXDEV and
     X/b is not a directory, so copy() receives rename_errno == EXDEV and does
     not rename again. */
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.rename_errno = EXDEV;
  x.verbose = true;
  write_file ("a", "A", 0644);
  write_file ("X/b", "old", 0644);
  CAP_OUT ();
  CHECK (mc_move ("a", "X/b", &x));
  CHECK_STR (mc_slurp ("X/b"), "A");
  CHECK_STR (OUT_TEXT (), "copied 'a' -> 'X/b'\nremoved 'a'\n");
}

TEST (mvx_into_symlinked_dir_relname)
{
  /* mv a X/d/ as main does it: dirfd of X/d and relname "a". */
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  make_dir ("X/d", 0755);
  write_file ("a", "A", 0644);
  int dfd = open ("X/d", O_RDONLY | O_DIRECTORY);
  char const *dst = "X/d/a";
  CHECK (mc_move_at ("a", dst, dfd, dst + 4, &x, NULL, NULL));
  CHECK_STR (mc_slurp ("X/d/a"), "A");
}

/* ======================= set_owner / copy_reg in move mode ======================= */

TEST (mvx_set_owner_move_mode_restricts_existing_dest)
{
  /* For an existing destination in move mode, set_owner first narrows the
     mode to old & new & u=rwx before chown (no window for others). */
  struct cp_options x; mc_opts (&x);
  x.preserve_mode = false;               /* move_mode alone triggers it */
  write_file ("src", "", 0600);
  write_file ("dst", "", 0666);
  struct stat ss = mc_lst ("src"), ds = mc_lst ("dst");
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &ss, false, &ds), 1);
  CHECK_MODE ("dst", 0600);
}

TEST (mvx_set_owner_new_dest_untouched_mode)
{
  struct cp_options x; mc_opts (&x);
  write_file ("src", "", 0600);
  write_file ("dst", "", 0666);
  struct stat ss = mc_lst ("src"), ds = mc_lst ("dst");
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &ss, true, &ds), 1);
  CHECK_MODE ("dst", 0666);
}

TEST (mvx_move_mode_alone_preserves_mode)
{
  /* copy_reg and copy_internal apply the source mode when move_mode is set
     even without preserve_mode (copy.c:1098, 2684). */
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  x.preserve_mode = false;
  umask (077);
  write_file ("a", "A", 0664);
  mc_fifo ("p", 0664);
  CHECK (mc_move ("a", "X/a", &x));
  CHECK (mc_move ("p", "X/p", &x));
  CHECK_MODE ("X/a", 0664);
  CHECK_MODE ("X/p", 0664);
}

TEST (mvx_copy_reg_move_mode_dangling_dest)
{
  /* Only cp looks through a dangling destination symlink; in move mode the
     O_EXCL create simply fails. */
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  mc_symlink ("nowhere", "b");
  struct stat ss = mc_lst ("a");
  bool new_dst = true;
  CAP_ERR ();
  bool ok = copy_reg ("a", "b", AT_FDCWD, "b", &x, 0644, 0, &new_dst, &ss);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot create regular file 'b': File exists\n");
  CHECK (!exists ("nowhere"));
}

TEST (mvx_copy_attr_stub_and_debug)
{
  /* No xattr support in this build: copy_attr succeeds without doing
     anything, which is what makes mv's preserve_xattr harmless. */
  struct cp_options x; mc_opts (&x);
  write_file ("a", "", 0644);
  write_file ("b", "", 0644);
  CHECK (copy_attr ("a", -1, "b", -1, &x));
}

TEST (mvx_create_hard_link_move_style)
{
  /* The hard link made for a second cross-device name (replace = true): with
     verbose it announces only the removal of the name it replaces. */
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  CAP_OUT ();
  CHECK (create_hard_link (NULL, AT_FDCWD, "a", "b", AT_FDCWD, "b", true,
                           true, false));
  CHECK (mc_same_ino ("a", "b"));
  CHECK_STR (OUT_TEXT (), "removed 'b'\n");
}

/* ============ added by independent verification (mutation testing) ============ */

TEST (mvx_hard_link_replaces_existing_dest)
{
  /* mv -v X/a X/b d/ with X/a, X/b hard links and d/b already there: b's
     inode was copied as d/a, so d/b becomes a hard link to d/a that replaces
     the old d/b (create_hard_link with REPLACE, copy.c:2136-2141); -v
     reports the replaced file as "removed". */
  struct cp_options x; mc_opts_multi (&x);
  mc_xdev ();
  x.verbose = true;
  write_file ("X/a", "L", 0644);
  mc_link ("X/a", "X/b");
  make_dir ("d", 0755);
  write_file ("d/b", "OLD", 0644);
  CAP_OUT ();
  CHECK (mc_move ("X/a", "d/a", &x));
  x.last_file = true;
  CHECK (mc_move ("X/b", "d/b", &x));
  CHECK_STR (OUT_TEXT (), "copied 'X/a' -> 'd/a'\nremoved 'X/a'\n"
                          "removed 'd/b'\nremoved 'X/b'\n");
  CHECK (mc_same_ino ("d/a", "d/b"));
  CHECK_STR (mc_slurp ("d/b"), "L");
  CHECK (!exists ("X/b"));
}

TEST (mvx_will_not_overwrite_just_copied)
{
  /* mv X/a X/e/a d/: the copied d/a is recorded in dest_info
     (copy.c:2617-2624), so the second X/.../a is refused and kept. */
  struct cp_options x; mc_opts_multi (&x);
  mc_xdev ();
  write_file ("X/a", "1", 0644);
  make_dir ("X/e", 0755);
  write_file ("X/e/a", "2", 0644);
  make_dir ("d", 0755);
  CHECK (mc_move ("X/a", "d/a", &x));
  x.last_file = true;
  CAP_ERR ();
  CHECK (!mc_move ("X/e/a", "d/a", &x));
  CHECK_STR (ERR_TEXT (),
             "mv: will not overwrite just-created 'd/a' with 'X/e/a'\n");
  CHECK_STR (mc_slurp ("d/a"), "1");
  CHECK_STR (mc_slurp ("X/e/a"), "2");
}

TEST (mvx_preserves_atime_of_non_regular_files)
{
  /* Directories, fifos and symlinks get both timestamps from the source
     (copy.c:2642-2654): atime and mtime differ to the nanosecond. */
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  make_dir ("dd", 0755);
  write_file ("dd/f", "F", 0644);
  mc_fifo ("p", 0644);
  mc_symlink ("t", "s");
  char const *names[] = { "dd", "p", "s" };
  for (int i = 0; i < 3; i++)
    mc_set_times (names[i], 100 + i, 11, 200 + i, 22);
  CHECK (mc_move ("dd", "X/dd", &x));
  CHECK (mc_move ("p", "X/p", &x));
  CHECK (mc_move ("s", "X/s", &x));
  char const *moved[] = { "X/dd", "X/p", "X/s" };
  for (int i = 0; i < 3; i++)
    {
      struct stat st = mc_lst (moved[i]);
      CHECK_INT (st.st_atim.tv_sec, 100 + i);
      CHECK_INT (st.st_atim.tv_nsec, 11);
      CHECK_INT (st.st_mtim.tv_sec, 200 + i);
      CHECK_INT (st.st_mtim.tv_nsec, 22);
    }
}

TEST (mvx_preserves_group_of_dir_fifo_symlink)
{
  /* The group of a directory, a fifo (copy.c:2657-2671, set_owner) and a
     symlink (lchownat, copy.c:2573-2586) survives a cross-device move. */
  struct cp_options x; mc_opts (&x);
  mc_xdev ();
  gid_t groups[64];
  int n = getgroups (64, groups);
  gid_t other = (gid_t) -1;
  for (int i = 0; i < n; i++)
    if (groups[i] != getegid ())
      other = groups[i];
  if (other == (gid_t) -1)
    SKIP ("needs a supplementary group to change a file's group");
  make_dir ("dd", 0750);
  mc_fifo ("p", 0640);
  mc_symlink ("t", "s");
  CHECK (chown ("dd", -1, other) == 0);
  CHECK (chown ("p", -1, other) == 0);
  CHECK (lchown ("s", -1, other) == 0);
  CHECK (mc_move ("dd", "X/dd", &x));
  CHECK (mc_move ("p", "X/p", &x));
  CHECK (mc_move ("s", "X/s", &x));
  CHECK_INT (mc_lst ("X/dd").st_gid, other);
  CHECK_INT (mc_lst ("X/p").st_gid, other);
  CHECK_INT (mc_lst ("X/s").st_gid, other);
  CHECK_MODE ("X/dd", 0750);
  CHECK_MODE ("X/p", 0640);
}

TEST (mvx_set_owner_restrictive_mode_is_owner_bits_only)
{
  /* The temporary mode is OLD & NEW & u=rwx (copy.c:500-511): group and
     other bits go even when both modes have them, and a set-ID bit on the
     old file triggers the narrowing even when NEW has every bit OLD has
     (04755 onto 04755). */
  struct cp_options x; mc_opts (&x);
  x.preserve_mode = false;               /* move_mode alone triggers it */
  write_file ("src", "", 0644);
  write_file ("dst", "", 0666);
  struct stat ss = mc_lst ("src"), ds = mc_lst ("dst");
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &ss, false, &ds), 1);
  CHECK_MODE ("dst", 0600);
  write_file ("s2", "", 0755);
  write_file ("d2", "", 0755);
  mc_chmod ("s2", 04755);
  mc_chmod ("d2", 04755);
  ss = mc_lst ("s2");
  ds = mc_lst ("d2");
  CHECK_INT (set_owner (&x, "d2", AT_FDCWD, "d2", -1, &ss, false, &ds), 1);
  CHECK_MODE ("d2", 0700);
  /* Nothing to narrow: OLD has no bit NEW lacks and no set-ID bit. */
  write_file ("d3", "", 0640);
  ds = mc_lst ("d3");
  CHECK_INT (set_owner (&x, "d3", AT_FDCWD, "d3", -1, &ss, false, &ds), 1);
  CHECK_MODE ("d3", 0640);
}
