/* mkancesdirs.c (gnulib): failures and the forking mode -- which errno is
   reported (MAKE_DIR's when the chdir then fails with ENOENT, otherwise the
   chdir's), FILE left truncated at the failing component, O_NOFOLLOW only
   for directories MAKE_DIR just made, symlinked ancestors that already
   exist, and the -2 return when savewd delegates to a child.  */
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
  return mkdir (component, 0777);
}

/* Claims success but makes a symlink: the following chdir must refuse to
   follow it, since MAKE_DIR said it made a directory.  */
static int
mk_symlink (char const *file, char const *component, void *arg)
{
  (void) file; (void) arg;
  ncalls++;
  return symlink (".", component);
}

/* Always fails with EIO without touching the file system.  */
static int
mk_eio (char const *file, char const *component, void *arg)
{
  (void) file; (void) component; (void) arg;
  ncalls++;
  errno = EIO;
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
  /* mkdir ("a") fails with EACCES, chdir ("a") with ENOENT: the more
     useful EACCES is reported and FILE stays cut at the failure.  */
  base_init ();
  need_non_root ();
  make_dir ("ro", 0555);
  char file[] = "ro/a/b/c";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), -1);
  CHECK_ERRNO (EACCES);
  CHECK_STR (file, "ro/a");
  CHECK_INT (ncalls, 2);
  CHECK (cwd_is (in_base ("ro")));      /* left in the last entered dir */
  CHECK_INT (savewd_restore (&wd, 0), 0);
  savewd_finish (&wd);
}

TEST (err_first_component_failure_leaves_cwd)
{
  base_init ();
  need_non_root ();
  CHECK (chmod (".", 0500) == 0);
  char file[] = "a/b";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), -1);
  chmod (".", 0700);
  CHECK_ERRNO (EACCES);
  CHECK_STR (file, "a");
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, FD_STATE);       /* saved before the failed chdir */
  savewd_finish (&wd);
}

TEST (err_file_ancestor_is_enotdir)
{
  /* mkdir fails with EEXIST, chdir with ENOTDIR: ENOTDIR is reported.  */
  base_init ();
  make_dir ("a", 0755);
  write_file ("a/f", "", 0644);
  char file[] = "a/f/g/h";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_STR (file, "a/f");
  CHECK (cwd_is (in_base ("a")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (err_dangling_symlink_ancestor_reports_eexist)
{
  /* mkdir ("l") fails with EEXIST (l is a dangling symlink), chdir follows
     it and fails with ENOENT, so MAKE_DIR's EEXIST replaces ENOENT.  */
  base_init ();
  CHECK (symlink ("nowhere", "l") == 0);
  char file[] = "l/x";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), -1);
  CHECK_ERRNO (EEXIST);
  CHECK_STR (file, "l");
  CHECK (!exists ("nowhere"));
  savewd_finish (&wd);
}

TEST (err_unsearchable_existing_ancestor)
{
  base_init ();
  need_non_root ();
  make_dir ("a", 0644);
  char file[] = "a/b/c";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), -1);
  CHECK_ERRNO (EACCES);
  CHECK_STR (file, "a");
  CHECK (cwd_is (BASE));
  savewd_finish (&wd);
}

TEST (err_made_dir_is_entered_without_following_symlinks)
{
  base_init ();
  char file[] = "s/t";
  struct savewd wd;
  CHECK_INT (run (file, mk_symlink, &wd), -1);
  /* O_NOFOLLOW | O_DIRECTORY on a symlink: ENOTDIR on Linux.  */
  CHECK_ERRNO (ENOTDIR);
  CHECK_STR (file, "s");
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, INITIAL_STATE);  /* the open failed before saving */
}

