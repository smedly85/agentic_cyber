/* copy() / copy_internal(): tests added by the independent verifier.  Each
   one kills a mutant of copy.c that survived the earlier core tests (the
   mutant id is noted per test).  */
#include "copy.c"
#include "unit.h"
#include "test_copy_core_util.h"

/* mv's option set (as in test_copy_core_move.c).  */
static void
vmv_opts (struct cp_options *x)
{
  core_opts (x);
  x->move_mode = true;
  x->recursive = true;
  x->copy_as_regular = false;
  x->dereference = DEREF_NEVER;
  x->preserve_links = x->preserve_mode = x->preserve_timestamps = true;
  x->preserve_ownership = true;
  x->src_info = NULL;
}

/* A directory on a file system other than the test's cwd (/dev/shm).  */
static char *
vshm_dir (void)
{
  static char p[256];
  snprintf (p, sizeof p, "/dev/shm/copy-core-v-%d", (int) getpid ());
  struct stat a, b;
  if (mkdir (p, 0700) != 0 || stat (p, &a) != 0 || stat (".", &b) != 0
      || a.st_dev == b.st_dev)
    SKIP ("no second writable file system (/dev/shm) for a cross-device move");
  return p;
}

static void
vshm_cleanup (char const *p)
{
  char cmd[512];
  snprintf (cmd, sizeof cmd, "chmod -R u+rwx %s; rm -rf %s", p, p);
  if (system (cmd) != 0) { /* best effort */ }
}

/* An empty directory owned by another user; STICKY selects one with the
   sticky bit (e.g. /var/tmp), otherwise one without it (e.g. /srv).  */
static char const *
vforeign_empty_dir (bool sticky)
{
  if (geteuid () == 0)
    SKIP ("running as root: nothing is foreign");
  char const *cands[] = { "/srv", "/mnt", "/media", "/var/tmp" };
  for (size_t i = 0; i < sizeof cands / sizeof *cands; i++)
    {
      struct stat st;
      if (lstat (cands[i], &st) != 0 || !S_ISDIR (st.st_mode)
          || st.st_uid == geteuid ()
          || !!(st.st_mode & S_ISVTX) != sticky
          || (st.st_mode & S_ISGID))
        continue;
      char *names = savedir (cands[i], SAVEDIR_SORT_NONE);
      bool empty = names && !*names;
      free (names);
      if (empty)
        return cands[i];
    }
  SKIP ("no empty %sdirectory owned by another user", sticky ? "sticky " : "");
}

/* ---- copy() ---- */

TEST (core_v_nonexistent_dst_positive_is_trusted)
{
  /* [C5] copy() must forward NONEXISTENT_DST: a positive value means "do
     not stat", so an existing destination is created with O_EXCL and the
     copy fails instead of overwriting.  */
  struct cp_options x; core_opts (&x);
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  ino_t ino = lst ("b").st_ino;
  CAP_ERR ();
  bool s = true, rs;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", 1, &x, &s, &rs));
  CHECK_STR (ERR_TEXT (), "cp: cannot create regular file 'b': File exists\n");
  CHECK (!s);
  CHECK_STR (slurp ("b"), "old");
  CHECK_INT (lst ("b").st_ino, ino);
}

/* ---- copy_internal: move mode ---- */

TEST (core_v_mv_exchange_missing_dst_no_rename)
{
  /* [M1] With --exchange the RENAME_NOREPLACE attempt is skipped, so a
     missing destination is never created by a plain rename: the move fails
     and the source stays.  (The diagnostic itself is the XFAIL
     core_mv_exchange_missing_dst.)  */
  struct cp_options x; vmv_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  CAP_ERR ();
  bool into, rs = true;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  ERR_TEXT ();
  CHECK (rs);                    /* exchange mode never writes it */
  CHECK_STR (slurp ("a"), "A");
  CHECK (!exists ("b"));
}

