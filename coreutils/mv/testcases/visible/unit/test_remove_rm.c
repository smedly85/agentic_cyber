/* remove.c: rm, end to end, first as mv uses it (rm_option_init's options:
   recursive, -d, no prompts, '/' protected; mv's -v copied into verbose) to
   delete a source tree after a cross-device copy, then rm's other modes.
   Entries the tree cannot lose, unreadable and unsearchable directories,
   status aggregation over several arguments, descriptor exhaustion, and the
   --one-file-system and --preserve-root=all checks on real mount points.  */
#include "remove.c"
#include "unit.h"
#include "test_remove_util.h"

SIGNATURE (rm, enum RM_status, char *const *, struct rm_options const *);

static enum RM_status
rm1 (char const *name, struct rm_options const *x)
{
  char *files[] = { (char *) name, NULL };
  return rm (files, x);
}

static struct rm_options
mv_opts (bool verbose)
{
  struct rm_options x;
  mv_rm_options (&x);
  x.verbose = verbose;
  return x;
}

/* A source tree with every kind of entry mv can leave behind.  */
static void
make_tree (void)
{
  make_dir ("src", 0755);
  write_file ("src/f", "data", 0644);
  write_file ("src/empty", "", 0644);
  write_file ("src/ro", "x", 0444);
  write_file ("src/none", "x", 0000);
  make_fifo ("src/p");
  make_socket ("src/s");
  make_symlink ("f", "src/l");
  make_symlink ("nowhere", "src/dl");
  make_dir ("src/sub", 0755);
  make_dir ("src/sub/deeper", 0755);
  write_file ("src/sub/deeper/g", "g", 0600);
  make_dir ("src/emptydir", 0755);
  make_dir ("src/rodir", 0755);
  write_file ("src/rodir/h", "", 0644);
  make_dir ("src/.hidden", 0755);
  if (link ("src/f", "src/hard") != 0)
    UNIT_FAIL ("link");
  CHECK_INT (chmod ("src/rodir", 0555), 0);
  CHECK_INT (chmod ("src", 0755), 0);
}

TEST (rm_no_files_is_ok)
{
  char *files[] = { NULL };
  struct rm_options x = mv_opts (true);
  begin_capture ();
  CHECK_INT (rm (files, &x), RM_OK);
  CHECK_STR (out (), "");
  CHECK_STR (err (), "");
}

TEST (rm_mv_removes_whole_tree)
{
  skip_if_root ();
  make_tree ();
  struct rm_options x = mv_opts (false);
  begin_capture ();
  CHECK_INT (rm1 ("src", &x), RM_ERROR);
  /* src/rodir is write-protected: its entry cannot go, so it and src stay;
     every other entry is removed without a question.  */
  CHECK_STR (err (), "mv: cannot remove 'src/rodir/h': Permission denied\n");
  CHECK_STR (out (), "");
  char const *gone[] = { "src/f", "src/empty", "src/ro", "src/none", "src/p",
                         "src/s", "src/l", "src/dl", "src/sub", "src/emptydir",
                         "src/.hidden", "src/hard" };
  for (size_t i = 0; i < countof (gone); i++)
    if (exists (gone[i]))
      UNIT_FAIL ("%s still exists", gone[i]);
  CHECK (exists ("src/rodir/h"));
}

TEST (rm_mv_removes_write_protected_entries)
{
  make_dir ("src", 0755);
  write_file ("src/ro", "", 0444);
  make_dir ("src/rodir", 0555);
  make_dir ("src/none", 0000);
  struct rm_options x = mv_opts (false);
  begin_capture ();
  CHECK_INT (rm1 ("src", &x), RM_OK);
  CHECK (!exists ("src"));
  CHECK_STR (err (), "");
}

TEST (rm_mv_verbose_chain)
{
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  write_file ("a/b/c", "", 0644);
  struct rm_options x = mv_opts (true);
  begin_capture ();
  CHECK_INT (rm1 ("a", &x), RM_OK);
  CHECK_STR (out (), "removed 'a/b/c'\nremoved directory 'a/b'\nremoved directory 'a'\n");
  CHECK_STR (err (), "");
}

