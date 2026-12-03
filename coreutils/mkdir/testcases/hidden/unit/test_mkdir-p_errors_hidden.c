/* mkdir-p.c (gnulib): make_dir_parents failures (hidden dual of
   test_mkdir-p_errors.c) -- a savewd already in an error state (relative
   vs absolute DIR), missing or non-directory parents with and without
   MAKE_ANCESTOR (DIR left truncated at the failing ancestor), EACCES, a new
   directory that cannot be opened (EMFILE), diagnostics quoting, and
   MAKE_ANCESTOR delegating to a child (mkancesdirs returning -2).  */
#include "mkdir-p.c"
#include "unit.h"
#define MKDIRP_TEST_MDP
#include "test_mkdirp_util.h"

SIGNATURE (make_dir_parents, bool, char *, struct savewd *,
           int (*) (char const *, char const *, void *), void *, mode_t,
           void (*) (char const *, void *), mode_t, uid_t, gid_t, bool);

static bool
mdp_err_wd (char const *name, int e, bool ancestors)
{
  snprintf (mdp_dir, sizeof mdp_dir, "%s", name);
  struct savewd wd;
  wd.state = ERROR_STATE;
  wd.val.errnum = e;
  nann = nanc = 0;
  return make_dir_parents (mdp_dir, &wd, ancestors ? make_ancestor : NULL,
                           NULL, 0750, announce, 0777, NOUID, NOGID, false);
}

TEST (wd_error_relative_dir_fails_without_trying)
{
  base_init ();
  err_begin ();
  CHECK (!mdp_err_wd ("rel", EROFS, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "rel", EROFS));
  CHECK (!exists ("rel"));
  CHECK_INT (nanc, 0);
  CHECK_INT (nann, 0);
}

TEST (wd_error_relative_nested_reports_full_name)
{
  base_init ();
  err_begin ();
  CHECK (!mdp_err_wd ("x/y/z", EPERM, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "x/y/z", EPERM));
  CHECK (!exists ("x"));
  CHECK_INT (nanc, 0);
}

TEST (wd_error_absolute_dir_still_made)
{
  base_init ();
  umask (022);
  err_begin ();
  CHECK (mdp_err_wd (in_base ("absd"), ENOSPC, true));
  CHECK (S_ISDIR (file_mode ("absd")));
  CHECK_INT (perm ("absd"), 0750);
  CHECK_INT (nann, 1);
  CHECK_STR (err_text (), "");
}

TEST (wd_final_state_with_errno_is_an_error)
{
  base_init ();
  snprintf (mdp_dir, sizeof mdp_dir, "fin");
  struct savewd wd;
  wd.state = FINAL_STATE;
  wd.val.errnum = ENOSPC;
  err_begin ();
  CHECK (!make_dir_parents (mdp_dir, &wd, make_ancestor, NULL, 0777, announce,
                            0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "fin", ENOSPC));
  CHECK (!exists ("fin"));
  wd.val.errnum = 0;
  CHECK (make_dir_parents (mdp_dir, &wd, make_ancestor, NULL, 0777, announce,
                           0, NOUID, NOGID, true));
  CHECK (S_ISDIR (file_mode ("fin")));
}

TEST (missing_parent_without_ancestors)
{
  base_init ();
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("gone/sub/leaf", &wd, false, 0700, 0, NOUID, NOGID, false));
  CHECK_STR (err_text (),
             diag ("cannot create directory %s", "gone/sub/leaf", ENOENT));
  CHECK (!exists ("gone"));
  err_begin ();
  CHECK (!mdp ("gone/sub/leaf", &wd, false, 0700, 0700, NOUID, NOGID, true));
  CHECK_STR (err_text (),
             diag ("cannot create directory %s", "gone/sub/leaf", ENOENT));
  CHECK_INT (nann, 0);
}

TEST (file_parent_without_ancestors)
{
  base_init ();
  write_file ("plain", "data\n", 0600);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("plain/kid", &wd, false, 0755, 0755, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "plain/kid", ENOTDIR));
}