TEST (core_v_mv_duplicate_source_after_rename_keeps_rename_succeeded)
{
  /* [M2] *rename_succeeded is set right after the initial rename, so the
     early "specified more than once" return still reports the rename.  */
  struct cp_options x; vmv_opts (&x);
  src_info_init (&x);
  write_file ("a", "A", 0644);
  bool into, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (rs);
  CHECK (link ("b", "a") == 0);               /* same name, same inode */
  CAP_ERR ();
  rs = false;
  CHECK (copy ("a", "c", AT_FDCWD, "c", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "cp: warning: source file 'a' specified more than once\n");
  CHECK (rs);
  CHECK (!exists ("a"));                      /* the rename did happen */
  CHECK (same_ino ("b", "c"));
}

TEST (core_v_mv_preset_eexist_none_fail_missing_src_not_statted)
{
  /* [M3b] rename_errno == EEXIST with --update=none-fail abandons the move
     without stat'ing the source (so a missing source is not reported).  */
  struct cp_options x; vmv_opts (&x);
  x.rename_errno = EEXIST;
  x.update = UPDATE_NONE_FAIL;
  write_file ("b", "B", 0644);
  CAP_ERR ();
  bool into, rs = false;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "cp: not replacing 'b'\n");
  CHECK (rs);
  CHECK_STR (slurp ("b"), "B");
}