TEST (rm_mv_verbose_tree)
{
  make_dir ("d", 0755);
  write_file ("d/f", "", 0644);
  make_symlink ("f", "d/l");
  make_dir ("d/e", 0755);
  write_file ("d/q x", "", 0644);
  struct rm_options x = mv_opts (true);
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_OK);
  char *o = out ();
  CHECK_STR (sorted_lines (o), "removed 'd/f'\nremoved 'd/l'\nremoved 'd/q x'\n"
                               "removed directory 'd'\nremoved directory 'd/e'\n");
  /* Post-order: the directory itself comes last.  */
  CHECK (strlen (o) > 22);
  CHECK_STR (o + strlen (o) - 22, "removed directory 'd'\n");
}

TEST (rm_mv_single_file_and_symlink)
{
  write_file ("f", "", 0644);
  make_dir ("t", 0755);
  write_file ("t/x", "", 0644);
  make_symlink ("t", "l");
  struct rm_options x = mv_opts (true);
  begin_capture ();
  CHECK_INT (rm1 ("f", &x), RM_OK);
  /* A symlink operand is removed itself; its target is not followed.  */
  CHECK_INT (rm1 ("l", &x), RM_OK);
  CHECK_STR (out (), "removed 'f'\nremoved 'l'\n");
  CHECK (!exists ("f") && !exists ("l") && exists ("t/x"));
}

TEST (rm_mv_does_not_follow_symlinks_or_hard_links_out)
{
  make_dir ("keep", 0755);
  write_file ("keep/k", "k", 0644);
  write_file ("other", "o", 0644);
  make_dir ("d", 0755);
  make_symlink ("../keep", "d/l");
  make_symlink ("../keep/k", "d/lk");
  if (link ("other", "d/h") != 0)
    UNIT_FAIL ("link");
  struct rm_options x = mv_opts (false);
  CHECK_INT (rm1 ("d", &x), RM_OK);
  CHECK (!exists ("d"));
  CHECK_STR (read_file ("keep/k"), "k");
  CHECK_STR (read_file ("other"), "o");
  struct stat st;
  CHECK_INT (lstat ("other", &st), 0);
  CHECK_INT (st.st_nlink, 1);
}

TEST (rm_mv_trailing_slash_and_dot_components)
{
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  make_dir ("e", 0755);
  make_dir ("e/s", 0755);
  struct rm_options x = mv_opts (true);
  begin_capture ();
  CHECK_INT (rm1 ("d/", &x), RM_OK);
  CHECK_INT (rm1 ("./e/s", &x), RM_OK);
  CHECK_STR (out (), "removed 'd/x'\nremoved directory 'd/'\nremoved directory './e/s'\n");
  CHECK (!exists ("d") && exists ("e"));
}

TEST (rm_mv_keeps_working_directory)
{
  /* mv sets require_restore_cwd: rm must leave the working directory as it
     was (FTS_CWDFD never changes it), so later relative operands work.  */
  make_dir ("d", 0755);
  make_dir ("d/s", 0755);
  write_file ("d/s/f", "", 0644);
  char before[4096], after[4096];
  CHECK (getcwd (before, sizeof before));
  int fd_before = first_free_fd ();
  struct rm_options x = mv_opts (false);
  CHECK_INT (rm1 ("d", &x), RM_OK);
  CHECK (getcwd (after, sizeof after));
  CHECK_STR (after, before);
  CHECK_INT (first_free_fd (), fd_before);   /* no descriptor leaked */
}

TEST (rm_mv_deep_tree_beyond_path_max)
{
  /* 40 levels of 200-byte names: 8000+ bytes, deeper than PATH_MAX.  */
  char name[201];
  memset (name, 'n', 200);
  name[200] = '\0';
  make_dir ("deep", 0755);
  int dfd = open ("deep", O_RDONLY | O_DIRECTORY);
  for (int i = 0; i < 40; i++)
    {
      if (mkdirat (dfd, name, 0755) != 0)
        UNIT_FAIL ("mkdirat level %d: %s", i, strerror (errno));
      int nfd = openat (dfd, name, O_RDONLY | O_DIRECTORY);
      close (dfd);
      dfd = nfd;
    }
  int f = openat (dfd, "leaf", O_WRONLY | O_CREAT, 0644);
  close (f);
  close (dfd);
  struct rm_options x = mv_opts (false);
  begin_capture ();
  CHECK_INT (rm1 ("deep", &x), RM_OK);
  CHECK_STR (err (), "");
  CHECK (!exists ("deep"));
}

