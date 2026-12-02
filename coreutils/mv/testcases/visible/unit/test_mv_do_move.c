/* mv.c: do_move, called directly with the options cp_option_init builds:
   a rename, a declined or skipped move, a directory into itself, a
   cross-device copy followed by the removal of the source (rm), and the
   failures of each step.  The second file system is /dev/shm (a separate
   tmpfs in Docker); those tests SKIP without one.  */
#define main mv_main
#include "mv.c"
#undef main
#include "unit.h"
#include "test_mv_util.h"

SIGNATURE (do_move, bool, char const *, char const *, int, char const *,
           const struct cp_options *);
SIGNATURE (cp_option_init, void, struct cp_options *);
SIGNATURE (rm_option_init, void, struct rm_options *);

/* Options as main builds them for one operand pair (no flags).  */
static struct cp_options
opts (void)
{
  struct cp_options x;
  cp_option_init (&x);
  x.backup_type = no_backups;
  x.last_file = true;
  hash_init ();
  return x;
}

/* Run do_move in a child with output captured; returns 1 for true, 0 for
   false, or the exit status if it exits (plus 100, so they differ).  */
static int
dm (char const *src, char const *dst, int dirfd, char const *rel,
    struct cp_options const *x)
{
  int rc;
  RUN_CAPTURED (rc, (do_move (src, dst, dirfd, rel, x) ? 1 : 0));
  return rc;
}

/* ---------- rename ---------- */

TEST (do_move_renames_file_keeping_inode)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0640);
  set_times ("a", 100, 200);
  ino_t i = ino ("a");
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "");
  CHECK (!exists ("a"));
  CHECK_FILE ("b", "A");
  CHECK_INT (ino ("b"), i);
  CHECK_INT (PERM ("b"), 0640);
  CHECK_INT (lst ("b").st_mtime, 200);
}

TEST (do_move_renames_directory_and_symlink)
{
  struct cp_options x = opts ();
  make_dir ("d", 0750);
  write_file ("d/f", "F", 0644);
  CHECK (symlink ("nowhere", "l") == 0);
  ino_t i = ino ("d");
  CHECK_INT (dm ("d", "e", AT_FDCWD, "e", &x), 1);
  CHECK_INT (dm ("l", "m", AT_FDCWD, "m", &x), 1);
  CHECK_STR (mv_err, "");
  CHECK (!exists ("d") && !exists ("l"));
  CHECK_INT (ino ("e"), i);
  CHECK_FILE ("e/f", "F");
  /* the symlink itself moves; its dangling target is not followed */
  CHECK_STR (link_target ("m"), "nowhere");
}

TEST (do_move_verbose_rename)
{
  struct cp_options x = opts ();
  x.verbose = true;
  write_file ("a", "A", 0644);
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 1);
  CHECK_STR (mv_out, "renamed 'a' -> 'b'\n");
  CHECK_STR (mv_err, "");
  /* names are quoted for the shell when needed */
  write_file ("it's", "Q", 0644);
  CHECK_INT (dm ("it's", "x y", AT_FDCWD, "x y", &x), 1);
  CHECK_STR (mv_out, "renamed \"it's\" -> 'x y'\n");
}

TEST (do_move_uses_dirfd_and_relname_dest_only_for_messages)
{
  struct cp_options x = opts ();
  x.verbose = true;
  make_dir ("d", 0755);
  write_file ("a", "A", 0644);
  int fd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (fd >= 0);
  /* the file goes to DIRFD/RELNAME; DEST is only what is reported */
  CHECK_INT (dm ("a", "shown/name", fd, "real", &x), 1);
  CHECK_STR (mv_out, "renamed 'a' -> 'shown/name'\n");
  CHECK_FILE ("d/real", "A");
  CHECK (!exists ("a") && !exists ("shown"));
  close (fd);
}

TEST (do_move_onto_existing_file_replaces_it)
{
  struct cp_options x = opts ();
  write_file ("a", "new", 0600);
  write_file ("b", "old", 0644);
  CHECK (link ("b", "b2") == 0);
  ino_t i = ino ("a");
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 1);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "new");
  CHECK_INT (ino ("b"), i);
  CHECK_FILE ("b2", "old");             /* the old inode lives on */
  CHECK (!exists ("a"));
}

