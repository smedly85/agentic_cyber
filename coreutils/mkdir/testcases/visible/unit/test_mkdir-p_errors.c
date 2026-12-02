/* mkdir-p.c (gnulib): make_dir_parents failures -- a savewd already in an
   error state (relative vs absolute DIR), missing or non-directory
   parents with and without MAKE_ANCESTOR (DIR left truncated at the
   failing ancestor), EACCES, a new directory that cannot be opened
   (EMFILE), diagnostics quoting, and MAKE_ANCESTOR delegating to a child
   (mkancesdirs returning -2).  */
#include "mkdir-p.c"
#include "unit.h"
#define MKDIRP_TEST_MDP
#include "test_mkdirp_util.h"

SIGNATURE (make_dir_parents, bool, char *, struct savewd *,
           int (*) (char const *, char const *, void *), void *, mode_t,
           void (*) (char const *, void *), mode_t, uid_t, gid_t, bool);

/* make_dir_parents with WD already in ERROR_STATE (errnum E).  */
static bool
mdp_err_wd (char const *name, int e, bool ancestors)
{
  snprintf (mdp_dir, sizeof mdp_dir, "%s", name);
  struct savewd wd;
  wd.state = ERROR_STATE;
  wd.val.errnum = e;
  nann = nanc = 0;
  return make_dir_parents (mdp_dir, &wd, ancestors ? make_ancestor : NULL,
                           NULL, 0777, announce, 0, NOUID, NOGID, true);
}

TEST (wd_error_relative_dir_fails_without_trying)
{
  base_init ();
  err_begin ();
  CHECK (!mdp_err_wd ("d", EIO, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "d", EIO));
  CHECK (!exists ("d"));
  CHECK_INT (nanc, 0);
  CHECK_INT (nann, 0);
}

TEST (wd_error_relative_nested_reports_full_name)
{
  base_init ();
  err_begin ();
  CHECK (!mdp_err_wd ("a/b", EACCES, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "a/b", EACCES));
  CHECK (!exists ("a"));
}

TEST (wd_error_absolute_dir_still_made)
{
  base_init ();
  err_begin ();
  CHECK (mdp_err_wd (in_base ("d"), EIO, false));
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_INT (nann, 1);
  CHECK_STR (err_text (), "");
}

TEST (wd_final_state_with_errno_is_an_error)
{
  /* savewd_errno also reports a FINAL wd's recorded error.  */
  base_init ();
  snprintf (mdp_dir, sizeof mdp_dir, "d");
  struct savewd wd;
  wd.state = FINAL_STATE;
  wd.val.errnum = ENOMEM;
  err_begin ();
  CHECK (!make_dir_parents (mdp_dir, &wd, NULL, NULL, 0777, announce, 0,
                            NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "d", ENOMEM));
  wd.val.errnum = 0;
  CHECK (make_dir_parents (mdp_dir, &wd, NULL, NULL, 0777, announce, 0,
                           NOUID, NOGID, true));
}

TEST (missing_parent_without_ancestors)
{
  base_init ();
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("a/b", &wd, false, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "a/b", ENOENT));
  CHECK (!exists ("a"));
  /* Also when the fix-up path would be taken.  */
  err_begin ();
  CHECK (!mdp ("a/b", &wd, false, 0777, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "a/b", ENOENT));
  CHECK_INT (nann, 0);
}

TEST (file_parent_without_ancestors)
{
  base_init ();
  write_file ("f", "", 0644);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("f/x", &wd, false, 0777, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "f/x", ENOTDIR));
}

TEST (file_ancestor_truncates_dir)
{
  /* The failing ancestor is named, and DIR keeps the '\0' that cut it.  */
  base_init ();
  make_dir ("a", 0755);
  write_file ("a/f", "", 0644);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("a/f/x/y", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "a/f", ENOTDIR));
  CHECK_STR (mdp_dir, "a/f");
  CHECK_INT (mdp_dir[3], '\0');
  CHECK_STR (mdp_dir + 4, "x/y");
  CHECK_INT (nann, 0);
}