TEST (err_existing_symlink_ancestor_is_followed)
{
  /* MAKE_DIR failed (EEXIST), so the existing name may be a symlink.  */
  base_init ();
  make_dir ("real", 0755);
  CHECK (symlink ("real", "l") == 0);
  char file[] = "l/x/y";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), 4);
  CHECK_STR (file, "l/x/y");
  CHECK (cwd_is (in_base ("real/x")));
  CHECK (S_ISDIR (file_mode (in_base ("real/x"))));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (err_make_dir_failure_ignored_when_chdir_works)
{
  base_init ();
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  char file[] = "a/b/c";
  struct savewd wd;
  CHECK_INT (run (file, mk_eio, &wd), 4);
  CHECK_INT (ncalls, 2);
  CHECK_STR (file, "a/b/c");
  CHECK (cwd_is (in_base ("a/b")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (err_make_dir_failure_reported_when_missing)
{
  base_init ();
  char file[] = "a/b";
  struct savewd wd;
  CHECK_INT (run (file, mk_eio, &wd), -1);
  CHECK_ERRNO (EIO);
  CHECK_STR (file, "a");
  CHECK_INT (ncalls, 1);
}

TEST (err_after_dotdot_reports_chdir_errno)
{
  /* "..": no MAKE_DIR, so a later failure is purely the chdir's.  */
  base_init ();
  make_dir ("a", 0755);
  write_file ("f", "", 0644);
  char file[] = "a/../f/x";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_STR (file, "a/../f");
  CHECK_INT (ncalls, 2);
  CHECK (cwd_is (BASE));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (err_wd_in_error_state_still_works)
{
  base_init ();
  char file[] = "a/b";
  struct savewd wd;
  wd.state = ERROR_STATE;
  wd.val.errnum = EIO;
  ncalls = 0;
  CHECK_INT (mkancesdirs (file, &wd, mk, NULL), 2);
  CHECK (cwd_is (in_base ("a")));
  CHECK_INT (wd.state, ERROR_STATE);
}

TEST (fork_unreadable_cwd_returns_minus_two_in_parent)
{
  base_init ();
  unreadable_cwd ();
  char file[] = "a/b/c";
  struct savewd wd;
  savewd_init (&wd);
  pid_t me = getpid ();
  ptrdiff_t r = mkancesdirs (file, &wd, mk, NULL);
  if (getpid () != me)
    {
      /* The child goes on: returns the prefix length from inside a/b.  */
      bool ok = r == 4 && strcmp (file, "a/b/c") == 0
                && cwd_is (in_base ("a/b")) && wd.state == FORKING_STATE
                && wd.val.child == 0;
      UNIT_EXIT (ok ? 8 : 1);
    }
  CHECK_INT (r, -2);
  CHECK_STR (file, "a/b/c");            /* FILE restored in the parent too */
  CHECK (cwd_is (BASE));
  CHECK (S_ISDIR (file_mode ("a")));    /* made before the fork */
  CHECK_INT (savewd_restore (&wd, 0), 8);
  CHECK (S_ISDIR (file_mode ("a/b")));  /* made by the child */
  savewd_finish (&wd);
}

TEST (fork_failure_continues_in_error_state)
{
  base_init ();
  unreadable_cwd ();
  forbid_fork ();
  char file[] = "a/b/c";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), 4);
  CHECK (cwd_is (in_base ("a/b")));
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), EAGAIN);
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (EAGAIN);
}

/* Claims to have made the directory but did not (it vanished at once, as
   when a racing process removes it).  */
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
  /* MAKE_DIR succeeded, so there is no MAKE_DIR error to substitute: the
     chdir's ENOENT is what is reported.  */
  base_init ();
  char file[] = "a/b";
  struct savewd wd;
  CHECK_INT (run (file, mk_lie, &wd), -1);
  CHECK_ERRNO (ENOENT);
  CHECK_STR (file, "a");
  CHECK_INT (ncalls, 1);
}

TEST (err_make_dir_eperm_replaces_enoent)
{
  /* Any MAKE_DIR errno (here EPERM, whose value is 1) replaces the chdir's
     ENOENT.  */
  base_init ();
  char file[] = "a/b";
  struct savewd wd;
  CHECK_INT (run (file, mk_eperm, &wd), -1);
  CHECK_ERRNO (EPERM);
  CHECK_STR (file, "a");
}

TEST (err_dotdot_after_made_dir_resets_nofollow)
{
  /* "n" is made (entered with O_NOFOLLOW), ".." is not made, so the
     existing symlink "l" after it is entered following symlinks.  */
  base_init ();
  make_dir ("real", 0755);
  CHECK (symlink ("real", "l") == 0);
  char file[] = "n/../l/x";
  struct savewd wd;
  CHECK_INT (run (file, mk, &wd), 7);
  CHECK_STR (file, "n/../l/x");
  CHECK_INT (ncalls, 2);                /* n and l; never ".." */
  CHECK (cwd_is (in_base ("real")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}
