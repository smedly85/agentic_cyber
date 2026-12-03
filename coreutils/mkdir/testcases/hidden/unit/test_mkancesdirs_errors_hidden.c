/* mkancesdirs.c (gnulib): failures and the forking mode (hidden dual of
   test_mkancesdirs_errors.c) -- which errno is reported (MAKE_DIR's when
   the chdir then fails with ENOENT, otherwise the chdir's), FILE left
   truncated at the failing component, O_NOFOLLOW only for directories
   MAKE_DIR just made, symlinked ancestors that already exist, and the -2
   return when savewd delegates to a child.  */
#include "mkancesdirs.c"
#include "unit.h"
#include "test_mkdirp_util.h"

SIGNATURE (mkancesdirs, ptrdiff_t, char *, struct savewd *,
           int (*) (char const *, char const *, void *), void *);

static int ncalls;

static int
mk (char const *file, char const *component, void *arg)
{
  (void) file; (void) arg;
  ncalls++;
  return mkdir (component, 0700);
}

/* Claims success but makes a symlink (to the parent).  */
static int
mk_symlink (char const *file, char const *component, void *arg)
{
  (void) file; (void) arg;
  ncalls++;
  return symlink ("..", component);
}

/* Always fails with ENOSPC without touching the file system.  */
static int
mk_enospc (char const *file, char const *component, void *arg)
{
  (void) file; (void) component; (void) arg;
  ncalls++;
  errno = ENOSPC;
  return -1;
}

static ptrdiff_t
run (char *file, int (*make) (char const *, char const *, void *),
     struct savewd *wd)
{
  savewd_init (wd);
  ncalls = 0;
  errno = 0;
  return mkancesdirs (file, wd, make, NULL);
}

TEST (err_unwritable_parent_reports_make_dir_errno)
{
  base_init ();
  need_non_root ();
  make_dir ("sealed", 0500);
  char file[] = "sealed/m/n/o";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), -1);
  CHECK_ERRNO (EACCES);
  CHECK_STR (file, "sealed/m");
  CHECK_INT (ncalls, 2);
  CHECK (cwd_is (in_base ("sealed")));
  CHECK_INT (savewd_restore (&wd, 0), 0);
  savewd_finish (&wd);
}

TEST (err_first_component_failure_leaves_cwd)
{
  base_init ();
  need_non_root ();
  CHECK (chmod (".", 0555) == 0);
  char file[] = "first/second/third";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), -1);
  chmod (".", 0700);
  CHECK_ERRNO (EACCES);
  CHECK_STR (file, "first");
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, FD_STATE);
  savewd_finish (&wd);
}

TEST (err_file_ancestor_is_enotdir)
{
  base_init ();
  make_dir ("p", 0755);
  make_dir ("p/q", 0700);
  write_file ("p/q/f", "file", 0600);
  char file[] = "p/q/f/g";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_STR (file, "p/q/f");
  CHECK (cwd_is (in_base ("p/q")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (err_dangling_symlink_ancestor_reports_eexist)
{
  base_init ();
  CHECK (symlink ("gone", "dl") == 0);
  char file[] = "dl/a/b";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), -1);
  CHECK_ERRNO (EEXIST);
  CHECK_STR (file, "dl");
  CHECK (!exists ("gone"));
  savewd_finish (&wd);
}

TEST (err_unsearchable_existing_ancestor)
{
  base_init ();
  need_non_root ();
  make_dir ("nx", 0600);
  char file[] = "nx/b";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), -1);
  CHECK_ERRNO (EACCES);
  CHECK_STR (file, "nx");
  CHECK (cwd_is (BASE));
  savewd_finish (&wd);
}