TEST (rm_mv_wide_directory)
{
  make_dir ("w", 0755);
  char p[64];
  for (int i = 0; i < 3000; i++)
    {
      snprintf (p, sizeof p, "w/f%04d", i);
      write_file (p, "", 0644);
    }
  struct rm_options x = mv_opts (false);
  CHECK_INT (rm1 ("w", &x), RM_OK);
  CHECK (!exists ("w"));
}

TEST (rm_mv_missing_operand)
{
  write_file ("f", "", 0644);
  struct rm_options x = mv_opts (false);
  begin_capture ();
  CHECK_INT (rm1 ("missing", &x), RM_ERROR);
  CHECK_INT (rm1 ("f/", &x), RM_ERROR);
  CHECK_INT (rm1 ("f/x", &x), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'missing': No such file or directory\n"
                     "mv: cannot remove 'f/': Not a directory\n"
                     "mv: cannot remove 'f/x': Not a directory\n");
  CHECK (exists ("f"));
}

TEST (rm_ignore_missing_is_silent)
{
  write_file ("f", "", 0644);
  struct rm_options x = mv_opts (true);
  x.ignore_missing_files = true;
  begin_capture ();
  CHECK_INT (rm1 ("missing", &x), RM_OK);
  CHECK_INT (rm1 ("f/", &x), RM_OK);
  CHECK_INT (rm1 ("f/x", &x), RM_OK);
  CHECK_INT (rm1 ("no/such/dir", &x), RM_OK);
  CHECK_STR (err (), "");
  CHECK_STR (out (), "");
  CHECK (exists ("f"));
}

TEST (rm_mv_refuses_dot_and_dotdot)
{
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  struct rm_options x = mv_opts (false);
  begin_capture ();
  CHECK_INT (rm1 (".", &x), RM_ERROR);
  CHECK_INT (rm1 ("d/..", &x), RM_ERROR);
  CHECK_INT (rm1 ("d/.", &x), RM_ERROR);
  CHECK_STR (err (),
             "mv: refusing to remove '.' or '..' directory: skipping '.'\n"
             "mv: refusing to remove '.' or '..' directory: skipping 'd/..'\n"
             "mv: refusing to remove '.' or '..' directory: skipping 'd/.'\n");
  CHECK (exists ("d/x"));
}

TEST (rm_preserve_root_refuses)
{
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  struct rm_options x = mv_opts (false);
  struct stat st;
  CHECK_INT (lstat ("d", &st), 0);
  struct dev_ino di = { .st_ino = st.st_ino, .st_dev = st.st_dev };
  x.root_dev_ino = &di;
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_ERROR);
  CHECK_INT (rm1 ("./d/", &x), RM_ERROR);
  CHECK_STR (err (),
             "mv: it is dangerous to operate recursively on 'd' (same as '/')\n"
             "mv: use --no-preserve-root to override this failsafe\n"
             "mv: it is dangerous to operate recursively on './d/' (same as '/')\n"
             "mv: use --no-preserve-root to override this failsafe\n");
  CHECK (exists ("d/x"));
  x.root_dev_ino = NULL;
  CHECK_INT (rm1 ("d", &x), RM_OK);
  CHECK (!exists ("d"));
}

/* ---- unreadable and unsearchable directories ---- */

TEST (rm_unreadable_nonempty_dir)
{
  skip_if_root ();
  make_dir ("d", 0755);
  make_dir ("d/u", 0755);
  write_file ("d/u/x", "", 0644);
  write_file ("d/f", "", 0644);
  CHECK_INT (chmod ("d/u", 0300), 0);
  struct rm_options x = mv_opts (true);
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_ERROR);
  /* rmdir's ENOTEMPTY is replaced by the opendir error; d is then not
     attempted (its child failed).  */
  CHECK_STR (err (), "mv: cannot remove 'd/u': Permission denied\n");
  CHECK_STR (out (), "removed 'd/f'\n");
  CHECK (exists ("d/u"));
  CHECK (!exists ("d/f"));
}

TEST (rm_unreadable_empty_dirs_are_removed)
{
  skip_if_root ();
  make_dir ("d", 0755);
  make_dir ("d/u", 0300);
  make_dir ("d/z", 0000);
  struct rm_options x = mv_opts (true);
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_OK);
  CHECK_STR (sorted_lines (out ()), "removed directory 'd'\n"
                                    "removed directory 'd/u'\n"
                                    "removed directory 'd/z'\n");
  CHECK_STR (err (), "");
  CHECK (!exists ("d"));
}

