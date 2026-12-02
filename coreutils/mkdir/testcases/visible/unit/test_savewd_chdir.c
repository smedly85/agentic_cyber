/* savewd.c (gnulib): savewd_chdir and savewd_restore -- every option
   combination (NOFOLLOW, SKIP_READABLE, OPEN_RESULT), EACCES fallbacks,
   state transitions, descriptor ownership, errno preservation, and the
   forking mode (child exit status, signal propagation, EINTR, aborts).  */
#include <config.h>
#include <unistd.h>
#ifdef UNIT_COVERAGE
extern void __gcov_dump (void);
# define _exit(s) (__gcov_dump (), _exit (s))
#endif
#include "savewd.c"
#undef _exit
#include "unit.h"
#include "test_mkdirp_util.h"

SIGNATURE (savewd_chdir, int, struct savewd *, char const *, int, int[2]);
SIGNATURE (savewd_restore, int, struct savewd *, int);

/* ---- savewd_chdir ---- */

TEST (chdir_plain_saves_then_changes)
{
  base_init ();
  make_dir ("d", 0755);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "d", 0, NULL), 0);
  CHECK (cwd_is (in_base ("d")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK (fd_is (wd.val.fd, BASE));
  /* Only the saved descriptor is open: chdir used no extra one.  */
  CHECK (!fd_open (wd.val.fd + 1));
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, FD_STATE);
  savewd_finish (&wd);
}

TEST (chdir_relative_chain_restores_to_original)
{
  base_init ();
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "a", 0, NULL), 0);
  CHECK_INT (savewd_chdir (&wd, "b", 0, NULL), 0);
  CHECK (cwd_is (in_base ("a/b")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (cwd_is (BASE));
  /* Restoring again in FD_STATE is a no-op.  */
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, FD_STATE);
  savewd_finish (&wd);
}

TEST (chdir_missing_dir_fails_after_saving)
{
  base_init ();
  struct savewd wd;
  savewd_init (&wd);
  errno = 0;
  CHECK_INT (savewd_chdir (&wd, "nope", 0, NULL), -1);
  CHECK_ERRNO (ENOENT);
  CHECK (cwd_is (BASE));
  /* The working directory was saved before chdir was attempted.  */
  CHECK_INT (wd.state, FD_STATE);
  savewd_finish (&wd);
}

TEST (chdir_into_file_is_enotdir)
{
  write_file ("f", "", 0644);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "f", 0, NULL), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_INT (wd.state, FD_STATE);
  savewd_finish (&wd);
}

