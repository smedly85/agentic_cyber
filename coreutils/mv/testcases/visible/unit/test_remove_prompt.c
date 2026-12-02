/* remove.c: prompt, every branch.  mv itself runs rm() with RMI_NEVER, so it
   never prompts; the interactive paths are rm's and are tested here because
   they are part of the translation unit mv links (and of any rewrite of it).
   prompt only reads its FTS and FTSENT (fts_cwd_fd, fts_path, fts_accpath,
   fts_number), so hand-built ones are used.  yesno (no NLS in this build)
   accepts an answer whose first byte is 'y' or 'Y'.  */
#include "remove.c"
#include "unit.h"
#include "test_remove_util.h"

SIGNATURE (prompt, enum RM_status, FTS const *, FTSENT const *, bool,
           struct rm_options const *, enum Prompt_action, int *);

/* prompt for NAME (used both as fts_accpath and fts_path) relative to the
   working directory.  */
static enum RM_status
ask (char const *name, bool is_dir, struct rm_options const *x,
     enum Prompt_action mode, int *ds)
{
  FTS fts = fake_fts (AT_FDCWD);
  FTSENT *ent = fake_ent (name, name, 1, NULL, FTS_F);
  return prompt (&fts, ent, is_dir, x, mode, ds);
}

static struct rm_options
always (void)
{
  struct rm_options x = plain_opts ();
  x.interactive = RMI_ALWAYS;
  return x;
}

static struct rm_options
tty_sometimes (void)
{
  struct rm_options x = plain_opts ();
  x.interactive = RMI_SOMETIMES;
  x.stdin_tty = true;
  return x;
}

/* The next byte stdin would give: shows whether an answer was consumed.  */
static int
next_stdin (void)
{
  return getchar ();
}

TEST (prompt_action_values)
{
  CHECK_INT (PA_DESCEND_INTO_DIR, 2);
  CHECK_INT (PA_REMOVE_DIR, 3);
  CHECK_INT (RMI_ALWAYS, 3);
  CHECK_INT (RMI_SOMETIMES, 4);
  CHECK_INT (RMI_NEVER, 5);
  CHECK_INT (RM_OK, 2);
  CHECK_INT (RM_USER_ACCEPTED, 3);
  CHECK_INT (RM_USER_DECLINED, 4);
  CHECK_INT (RM_ERROR, 5);
  CHECK_INT (RM_NONEMPTY_DIR, 6);
}

/* ---- early returns ---- */

TEST (prompt_marked_entry_is_declined_silently)
{
  /* fts_number set (a child could not be removed) wins over everything,
     including RMI_NEVER, and asks nothing.  */
  write_file ("f", "", 0644);
  set_stdin ("y\n");
  begin_capture ();
  FTS fts = fake_fts (AT_FDCWD);
  FTSENT *ent = fake_ent ("f", "f", 1, NULL, FTS_DP);
  ent->fts_number = 1;
  int ds = DS_UNKNOWN;
  struct rm_options x = plain_opts ();
  CHECK_INT (prompt (&fts, ent, true, &x, PA_REMOVE_DIR, &ds), RM_USER_DECLINED);
  x = always ();
  CHECK_INT (prompt (&fts, ent, false, &x, PA_DESCEND_INTO_DIR, &ds), RM_USER_DECLINED);
  ent->fts_number = -3;   /* any nonzero value */
  CHECK_INT (prompt (&fts, ent, false, &x, PA_REMOVE_DIR, &ds), RM_USER_DECLINED);
  CHECK_STR (err (), "");
  CHECK_INT (ds, DS_UNKNOWN);
  CHECK_INT (next_stdin (), 'y');
}