TEST (do_move_with_simple_backup)
{
  struct cp_options x = opts ();
  x.backup_type = simple_backups;
  x.verbose = true;
  set_simple_backup_suffix (NULL);
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 1);
  CHECK_STR (mv_out, "renamed 'a' -> 'b' (backup: 'b~')\n");
  CHECK_FILE ("b", "new");
  CHECK_FILE ("b~", "old");
}

TEST (do_move_exchange)
{
  struct cp_options x = opts ();
  x.exchange = true;
  x.verbose = true;
  write_file ("a", "A", 0644);
  make_dir ("b", 0700);
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 1);
  CHECK_STR (mv_out, "exchanged 'a' <-> 'b'\n");
  CHECK (IS_DIR ("a"));
  CHECK_FILE ("b", "A");
}

TEST (do_move_rename_already_done_by_caller)
{
  /* main renames a 2-operand pair itself and passes rename_errno 0: copy
     then only reports, and nothing is removed */
  struct cp_options x = opts ();
  x.verbose = true;
  write_file ("b", "B", 0644);
  x.rename_errno = 0;
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 1);
  CHECK_STR (mv_out, "renamed 'a' -> 'b'\n");
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "B");
  CHECK (!exists ("a"));
}

/* ---------- failures before or instead of a move ---------- */

TEST (do_move_missing_source)
{
  struct cp_options x = opts ();
  CHECK_INT (dm ("nosuch", "b", AT_FDCWD, "b", &x), 0);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: cannot stat 'nosuch': No such file or directory\n");
  CHECK (!exists ("b"));
}

TEST (do_move_directory_into_itself)
{
  struct cp_options x = opts ();
  x.verbose = true;
  make_dir ("d", 0755);
  write_file ("d/f", "F", 0644);
  ino_t i = ino ("d");
  CHECK_INT (dm ("d", "d/d", AT_FDCWD, "d/d", &x), 0);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: cannot move 'd' to a subdirectory of itself, 'd/d'\n");
  /* nothing was copied or removed */
  CHECK_INT (ino ("d"), i);
  CHECK_INT (count_entries ("d"), 1);
  CHECK_FILE ("d/f", "F");
  /* deeper, and onto itself through "." */
  make_dir ("d/s", 0755);
  CHECK_INT (dm ("d", "d/s/t", AT_FDCWD, "d/s/t", &x), 0);
  CHECK_STR (mv_err, "mv: cannot move 'd' to a subdirectory of itself, 'd/s/t'\n");
  CHECK (!exists ("d/s/t"));
}

TEST (do_move_directory_onto_file_and_back)
{
  struct cp_options x = opts ();
  make_dir ("d", 0755);
  write_file ("f", "F", 0644);
  CHECK_INT (dm ("d", "f", AT_FDCWD, "f", &x), 0);
  CHECK_STR (mv_err, "mv: cannot overwrite non-directory 'f' with directory 'd'\n");
  CHECK_INT (dm ("f", "d", AT_FDCWD, "d", &x), 0);
  CHECK_STR (mv_err, "mv: cannot overwrite directory 'd' with non-directory 'f'\n");
  CHECK (IS_DIR ("d"));
  CHECK_FILE ("f", "F");
}

TEST (do_move_onto_nonempty_directory)
{
  struct cp_options x = opts ();
  make_dir ("a", 0755);
  make_dir ("b", 0755);
  write_file ("b/x", "X", 0644);
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 0);
  CHECK_STR (mv_err, "mv: cannot overwrite 'b': Directory not empty\n");
  CHECK (IS_DIR ("a"));
  CHECK_FILE ("b/x", "X");
  /* an empty destination directory is replaced */
  make_dir ("c", 0755);
  ino_t i = ino ("a");
  CHECK_INT (dm ("a", "c", AT_FDCWD, "c", &x), 1);
  CHECK_INT (ino ("c"), i);
}

TEST (do_move_same_file)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  CHECK (link ("a", "h") == 0);
  /* hard links to one file: rename(2) does nothing, mv says so */
  CHECK_INT (dm ("a", "h", AT_FDCWD, "h", &x), 0);
  CHECK_STR (mv_err, "mv: 'a' and 'h' are the same file\n");
  CHECK (exists ("a") && exists ("h"));
  CHECK_INT (dm ("a", "./a", AT_FDCWD, "./a", &x), 0);
  CHECK_STR (mv_err, "mv: 'a' and './a' are the same file\n");
  CHECK_FILE ("a", "A");
}