TEST (file_ancestor_truncates_dir)
{
  base_init ();
  make_dir ("top", 0755);
  make_dir ("top/mid", 0700);
  write_file ("top/mid/reg", "r", 0600);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("top/mid/reg/c", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (),
             diag ("cannot create directory %s", "top/mid/reg", ENOTDIR));
  CHECK_STR (mdp_dir, "top/mid/reg");
  CHECK_INT (mdp_dir[11], '\0');
  CHECK_STR (mdp_dir + 12, "c");
  CHECK_INT (nann, 0);
}

TEST (unwritable_ancestor_reports_eacces)
{
  base_init ();
  need_non_root ();
  make_dir ("locked", 0500);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("locked/p/q/r", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "locked/p", EACCES));
  CHECK_STR (mdp_dir, "locked/p");
  CHECK (cwd_is (in_base ("locked")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (unwritable_parent_fixup_path_reports_mkdir_errno)
{
  base_init ();
  need_non_root ();
  make_dir ("locked", 0511);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("locked/y", &wd, true, 0700, 0700, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "locked/y", EACCES));
  CHECK (!fd_open (3) || fd_is (3, BASE));
}

TEST (new_dir_cannot_be_opened_emfile)
{
  base_init ();
  umask (027);
  err_begin ();
  struct savewd wd;
  snprintf (mdp_dir, sizeof mdp_dir, "fdless");
  savewd_init (&wd);
  nann = 0;
  rlim_t old = exhaust_fds ();
  bool r = make_dir_parents (mdp_dir, &wd, NULL, NULL, 0775, announce, 0777,
                             NOUID, NOGID, true);
  restore_fds (old);
  CHECK (!r);
  CHECK_STR (err_text (), diag ("cannot create directory %s", "fdless", EMFILE));
  CHECK_INT (nann, 1);
  CHECK_INT (perm ("fdless"), 0750);
}

TEST (diagnostic_quotes_odd_names)
{
  base_init ();
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("two words/x", &wd, false, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (),
             diag ("cannot create directory %s", "two words/x", ENOENT));
  err_begin ();
  CHECK (!mdp ("don't/x", &wd, false, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (),
             "mkdir: cannot create directory 'don\\'t/x': No such file or directory\n");
  err_begin ();
  CHECK (!mdp ("tab\t/x", &wd, false, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (),
             "mkdir: cannot create directory 'tab\\t/x': No such file or directory\n");
}

TEST (empty_name_is_enoent)
{
  base_init ();
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("", &wd, false, 0700, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "", ENOENT));
}

TEST (ancestors_delegated_to_child_returns_true)
{
  base_init ();
  umask (027);
  unreadable_cwd ();
  struct savewd wd;
  pid_t me = getpid ();
  err_begin ();
  bool r = mdp ("r/s/t/u", &wd, true, 0777, 0, NOUID, NOGID, true);
  if (getpid () != me)
    {
      bool ok = r && nann == 1 && strcmp (ann[0], "r/s/t/u") == 0
                && cwd_is (in_base ("r/s/t")) && wd.val.child == 0;
      UNIT_EXIT (ok ? 29 : 1);
    }
  CHECK (r);
  CHECK_INT (nann, 0);
  CHECK_INT (nanc, 1);                  /* "r" made before the fork */
  CHECK (cwd_is (BASE));
  CHECK_INT (savewd_restore (&wd, 0), 29);
  CHECK (S_ISDIR (file_mode ("r/s/t/u")));
  CHECK_INT (perm ("r/s/t/u"), 0750);
  CHECK_STR (err_text (), "");
}

TEST (ancestors_delegated_child_failure_status)
{
  base_init ();
  make_dir ("d1", 0700);
  write_file ("d1/blob", "b", 0600);
  unreadable_cwd ();
  struct savewd wd;
  pid_t me = getpid ();
  err_begin ();
  bool r = mdp ("d1/blob/q/w", &wd, true, 0777, 0, NOUID, NOGID, true);
  if (getpid () != me)
    UNIT_EXIT (r ? 0 : 1);
  CHECK (r);
  CHECK_INT (savewd_restore (&wd, 0), 1);
  CHECK_STR (err_text (), diag ("cannot create directory %s", "d1/blob", ENOTDIR));
}