TEST (core_v_mv_file_onto_symlink_to_dir)
{
  /* [M11c] Move mode lstat()s the destination: a symlink to a directory is
     a non-directory and is replaced by the file.  */
  struct cp_options x; vmv_opts (&x);
  make_dir ("D", 0755);
  CHECK (symlink ("D", "l") == 0);
  write_file ("a", "data", 0644);
  CAP_ERR ();
  bool into, rs = false;
  CHECK (copy ("a", "l", AT_FDCWD, "l", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "");
  CHECK (rs);
  CHECK (S_ISREG (file_mode ("l")));
  CHECK_STR (slurp ("l"), "data");
  CHECK (S_ISDIR (file_mode ("D")));
  CHECK (!exists ("D/a"));
}

TEST (core_v_mv_exchange_onto_just_moved_symlink)
{
  /* [M30b] The "just-created symlink" check is skipped in move mode: an
     exchange with a symlink that an earlier mv created succeeds.  */
  struct cp_options x; vmv_opts (&x);
  CHECK (symlink ("t", "s") == 0);
  bool into, rs = false;
  CHECK (copy ("s", "x", AT_FDCWD, "x", 0, &x, &into, &rs));
  struct stat xs = lst ("x");
  CHECK (seen_file (x.dest_info, "x", &xs));
  write_file ("f", "F", 0644);
  x.exchange = true;
  CAP_ERR ();
  rs = false;
  bool ok = copy ("f", "x", AT_FDCWD, "x", 0, &x, &into, &rs);
  char const *err = ERR_TEXT ();
  if (!ok && strstr (err, "Invalid argument"))
    SKIP ("RENAME_EXCHANGE unsupported on this filesystem");
  CHECK_STR (err, "");
  CHECK (ok);
  CHECK (rs);
  CHECK_STR (slurp ("x"), "F");
  CHECK_STR (link_target ("f"), "t");
}

TEST (core_v_mv_exchange_ignores_hard_link_tracking)
{
  /* [M32] With --exchange no src->dst hard-link mapping is recorded or
     used: exchanging a second name of an already exchanged inode
     exchanges again instead of hard-linking to the earlier destination.  */
  struct cp_options x; vmv_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  CHECK (link ("a", "a2") == 0);
  write_file ("b", "B", 0644);
  write_file ("c", "C", 0644);
  ino_t ia = lst ("a").st_ino, ic = lst ("c").st_ino;
  bool into, rs = false;
  CAP_ERR ();
  bool ok = copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs);
  char const *err = ERR_TEXT ();
  if (!ok && strstr (err, "Invalid argument"))
    SKIP ("RENAME_EXCHANGE unsupported on this filesystem");
  CHECK (ok);
  CHECK_INT (lst ("b").st_ino, ia);
  struct stat sa2 = lst ("a2");
  CHECK (src_to_dest_lookup (sa2.st_ino, sa2.st_dev) == NULL);
  rs = false;
  CHECK (copy ("a2", "c", AT_FDCWD, "c", 0, &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (slurp ("a2"), "C");
  CHECK_INT (lst ("a2").st_ino, ic);
  CHECK_INT (lst ("c").st_ino, ia);
  CHECK_INT (lst ("c").st_nlink, 2);
  CHECK_STR (slurp ("b"), "A");
}

TEST (core_v_mv_preset_errno_messages)
{
  /* [M46b] A failed rename with errno in the "destination is the problem"
     class reports "cannot overwrite DST"; others "cannot move SRC to DST".
     Nothing is created or removed.  */
  static int const overwrite_class[] =
    { EDQUOT, EISDIR, EMLINK, ENOSPC, ETXTBSY, ENOTEMPTY };
  for (size_t i = 0; i < sizeof overwrite_class / sizeof *overwrite_class; i++)
    {
      struct cp_options x; vmv_opts (&x);
      x.rename_errno = overwrite_class[i];
      write_file ("a", "A", 0644);
      CAP_ERR ();
      bool into, rs = true;
      CHECK (!copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
      char want[256];
      snprintf (want, sizeof want, "cp: cannot overwrite 'b': %s\n",
                strerror (overwrite_class[i]));
      CHECK_STR (ERR_TEXT (), want);
      CHECK (!rs);
      CHECK (!into);
      CHECK_STR (slurp ("a"), "A");
      CHECK (!exists ("b"));
    }
  struct cp_options x; vmv_opts (&x);
  x.rename_errno = EACCES;
  CAP_ERR ();
  bool into, rs = true;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "cp: cannot move 'a' to 'b': Permission denied\n");
  CHECK (!rs);
  CHECK (!exists ("b"));
}

TEST (core_v_mv_failed_rename_forgets_created_dir)
{
  /* [M47] Moving a command-line directory records src dev/ino -> dst name;
     a failed rename must forget that entry again.  */
  struct cp_options x; vmv_opts (&x);
  x.rename_errno = EACCES;
  make_dir ("d", 0755);
  struct stat sd = lst ("d");
  CAP_ERR ();
  bool into, rs = true;
  CHECK (!copy ("d", "e", AT_FDCWD, "e", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "cp: cannot move 'd' to 'e': Permission denied\n");
  CHECK (src_to_dest_lookup (sd.st_ino, sd.st_dev) == NULL);
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK (!exists ("e"));
}

TEST (core_v_mv_exchange_failure_message)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  /* [M126] A failed exchange is reported as "cannot exchange", both files
     stay where they were.  */
  struct cp_options x; vmv_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  write_file ("d/b", "B", 0644);
  CHECK (chmod ("d", 0555) == 0);
  CAP_ERR ();
  bool into, rs = true;
  bool ok = copy ("a", "d/b", AT_FDCWD, "d/b", 0, &x, &into, &rs);
  chmod ("d", 0755);
  CHECK (!ok);
  CHECK_STR (ERR_TEXT (), "cp: cannot exchange 'a' and 'd/b': Permission denied\n");
  CHECK (rs);                    /* exchange mode never writes it */
  CHECK (!into);
  CHECK_STR (slurp ("a"), "A");
  CHECK_STR (slurp ("d/b"), "B");
}

TEST (core_v_mv_verbose_fifo_onto_file_no_unlink)
{
  /* [M119] Move mode never unlinks the destination itself (the rename
     replaces it): no "removed" line, just "renamed".  */
  struct cp_options x; vmv_opts (&x);
  x.verbose = true;
  CHECK (mkfifo ("a", 0644) == 0);
  write_file ("b", "B", 0644);
  CAP_OUT ();
  bool into, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'b'\n");
  CHECK (rs);
  CHECK (S_ISFIFO (file_mode ("b")));
  CHECK (!exists ("a"));
}

TEST (core_v_mv_exdev_dir_mode_copied_without_preserve_mode)
{
  /* [M69] A cross-device move copies the source mode (xcopy_acl) even when
     preserve_mode is off: group/other write bits survive the umask.  */
  struct cp_options x; vmv_opts (&x);
  x.preserve_mode = false;
  x.preserve_ownership = false;
  umask (022);
  char *d = vshm_dir ();
  char src[300];
  snprintf (src, sizeof src, "%s/D", d);
  make_dir (src, 0777);
  bool into, rs = true;
  bool ok = copy (src, "D", AT_FDCWD, "D", 0, &x, &into, &rs);
  bool src_gone = !exists (src);
  vshm_cleanup (d);
  CHECK (ok);
  CHECK (!rs);
  CHECK (src_gone == false);              /* copy() leaves removal to mv */
  CHECK_INT (file_mode ("D") & 07777, 0777);
}

/* ---- copy_internal: copy mode ---- */

TEST (core_v_backup_dangling_symlink_dst)
{
  /* [M11] With --backup the destination is lstat'ed: a dangling symlink
     destination is backed up (as a symlink) and replaced by a new file;
     its target is not created.  */
  struct cp_options x; core_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "data", 0644);
  CHECK (symlink ("nowhere", "l") == 0);
  CAP_ERR ();
  bool s, rs;
  CHECK (copy ("a", "l", AT_FDCWD, "l", 0, &x, &s, &rs));
  CHECK_STR (ERR_TEXT (), "");
  CHECK (S_ISREG (file_mode ("l")));
  CHECK_STR (slurp ("l"), "data");
  CHECK_STR (link_target ("l~"), "nowhere");
  CHECK (!exists ("nowhere"));
}

TEST (core_v_fifo_backup_no_preserve_mode_is_new_dst)
{
  /* [M26] After backing up the destination it counts as new: with
     --no-preserve=mode the FIFO gets the default 0666 & ~umask.  */
  struct cp_options x; core_opts_r (&x);
  x.backup_type = simple_backups;
  x.explicit_no_preserve_mode = true;
  umask (022);
  CHECK (mkfifo ("a", 0600) == 0);
  CHECK (chmod ("a", 0600) == 0);
  write_file ("b", "old", 0600);
  bool s, rs;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &s, &rs));
  CHECK (S_ISFIFO (file_mode ("b")));
  CHECK_INT (file_mode ("b") & 07777, 0644);
  CHECK_STR (slurp ("b~"), "old");
}