TEST (rm_unreadable_operand)
{
  skip_if_root ();
  make_dir ("u", 0000);
  make_dir ("n", 0755);
  write_file ("n/x", "", 0644);
  CHECK_INT (chmod ("n", 0000), 0);
  struct rm_options x = mv_opts (false);
  begin_capture ();
  CHECK_INT (rm1 ("u", &x), RM_OK);
  CHECK_INT (rm1 ("n", &x), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'n': Permission denied\n");
  CHECK (!exists ("u"));
  CHECK_INT (chmod ("n", 0755), 0);
  CHECK (exists ("n/x"));
}

TEST (rm_unsearchable_dir)
{
  /* Readable but not searchable: the names can be listed but not removed.  */
  skip_if_root ();
  make_dir ("d", 0755);
  write_file ("d/f", "", 0644);
  CHECK_INT (chmod ("d", 0600), 0);
  struct rm_options x = mv_opts (false);
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'd/f': Permission denied\n");
  CHECK_INT (chmod ("d", 0755), 0);
  CHECK (exists ("d/f"));
}

TEST (rm_unsearchable_dir_with_subdir)
{
  skip_if_root ();
  make_dir ("d", 0755);
  make_dir ("d/s", 0755);
  CHECK_INT (chmod ("d", 0600), 0);
  struct rm_options x = mv_opts (false);
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_ERROR);
  /* d/s cannot even be lstat'ed (FTS_NS): removed as a non-directory.  */
  CHECK_STR (err (), "mv: cannot remove 'd/s': Permission denied\n");
  CHECK_INT (chmod ("d", 0755), 0);
  CHECK (exists ("d/s"));
}

TEST (rm_write_protected_parent_of_operand)
{
  skip_if_root ();
  make_dir ("p", 0755);
  make_dir ("p/d", 0755);
  write_file ("p/d/x", "", 0644);
  CHECK_INT (chmod ("p", 0555), 0);
  struct rm_options x = mv_opts (true);
  begin_capture ();
  CHECK_INT (rm1 ("p/d", &x), RM_ERROR);
  CHECK_STR (out (), "removed 'p/d/x'\n");
  CHECK_STR (err (), "mv: cannot remove 'p/d': Permission denied\n");
  CHECK (exists ("p/d"));
}

