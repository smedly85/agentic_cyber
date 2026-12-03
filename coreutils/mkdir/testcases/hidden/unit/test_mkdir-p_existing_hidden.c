/* mkdir-p.c (gnulib): make_dir_parents when DIR already exists (hidden dual
   of test_mkdir-p_existing.c) -- PRESERVE_EXISTING with and without
   MAKE_ANCESTOR, the stat check (directory, non-directory, dangling
   symlink, symlink loop -> "cannot stat"), and without PRESERVE_EXISTING
   the mode/ownership fix-up of the existing directory (by descriptor,
   after chdir, or by name) and its failure diagnostics.  */
#include "mkdir-p.c"
#include "unit.h"
#define MKDIRP_TEST_MDP
#include "test_mkdirp_util.h"

SIGNATURE (make_dir_parents, bool, char *, struct savewd *,
           int (*) (char const *, char const *, void *), void *, mode_t,
           void (*) (char const *, void *), mode_t, uid_t, gid_t, bool);

/* A root-owned directory this user cannot chmod (another one than the
   visible tests use, when there is one).  */
static char const *
foreign_dir (void)
{
  need_non_root ();
  static char const *const cand[] = { "/usr", "/etc", "/" };
  for (size_t i = 0; i < sizeof cand / sizeof *cand; i++)
    {
      struct stat st;
      if (stat (cand[i], &st) == 0 && S_ISDIR (st.st_mode)
          && st.st_uid != geteuid ())
        return cand[i];
    }
  SKIP ("no directory owned by another user");
}

/* ---- PRESERVE_EXISTING ---- */