TEST (core_v_fifo_onto_file_unlinked_is_new_dst)
{
  /* [M29b] Unlinking the destination makes it new: --no-preserve=mode then
     applies 0666 & ~umask to the FIFO.  */
  struct cp_options x; core_opts_r (&x);
  x.explicit_no_preserve_mode = true;
  umask (022);
  CHECK (mkfifo ("a", 0600) == 0);
  CHECK (chmod ("a", 0600) == 0);
  write_file ("b", "old", 0600);
  bool s, rs;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &s, &rs));
  CHECK (S_ISFIFO (file_mode ("b")));
  CHECK_INT (file_mode ("b") & 07777, 0644);
}

TEST (core_v_numbered_backup_over_just_created_symlink)
{
  /* [M30] With backups the "through just-created symlink" check is
     skipped: the symlink is backed up and a new file takes its place.  */
  struct cp_options x; core_opts_r (&x);
  CHECK (symlink ("t", "s") == 0);
  bool into;
  CHECK (cp1 ("s", "x", &x, &into));
  CHECK_STR (link_target ("x"), "t");
  write_file ("f", "F", 0644);
  x.backup_type = numbered_backups;
  CAP_ERR ();
  CHECK (cp1 ("f", "x", &x, &into));
  CHECK_STR (ERR_TEXT (), "");
  CHECK (S_ISREG (file_mode ("x")));
  CHECK_STR (slurp ("x"), "F");
  CHECK_STR (link_target ("x.~1~"), "t");
  CHECK (!exists ("t"));
}

TEST (core_v_symbolic_link_relative_into_parent_refused)
{
  /* [M57] A relative -s source with a destination "../x" is not in the
     current directory: refused, nothing created.  */
  struct cp_options x; core_opts (&x);
  x.symbolic_link = true;
  make_dir ("sub", 0755);
  CHECK (chdir ("sub") == 0);
  write_file ("a", "A", 0644);
  CAP_ERR ();
  bool s, rs;
  CHECK (!copy ("a", "../x", AT_FDCWD, "../x", 0, &x, &s, &rs));
  CHECK_STR (ERR_TEXT (),
             "cp: ../x: can make relative symbolic links only in current directory\n");
  CHECK (!exists ("../x"));
}