TEST (chdir_follows_symlink_by_default)
{
  base_init ();
  make_dir ("d", 0755);
  CHECK (symlink ("d", "l") == 0);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "l", 0, NULL), 0);
  CHECK (cwd_is (in_base ("d")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (chdir_nofollow_rejects_symlink_before_saving)
{
  base_init ();
  make_dir ("d", 0755);
  CHECK (symlink ("d", "l") == 0);
  struct savewd wd;
  savewd_init (&wd);
  errno = 0;
  CHECK_INT (savewd_chdir (&wd, "l", SAVEWD_CHDIR_NOFOLLOW, NULL), -1);
  /* Linux: O_NOFOLLOW | O_DIRECTORY on a symlink fails with ENOTDIR.  */
  CHECK_ERRNO (ENOTDIR);
  CHECK (cwd_is (BASE));
  /* The open failed, so savewd_save was never reached.  */
  CHECK_INT (wd.state, INITIAL_STATE);
  CHECK (!fd_open (3));
}

TEST (chdir_nofollow_dir_uses_fchdir_and_closes)
{
  base_init ();
  make_dir ("d", 0755);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "d", SAVEWD_CHDIR_NOFOLLOW, NULL), 0);
  CHECK (cwd_is (in_base ("d")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  /* The temporary descriptor for "d" was closed; only the saved one stays.  */
  for (int fd = 3; fd < 20; fd++)
    if (fd != wd.val.fd)
      CHECK (!fd_open (fd));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (chdir_nofollow_unsearchable_dir_keeps_errno)
{
  /* "d" is readable but not searchable: the open works, fchdir fails with
     EACCES, and closing the descriptor does not clobber errno.  */
  base_init ();
  need_non_root ();
  make_dir ("d", 0644);
  struct savewd wd;
  savewd_init (&wd);
  errno = 0;
  CHECK_INT (savewd_chdir (&wd, "d", SAVEWD_CHDIR_NOFOLLOW, NULL), -1);
  CHECK_ERRNO (EACCES);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, FD_STATE);
  for (int fd = 3; fd < 20; fd++)
    if (fd != wd.val.fd)
      CHECK (!fd_open (fd));
  savewd_finish (&wd);
}

TEST (chdir_open_result_returns_descriptor)
{
  base_init ();
  make_dir ("d", 0755);
  struct savewd wd;
  savewd_init (&wd);
  int r[2] = { -7, -7 };
  CHECK_INT (savewd_chdir (&wd, "d", 0, r), 0);
  CHECK (cwd_is (in_base ("d")));
  /* The descriptor belongs to the caller now: still open, names "d".  */
  CHECK (fd_open (r[0]));
  CHECK (fd_is (r[0], in_base ("d")));
  CHECK (r[0] != wd.val.fd);
  close (r[0]);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (chdir_open_result_missing_records_errno)
{
  struct savewd wd;
  savewd_init (&wd);
  int r[2] = { 99, 99 };
  CHECK_INT (savewd_chdir (&wd, "missing", 0, r), -1);
  CHECK_ERRNO (ENOENT);
  CHECK_INT (r[0], -1);
  CHECK_INT (r[1], ENOENT);
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (chdir_open_result_on_file_is_enotdir)
{
  write_file ("f", "x", 0644);
  struct savewd wd;
  savewd_init (&wd);
  int r[2];
  CHECK_INT (savewd_chdir (&wd, "f", 0, r), -1);
  CHECK_INT (r[0], -1);
  CHECK_INT (r[1], ENOTDIR);
  CHECK_ERRNO (ENOTDIR);
}

TEST (chdir_open_result_nofollow_symlink)
{
  make_dir ("d", 0755);
  CHECK (symlink ("d", "l") == 0);
  struct savewd wd;
  savewd_init (&wd);
  int r[2];
  CHECK_INT (savewd_chdir (&wd, "l", SAVEWD_CHDIR_NOFOLLOW, r), -1);
  CHECK_INT (r[0], -1);
  CHECK_INT (r[1], ENOTDIR);       /* O_DIRECTORY | O_NOFOLLOW on Linux */
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (chdir_unreadable_dir_falls_back_to_chdir)
{
  /* open fails with EACCES, which is not an error: chdir by name.  */
  base_init ();
  need_non_root ();
  make_dir ("d", 0111);
  struct savewd wd;
  savewd_init (&wd);
  int r[2] = { 5, 5 };
  CHECK_INT (savewd_chdir (&wd, "d", SAVEWD_CHDIR_SKIP_READABLE, r), 0);
  CHECK_INT (r[0], -1);
  CHECK_INT (r[1], EACCES);
  CHECK (cwd_is (in_base ("d")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  savewd_restore (&wd, 0);
  CHECK (cwd_is (BASE));
  savewd_finish (&wd);
}

TEST (chdir_unreadable_nofollow_without_result)
{
  base_init ();
  need_non_root ();
  make_dir ("d", 0111);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "d", SAVEWD_CHDIR_NOFOLLOW, NULL), 0);
  CHECK (cwd_is (in_base ("d")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (chdir_inaccessible_dir_fails_with_eacces)
{
  base_init ();
  need_non_root ();
  make_dir ("d", 0000);
  struct savewd wd;
  savewd_init (&wd);
  int r[2];
  CHECK_INT (savewd_chdir (&wd, "d", 0, r), -1);
  CHECK_ERRNO (EACCES);
  CHECK_INT (r[0], -1);
  CHECK_INT (r[1], EACCES);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, FD_STATE);
  savewd_finish (&wd);
}

TEST (chdir_skip_readable_does_not_chdir)
{
  base_init ();
  make_dir ("d", 0755);
  struct savewd wd;
  savewd_init (&wd);
  int r[2];
  CHECK_INT (savewd_chdir (&wd, "d", SAVEWD_CHDIR_SKIP_READABLE, r), 0);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, INITIAL_STATE);   /* nothing saved, nothing to restore */
  CHECK (fd_is (r[0], in_base ("d")));
  close (r[0]);
  CHECK_INT (savewd_restore (&wd, 0), 0);
}

TEST (chdir_skip_readable_nofollow_closes_descriptor)
{
  base_init ();
  make_dir ("d", 0755);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "d",
                           SAVEWD_CHDIR_SKIP_READABLE | SAVEWD_CHDIR_NOFOLLOW,
                           NULL), 0);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, INITIAL_STATE);
  CHECK (!fd_open (3));
}

TEST (chdir_skip_readable_without_open_is_plain_chdir)
{
  /* SKIP_READABLE alone opens nothing (no OPEN_RESULT, no NOFOLLOW), so it
     cannot know the directory is readable: it chdirs.  */
  base_init ();
  make_dir ("d", 0755);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "d", SAVEWD_CHDIR_SKIP_READABLE, NULL), 0);
  CHECK (cwd_is (in_base ("d")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (chdir_in_error_state_still_changes_dir)
{
  base_init ();
  make_dir ("d", 0755);
  struct savewd wd;
  wd.state = ERROR_STATE;
  wd.val.errnum = EIO;
  CHECK_INT (savewd_chdir (&wd, "d", 0, NULL), 0);
  CHECK (cwd_is (in_base ("d")));
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), EIO);
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (EIO);
  CHECK (cwd_is (in_base ("d")));
}

TEST (chdir_in_final_state_still_changes_dir)
{
  base_init ();
  make_dir ("d", 0755);
  struct savewd wd;
  savewd_init (&wd);
  savewd_finish (&wd);
  CHECK_INT (savewd_chdir (&wd, "d", 0, NULL), 0);
  CHECK (cwd_is (in_base ("d")));
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (savewd_errno (&wd), 0);
}

TEST (chdir_after_fork_failure_runs_in_error_state)
{
  /* "." is unreadable and fork fails: savewd_save records EAGAIN, but
     savewd_chdir still changes directory; restoring then fails.  */
  base_init ();
  make_dir ("d", 0755);
  unreadable_cwd ();
  forbid_fork ();
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "d", 0, NULL), 0);
  CHECK (cwd_is (in_base ("d")));
  CHECK_INT (wd.state, ERROR_STATE);
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (EAGAIN);
}