TEST (rm_operation_not_permitted)
{
  struct stat st;
  if (lstat ("/proc/self/comm", &st) != 0)
    SKIP ("no /proc");
  struct rm_options x = mv_opts (false);
  begin_capture ();
  CHECK_INT (rm1 ("/proc/self/comm", &x), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove '/proc/self/comm': Operation not permitted\n");
}

/* ---- several operands: status aggregation ---- */

TEST (rm_status_aggregation)
{
  write_file ("a", "", 0644);
  write_file ("b", "", 0644);
  make_dir ("d", 0755);
  struct rm_options x = plain_opts ();
  x.interactive = RMI_ALWAYS;
  char *files1[] = { (char *) "a", (char *) "b", NULL };
  set_stdin ("n\ny\n");
  begin_capture ();
  /* declined then ok: declined.  */
  CHECK_INT (rm (files1, &x), RM_USER_DECLINED);
  CHECK (exists ("a") && !exists ("b"));
  /* error then declined: error.  */
  write_file ("b", "", 0644);
  char *files2[] = { (char *) "missing", (char *) "a", NULL };
  set_stdin ("n\n");
  CHECK_INT (rm (files2, &x), RM_ERROR);
  /* declined then error: error; error does not stop the rest.  */
  char *files3[] = { (char *) "a", (char *) "d", (char *) "b", NULL };
  set_stdin ("n\ny\n");
  CHECK_INT (rm (files3, &x), RM_ERROR);
  CHECK (exists ("a") && exists ("d") && !exists ("b"));
  /* accepted everywhere: OK (RM_USER_ACCEPTED is never the result).  */
  write_file ("b", "", 0644);
  char *files4[] = { (char *) "a", (char *) "b", NULL };
  set_stdin ("y\ny\n");
  CHECK_INT (rm (files4, &x), RM_OK);
  CHECK (!exists ("a") && !exists ("b"));
}

TEST (rm_continues_after_error)
{
  write_file ("a", "", 0644);
  make_dir ("d", 0755);
  write_file ("z", "", 0644);
  struct rm_options x = plain_opts ();
  x.verbose = true;
  char *files[] = { (char *) "a", (char *) "d", (char *) "missing", (char *) "z", NULL };
  begin_capture ();
  CHECK_INT (rm (files, &x), RM_ERROR);
  CHECK_STR (out (), "removed 'a'\nremoved 'z'\n");
  CHECK_STR (err (), "mv: cannot remove 'd': Is a directory\n"
                     "mv: cannot remove 'missing': No such file or directory\n");
  CHECK (exists ("d"));
}

/* ---- non-recursive modes ---- */

TEST (rm_dir_option_without_recursion)
{
  make_dir ("e", 0755);
  make_dir ("n", 0755);
  write_file ("n/x", "", 0644);
  struct rm_options x = plain_opts ();
  x.remove_empty_directories = true;
  x.verbose = true;
  char *files[] = { (char *) "e", (char *) "n", NULL };
  begin_capture ();
  CHECK_INT (rm (files, &x), RM_ERROR);
  CHECK_STR (out (), "removed directory 'e'\n");
  CHECK_STR (err (), "mv: cannot remove 'n': Directory not empty\n");
  CHECK (exists ("n/x"));
}

TEST (rm_dir_option_inaccessible_empty_dir_interactive)
{
  skip_if_root ();
  make_dir ("u", 0300);
  struct rm_options x = plain_opts ();
  x.remove_empty_directories = true;
  x.interactive = RMI_ALWAYS;
  set_stdin ("y\n");
  begin_capture ();
  CHECK_INT (rm1 ("u", &x), RM_OK);
  CHECK_STR (err (), "mv: attempt removal of inaccessible directory 'u'? ");
  CHECK (!exists ("u"));
}

/* ---- interactive (rm -i / rm on a terminal) ---- */

TEST (rm_interactive_full_tree)
{
  make_dir ("d", 0755);
  write_file ("d/f", "1", 0644);
  struct rm_options x = plain_opts ();
  x.recursive = true;
  x.interactive = RMI_ALWAYS;
  x.verbose = true;
  set_stdin ("y\ny\ny\n");
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_OK);
  CHECK_STR (err (), "mv: descend into directory 'd'? "
                     "mv: remove regular file 'd/f'? "
                     "mv: remove directory 'd'? ");
  CHECK_STR (out (), "removed 'd/f'\nremoved directory 'd'\n");
  CHECK (!exists ("d"));
}

/* Declining (or failing) a directory marks its ancestors (remove.c:537), so
   they are not asked about.  Declining a non-directory does not: rm_fts
   returns at remove.c:570-571 without calling mark_ancestor_dirs, although
   the function's comment (remove.c:372-374) and prompt's (remove.c:203-205)
   say a declined entry marks them.  The parent is then asked about and its
   rmdir fails with ENOTEMPTY.  */
#define DECLINED_FILE_BUG "remove.c:570-571 return RM_USER_DECLINED for a non-directory without mark_ancestor_dirs (whose comment, remove.c:372-374, says declining marks the ancestors), so the parent is prompted for and fails with 'Directory not empty'"

static void
declined_file_tree (void)
{
  make_dir ("d", 0755);
  make_dir ("d/s", 0755);
  write_file ("d/s/f", "", 0644);
}

TEST (rm_interactive_declined_dir_keeps_parents)
{
  declined_file_tree ();
  struct rm_options x = plain_opts ();
  x.recursive = true;
  x.interactive = RMI_ALWAYS;
  set_stdin ("y\nn\ny\ny\n");
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_USER_DECLINED);
  CHECK_STR (err (), "mv: descend into directory 'd'? "
                     "mv: descend into directory 'd/s'? ");
  CHECK (exists ("d/s/f"));
  CHECK_INT (getchar (), 'y');   /* d is not asked about */
}