TEST (core_v_regular_setuid_source_bits_dropped)
{
  /* [M99] Without --preserve=mode the new file is created with only the
     permission bits of the source (setuid/setgid/sticky dropped).  The
     source is empty: writing data would make the kernel clear S_ISUID
     anyway and hide the difference.  */
  struct cp_options x; core_opts (&x);
  umask (022);
  write_file ("a", "", 0755);
  if (chmod ("a", 04755) != 0 || !(file_mode ("a") & S_ISUID))
    SKIP ("cannot set the setuid bit on an own file here");
  bool into;
  CHECK (cp1 ("a", "b", &x, &into));
  CHECK_INT (file_mode ("b") & 07777, 0755);
}

TEST (core_v_hard_link_dir_attrs_restored)
{
  /* [M122] cp -rl -p: the early "hard link done" return applies only to
     non-directories, so the created directory gets its timestamps and
     omitted permission bits back.  */
  struct cp_options x; core_opts_r (&x);
  x.hard_link = true;
  x.preserve_timestamps = true;
  umask (002);
  make_dir ("s", 0775);
  write_file ("s/f", "x", 0644);
  set_time ("s", 1000);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK (same_ino ("s/f", "d/f"));
  CHECK_INT (lst ("d").st_mtime, 1000);
  CHECK_INT (lst ("d").st_atime, 1000);
  CHECK_INT (file_mode ("d") & 07777, 0775);
}

TEST (core_v_hard_link_verbose_single_line)
{
  /* [M136] cp -l -f -v replacing an existing file prints only the
     "a -> b" line (create_hard_link is told not to be verbose, so no
     "removed 'b'").  */
  struct cp_options x; core_opts (&x);
  x.hard_link = true;
  x.verbose = true;
  x.unlink_dest_after_failed_open = true;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  CAP_OUT ();
  bool into;
  CHECK (cp1 ("a", "b", &x, &into));
  CHECK_STR (OUT_TEXT (), "'a' -> 'b'\n");
  CHECK (same_ino ("a", "b"));
}

TEST (core_v_foreign_dir_owner_failure_leaves_restrictive_mode)
{
  /* [M50][M96] When ownership must be preserved, a new directory is created
     without any group/other bits; if set_owner then fails hard
     (chown_privileges + require_preserve), copy returns before restoring
     them, so the directory stays 0700.  */
  struct cp_options x; core_opts_r (&x);
  x.preserve_ownership = true;
  x.chown_privileges = true;
  x.require_preserve = true;
  umask (022);
  char const *src = vforeign_empty_dir (false);
  if ((lst (src).st_mode & 0077) == 0)
    SKIP ("%s has no group/other permission bits", src);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 (src, "d", &x, &into));
  CHECK_STR (ERR_TEXT (), "cp: failed to preserve ownership for 'd': Operation not permitted\n");
  CHECK_INT (file_mode ("d") & 07777, 0700);
}

TEST (core_v_foreign_sticky_dir_special_bits_cleared)
{
  /* [M68] cp -rp of a sticky directory owned by someone else: the ignored
     chown failure (set_owner == 0) clears S_ISUID/S_ISGID/S_ISVTX from the
     mode that is then copied.  */
  struct cp_options x; core_opts_r (&x);
  x.preserve_ownership = true;
  x.preserve_mode = true;
  char const *src = vforeign_empty_dir (true);
  struct stat ss = lst (src);
  CAP_ERR ();
  bool into;
  CHECK (cp1 (src, "d", &x, &into));
  CHECK_STR (ERR_TEXT (), "");
  CHECK_INT (lst ("d").st_uid, geteuid ());
  CHECK_INT (file_mode ("d") & 07777, ss.st_mode & 0777);
}