TEST (chdir_unreadable_cwd_forks)
{
  base_init ();
  make_dir ("d", 0755);
  unreadable_cwd ();
  struct savewd wd;
  savewd_init (&wd);
  pid_t me = getpid ();
  int r = savewd_chdir (&wd, "d", 0, NULL);
  if (getpid () != me)
    {
      /* The child does the work: chdir succeeded, still FORKING, child 0.  */
      bool ok = r == 0 && cwd_is (in_base ("d")) && wd.state == FORKING_STATE
                && wd.val.child == 0;
      UNIT_EXIT (ok ? 3 : 1);
    }
  CHECK_INT (r, -2);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK (wd.val.child > 0);
  CHECK_INT (savewd_restore (&wd, 0), 3);
  CHECK_INT (wd.val.child, -1);
  savewd_finish (&wd);
}

TEST (chdir_fork_parent_closes_open_result)
{
  /* With OPEN_RESULT the parent closes the descriptor it opened (its
     contents are then indeterminate); the child keeps and uses it.  */
  base_init ();
  make_dir ("d", 0755);
  unreadable_cwd ();
  struct savewd wd;
  savewd_init (&wd);
  pid_t me = getpid ();
  int r[2] = { -9, -9 };
  int res = savewd_chdir (&wd, "d", SAVEWD_CHDIR_NOFOLLOW, r);
  if (getpid () != me)
    {
      bool ok = res == 0 && fd_open (r[0]) && fd_is (r[0], in_base ("d"))
                && cwd_is (in_base ("d"));
      UNIT_EXIT (ok ? 4 : 1);
    }
  CHECK_INT (res, -2);
  CHECK (r[0] >= 0);
  CHECK (!fd_open (r[0]));
  CHECK_INT (savewd_restore (&wd, 0), 4);
}

TEST (chdir_in_forking_child_state)
{
  base_init ();
  make_dir ("d", 0755);
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = 0;
  CHECK_INT (savewd_chdir (&wd, "d", 0, NULL), 0);
  CHECK (cwd_is (in_base ("d")));
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK_INT (wd.val.child, 0);
}

TEST (chdir_in_forking_parent_aborts)
{
  /* Misuse: the parent must not chdir while a child does the work.  */
  make_dir ("d", 0755);
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = 31337;
  CHECK_SIGNAL (SIGABRT, savewd_chdir (&wd, "d", 0, NULL));
}

/* ---- savewd_restore ---- */

TEST (restore_initial_and_fd_states_are_noops)
{
  base_init ();
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_restore (&wd, 9), 0);
  CHECK_INT (wd.state, INITIAL_STATE);
  savewd_save (&wd);
  CHECK_INT (savewd_restore (&wd, 9), 0);
  CHECK_INT (wd.state, FD_STATE);
  CHECK (cwd_is (BASE));
  savewd_finish (&wd);
}

TEST (restore_fchdir_failure_becomes_error_state)
{
  /* The original directory loses search permission: fchdir fails, the saved
     descriptor is closed and the error sticks.  */
  base_init ();
  need_non_root ();
  make_dir ("d", 0755);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "d", 0, NULL), 0);
  int fd = wd.val.fd;
  CHECK (chmod (BASE, 0600) == 0);
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (EACCES);
  chmod (BASE, 0700);
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), EACCES);
  CHECK (!fd_open (fd));
  CHECK (cwd_is (in_base ("d")));
  /* Every later restore reports the same error.  */
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (EACCES);
  savewd_finish (&wd);
  CHECK_INT (savewd_errno (&wd), EACCES);
}