TEST (preserve_existing_dir_with_ancestors_is_ok)
{
  base_init ();
  make_dir ("have", 0750);
  err_begin ();
  struct savewd wd;
  CHECK (mdp ("have", &wd, true, 0700, 0777, NOUID, NOGID, true));
  CHECK_INT (nann, 0);
  CHECK_INT (perm ("have"), 0750);
  CHECK_STR (err_text (), "");
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (preserve_existing_nested_dir)
{
  base_init ();
  make_dir ("e", 0755);
  make_dir ("e/f", 0750);
  make_dir ("e/f/g", 0701);
  struct savewd wd;
  CHECK (mdp ("e/f/g", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_INT (nann, 0);
  CHECK_INT (perm (in_base ("e/f/g")), 0701);
  CHECK (cwd_is (in_base ("e/f")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (preserve_existing_symlink_to_dir_is_ok)
{
  base_init ();
  make_dir ("target", 0700);
  CHECK (symlink ("target", "alias") == 0);
  struct savewd wd;
  CHECK (mdp ("alias", &wd, true, 0755, 0777, NOUID, NOGID, true));
  CHECK (S_ISLNK (file_mode ("alias")));
  CHECK_INT (perm ("target"), 0700);
}

TEST (preserve_existing_dir_without_ancestors_fails)
{
  base_init ();
  make_dir ("have", 0700);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("have", &wd, false, 0755, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "have", EEXIST));
  CHECK_INT (nann, 0);
  CHECK_INT (perm ("have"), 0700);
}

TEST (preserve_existing_file_fails)
{
  base_init ();
  write_file ("doc", "abc", 0600);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("doc", &wd, true, 0755, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "doc", EEXIST));
  CHECK (S_ISREG (file_mode ("doc")));
}

TEST (preserve_dangling_symlink_fails_with_eexist)
{
  base_init ();
  CHECK (symlink ("absent", "dang") == 0);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("dang", &wd, true, 0700, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "dang", EEXIST));
  CHECK (!exists ("absent"));
}

TEST (preserve_file_with_trailing_slash_fails_with_eexist)
{
  base_init ();
  write_file ("doc", "abc", 0600);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("doc//", &wd, true, 0755, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "doc//", EEXIST));
}

TEST (preserve_symlink_loop_cannot_stat)
{
  base_init ();
  CHECK (symlink ("ring2", "ring1") == 0);
  CHECK (symlink ("ring1", "ring2") == 0);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("ring1", &wd, true, 0700, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot stat %s", "ring1", ELOOP));
  CHECK_INT (nann, 0);
}

TEST (preserve_symlink_loop_nested_cannot_stat_full_name)
{
  base_init ();
  make_dir ("w", 0755);
  make_dir ("w/v", 0755);
  CHECK (symlink ("c2", "w/v/c1") == 0);
  CHECK (symlink ("c1", "w/v/c2") == 0);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("w/v/c1", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot stat %s", "w/v/c1", ELOOP));
}

TEST (preserve_unwritable_parent_reports_mkdir_errno)
{
  base_init ();
  need_non_root ();
  make_dir ("ro2", 0500);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("ro2/new", &wd, true, 0700, 0, NOUID, NOGID, true));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "ro2/new", EACCES));
  CHECK_STR (mdp_dir, "ro2/new");
}

/* ---- !PRESERVE_EXISTING: fix up the existing directory ---- */

TEST (fixup_existing_dir_mode)
{
  base_init ();
  make_dir ("ex", 0700);
  struct savewd wd;
  CHECK (mdp ("ex", &wd, true, 0751, 0777, NOUID, NOGID, false));
  CHECK_INT (perm ("ex"), 0751);
  CHECK_INT (nann, 0);
  CHECK (cwd_is (BASE));
  CHECK (!fd_open (3));
}

TEST (fixup_existing_dir_keeps_unmanaged_bits)
{
  base_init ();
  make_dir ("ex", 01750);
  struct savewd wd;
  CHECK (mdp ("ex", &wd, true, 0005, 0007, NOUID, NOGID, false));
  CHECK_INT (perm ("ex"), 01755);
}

TEST (fixup_existing_dir_without_ancestors_succeeds)
{
  base_init ();
  make_dir ("ex", 0700);
  err_begin ();
  struct savewd wd;
  CHECK (mdp ("ex", &wd, false, 0750, 0777, NOUID, NOGID, false));
  CHECK_INT (perm ("ex"), 0750);
  CHECK_STR (err_text (), "");
}

TEST (fixup_existing_symlink_follows_it)
{
  base_init ();
  make_dir ("real", 0700);
  CHECK (symlink ("real", "ln") == 0);
  struct savewd wd;
  CHECK (mdp ("ln", &wd, true, 0750, 0777, NOUID, NOGID, false));
  CHECK_INT (perm ("real"), 0750);
  CHECK (S_ISLNK (file_mode ("ln")));
}

TEST (fixup_existing_inaccessible_dir_by_name)
{
  base_init ();
  need_non_root ();
  make_dir ("shut", 0000);
  struct savewd wd;
  CHECK (mdp ("shut", &wd, true, 0700, 0777, NOUID, NOGID, false));
  CHECK_INT (perm ("shut"), 0700);
  CHECK (cwd_is (BASE));
}

TEST (fixup_existing_unreadable_dir_after_chdir)
{
  base_init ();
  need_non_root ();
  make_dir ("wx", 0300);
  struct savewd wd;
  CHECK (mdp ("wx", &wd, true, 0750, 0777, NOUID, NOGID, false));
  CHECK_INT (perm (in_base ("wx")), 0750);
  CHECK (cwd_is (in_base ("wx")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (fixup_existing_file_fails_with_eexist)
{
  base_init ();
  write_file ("doc", "z", 0600);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("doc", &wd, true, 0700, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "doc", EEXIST));
  CHECK_INT (perm ("doc"), 0600);
  CHECK (!fd_open (3));
}

TEST (fixup_dangling_symlink_fails_with_eexist)
{
  base_init ();
  CHECK (symlink ("void", "dl") == 0);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("dl", &wd, true, 0700, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "dl", EEXIST));
  CHECK (!exists ("void"));
}

TEST (fixup_foreign_dir_unchanged_mode_succeeds)
{
  char const *d = foreign_dir ();
  base_init ();
  mode_t m = perm (d);
  err_begin ();
  struct savewd wd;
  CHECK (mdp (d, &wd, false, m & 0777, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), "");
}

TEST (fixup_foreign_dir_with_ancestors_cannot_change_permissions)
{
  char const *d = foreign_dir ();
  base_init ();
  mode_t m = perm (d);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp (d, &wd, true, (m ^ 0010) & 0777, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot change permissions of %s", d, EPERM));
  CHECK_INT (perm (d), m);
}

TEST (fixup_foreign_dir_with_ancestors_cannot_change_owner)
{
  char const *d = foreign_dir ();
  base_init ();
  err_begin ();
  struct savewd wd;
  CHECK (!mdp (d, &wd, true, 0700, 0700, geteuid (), getegid (), false));
  CHECK_STR (err_text (),
             diag ("cannot change owner and permissions of %s", d, EPERM));
}

TEST (fixup_foreign_dir_without_ancestors_reports_eexist)
{
  char const *d = foreign_dir ();
  base_init ();
  mode_t m = perm (d);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp (d, &wd, false, (m ^ 0002) & 0777, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", d, EEXIST));
  CHECK_INT (perm (d), m);
}

TEST (fixup_existing_dir_owner_denied)
{
  base_init ();
  need_non_root ();
  make_dir ("mine", 0750);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("mine", &wd, true, 0700, 0777, geteuid () + 2, NOGID, false));
  CHECK_STR (err_text (),
             diag ("cannot change owner and permissions of %s", "mine", EPERM));
  CHECK_INT (perm ("mine"), 0750);
}

TEST (fixup_existing_dir_in_ancestor_chain)
{
  base_init ();
  make_dir ("h", 0755);
  make_dir ("h/i", 0755);
  make_dir ("h/i/j", 0700);
  struct savewd wd;
  CHECK (mdp ("h/i/j", &wd, true, 0705, 0777, NOUID, NOGID, false));
  CHECK (cwd_is (in_base ("h/i")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("h/i/j"), 0705);
}

TEST (fixup_existing_symlink_to_inaccessible_dir_follows_by_name)
{
  base_init ();
  need_non_root ();
  make_dir ("locked0", 0000);
  CHECK (symlink ("locked0", "sl") == 0);
  err_begin ();
  struct savewd wd;
  CHECK (mdp ("sl", &wd, true, 0715, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), "");
  CHECK_INT (perm ("locked0"), 0715);
  CHECK (S_ISLNK (file_mode ("sl")));
  CHECK (cwd_is (BASE));
  CHECK (chmod ("locked0", 0) == 0);
  CHECK (mdp ("sl", &wd, false, 0750, 0777, NOUID, NOGID, false));
  CHECK_INT (perm ("locked0"), 0750);
}