TEST (do_move_rename_permission_denied)
{
  if (geteuid () == 0)
    SKIP ("root ignores directory permissions");
  struct cp_options x = opts ();
  make_dir ("ro", 0755);
  write_file ("ro/a", "A", 0644);
  CHECK (chmod ("ro", 0555) == 0);
  CHECK_INT (dm ("ro/a", "b", AT_FDCWD, "b", &x), 0);
  CHECK_STR (mv_err, "mv: cannot move 'ro/a' to 'b': Permission denied\n");
  CHECK (exists ("ro/a") && !exists ("b"));
}

/* ---------- declined and skipped moves (rename_succeeded pretended) ---------- */

TEST (do_move_interactive_declined_fails_keeping_both)
{
  struct cp_options x = opts ();
  x.interactive = I_ASK_USER;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  set_stdin ("n\n");
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 0);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: overwrite 'b'? ");
  /* the source is not removed even though copy "succeeded" in skipping */
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
}

TEST (do_move_interactive_accepted)
{
  struct cp_options x = opts ();
  x.interactive = I_ASK_USER;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  set_stdin ("yes\n");
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 1);
  CHECK_STR (mv_err, "mv: overwrite 'b'? ");
  CHECK (!exists ("a"));
  CHECK_FILE ("b", "A");
}

TEST (do_move_update_none_skips_successfully)
{
  struct cp_options x = opts ();
  x.update = UPDATE_NONE;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "");
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
}

TEST (do_move_update_none_fail_reports)
{
  struct cp_options x = opts ();
  x.update = UPDATE_NONE_FAIL;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 0);
  CHECK_STR (mv_err, "mv: not replacing 'b'\n");
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
}

TEST (do_move_update_older)
{
  struct cp_options x = opts ();
  x.update = UPDATE_OLDER;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  set_times ("a", 1000, 1000);
  set_times ("b", 2000, 2000);
  /* destination newer: skipped, success, source kept */
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 1);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
  /* same age: still skipped */
  set_times ("a", 2000, 2000);
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 1);
  CHECK_FILE ("a", "A");
  /* destination older: moved */
  set_times ("a", 3000, 3000);
  CHECK_INT (dm ("a", "b", AT_FDCWD, "b", &x), 1);
  CHECK (!exists ("a"));
  CHECK_FILE ("b", "A");
}

/* ---------- cross-device: copy, then rm the source ---------- */

TEST (do_move_cross_device_file)
{
  struct cp_options x = opts ();
  shm_dir ();
  write_file (shm ("s"), "data", 0604);
  set_times (shm ("s"), 111, 222);
  int rc = dm (shm ("s"), "d", AT_FDCWD, "d", &x);
  bool gone = !exists (shm ("s"));
  shm_cleanup ();
  CHECK_INT (rc, 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "");
  CHECK (gone);
  /* times before reading the file (reading updates the atime) */
  CHECK_INT (lst ("d").st_mtime, 222);
  CHECK_INT (lst ("d").st_atime, 111);
  CHECK_INT (PERM ("d"), 0604);
  CHECK_FILE ("d", "data");
}

TEST (do_move_cross_device_verbose_reports_copy_and_removal)
{
  struct cp_options x = opts ();
  x.verbose = true;
  shm_dir ();
  write_file (shm ("s"), "data", 0644);
  int rc = dm (shm ("s"), "d", AT_FDCWD, "d", &x);
  char want[1200];
  snprintf (want, sizeof want, "copied '%s' -> 'd'\nremoved '%s'\n",
            shm ("s"), shm ("s"));
  shm_cleanup ();
  CHECK_INT (rc, 1);
  CHECK_STR (mv_out, want);
  CHECK_STR (mv_err, "");
}