TEST (restore_closed_saved_descriptor_is_ebadf)
{
  base_init ();
  make_dir ("d", 0755);
  struct savewd wd;
  savewd_init (&wd);
  savewd_chdir (&wd, "d", 0, NULL);
  close (wd.val.fd);
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (EBADF);
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), EBADF);
}

TEST (restore_error_state_sets_errno)
{
  struct savewd wd;
  wd.state = ERROR_STATE;
  wd.val.errnum = ENAMETOOLONG;
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (ENAMETOOLONG);
  CHECK_INT (wd.state, ERROR_STATE);
}

TEST (restore_forking_without_child_returns_zero)
{
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = -1;
  CHECK_INT (savewd_restore (&wd, 17), 0);
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK_INT (wd.val.child, -1);
}

TEST (restore_in_child_exits_with_status)
{
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = 0;
  CHECK_EXITS (42, savewd_restore (&wd, 42));
  CHECK_EXITS (0, savewd_restore (&wd, 0));
  CHECK_EXITS (1, savewd_restore (&wd, 1));
}

TEST (restore_waits_for_child_and_returns_status)
{
  fflush (NULL);
  pid_t c = fork ();
  if (c == 0)
    {
      usleep (50000);
      UNIT_EXIT (5);
    }
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = c;
  CHECK_INT (savewd_restore (&wd, 0), 5);
  CHECK_INT (wd.val.child, -1);
  CHECK_INT (wd.state, FORKING_STATE);
  errno = 0;
  CHECK_INT (waitpid (c, NULL, WNOHANG), -1);     /* reaped */
  CHECK_ERRNO (ECHILD);
}

TEST (restore_child_success_is_zero)
{
  fflush (NULL);
  pid_t c = fork ();
  if (c == 0)
    UNIT_EXIT (0);
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = c;
  CHECK_INT (savewd_restore (&wd, 99), 0);
}

static void
restore_killed_child (void)
{
  fflush (NULL);
  pid_t c = fork ();
  if (c == 0)
    {
      signal (SIGUSR1, SIG_DFL);
      raise (SIGUSR1);
      UNIT_EXIT (0);
    }
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = c;
  savewd_restore (&wd, 0);
}

TEST (restore_reraises_child_signal)
{
  /* The child died of SIGUSR1: the parent raises the same signal.  */
  CHECK_SIGNAL (SIGUSR1, restore_killed_child ());
}

static volatile sig_atomic_t usr1_seen;
static void on_usr1 (int s) { (void) s; usr1_seen = 1; }

TEST (restore_child_signal_caught_by_parent_returns_zero)
{
  /* If the parent survives the re-raised signal (it handles it), the
     signal's "exit status" WEXITSTATUS is 0, so restore reports success.  */
  signal (SIGUSR1, on_usr1);
  fflush (NULL);
  pid_t c = fork ();
  if (c == 0)
    {
      signal (SIGUSR1, SIG_DFL);
      raise (SIGUSR1);
      UNIT_EXIT (0);
    }
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = c;
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (usr1_seen);
  CHECK_INT (wd.val.child, -1);
}

static volatile sig_atomic_t alarms;
static void on_alarm (int s) { (void) s; alarms++; }

TEST (restore_retries_waitpid_after_eintr)
{
  struct sigaction sa;
  memset (&sa, 0, sizeof sa);
  sa.sa_handler = on_alarm;          /* no SA_RESTART: waitpid gets EINTR */
  sigaction (SIGALRM, &sa, NULL);
  fflush (NULL);
  pid_t c = fork ();
  if (c == 0)
    {
      usleep (400000);
      UNIT_EXIT (6);
    }
  struct itimerval it = { { 0, 0 }, { 0, 100000 } };
  setitimer (ITIMER_REAL, &it, NULL);
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = c;
  CHECK_INT (savewd_restore (&wd, 0), 6);
  CHECK (alarms >= 1);
  CHECK_INT (wd.val.child, -1);
}

TEST (restore_waitpid_error_aborts)
{
  /* waitpid fails with ECHILD (not our child): assure (errno == EINTR).  */
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = 1;
  CHECK_SIGNAL (SIGABRT, savewd_restore (&wd, 0));
}

TEST (restore_final_or_invalid_state_aborts)
{
  struct savewd wd;
  savewd_init (&wd);
  savewd_finish (&wd);
  CHECK_SIGNAL (SIGABRT, savewd_restore (&wd, 0));
  wd.state = FINAL_STATE + 3;
  CHECK_SIGNAL (SIGABRT, savewd_restore (&wd, 0));
}