TEST (prompt_never_is_ok_without_looking)
{
  begin_capture ();
  int ds = DS_UNKNOWN;
  struct rm_options x = plain_opts ();
  x.stdin_tty = true;
  CHECK_INT (ask ("missing", false, &x, PA_REMOVE_DIR, &ds), RM_OK);
  CHECK_INT (ask ("missing", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_OK);
  CHECK_STR (err (), "");
  CHECK_INT (ds, DS_UNKNOWN);
}

TEST (prompt_mv_options_never_prompt)
{
  /* rm_option_init: RMI_NEVER, stdin_tty false, so a write-protected file
     or directory is accepted without a question.  */
  write_file ("ro", "", 0444);
  make_dir ("d", 0555);
  struct rm_options x;
  mv_rm_options (&x);
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("ro", false, &x, PA_REMOVE_DIR, &ds), RM_OK);
  CHECK_INT (ask ("d", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_OK);
  CHECK_STR (err (), "");
}

TEST (prompt_sometimes_without_tty_does_not_check)
{
  skip_if_root ();
  write_file ("ro", "", 0444);
  struct rm_options x = tty_sometimes ();
  x.stdin_tty = false;
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("ro", false, &x, PA_REMOVE_DIR, &ds), RM_OK);
  CHECK_INT (ask ("missing", false, &x, PA_REMOVE_DIR, &ds), RM_OK);
  CHECK_STR (err (), "");
}

TEST (prompt_tty_writable_is_ok)
{
  skip_if_root ();
  write_file ("f", "x", 0644);
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  struct rm_options x = tty_sometimes ();
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("f", false, &x, PA_REMOVE_DIR, &ds), RM_OK);
  CHECK_INT (ask ("d", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_OK);
  x.recursive = true;
  CHECK_INT (ask ("d", true, &x, PA_REMOVE_DIR, &ds), RM_OK);
  CHECK_STR (err (), "");
  CHECK_INT (ds, DS_UNKNOWN);
}

TEST (prompt_tty_symlink_to_readonly_is_ok)
{
  skip_if_root ();
  write_file ("ro", "", 0444);
  make_symlink ("ro", "l");
  make_symlink ("nowhere", "dl");
  struct rm_options x = tty_sometimes ();
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("l", false, &x, PA_REMOVE_DIR, &ds), RM_OK);
  CHECK_INT (ask ("dl", false, &x, PA_REMOVE_DIR, &ds), RM_OK);
  CHECK_STR (err (), "");
}

TEST (prompt_ignore_missing_skips_write_protection)
{
  /* rm -f: no write-protection question even on a terminal.  */
  skip_if_root ();
  write_file ("ro", "", 0444);
  struct rm_options x = tty_sometimes ();
  x.ignore_missing_files = true;
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("ro", false, &x, PA_REMOVE_DIR, &ds), RM_OK);
  CHECK_INT (ask ("missing", false, &x, PA_REMOVE_DIR, &ds), RM_OK);
  CHECK_STR (err (), "");
}

/* ---- write-protected files on a terminal ---- */