TEST (core_v_mv_rename_stat_uses_dst_dirfd)
{
  /* [R2] After a successful rename the destination is stat'ed relative to
     DST_DIRFD, not the cwd.  */
  struct cp_options x; vmv_opts (&x);
  make_dir ("d", 0755);
  int fd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (fd >= 0);
  write_file ("a", "A", 0644);
  CAP_ERR ();
  bool into, rs = false;
  CHECK (copy ("a", "d/b", fd, "b", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "");
  CHECK (rs);
  CHECK_STR (slurp ("d/b"), "A");
  CHECK (!exists ("a"));
}

TEST (core_v_removed_message_uses_full_dst_name)
{
  /* [R5] The "removed" line names DST_NAME (not the dirfd-relative name). */
  struct cp_options x; core_opts_r (&x);
  x.verbose = true;
  make_dir ("d", 0755);
  int fd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (fd >= 0);
  CHECK (mkfifo ("a", 0644) == 0);
  write_file ("d/b", "old", 0644);
  CAP_OUT ();
  bool s, rs;
  CHECK (copy ("a", "d/b", fd, "b", 0, &x, &s, &rs));
  CHECK_STR (OUT_TEXT (), "removed 'd/b'\n'a' -> 'd/b'\n");
  CHECK (S_ISFIFO (file_mode ("d/b")));
}

TEST (core_v_mv_exdev_verbose_with_backup)
{
  /* [R8] A cross-device move with --backup reports the backup name in its
     "copied" line; the old destination survives as the backup.  */
  struct cp_options x; vmv_opts (&x);
  x.backup_type = simple_backups;
  x.verbose = true;
  char *d = vshm_dir ();
  char src[300], want[700];
  snprintf (src, sizeof src, "%s/a", d);
  write_file (src, "new", 0644);
  write_file ("b", "old", 0644);
  CAP_OUT ();
  bool into, rs = true;
  bool ok = copy (src, "b", AT_FDCWD, "b", 0, &x, &into, &rs);
  vshm_cleanup (d);
  CHECK (ok);
  CHECK (!rs);
  snprintf (want, sizeof want, "copied '%s' -> 'b' (backup: 'b~')\n", src);
  CHECK_STR (OUT_TEXT (), want);
  CHECK_STR (slurp ("b"), "new");
  CHECK_STR (slurp ("b~"), "old");
}

TEST (core_v_fifo_preserve_distinct_atime_mtime)
{
  /* [R16][R17] atime and mtime are preserved separately. */
  struct cp_options x; core_opts_r (&x);
  x.preserve_timestamps = true;
  CHECK (mkfifo ("a", 0644) == 0);
  struct timespec ts[2] = { { 1000, 111 }, { 2000, 222 } };
  CHECK (utimensat (AT_FDCWD, "a", ts, AT_SYMLINK_NOFOLLOW) == 0);
  bool into;
  CHECK (cp1 ("a", "b", &x, &into));
  struct stat sb = lst ("b");
  CHECK_INT (sb.st_atim.tv_sec, 1000);
  CHECK_INT (sb.st_atim.tv_nsec, 111);
  CHECK_INT (sb.st_mtim.tv_sec, 2000);
  CHECK_INT (sb.st_mtim.tv_nsec, 222);
}

TEST (core_v_will_not_hardlink_directory_dirfd_names)
{
  /* [R26] The earlier directory is named relative to DST_NAME's directory
     part when a DST_DIRFD is used.  */
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  make_dir ("out", 0755);
  int fd = open ("out", O_RDONLY | O_DIRECTORY);
  CHECK (fd >= 0);
  bool into, rs;
  CHECK (copy ("s", "out/one", fd, "one", 0, &x, &into, &rs));
  CHECK (S_ISDIR (file_mode ("out/one")));
  CAP_ERR ();
  bool first = false;
  CHECK (!copy_internal ("s", "out/two", fd, "two", 0, NULL, NULL, &x,
                         false, &first, &into, &rs));
  CHECK_STR (ERR_TEXT (),
             "cp: will not create hard link 'out/two' to directory 'out/one'\n");
  CHECK (!exists ("out/two"));
}

TEST (core_v_attr_only_identical_symlink_update_all_fails)
{
  /* [R33] Only --update=older accepts an existing identical symlink when
     the new symlink cannot be created; with the default update mode
     (and attributes-only, so the destination is not unlinked) it fails.  */
  struct cp_options x; core_opts_r (&x);
  x.data_copy_required = false;
  CHECK (symlink ("t", "s") == 0);
  CHECK (symlink ("t", "d") == 0);
  ino_t ino = lst ("d").st_ino;
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", "d", &x, &into));
  CHECK_STR (ERR_TEXT (), "cp: cannot create symbolic link 'd': File exists\n");
  CHECK_INT (lst ("d").st_ino, ino);
  CHECK_STR (link_target ("d"), "t");
}