TEST (unwritable_ancestor_reports_eacces)
{
  base_init ();
  need_non_root ();
  make_dir ("ro", 0555);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("ro/a/b", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "ro/a", EACCES));
  CHECK_STR (mdp_dir, "ro/a");
  CHECK (cwd_is (in_base ("ro")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (unwritable_parent_fixup_path_reports_mkdir_errno)
{
  /* !PRESERVE_EXISTING: mkdir EACCES, then the open fails with ENOENT;
     the mkdir errno is the one reported.  */
  base_init ();
  need_non_root ();
  make_dir ("ro", 0555);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("ro/x", &wd, true, 0777, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "ro/x", EACCES));
  CHECK (!fd_open (3) || fd_is (3, BASE));
}

TEST (new_dir_cannot_be_opened_emfile)
{
  /* The directory is made and announced, but opening it for the fix-up
     fails with EMFILE: reported as "cannot create directory".  */
  base_init ();
  umask (022);
  err_begin ();
  struct savewd wd;
  snprintf (mdp_dir, sizeof mdp_dir, "d");
  savewd_init (&wd);
  nann = 0;
  rlim_t old = exhaust_fds ();
  bool r = make_dir_parents (mdp_dir, &wd, NULL, NULL, 0777, announce, 0777,
                             NOUID, NOGID, true);
  restore_fds (old);
  CHECK (!r);
  CHECK_STR (err_text (), diag ("cannot create directory %s", "d", EMFILE));
  CHECK_INT (nann, 1);
  CHECK_INT (perm ("d"), 0755);         /* never fixed up */
}

TEST (diagnostic_quotes_odd_names)
{
  base_init ();
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("no such/d", &wd, false, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "no such/d", ENOENT));
  err_begin ();
  /* quote () uses locale_quoting_style: C-style escapes inside '...'.  */
  CHECK (!mdp ("it's/d", &wd, false, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (),
             "mkdir: cannot create directory 'it\\'s/d': No such file or directory\n");
  err_begin ();
  CHECK (!mdp ("nl\n/d", &wd, false, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (),
             "mkdir: cannot create directory 'nl\\n/d': No such file or directory\n");
}

TEST (empty_name_is_enoent)
{
  base_init ();
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "", ENOENT));
}

TEST (ancestors_delegated_to_child_returns_true)
{
  /* "." cannot be saved: entering the first ancestor forks.  The parent
     returns true immediately (mkancesdirs gave -2); the child makes the
     rest and announces DIR.  */
  base_init ();
  umask (022);
  unreadable_cwd ();
  struct savewd wd;
  pid_t me = getpid ();
  err_begin ();
  bool r = mdp ("a/b/c", &wd, true, 0777, 0, NOUID, NOGID, true);
  if (getpid () != me)
    {
      bool ok = r && nann == 1 && strcmp (ann[0], "a/b/c") == 0
                && cwd_is (in_base ("a/b")) && wd.val.child == 0;
      UNIT_EXIT (ok ? 23 : 1);
    }
  CHECK (r);
  CHECK_INT (nann, 0);
  CHECK_INT (nanc, 1);                  /* "a" made before the fork */
  CHECK (cwd_is (BASE));
  CHECK_INT (savewd_restore (&wd, 0), 23);
  CHECK (S_ISDIR (file_mode ("a/b/c")));
  CHECK_STR (err_text (), "");
}

TEST (ancestors_delegated_child_failure_status)
{
  /* The child reports failures itself and its status reaches the parent.  */
  base_init ();
  make_dir ("a", 0755);
  write_file ("a/f", "", 0644);
  unreadable_cwd ();
  struct savewd wd;
  pid_t me = getpid ();
  err_begin ();
  bool r = mdp ("a/f/x", &wd, true, 0777, 0, NOUID, NOGID, true);
  if (getpid () != me)
    UNIT_EXIT (r ? 0 : 1);
  CHECK (r);
  CHECK_INT (savewd_restore (&wd, 0), 1);
  CHECK_STR (err_text (), diag ("cannot create directory %s", "a/f", ENOTDIR));
}