TEST_GNU_PIN (rm_interactive_declined_file_asks_for_parents, "rm_interactive_declined_file_keeps_parents")
{
  /* GNU 9.11 behaviour pinned (see DECLINED_FILE_BUG).  */
  declined_file_tree ();
  struct rm_options x = plain_opts ();
  x.recursive = true;
  x.interactive = RMI_ALWAYS;
  set_stdin ("y\ny\nn\ny\nx\n");
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_ERROR);
  CHECK_STR (err (), "mv: descend into directory 'd'? "
                     "mv: descend into directory 'd/s'? "
                     "mv: remove regular empty file 'd/s/f'? "
                     "mv: remove directory 'd/s'? "
                     "mv: cannot remove 'd/s': Directory not empty\n");
  CHECK (exists ("d/s/f"));
  CHECK_INT (getchar (), 'x');   /* the failure marked d: not asked about */
}

TEST_XFAIL (rm_interactive_declined_file_keeps_parents, DECLINED_FILE_BUG)
{
  declined_file_tree ();
  struct rm_options x = plain_opts ();
  x.recursive = true;
  x.interactive = RMI_ALWAYS;
  set_stdin ("y\ny\nn\nx\n");
  begin_capture ();
  enum RM_status s = rm1 ("d", &x);
  CHECK_STR (err (), "mv: descend into directory 'd'? "
                     "mv: descend into directory 'd/s'? "
                     "mv: remove regular empty file 'd/s/f'? ");
  CHECK_INT (s, RM_USER_DECLINED);
}

TEST_GNU_PIN (rm_terminal_write_protected_prompt, "rm_interactive_declined_file_keeps_parents")
{
  /* GNU 9.11 behaviour pinned: the kept file's directory is then tried
     (DECLINED_FILE_BUG) and fails without a question (it is writable).  */
  skip_if_root ();
  make_dir ("d", 0755);
  write_file ("d/ro", "", 0444);
  write_file ("d/rw", "", 0644);
  struct rm_options x = plain_opts ();
  x.recursive = true;
  x.interactive = RMI_SOMETIMES;
  x.stdin_tty = true;
  set_stdin ("n\n");
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_ERROR);
  CHECK_STR (err (), "mv: remove write-protected regular empty file 'd/ro'? "
                     "mv: cannot remove 'd': Directory not empty\n");
  CHECK (exists ("d/ro") && !exists ("d/rw"));
}

TEST (rm_terminal_write_protected_accepted)
{
  skip_if_root ();
  make_dir ("d", 0755);
  write_file ("d/ro", "", 0444);
  make_dir ("d/rodir", 0555);
  struct rm_options x = plain_opts ();
  x.recursive = true;
  x.interactive = RMI_SOMETIMES;
  x.stdin_tty = true;
  set_stdin ("y\ny\n");
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_OK);
  /* Two questions, in readdir order.  */
  char *e = err ();
  char const *a = "mv: remove write-protected directory 'd/rodir'? ";
  char const *b = "mv: remove write-protected regular empty file 'd/ro'? ";
  char ab[256], ba[256];
  snprintf (ab, sizeof ab, "%s%s", a, b);
  snprintf (ba, sizeof ba, "%s%s", b, a);
  if (!streq (e, ab) && !streq (e, ba))
    UNIT_FAIL ("unexpected prompts: %s", e);
  CHECK (!exists ("d"));
}

/* ---- --one-file-system and --preserve-root=all on real mount points ---- */

TEST (rm_one_file_system_skips_mount_points)
{
  /* /dev holds the mount points /dev/shm, /dev/pts and /dev/mqueue in a
     container.  Nothing in /dev can be removed by a normal user, and
     FTS_XDEV keeps rm out of the mounts.  */
  skip_if_root ();
  struct stat a, b;
  if (lstat ("/dev", &a) != 0 || lstat ("/dev/shm", &b) != 0
      || a.st_dev == b.st_dev)
    SKIP ("/dev/shm is not a separate mount here");
  /* A file of ours on the other file system: only FTS_XDEV protects it.  */
  char mine[64];
  snprintf (mine, sizeof mine, "/dev/shm/rm-unit-%d", (int) getpid ());
  write_file (mine, "", 0644);
  struct rm_options x = mv_opts (false);
  x.one_file_system = true;
  begin_capture ();
  enum RM_status s = rm1 ("/dev", &x);
  bool kept = exists (mine);
  unlink (mine);
  CHECK_INT (s, RM_ERROR);
  CHECK (kept);
  char *e = err ();
  CHECK (strstr (e, "mv: skipping '/dev/shm', since it's on a different device\n"));
  CHECK (strstr (e, "mv: cannot remove '/dev/null': Permission denied\n"));
  CHECK (!strstr (e, "/dev/shm/"));   /* never entered */
  CHECK (exists ("/dev/null") && exists ("/dev/shm"));
}