TEST (do_move_cross_device_directory_tree)
{
  struct cp_options x = opts ();
  x.verbose = true;
  shm_dir ();
  make_dir (shm ("t"), 0750);
  make_dir (shm ("t/sub"), 0700);
  write_file (shm ("t/sub/f"), "F", 0640);
  CHECK (symlink ("sub/f", shm ("t/l")) == 0);
  int rc = dm (shm ("t"), "dd", AT_FDCWD, "dd", &x);
  bool gone = !exists (shm ("t"));
  char want[3000];
  snprintf (want, sizeof want,
            "created directory 'dd'\n"
            "created directory 'dd/sub'\n"
            "copied '%s/t/sub/f' -> 'dd/sub/f'\n"
            "copied '%s/t/l' -> 'dd/l'\n",
            shm_path, shm_path);
  char const *out = mv_out;
  shm_cleanup ();
  CHECK_INT (rc, 1);
  CHECK_STR (mv_err, "");
  CHECK (gone);
  /* directory creation and copies first, then rm's removals */
  if (strncmp (out, want, strlen (want)) != 0)
    UNIT_FAIL ("stdout \"%s\" does not start with \"%s\"", out, want);
  CHECK_CONTAINS (out, "removed directory '");
  CHECK_INT (PERM ("dd"), 0750);
  CHECK_INT (PERM ("dd/sub"), 0700);
  CHECK_FILE ("dd/sub/f", "F");
  CHECK_STR (link_target ("dd/l"), "sub/f");
}

TEST (do_move_cross_device_replaces_existing_destination)
{
  struct cp_options x = opts ();
  shm_dir ();
  write_file (shm ("s"), "new", 0644);
  write_file ("d", "old", 0644);
  CHECK (link ("d", "d2") == 0);
  int rc = dm (shm ("s"), "d", AT_FDCWD, "d", &x);
  shm_cleanup ();
  CHECK_INT (rc, 1);
  CHECK_FILE ("d", "new");
  CHECK_FILE ("d2", "old");
  CHECK (ino ("d") != ino ("d2"));
}

TEST (do_move_cross_device_remove_failure)
{
  if (geteuid () == 0)
    SKIP ("root ignores directory permissions");
  struct cp_options x = opts ();
  shm_dir ();
  make_dir (shm ("e"), 0755);
  make_dir (shm ("e/sub"), 0755);
  write_file (shm ("e/sub/f"), "z", 0644);
  CHECK (chmod (shm ("e/sub"), 0555) == 0);
  int rc = dm (shm ("e"), "ee", AT_FDCWD, "ee", &x);
  char want[1200];
  snprintf (want, sizeof want, "mv: cannot remove '%s': Permission denied\n",
            shm ("e/sub/f"));
  bool left = exists (shm ("e/sub/f"));
  shm_cleanup ();
  /* the copy is complete, the source could not be removed: failure */
  CHECK_INT (rc, 0);
  CHECK_STR (mv_err, want);
  CHECK_FILE ("ee/sub/f", "z");
  CHECK_INT (PERM ("ee/sub"), 0555);
  CHECK (left);
}

TEST (do_move_cross_device_copy_failure_keeps_source)
{
  if (geteuid () == 0)
    SKIP ("root reads anything");
  struct cp_options x = opts ();
  shm_dir ();
  write_file (shm ("s"), "secret", 0200);
  int rc = dm (shm ("s"), "d", AT_FDCWD, "d", &x);
  char want[1200];
  snprintf (want, sizeof want,
            "mv: cannot open '%s' for reading: Permission denied\n", shm ("s"));
  bool left = exists (shm ("s"));
  shm_cleanup ();
  CHECK_INT (rc, 0);
  CHECK_STR (mv_err, want);
  CHECK (left);
  CHECK (!exists ("d"));
}

TEST (do_move_cross_device_no_copy)
{
  struct cp_options x = opts ();
  x.no_copy = true;
  shm_dir ();
  write_file (shm ("s"), "S", 0644);
  int rc = dm (shm ("s"), "d", AT_FDCWD, "d", &x);
  char want[1200];
  snprintf (want, sizeof want,
            "mv: cannot move '%s' to 'd': Invalid cross-device link\n", shm ("s"));
  bool left = exists (shm ("s"));
  shm_cleanup ();
  CHECK_INT (rc, 0);
  CHECK_STR (mv_err, want);
  CHECK (left);
  CHECK (!exists ("d"));
}

TEST (do_move_cross_device_exchange_fails)
{
  struct cp_options x = opts ();
  x.exchange = true;
  shm_dir ();
  write_file (shm ("s"), "S", 0644);
  write_file ("d", "D", 0644);
  int rc = dm (shm ("s"), "d", AT_FDCWD, "d", &x);
  char want[1200];
  snprintf (want, sizeof want,
            "mv: cannot exchange '%s' and 'd': Invalid cross-device link\n",
            shm ("s"));
  shm_cleanup ();
  CHECK_INT (rc, 0);
  CHECK_STR (mv_err, want);
  CHECK_FILE ("d", "D");
}