TEST (prompt_tty_write_protected_yes)
{
  skip_if_root ();
  write_file ("ro", "data", 0444);
  struct rm_options x = tty_sometimes ();
  set_stdin ("y\nnext");
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("ro", false, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_STR (err (), "mv: remove write-protected regular file 'ro'? ");
  CHECK_INT (next_stdin (), 'n');   /* exactly one line consumed */
  CHECK (exists ("ro"));            /* prompt only asks */
  CHECK_INT (ds, DS_UNKNOWN);
}

TEST (prompt_tty_write_protected_answers)
{
  skip_if_root ();
  write_file ("ro", "", 0444);
  struct rm_options x = tty_sometimes ();
  struct { char const *in; enum RM_status r; } t[] = {
    { "y\n", RM_USER_ACCEPTED }, { "Y\n", RM_USER_ACCEPTED },
    { "yes\n", RM_USER_ACCEPTED }, { "yno\n", RM_USER_ACCEPTED },
    { "y", RM_USER_ACCEPTED }, { "n\n", RM_USER_DECLINED },
    { "N\n", RM_USER_DECLINED }, { " y\n", RM_USER_DECLINED },
    { "\n", RM_USER_DECLINED }, { "", RM_USER_DECLINED },
    { "x\n", RM_USER_DECLINED },
  };
  for (size_t i = 0; i < countof (t); i++)
    {
      set_stdin (t[i].in);
      begin_capture ();
      int ds = DS_UNKNOWN;
      enum RM_status r = ask ("ro", false, &x, PA_REMOVE_DIR, &ds);
      if (r != t[i].r)
        UNIT_FAIL ("answer \"%s\": got %d, expected %d", t[i].in, r, t[i].r);
      CHECK_STR (err (), "mv: remove write-protected regular empty file 'ro'? ");
    }
}

TEST (prompt_tty_write_protected_special_types)
{
  skip_if_root ();
  make_fifo ("p");
  CHECK_INT (chmod ("p", 0444), 0);
  make_socket ("s");
  CHECK_INT (chmod ("s", 0555), 0);
  struct rm_options x = tty_sometimes ();
  int ds = DS_UNKNOWN;
  set_stdin ("n\ny\n");
  begin_capture ();
  CHECK_INT (ask ("p", false, &x, PA_REMOVE_DIR, &ds), RM_USER_DECLINED);
  CHECK_INT (ask ("s", false, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_STR (err (), "mv: remove write-protected fifo 'p'? "
                     "mv: remove write-protected socket 's'? ");
}

TEST (prompt_tty_write_protected_dir_without_recursion_is_eisdir)
{
  /* is_dir false but the file is a directory: found by lstat.  */
  skip_if_root ();
  make_dir ("d", 0555);
  struct rm_options x = tty_sometimes ();
  set_stdin ("y\n");
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("d", false, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'd': Is a directory\n");
  CHECK_INT (next_stdin (), 'y');
  CHECK_INT (ds, DS_UNKNOWN);
}

TEST (prompt_tty_stat_failure_is_error)
{
  skip_if_root ();
  write_file ("f", "", 0644);
  make_dir ("u", 0755);
  write_file ("u/g", "", 0644);
  CHECK_INT (chmod ("u", 0600), 0);
  struct rm_options x = tty_sometimes ();
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("f/x", false, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  CHECK_INT (ask ("u/g", false, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  CHECK_INT (ask ("missing", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'f/x': Not a directory\n"
                     "mv: cannot remove 'u/g': Permission denied\n"
                     "mv: cannot remove 'missing': No such file or directory\n");
}

/* ---- RMI_ALWAYS (rm -i) ---- */

TEST (prompt_always_file_types)
{
  write_file ("f", "x", 0644);
  write_file ("e", "", 0644);
  make_fifo ("p");
  make_socket ("s");
  make_symlink ("f", "l");
  make_symlink ("nowhere", "dl");
  struct rm_options x = always ();
  set_stdin ("y\nn\ny\nn\ny\nY\n");
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("f", false, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_INT (ask ("e", false, &x, PA_REMOVE_DIR, &ds), RM_USER_DECLINED);
  CHECK_INT (ask ("p", false, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_INT (ask ("s", false, &x, PA_DESCEND_INTO_DIR, &ds), RM_USER_DECLINED);
  CHECK_INT (ask ("l", false, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_INT (ask ("dl", false, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_STR (err (), "mv: remove regular file 'f'? "
             "mv: remove regular empty file 'e'? "
             "mv: remove fifo 'p'? "
             "mv: remove socket 's'? "
             "mv: remove symbolic link 'l'? "
             "mv: remove symbolic link 'dl'? ");
  CHECK_INT (ds, DS_UNKNOWN);
}

TEST (prompt_always_write_protected_file)
{
  skip_if_root ();
  write_file ("ro", "z", 0400);
  struct rm_options x = always ();
  set_stdin ("y\n");
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("ro", false, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_STR (err (), "mv: remove write-protected regular file 'ro'? ");
}

TEST (prompt_always_ignore_missing_still_stats)
{
  /* -f with -i (ignore_missing and RMI_ALWAYS): no write-protection check,
     but the file is still lstat'ed for its type; a missing file is an error.  */
  write_file ("f", "", 0444);
  make_symlink ("f", "l");
  struct rm_options x = always ();
  x.ignore_missing_files = true;
  set_stdin ("y\ny\n");
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("f", false, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_INT (ask ("l", false, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_INT (ask ("missing", false, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  CHECK_INT (ask ("", false, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  CHECK_STR (err (), "mv: remove regular empty file 'f'? "
                     "mv: remove symbolic link 'l'? "
                     "mv: cannot remove 'missing': No such file or directory\n"
                     "mv: cannot remove '': No such file or directory\n");
}

TEST (prompt_always_missing_file)
{
  struct rm_options x = always ();
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("missing", false, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'missing': No such file or directory\n");
}

TEST (prompt_always_dir_without_recursion_is_eisdir)
{
  make_dir ("d", 0755);
  make_dir ("n", 0755);
  write_file ("n/x", "", 0644);
  struct rm_options x = always ();
  set_stdin ("y\n");
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("d", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_ERROR);
  CHECK_INT (ds, DS_UNKNOWN);   /* not looked at without -d */
  CHECK_INT (ask ("d", false, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  /* -d with a nonempty directory: also EISDIR, after looking.  */
  x.remove_empty_directories = true;
  CHECK_INT (ask ("n", true, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  CHECK_INT (ds, DS_NONEMPTY);
  CHECK_STR (err (), "mv: cannot remove 'd': Is a directory\n"
                     "mv: cannot remove 'd': Is a directory\n"
                     "mv: cannot remove 'n': Is a directory\n");
  CHECK_INT (next_stdin (), 'y');
}

TEST (prompt_preset_positive_dir_status_is_the_errno)
{
  /* Without -r and -d, a directory status already known to be an error is
     reported with that errno instead of EISDIR.  */
  make_dir ("d", 0755);
  struct rm_options x = always ();
  begin_capture ();
  int ds = EACCES;
  CHECK_INT (ask ("d", true, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  ds = DS_EMPTY;
  CHECK_INT (ask ("d", true, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  ds = DS_NONEMPTY;
  CHECK_INT (ask ("d", true, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'd': Permission denied\n"
                     "mv: cannot remove 'd': Is a directory\n"
                     "mv: cannot remove 'd': Is a directory\n");
}

TEST (prompt_preset_nonempty_status_in_postorder)
{
  /* A cached DS_NONEMPTY (0) is not an error: the post-order question is
     asked as usual.  */
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  struct rm_options x = always ();
  x.recursive = true;
  set_stdin ("y\n");
  begin_capture ();
  int ds = DS_NONEMPTY;
  CHECK_INT (ask ("d", true, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_STR (err (), "mv: remove directory 'd'? ");
  CHECK_INT (ds, DS_NONEMPTY);
}

TEST (prompt_always_empty_dir_with_d)
{
  make_dir ("d", 0755);
  struct rm_options x = always ();
  x.remove_empty_directories = true;
  set_stdin ("y\nn\n");
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("d", true, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_INT (ds, DS_EMPTY);
  ds = DS_UNKNOWN;
  CHECK_INT (ask ("d", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_USER_DECLINED);
  CHECK_STR (err (), "mv: remove directory 'd'? mv: remove directory 'd'? ");
}

TEST (prompt_d_inaccessible_dir)
{
  skip_if_root ();
  make_dir ("d", 0755);
  CHECK_INT (chmod ("d", 0300), 0);
  struct rm_options x = always ();
  x.remove_empty_directories = true;
  set_stdin ("y\nn\n");
  begin_capture ();
  int ds = DS_UNKNOWN;
  /* First visit: cannot descend, so no question.  */
  CHECK_INT (ask ("d", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_OK);
  CHECK_INT (ds, EACCES);
  ds = DS_UNKNOWN;
  CHECK_INT (ask ("d", true, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_INT (ds, EACCES);
  ds = DS_UNKNOWN;
  CHECK_INT (ask ("d", true, &x, PA_REMOVE_DIR, &ds), RM_USER_DECLINED);
  CHECK_STR (err (), "mv: attempt removal of inaccessible directory 'd'? "
                     "mv: attempt removal of inaccessible directory 'd'? ");
  /* Recursive with -d (mv's combination): the same, the first visit passes.  */
  x.recursive = true;
  ds = DS_UNKNOWN;
  CHECK_INT (ask ("d", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_OK);
}

TEST (prompt_d_other_dir_errors_are_reported)
{
  /* Only EACCES gets the "inaccessible" question; another error is fatal.  */
  write_file ("f", "", 0644);
  struct rm_options x = always ();
  x.remove_empty_directories = true;
  x.recursive = true;
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("f", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_ERROR);
  CHECK_INT (ds, ENOTDIR);
  ds = EIO;
  CHECK_INT (ask ("f", true, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'f': Not a directory\n"
                     "mv: cannot remove 'f': Input/output error\n");
}

TEST (prompt_recursive_unreadable_dir_is_error)
{
  skip_if_root ();
  make_dir ("d", 0755);
  CHECK_INT (chmod ("d", 0300), 0);
  struct rm_options x = always ();
  x.recursive = true;
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("d", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_ERROR);
  CHECK_INT (ds, EACCES);
  CHECK_STR (err (), "mv: cannot remove 'd': Permission denied\n");
}

TEST (prompt_recursive_descend_questions)
{
  skip_if_root ();
  make_dir ("n", 0755);
  write_file ("n/x", "", 0644);
  make_dir ("w", 0755);
  write_file ("w/x", "", 0644);
  CHECK_INT (chmod ("w", 0555), 0);
  struct rm_options x = always ();
  x.recursive = true;
  set_stdin ("y\nn\n");
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("n", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_INT (ds, DS_NONEMPTY);
  ds = DS_UNKNOWN;
  CHECK_INT (ask ("w", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_USER_DECLINED);
  CHECK_STR (err (), "mv: descend into directory 'n'? "
                     "mv: descend into write-protected directory 'w'? ");
}

TEST (prompt_recursive_empty_dir_asks_remove_on_descent)
{
  skip_if_root ();
  make_dir ("e", 0755);
  make_dir ("w", 0555);
  struct rm_options x = always ();
  x.recursive = true;
  set_stdin ("y\ny\n");
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("e", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_INT (ds, DS_EMPTY);
  ds = DS_UNKNOWN;
  CHECK_INT (ask ("w", true, &x, PA_DESCEND_INTO_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_STR (err (), "mv: remove directory 'e'? "
                     "mv: remove write-protected directory 'w'? ");
}

TEST (prompt_recursive_postorder_asks_remove)
{
  skip_if_root ();
  make_dir ("n", 0755);
  write_file ("n/x", "", 0644);
  make_dir ("w", 0755);
  write_file ("w/x", "", 0644);
  CHECK_INT (chmod ("w", 0500), 0);
  struct rm_options x = always ();
  x.recursive = true;
  set_stdin ("y\nn\n");
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("n", true, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_INT (ds, DS_UNKNOWN);   /* the post-order question does not look inside */
  CHECK_INT (ask ("w", true, &x, PA_REMOVE_DIR, &ds), RM_USER_DECLINED);
  CHECK_STR (err (), "mv: remove directory 'n'? "
                     "mv: remove write-protected directory 'w'? ");
}

TEST (prompt_recursive_ignore_missing_vanished_dir)
{
  /* With -f -i -r the write-protection lstat is skipped, so a directory that
     vanished is found by the type lstat just before the question.  */
  struct rm_options x = always ();
  x.recursive = true;
  x.ignore_missing_files = true;
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("gone", true, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'gone': No such file or directory\n");
  CHECK_INT (ds, DS_UNKNOWN);
}

TEST (prompt_uses_cwd_fd_accpath_and_quotes_path)
{
  make_dir ("p", 0755);
  write_file ("p/f", "1", 0644);
  write_file ("p/a b", "", 0644);
  int fd = open ("p", O_RDONLY | O_DIRECTORY);
  FTS fts = fake_fts (fd);
  struct rm_options x = always ();
  set_stdin ("y\ny\ny\n");
  begin_capture ();
  int ds = DS_UNKNOWN;
  FTSENT *ent = fake_ent ("f", "some/where/f", 2, NULL, FTS_F);
  CHECK_INT (prompt (&fts, ent, false, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  ent = fake_ent ("a b", "p/a b", 2, NULL, FTS_F);
  CHECK_INT (prompt (&fts, ent, false, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  ent = fake_ent ("f", "p/x\ny", 2, NULL, FTS_F);
  CHECK_INT (prompt (&fts, ent, false, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  CHECK_STR (err (), "mv: remove regular file 'some/where/f'? "
                     "mv: remove regular empty file 'p/a b'? "
                     "mv: remove regular file 'p/x'$'\\n''y'? ");
  /* Relative to the working directory the names do not exist.  */
  fts = fake_fts (AT_FDCWD);
  ent = fake_ent ("f", "p/f", 2, NULL, FTS_F);
  CHECK_INT (prompt (&fts, ent, false, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  close (fd);
}

TEST (prompt_does_not_modify_files)
{
  skip_if_root ();
  write_file ("ro", "keep", 0444);
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  struct rm_options x = always ();
  x.recursive = true;
  set_stdin ("y\ny\n");
  int ds = DS_UNKNOWN;
  begin_capture ();
  ask ("ro", false, &x, PA_REMOVE_DIR, &ds);
  ask ("d", true, &x, PA_REMOVE_DIR, &ds);
  CHECK_STR (read_file ("ro"), "keep");
  CHECK_INT (file_mode ("ro") & 07777, 0444);
  CHECK (exists ("d/x"));
}

TEST (prompt_vanished_entry_error_beats_cached_dir_status)
{
  /* -f -i -d: the write-protection check is skipped, so the type lstat
     (remove.c:225) is the first look at the file.  When it fails, that error
     is reported at once (remove.c:236-237, 266-269), whatever directory
     status the caller has cached: no "inaccessible directory" question, and
     no silent RM_OK on the descent visit.  */
  struct rm_options x = always ();
  x.ignore_missing_files = true;
  x.remove_empty_directories = true;
  set_stdin ("y\ny\n");
  begin_capture ();
  int ds = EACCES;
  CHECK_INT (ask ("gone", false, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  ds = EACCES;
  CHECK_INT (ask ("gone", false, &x, PA_DESCEND_INTO_DIR, &ds), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'gone': No such file or directory\n"
                     "mv: cannot remove 'gone': No such file or directory\n");
  CHECK_INT (ds, EACCES);
  CHECK_INT (next_stdin (), 'y');   /* nothing was asked */
}

TEST (prompt_dir_question_names_type_from_lstat)
{
  /* With -f the write-protection lstat is skipped and IS_DIR skips the type
     lstat, so the type in the question comes from the lstat at remove.c:303:
     a symlink is named as one (not followed to its directory), and a
     dangling one is still asked about.  */
  make_dir ("t", 0755);
  write_file ("t/x", "", 0644);
  make_symlink ("t", "l");
  make_symlink ("nowhere", "dl");
  struct rm_options x = always ();
  x.recursive = true;
  x.ignore_missing_files = true;
  set_stdin ("y\nn\n");
  begin_capture ();
  int ds = DS_UNKNOWN;
  CHECK_INT (ask ("l", true, &x, PA_REMOVE_DIR, &ds), RM_USER_ACCEPTED);
  ds = DS_UNKNOWN;
  CHECK_INT (ask ("dl", true, &x, PA_REMOVE_DIR, &ds), RM_USER_DECLINED);
  CHECK_STR (err (), "mv: remove symbolic link 'l'? "
                     "mv: remove symbolic link 'dl'? ");
  CHECK (exists ("l") && exists ("t/x"));
}