TEST (rm_preserve_all_root_mount_point)
{
  skip_if_root ();
  struct stat a, b;
  if (lstat ("/proc", &a) != 0 || lstat ("/", &b) != 0 || a.st_dev == b.st_dev)
    SKIP ("/proc is not a separate mount here");
  struct rm_options x = mv_opts (false);
  x.preserve_all_root = true;
  begin_capture ();
  CHECK_INT (rm1 ("/proc", &x), RM_ERROR);
  CHECK_STR (err (), "mv: skipping '/proc', since it's on a different device\n"
                     "mv: and --preserve-root=all is in effect\n");
}

TEST (rm_preserve_all_root_parent_unreachable)
{
  skip_if_root ();
  make_dir ("u", 0755);
  write_file ("u/x", "", 0644);
  CHECK_INT (chmod ("u", 0600), 0);
  struct rm_options x = mv_opts (false);
  x.preserve_all_root = true;
  begin_capture ();
  CHECK_INT (rm1 ("u", &x), RM_ERROR);
  CHECK_STR (err (), "mv: failed to stat 'u/..': skipping 'u'\n");
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  CHECK_INT (rm1 ("d", &x), RM_OK);   /* same device as its parent */
  CHECK (!exists ("d"));
}

/* ---- descriptor exhaustion: fts reports FTS_ERR ---- */

/* With exactly one descriptor free, fts opens d but cannot duplicate the
   descriptor to enter it, and returns d as FTS_ERR.  */
static enum RM_status
rm_d_then_e_with_one_free_fd (void)
{
  make_dir ("d", 0755);
  make_dir ("d/sub", 0755);   /* not a leaf: fts must enter d */
  write_file ("d/x", "", 0644);
  write_file ("e", "", 0644);
  struct rm_options x = mv_opts (false);
  char *files[] = { (char *) "d", (char *) "e", NULL };
  begin_capture ();
  limit_fds (first_free_fd () + 1);
  return rm (files, &x);
}

TEST (rm_traversal_error_reported)
{
  CHECK_INT (rm_d_then_e_with_one_free_fd (), RM_ERROR);
  CHECK_STR (err (), "mv: traversal failed: d: Too many open files\n");
  CHECK (exists ("d/x"));
  /* GNU 9.11 silently skips the next operand (a bug, see the xfail); any
     other tree must remove it.  */
  CHECK (exists ("e") == GNU_BUG (true, false));
}

TEST_XFAIL (rm_traversal_error_keeps_processing_next_argument,
            "remove.c:585 calls fts_skip_tree on an FTS_ERR entry; fts will not "
            "revisit it, so the fts_read at remove.c:369 consumes the next operand "
            "'e', which is neither removed nor diagnosed")
{
  rm_d_then_e_with_one_free_fd ();
  CHECK (!exists ("e"));
}

TEST (rm_descriptor_limits_never_lose_data_silently)
{
  /* For each descriptor limit, either the tree is gone and the status is
     RM_OK, or the status is RM_ERROR with a diagnostic.  */
  int base = first_free_fd ();
  for (int extra = 1; extra <= 12; extra++)
    {
      pid_t pid = fork ();
      if (pid == 0)
        {
          char dir[32];
          snprintf (dir, sizeof dir, "run%d", extra);
          make_dir (dir, 0755);
          if (chdir (dir) != 0)
            UNIT_EXIT (3);
          make_dir ("d", 0755);
          make_dir ("d/a", 0755);
          make_dir ("d/a/b", 0755);
          make_dir ("d/a/b/c", 0755);
          write_file ("d/a/b/c/f", "", 0644);
          struct rm_options x = mv_opts (false);
          begin_capture ();
          limit_fds (base + extra);
          enum RM_status s = rm1 ("d", &x);
          char *e = err ();
          bool ok = (s == RM_OK && !exists ("d") && !*e)
                    || (s == RM_ERROR && *e);
          UNIT_EXIT (ok ? 0 : 1);
        }
      int st;
      waitpid (pid, &st, 0);
      if (!WIFEXITED (st) || WEXITSTATUS (st) != 0)
        UNIT_FAIL ("descriptor limit %d: inconsistent result", base + extra);
    }
}
