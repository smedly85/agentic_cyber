/* mkdir-p.c (gnulib): make_dir_parents when DIR already exists (mkdir
   fails with EEXIST) -- PRESERVE_EXISTING with and without MAKE_ANCESTOR,
   the stat check (directory, non-directory, dangling symlink, symlink loop
   -> "cannot stat"), and without PRESERVE_EXISTING the mode/ownership
   fix-up of the existing directory (by descriptor, after chdir, or by name)
   and its failure diagnostics.  */
#include "mkdir-p.c"
#include "unit.h"
#define MKDIRP_TEST_MDP
#include "test_mkdirp_util.h"

SIGNATURE (make_dir_parents, bool, char *, struct savewd *,
           int (*) (char const *, char const *, void *), void *, mode_t,
           void (*) (char const *, void *), mode_t, uid_t, gid_t, bool);

/* A root-owned directory this user cannot chmod.  */
static char const *
foreign_dir (void)
{
  need_non_root ();
  struct stat st;
  if (stat ("/", &st) != 0 || st.st_uid == geteuid ())
    SKIP ("/ is owned by this user");
  return "/";
}

/* ---- PRESERVE_EXISTING ---- */

TEST (preserve_existing_dir_with_ancestors_is_ok)
{
  /* mkdir -p on an existing directory: success, nothing announced, its
     mode untouched even though MODE/MODE_BITS differ.  */
  base_init ();
  make_dir ("d", 0700);
  err_begin ();
  struct savewd wd;
  CHECK (mdp ("d", &wd, true, 0755, 0777, NOUID, NOGID, true));
  CHECK_INT (nann, 0);
  CHECK_INT (perm ("d"), 0700);
  CHECK_STR (err_text (), "");
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (preserve_existing_nested_dir)
{
  base_init ();
  make_dir ("a", 0755);
  make_dir ("a/b", 0711);
  struct savewd wd;
  CHECK (mdp ("a/b", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_INT (nann, 0);
  CHECK_INT (perm (in_base ("a/b")), 0711);
  CHECK (cwd_is (in_base ("a")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (preserve_existing_symlink_to_dir_is_ok)
{
  base_init ();
  make_dir ("d", 0755);
  CHECK (symlink ("d", "l") == 0);
  struct savewd wd;
  CHECK (mdp ("l", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK (S_ISLNK (file_mode ("l")));
}

TEST (preserve_existing_dir_without_ancestors_fails)
{
  /* Plain mkdir: an existing directory is an error.  */
  base_init ();
  make_dir ("d", 0755);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("d", &wd, false, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "d", EEXIST));
  CHECK_INT (nann, 0);
}

TEST (preserve_existing_file_fails)
{
  base_init ();
  write_file ("f", "x", 0644);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("f", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "f", EEXIST));
  CHECK (S_ISREG (file_mode ("f")));
}

TEST (preserve_dangling_symlink_fails_with_eexist)
{
  /* stat fails with ENOENT: not "cannot stat", the mkdir error stands.  */
  base_init ();
  CHECK (symlink ("nowhere", "l") == 0);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("l", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "l", EEXIST));
  CHECK (!exists ("nowhere"));
}

TEST (preserve_file_with_trailing_slash_fails_with_eexist)
{
  /* mkdir ("f/") is EEXIST, stat ("f/") is ENOTDIR: also not "cannot stat".  */
  base_init ();
  write_file ("f", "", 0644);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("f/", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "f/", EEXIST));
}

TEST (preserve_symlink_loop_cannot_stat)
{
  base_init ();
  CHECK (symlink ("loop", "loop") == 0);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("loop", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot stat %s", "loop", ELOOP));
  CHECK_INT (nann, 0);
}

TEST (preserve_symlink_loop_nested_cannot_stat_full_name)
{
  /* The diagnostic names DIR in full, though stat used the last part.  */
  base_init ();
  make_dir ("a", 0755);
  CHECK (symlink ("x", "a/x") == 0);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("a/x", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot stat %s", "a/x", ELOOP));
}

TEST (preserve_unwritable_parent_reports_mkdir_errno)
{
  /* mkdir fails with EACCES; stat fails with ENOENT: EACCES is reported.  */
  base_init ();
  need_non_root ();
  make_dir ("ro", 0555);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("ro/x", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "ro/x", EACCES));
  CHECK_STR (mdp_dir, "ro/x");
}

/* ---- !PRESERVE_EXISTING: fix up the existing directory ---- */

TEST (fixup_existing_dir_mode)
{
  base_init ();
  make_dir ("d", 0755);
  struct savewd wd;
  CHECK (mdp ("d", &wd, true, 0700, 0777, NOUID, NOGID, false));
  CHECK_INT (perm ("d"), 0700);
  CHECK_INT (nann, 0);
  CHECK (cwd_is (BASE));                /* by descriptor, no chdir */
  CHECK (!fd_open (3));
}

TEST (fixup_existing_dir_keeps_unmanaged_bits)
{
  base_init ();
  make_dir ("d", 02755);
  struct savewd wd;
  CHECK (mdp ("d", &wd, true, 0070, 0070, NOUID, NOGID, false));
  CHECK_INT (perm ("d"), 02775);
}

TEST (fixup_existing_dir_without_ancestors_succeeds)
{
  /* Without MAKE_ANCESTOR, an existing DIR whose fix-up works is reported
     as success (the "exists" error is only used if the fix-up fails).  */
  base_init ();
  make_dir ("d", 0755);
  err_begin ();
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0711, 0777, NOUID, NOGID, false));
  CHECK_INT (perm ("d"), 0711);
  CHECK_STR (err_text (), "");
}

TEST (fixup_existing_symlink_follows_it)
{
  /* An existing name is opened following symlinks (no O_NOFOLLOW).  */
  base_init ();
  make_dir ("d", 0755);
  CHECK (symlink ("d", "l") == 0);
  struct savewd wd;
  CHECK (mdp ("l", &wd, true, 0701, 0777, NOUID, NOGID, false));
  CHECK_INT (perm ("d"), 0701);
}

TEST (fixup_existing_inaccessible_dir_by_name)
{
  /* Mode 0000: neither open nor chdir works; chmod by name (following
     symlinks: it was not just made).  */
  base_init ();
  need_non_root ();
  make_dir ("d", 0000);
  struct savewd wd;
  CHECK (mdp ("d", &wd, true, 0755, 0777, NOUID, NOGID, false));
  CHECK_INT (perm ("d"), 0755);
  CHECK (cwd_is (BASE));
}

TEST (fixup_existing_unreadable_dir_after_chdir)
{
  base_init ();
  need_non_root ();
  make_dir ("d", 0111);
  struct savewd wd;
  CHECK (mdp ("d", &wd, true, 0755, 0777, NOUID, NOGID, false));
  CHECK_INT (perm (in_base ("d")), 0755);
  CHECK (cwd_is (in_base ("d")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (fixup_existing_file_fails_with_eexist)
{
  base_init ();
  write_file ("f", "", 0644);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("f", &wd, true, 0755, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "f", EEXIST));
  CHECK_INT (perm ("f"), 0644);
  CHECK (!fd_open (3));
}

TEST (fixup_dangling_symlink_fails_with_eexist)
{
  base_init ();
  CHECK (symlink ("nowhere", "l") == 0);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("l", &wd, true, 0755, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "l", EEXIST));
}

TEST (fixup_foreign_dir_unchanged_mode_succeeds)
{
  char const *d = foreign_dir ();
  base_init ();
  mode_t m = perm (d);
  err_begin ();
  struct savewd wd;
  CHECK (mdp (d, &wd, true, m, 07777, NOUID, NOGID, false));
  CHECK_STR (err_text (), "");
}

TEST (fixup_foreign_dir_with_ancestors_cannot_change_permissions)
{
  char const *d = foreign_dir ();
  base_init ();
  mode_t m = perm (d);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp (d, &wd, true, m ^ 0001, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot change permissions of %s", d, EPERM));
  CHECK_INT (perm (d), m);
}

TEST (fixup_foreign_dir_with_ancestors_cannot_change_owner)
{
  char const *d = foreign_dir ();
  base_init ();
  err_begin ();
  struct savewd wd;
  CHECK (!mdp (d, &wd, true, 0755, 0777, geteuid (), NOGID, false));
  CHECK_STR (err_text (),
             diag ("cannot change owner and permissions of %s", d, EPERM));
}

TEST (fixup_foreign_dir_without_ancestors_reports_eexist)
{
  /* Without MAKE_ANCESTOR the fix-up failure is reported as the original
     mkdir failure.  */
  char const *d = foreign_dir ();
  base_init ();
  mode_t m = perm (d);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp (d, &wd, false, m ^ 0001, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", d, EEXIST));
}

TEST (fixup_existing_dir_owner_denied)
{
  base_init ();
  need_non_root ();
  make_dir ("d", 0755);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("d", &wd, true, 0755, 0777, geteuid () + 1, NOGID, false));
  CHECK_STR (err_text (),
             diag ("cannot change owner and permissions of %s", "d", EPERM));
  CHECK_INT (perm ("d"), 0755);
}

TEST (fixup_existing_dir_in_ancestor_chain)
{
  base_init ();
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  struct savewd wd;
  CHECK (mdp ("a/b", &wd, true, 0750, 0777, NOUID, NOGID, false));
  CHECK (cwd_is (in_base ("a")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("a/b"), 0750);
}

TEST (fixup_existing_symlink_to_inaccessible_dir_follows_by_name)
{
  /* DIR is an existing symlink to a mode-0000 directory: open and chdir
     both fail with EACCES, so it is fixed up by name -- with chmod, which
     follows the symlink (it was not just made, so mkdir_mode is -1 and
     lchmod, which fails on symlinks, is not used).  */
  base_init ();
  need_non_root ();
  make_dir ("d", 0000);
  CHECK (symlink ("d", "l") == 0);
  err_begin ();
  struct savewd wd;
  CHECK (mdp ("l", &wd, true, 0751, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), "");
  CHECK_INT (perm ("d"), 0751);
  CHECK (S_ISLNK (file_mode ("l")));
  CHECK (cwd_is (BASE));
  /* Same without MAKE_ANCESTOR.  */
  CHECK (chmod ("d", 0) == 0);
  CHECK (mdp ("l", &wd, false, 0705, 0777, NOUID, NOGID, false));
  CHECK_INT (perm ("d"), 0705);
}
