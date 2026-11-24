/* copy() / copy_internal() in move mode (mv's use of copy.c): rename,
   exchange, abandon, cross-device fallback via a preset rename_errno.  */
#include "copy.c"
#include "unit.h"
#include "test_copy_core_util.h"

static void
mv_opts (struct cp_options *x)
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

TEST (core_mv_rename_new)
{
  struct cp_options x; mv_opts (&x);
  x.verbose = true;
  write_file ("a", "data", 0644);
  ino_t ino = lst ("a").st_ino;
  CAP_OUT ();
  bool into = true, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (rs);
  CHECK (!into);
  CHECK (!exists ("a"));
  CHECK_INT (lst ("b").st_ino, ino);
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'b'\n");
  struct stat sb = lst ("b");
  CHECK (seen_file (x.dest_info, "b", &sb));      /* recorded: !last_file */
}

TEST (core_mv_rename_last_file_not_recorded)
{
  struct cp_options x; mv_opts (&x);
  x.last_file = true;
  write_file ("a", "data", 0644);
  bool into, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (rs);
  struct stat sb = lst ("b");
  CHECK (!seen_file (x.dest_info, "b", &sb));
}

TEST (core_mv_rename_over_existing)
{
  struct cp_options x; mv_opts (&x);
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  ino_t ino = lst ("a").st_ino;
  bool into, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (rs);
  CHECK (!exists ("a"));
  CHECK_INT (lst ("b").st_ino, ino);
}

TEST (core_mv_rename_over_existing_with_backup)
{
  struct cp_options x; mv_opts (&x);
  x.backup_type = simple_backups;
  x.verbose = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CAP_OUT ();
  bool into, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK_STR (slurp ("b"), "new");
  CHECK_STR (slurp ("b~"), "old");
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'b' (backup: 'b~')\n");
}

TEST (core_mv_backup_source_is_backup)
{
  struct cp_options x; mv_opts (&x);
  x.backup_type = simple_backups;
  write_file ("a", "", 0644);
  write_file ("a~", "A", 0644);
  CAP_ERR ();
  bool into, rs = false;
  CHECK (!copy ("a~", "a", AT_FDCWD, "a", 0, &x, &into, &rs));
  CHECK_STR (slurp ("a~"), "A");
  CHECK_STR (ERR_TEXT (), "cp: backing up 'a' might destroy source;  'a~' not moved\n");
}

TEST (core_mv_backup_directory_in_move_mode)
{
  struct cp_options x; mv_opts (&x);
  x.backup_type = simple_backups;
  make_dir ("s", 0755);
  write_file ("s/f", "new", 0644);
  make_dir ("d", 0755);
  write_file ("d/f", "old", 0644);
  bool into, rs;
  CHECK (copy ("s", "d", AT_FDCWD, "d", 0, &x, &into, &rs));
  CHECK_STR (slurp ("d/f"), "new");
  CHECK_STR (slurp ("d~/f"), "old");
}

TEST (core_mv_update_none_abandons)
{
  struct cp_options x; mv_opts (&x);
  x.update = UPDATE_NONE;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  bool into, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (rs);                          /* pretend success: keep source */
  CHECK_STR (slurp ("a"), "new");
  CHECK_STR (slurp ("b"), "old");
}

TEST (core_mv_update_none_fail_abandons)
{
  struct cp_options x; mv_opts (&x);
  x.update = UPDATE_NONE_FAIL;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CAP_ERR ();
  bool into, rs = false;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (slurp ("b"), "old");
  CHECK_STR (ERR_TEXT (), "cp: not replacing 'b'\n");
}

TEST (core_mv_interactive_no)
{
  struct cp_options x; mv_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_stdin ("n\n");
  CAP_ERR ();
  bool into, rs = false;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (slurp ("a"), "new");
  CHECK_STR (slurp ("b"), "old");
  CHECK_STR (ERR_TEXT (), "cp: overwrite 'b'? ");
}

TEST (core_mv_interactive_yes)
{
  struct cp_options x; mv_opts (&x);
  x.interactive = I_ASK_USER;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_stdin ("y\n");
  CAP_ERR ();
  bool into, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (slurp ("b"), "new");
}