TEST (err_made_dir_is_entered_without_following_symlinks)
{
  base_init ();
  char file[] = "lnk/deep/x";
  struct savewd wd;
  CHECK_INT (run (file, mk_symlink, &wd), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_STR (file, "lnk");
  CHECK_INT (ncalls, 1);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (err_existing_symlink_ancestor_is_followed)
{
  base_init ();
  make_dir ("realdir", 0700);
  CHECK (symlink ("realdir", "ptr") == 0);
  char file[] = "ptr/k/l/m";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), 8);
  CHECK_STR (file, "ptr/k/l/m");
  CHECK (cwd_is (in_base ("realdir/k/l")));
  CHECK (S_ISDIR (file_mode (in_base ("realdir/k"))));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (err_make_dir_failure_ignored_when_chdir_works)
{
  base_init ();
  make_dir ("u", 0755);
  make_dir ("u/v", 0755);
  make_dir ("u/v/w", 0700);
  char file[] = "u/v/w/x";
  struct savewd wd;
  CHECK_INT (run (file, mk_enospc, &wd), 6);
  CHECK_INT (ncalls, 3);
  CHECK_STR (file, "u/v/w/x");
  CHECK (cwd_is (in_base ("u/v/w")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (err_make_dir_failure_reported_when_missing)
{
  base_init ();
  make_dir ("have", 0755);
  char file[] = "have/only/x";
  struct savewd wd;
  CHECK_INT (run (file, mk_enospc, &wd), -1);
  CHECK_ERRNO (ENOSPC);
  CHECK_STR (file, "have/only");
  CHECK_INT (ncalls, 2);
}

TEST (err_after_dotdot_reports_chdir_errno)
{
  base_init ();
  make_dir ("a2", 0700);
  write_file ("f2", "two", 0600);
  char file[] = "a2/../f2/x/y";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_STR (file, "a2/../f2");
  CHECK_INT (ncalls, 2);
  CHECK (cwd_is (BASE));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (err_wd_in_error_state_still_works)
{
  base_init ();
  char file[] = "k/m/n";
  struct savewd wd;
  wd.state = ERROR_STATE;
  wd.val.errnum = ENOSPC;
  ncalls = 0;
  CHECK_INT (mkancesdirs (file, &wd, mk, NULL), 4);
  CHECK_INT (ncalls, 2);
  CHECK (cwd_is (in_base ("k/m")));
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), ENOSPC);
}

TEST (fork_unreadable_cwd_returns_minus_two_in_parent)
{
  base_init ();
  unreadable_cwd ();
  char file[] = "g/h/i/j";
  struct savewd wd;
  savewd_init (&wd);
  pid_t me = getpid ();
  ptrdiff_t r = mkancesdirs (file, &wd, mk, NULL);
  if (getpid () != me)
    {
      bool ok = r == 6 && strcmp (file, "g/h/i/j") == 0
                && cwd_is (in_base ("g/h/i")) && wd.state == FORKING_STATE
                && wd.val.child == 0;
      UNIT_EXIT (ok ? 9 : 1);
    }
  CHECK_INT (r, -2);
  CHECK_STR (file, "g/h/i/j");
  CHECK (cwd_is (BASE));
  CHECK (S_ISDIR (file_mode ("g")));
  CHECK_INT (savewd_restore (&wd, 0), 9);
  CHECK (S_ISDIR (file_mode ("g/h/i")));
  CHECK (!exists ("g/h/i/j"));
  savewd_finish (&wd);
}

TEST (fork_failure_continues_in_error_state)
{
  base_init ();
  unreadable_cwd ();
  forbid_fork ();
  char file[] = "s/t/u/v";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), 6);
  CHECK (cwd_is (in_base ("s/t/u")));
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), EAGAIN);
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (EAGAIN);
}

static int
mk_lie (char const *file, char const *component, void *arg)
{
  (void) file; (void) component; (void) arg;
  ncalls++;
  return 0;
}

static int
mk_eperm (char const *file, char const *component, void *arg)
{
  (void) file; (void) component; (void) arg;
  ncalls++;
  errno = EPERM;
  return -1;
}

TEST (err_made_dir_vanished_reports_chdir_enoent)
{
  base_init ();
  char file[] = "ghost/x/y";
  struct savewd wd;
  CHECK_INT (run (file, mk_lie, &wd), -1);
  CHECK_ERRNO (ENOENT);
  CHECK_STR (file, "ghost");
  CHECK_INT (ncalls, 1);
  CHECK (!exists ("ghost"));
}

TEST (err_make_dir_eperm_replaces_enoent)
{
  base_init ();
  make_dir ("ok", 0700);
  char file[] = "ok/perm/x";
  struct savewd wd;
  CHECK_INT (run (file, mk_eperm, &wd), -1);
  CHECK_ERRNO (EPERM);
  CHECK_STR (file, "ok/perm");
  CHECK_INT (ncalls, 2);
}

TEST (err_dotdot_after_made_dir_resets_nofollow)
{
  base_init ();
  make_dir ("tgt", 0700);
  CHECK (symlink ("tgt", "ln") == 0);
  char file[] = "new/../ln/x";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), 10);
  CHECK_STR (file, "new/../ln/x");
  CHECK_INT (ncalls, 2);                /* new and ln; never ".." */
  CHECK (cwd_is (in_base ("tgt")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK (S_ISDIR (file_mode ("new")));
}