TEST (core_mv_tty_unwritable_prompt)
{
  /* mv without -i/-f, stdin a tty, dst unwritable: prompt. */
  struct cp_options x; mv_opts (&x);
  x.stdin_tty = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0444);
  if (geteuid () == 0)
    SKIP ("root can write any file");
  set_stdin ("n\n");
  CAP_ERR ();
  bool into, rs = false;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK_STR (slurp ("b"), "old");
  CHECK_STR (ERR_TEXT (), "cp: replace 'b', overriding mode 0444 (r--r--r--)? ");
}

TEST (core_mv_tty_writable_no_prompt)
{
  struct cp_options x; mv_opts (&x);
  x.stdin_tty = true;
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CAP_ERR ();
  bool into, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK_STR (slurp ("b"), "new");
  CHECK_STR (ERR_TEXT (), "");
}

TEST (core_mv_same_file)
{
  struct cp_options x; mv_opts (&x);
  write_file ("a", "data", 0644);
  CHECK (link ("a", "b") == 0);
  CAP_ERR ();
  bool into, rs = false;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "cp: 'a' and 'b' are the same file\n");
  CHECK (exists ("a"));
}

TEST (core_mv_symlink_onto_hardlinked_dst_ok)
{
  /* mv s l where s -> f and l is another link of f: allowed. */
  struct cp_options x; mv_opts (&x);
  write_file ("f", "data", 0644);
  CHECK (link ("f", "l") == 0);
  CHECK (symlink ("f", "s") == 0);
  bool into, rs = false;
  CHECK (copy ("s", "l", AT_FDCWD, "l", 0, &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (link_target ("l"), "f");
  CHECK (!exists ("s"));
  CHECK_INT (lst ("f").st_nlink, 1);
}

TEST (core_mv_symlink_onto_its_referent_fails)
{
  /* mv s f where s -> f (f has 2 links): must fail. */
  struct cp_options x; mv_opts (&x);
  write_file ("f", "data", 0644);
  CHECK (link ("f", "l") == 0);
  CHECK (symlink ("f", "s") == 0);
  CAP_ERR ();
  bool into, rs = false;
  CHECK (!copy ("s", "f", AT_FDCWD, "f", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "cp: 's' and 'f' are the same file\n");
  CHECK_STR (link_target ("s"), "f");
  CHECK_STR (slurp ("f"), "data");
}

TEST (core_mv_symlink_onto_its_single_referent_fails)
{
  struct cp_options x; mv_opts (&x);
  write_file ("f", "data", 0644);
  CHECK (symlink ("f", "s") == 0);
  CAP_ERR ();
  bool into, rs = false;
  CHECK (!copy ("s", "f", AT_FDCWD, "f", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "cp: 's' and 'f' are the same file\n");
}

TEST (core_mv_hardlinked_symlinks)
{
  /* Two hard links to one symlink: mv returns early, reporting failure. */
  struct cp_options x; mv_opts (&x);
  CHECK (symlink ("t", "s") == 0);
  CHECK (link ("s", "s2") == 0);
  bool into, rs = false;
  CAP_ERR ();
  CHECK (!copy ("s", "s2", AT_FDCWD, "s2", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "cp: 's' and 's2' are the same file\n");
  CHECK (exists ("s"));
}

TEST (core_mv_dir_into_own_subdir)
{
  struct cp_options x; mv_opts (&x);
  make_dir ("a", 0755);
  make_dir ("a/sub", 0755);
  CAP_ERR ();
  bool into = false, rs = true;
  CHECK (copy ("a", "a/sub/a", AT_FDCWD, "a/sub/a", 0, &x, &into, &rs));
  CHECK (into);
  CHECK (!rs);
  CHECK (S_ISDIR (file_mode ("a")));
  CHECK_STR (ERR_TEXT (), "cp: cannot move 'a' to a subdirectory of itself, 'a/sub/a'\n");
}

TEST (core_mv_rename_fails_other_error)
{
  struct cp_options x; mv_opts (&x);
  write_file ("a", "data", 0644);
  CAP_ERR ();
  bool into, rs = true;
  CHECK (!copy ("a", "nodir/b", AT_FDCWD, "nodir/b", 0, &x, &into, &rs));
  CHECK (!rs);
  CHECK (exists ("a"));
  CHECK_STR (ERR_TEXT (), "cp: cannot move 'a' to 'nodir/b': No such file or directory\n");
}

TEST (core_mv_rename_fails_overwrite_class)
{
  /* Second rename (dst existed) fails with EISDIR/ENOTEMPTY-class errors:
     only the destination is mentioned. */
  struct cp_options x; mv_opts (&x);
  make_dir ("a", 0755);
  make_dir ("b", 0755);
  write_file ("b/f", "x", 0644);
  CAP_ERR ();
  bool into, rs = true;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (!rs);
  CHECK_STR (ERR_TEXT (), "cp: cannot overwrite 'b': Directory not empty\n");
}

TEST (core_mv_missing_source)
{
  struct cp_options x; mv_opts (&x);
  CAP_ERR ();
  bool into, rs = true;
  CHECK (!copy ("nope", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (!rs);
  CHECK_STR (ERR_TEXT (), "cp: cannot stat 'nope': No such file or directory\n");
}

TEST (core_mv_preset_rename_success_last_file)
{
  /* rename_errno == 0 (caller already renamed) and last_file: no stat at
     all, immediate success. */
  struct cp_options x; mv_opts (&x);
  x.rename_errno = 0;
  x.last_file = true;
  x.verbose = true;
  write_file ("b", "moved", 0644);
  CAP_OUT ();
  bool into, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (slurp ("b"), "moved");
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'b'\n");
  struct stat sb = lst ("b");
  CHECK (!seen_file (x.dest_info, "b", &sb));
}

TEST (core_mv_preset_rename_success_not_last)
{
  /* rename_errno == 0, not last: dst is stat'ed and recorded. */
  struct cp_options x; mv_opts (&x);
  x.rename_errno = 0;
  write_file ("b", "moved", 0644);
  bool into, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (rs);
  struct stat sb = lst ("b");
  CHECK (seen_file (x.dest_info, "b", &sb));
}

TEST (core_mv_preset_rename_success_dst_missing)
{
  struct cp_options x; mv_opts (&x);
  x.rename_errno = 0;
  CAP_ERR ();
  bool into, rs = false;
  CHECK (!copy ("a", "gone", AT_FDCWD, "gone", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "cp: cannot stat 'gone': No such file or directory\n");
}

TEST (core_mv_preset_eexist_update_none)
{
  /* mv -n where the NOREPLACE rename already failed with EEXIST: no stat
     of the source at all, move abandoned. */
  struct cp_options x; mv_opts (&x);
  x.rename_errno = EEXIST;
  x.update = UPDATE_NONE;
  write_file ("b", "old", 0644);
  bool into, rs = false;
  CHECK (copy ("nonexistent-src", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (slurp ("b"), "old");
}

TEST (core_mv_exdev_copies_file)
{
  /* Pretend rename failed with EXDEV: falls back to copying. */
  struct cp_options x; mv_opts (&x);
  x.rename_errno = EXDEV;
  x.verbose = true;
  write_file ("a", "data", 0640);
  set_time ("a", 777);
  CAP_OUT ();
  bool into, rs = true;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK_STR (slurp ("b"), "data");
  CHECK (exists ("a"));                 /* caller (mv) removes the source */
  CHECK (!same_ino ("a", "b"));
  CHECK_INT (file_mode ("b") & 07777, 0640);
  CHECK_INT (lst ("b").st_mtime, 777);
  CHECK_STR (OUT_TEXT (), "copied 'a' -> 'b'\n");
}

/* A real cross-device source: /dev/shm is a different file system than the
   test's tmpfs /tmp.  Returns the malloc'd path of a fresh dir there. */
static char *
shm_dir (void)
{
  static char p[256];
  snprintf (p, sizeof p, "/dev/shm/copy-core-%d", (int) getpid ());
  struct stat a, b;
  if (mkdir (p, 0700) != 0 || stat (p, &a) != 0 || stat (".", &b) != 0
      || a.st_dev == b.st_dev)
    SKIP ("no second writable file system (/dev/shm) for a cross-device move");
  return p;
}

static void
shm_cleanup (char const *p)
{
  char cmd[512];
  snprintf (cmd, sizeof cmd, "chmod -R u+rwx %s; rm -rf %s", p, p);
  if (system (cmd) != 0) { /* best effort */ }
}

TEST (core_mv_real_exdev_removes_existing_dst)
{
  struct cp_options x; mv_opts (&x);
  char *d = shm_dir ();
  char src[300];
  snprintf (src, sizeof src, "%s/a", d);
  write_file (src, "data", 0644);
  write_file ("b", "old", 0644);
  CHECK (link ("b", "b2") == 0);
  bool into, rs = true;
  bool ok = copy (src, "b", AT_FDCWD, "b", 0, &x, &into, &rs);
  shm_cleanup (d);
  CHECK (ok);
  CHECK (!rs);                            /* not a rename */
  CHECK_STR (slurp ("b"), "data");
  CHECK_STR (slurp ("b2"), "old");
  CHECK (!same_ino ("b", "b2"));
}

TEST (core_mv_real_exdev_new_dst)
{
  struct cp_options x; mv_opts (&x);
  x.verbose = true;
  char *d = shm_dir ();
  char src[300];
  snprintf (src, sizeof src, "%s/a", d);
  write_file (src, "data", 0604);
  CAP_OUT ();
  bool into, rs = true;
  bool ok = copy (src, "b", AT_FDCWD, "b", 0, &x, &into, &rs);
  char const *out = OUT_TEXT ();
  char want[400];
  snprintf (want, sizeof want, "copied '%s' -> 'b'\n", src);
  shm_cleanup (d);
  CHECK (ok);
  CHECK (!rs);
  CHECK_STR (slurp ("b"), "data");
  CHECK_INT (file_mode ("b") & 07777, 0604);
  CHECK_STR (out, want);
}

TEST (core_mv_real_exdev_directory_replaces_empty_dir)
{
  struct cp_options x; mv_opts (&x);
  char *d = shm_dir ();
  char src[300], f[320];
  snprintf (src, sizeof src, "%s/s", d);
  snprintf (f, sizeof f, "%s/s/f", d);
  make_dir (src, 0750);
  write_file (f, "x", 0644);
  make_dir ("dst", 0700);
  bool into, rs = true;
  bool ok = copy (src, "dst", AT_FDCWD, "dst", 0, &x, &into, &rs);
  shm_cleanup (d);
  CHECK (ok);
  CHECK_STR (slurp ("dst/f"), "x");
  CHECK_INT (file_mode ("dst") & 07777, 0750);
}

TEST (core_mv_real_exdev_unlink_dst_fails)
{
  struct cp_options x; mv_opts (&x);
  if (geteuid () == 0)
    SKIP ("root ignores directory permissions");
  char *d = shm_dir ();
  char src[300];
  snprintf (src, sizeof src, "%s/a", d);
  write_file (src, "data", 0644);
  make_dir ("ro", 0755);
  write_file ("ro/b", "old", 0644);
  CHECK (chmod ("ro", 0555) == 0);
  CAP_ERR ();
  bool into, rs;
  bool ok = copy (src, "ro/b", AT_FDCWD, "ro/b", 0, &x, &into, &rs);
  char const *err = ERR_TEXT ();
  char want[400];
  snprintf (want, sizeof want, "cp: inter-device move failed: '%s' to 'ro/b'; unable to remove target: Permission denied\n", src);
  shm_cleanup (d);
  CHECK (!ok);
  CHECK_STR (slurp ("ro/b"), "old");
  CHECK_STR (err, want);
}

TEST (core_mv_exdev_directory)
{
  struct cp_options x; mv_opts (&x);
  x.rename_errno = EXDEV;
  x.verbose = true;
  make_dir ("s", 0750);
  write_file ("s/f", "x", 0644);
  CAP_OUT ();
  bool into, rs;
  CHECK (copy ("s", "d", AT_FDCWD, "d", 0, &x, &into, &rs));
  CHECK_STR (slurp ("d/f"), "x");
  CHECK_INT (file_mode ("d") & 07777, 0750);
  CHECK (exists ("s/f"));
  CHECK_STR (OUT_TEXT (), "created directory 'd'\ncopied 's/f' -> 'd/f'\n");
}

TEST (core_mv_exdev_no_copy)
{
  struct cp_options x; mv_opts (&x);
  x.rename_errno = EXDEV;
  x.no_copy = true;
  write_file ("a", "data", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (!exists ("b"));
  CHECK_STR (ERR_TEXT (), "cp: cannot move 'a' to 'b': Invalid cross-device link\n");
}

TEST (core_mv_exdev_hardlinks_followed)
{
  /* Cross-device mv of two links of one file: the second becomes a hard
     link of the first copy (move_mode lookup, nlink 1 case included). */
  struct cp_options x; mv_opts (&x);
  x.rename_errno = EXDEV;
  write_file ("a", "data", 0644);
  CHECK (link ("a", "b") == 0);
  make_dir ("d", 0755);
  bool into, rs;
  CHECK (copy ("a", "d/a", AT_FDCWD, "d/a", 0, &x, &into, &rs));
  CHECK (unlink ("a") == 0);            /* as mv would */
  CHECK_INT (lst ("b").st_nlink, 1);
  CHECK (copy ("b", "d/b", AT_FDCWD, "d/b", 0, &x, &into, &rs));
  CHECK (same_ino ("d/a", "d/b"));
}

TEST (core_mv_exchange)
{
  struct cp_options x; mv_opts (&x);
  x.exchange = true;
  x.verbose = true;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  CAP_OUT ();
  CAP_ERR ();
  bool into, rs = false;
  bool ok = copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs);
  if (!ok && strstr (ERR_TEXT (), "Invalid argument"))
    SKIP ("RENAME_EXCHANGE unsupported on this filesystem");
  CHECK (ok);
  CHECK (rs);
  CHECK_STR (slurp ("a"), "B");
  CHECK_STR (slurp ("b"), "A");
  CHECK_STR (OUT_TEXT (), "exchanged 'a' <-> 'b'\n");
}

TEST (core_mv_exchange_file_with_dir)
{
  /* --exchange allows non-dir <-> dir. */
  struct cp_options x; mv_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  make_dir ("b", 0755);
  bool into, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (S_ISDIR (file_mode ("a")));
  CHECK_STR (slurp ("b"), "A");
}

TEST_XFAIL (core_mv_exchange_missing_dst, "copy_internal with move_mode+exchange and a missing destination never attempts the exchange rename (rename_errno stays -1) and reports error(0, -1, ...): \"cannot exchange 'a' and 'b': Unknown error -1\" instead of ENOENT")
{
  struct cp_options x; mv_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  CAP_ERR ();
  bool into, rs = true;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (exists ("a"));
  CHECK_STR (ERR_TEXT (), "cp: cannot exchange 'a' and 'b': No such file or directory\n");
}

TEST (core_mv_dir_onto_file)
{
  struct cp_options x; mv_opts (&x);
  make_dir ("a", 0755);
  write_file ("b", "B", 0644);
  CAP_ERR ();
  bool into, rs;
  CHECK (!copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK_STR (ERR_TEXT (), "cp: cannot overwrite non-directory 'b' with directory 'a'\n");
}

TEST (core_mv_will_not_overwrite_just_moved)
{
  /* mv a/f b/f c: the second would clobber the first. */
  struct cp_options x; mv_opts (&x);
  make_dir ("a", 0755);
  make_dir ("b", 0755);
  make_dir ("c", 0755);
  write_file ("a/f", "A", 0644);
  write_file ("b/f", "B", 0644);
  bool into, rs;
  CHECK (copy ("a/f", "c/f", AT_FDCWD, "c/f", 0, &x, &into, &rs));
  CAP_ERR ();
  CHECK (!copy ("b/f", "c/f", AT_FDCWD, "c/f", 0, &x, &into, &rs));
  CHECK_STR (slurp ("c/f"), "A");
  CHECK_STR (slurp ("b/f"), "B");
  CHECK_STR (ERR_TEXT (), "cp: will not overwrite just-created 'c/f' with 'b/f'\n");
}

TEST (core_mv_source_dir_twice_sets_rename_succeeded)
{
  /* Directory reached again as a "specified more than once" source in move
     mode: pretend success so the source is kept. */
  struct cp_options x; mv_opts (&x);
  x.rename_errno = EXDEV;
  make_dir ("s", 0755);
  make_dir ("d", 0755);
  bool into, rs = false;
  CHECK (copy ("s", "d/s", AT_FDCWD, "d/s", 0, &x, &into, &rs));
  rs = false;
  CAP_ERR ();
  CHECK (copy ("s", "d/s", AT_FDCWD, "d/s", 0, &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (ERR_TEXT (), "cp: warning: source directory 's' specified more than once\n");
}
