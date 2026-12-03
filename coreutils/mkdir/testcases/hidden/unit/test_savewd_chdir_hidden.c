/* savewd.c (gnulib): savewd_chdir and savewd_restore (hidden dual of
   test_savewd_chdir.c) -- every option combination (NOFOLLOW,
   SKIP_READABLE, OPEN_RESULT), EACCES fallbacks, state transitions,
   descriptor ownership, errno preservation, and the forking mode (child
   exit status, signal propagation, EINTR, aborts).  */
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
  make_dir ("sub1", 0700);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "sub1", 0, NULL), 0);
  CHECK (cwd_is (in_base ("sub1")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK (fd_is (wd.val.fd, BASE));
  CHECK (!fd_open (wd.val.fd + 1));
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, FD_STATE);
  savewd_finish (&wd);
}

TEST (chdir_relative_chain_restores_to_original)
{
  base_init ();
  make_dir ("a1", 0755);
  make_dir ("a1/b1", 0711);
  make_dir ("a1/b1/c1", 0700);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "a1", 0, NULL), 0);
  CHECK_INT (savewd_chdir (&wd, "b1", 0, NULL), 0);
  CHECK_INT (savewd_chdir (&wd, "c1", 0, NULL), 0);
  CHECK (cwd_is (in_base ("a1/b1/c1")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (cwd_is (BASE));
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, FD_STATE);
  savewd_finish (&wd);
}

TEST (chdir_missing_dir_fails_after_saving)
{
  base_init ();
  make_dir ("p", 0700);
  struct savewd wd;
  savewd_init (&wd);
  errno = 0;
  CHECK_INT (savewd_chdir (&wd, "p/absent", 0, NULL), -1);
  CHECK_ERRNO (ENOENT);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, FD_STATE);
  savewd_finish (&wd);
}

TEST (chdir_into_file_is_enotdir)
{
  write_file ("notes", "n\n", 0600);
  struct savewd wd;
  savewd_init (&wd);
  errno = 0;
  CHECK_INT (savewd_chdir (&wd, "notes", 0, NULL), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_INT (wd.state, FD_STATE);
  savewd_finish (&wd);
}

TEST (chdir_follows_symlink_by_default)
{
  base_init ();
  make_dir ("tgt", 0700);
  CHECK (symlink ("tgt", "ptr") == 0);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "ptr", 0, NULL), 0);
  CHECK (cwd_is (in_base ("tgt")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (chdir_nofollow_rejects_symlink_before_saving)
{
  base_init ();
  make_dir ("tgt", 0700);
  CHECK (symlink ("tgt", "ptr") == 0);
  struct savewd wd;
  savewd_init (&wd);
  errno = 0;
  CHECK_INT (savewd_chdir (&wd, "ptr", SAVEWD_CHDIR_NOFOLLOW, NULL), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, INITIAL_STATE);
  CHECK (!fd_open (3));
}

TEST (chdir_nofollow_dir_uses_fchdir_and_closes)
{
  base_init ();
  make_dir ("nf", 0711);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "nf", SAVEWD_CHDIR_NOFOLLOW, NULL), 0);
  CHECK (cwd_is (in_base ("nf")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  for (int fd = 3; fd < 24; fd++)
    if (fd != wd.val.fd)
      CHECK (!fd_open (fd));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (chdir_nofollow_unsearchable_dir_keeps_errno)
{
  base_init ();
  need_non_root ();
  make_dir ("ro", 0400);
  struct savewd wd;
  savewd_init (&wd);
  errno = 0;
  CHECK_INT (savewd_chdir (&wd, "ro", SAVEWD_CHDIR_NOFOLLOW, NULL), -1);
  CHECK_ERRNO (EACCES);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, FD_STATE);
  for (int fd = 3; fd < 24; fd++)
    if (fd != wd.val.fd)
      CHECK (!fd_open (fd));
  savewd_finish (&wd);
}

TEST (chdir_open_result_returns_descriptor)
{
  base_init ();
  make_dir ("od", 0700);
  struct savewd wd;
  savewd_init (&wd);
  int r[2] = { -3, -3 };
  CHECK_INT (savewd_chdir (&wd, "od", 0, r), 0);
  CHECK (cwd_is (in_base ("od")));
  CHECK (fd_open (r[0]));
  CHECK (fd_is (r[0], in_base ("od")));
  CHECK (r[0] != wd.val.fd);
  close (r[0]);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (chdir_open_result_missing_records_errno)
{
  struct savewd wd;
  savewd_init (&wd);
  int r[2] = { 42, 42 };
  errno = 0;
  CHECK_INT (savewd_chdir (&wd, "nothing/here", 0, r), -1);
  CHECK_ERRNO (ENOENT);
  CHECK_INT (r[0], -1);
  CHECK_INT (r[1], ENOENT);
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (chdir_open_result_on_file_is_enotdir)
{
  write_file ("blob", "bytes", 0600);
  struct savewd wd;
  savewd_init (&wd);
  int r[2] = { 6, 6 };
  errno = 0;
  CHECK_INT (savewd_chdir (&wd, "blob", SAVEWD_CHDIR_SKIP_READABLE, r), -1);
  CHECK_INT (r[0], -1);
  CHECK_INT (r[1], ENOTDIR);
  CHECK_ERRNO (ENOTDIR);
}

TEST (chdir_open_result_nofollow_symlink)
{
  make_dir ("tgt", 0700);
  CHECK (symlink ("tgt", "ptr") == 0);
  struct savewd wd;
  savewd_init (&wd);
  int r[2] = { 0, 0 };
  CHECK_INT (savewd_chdir (&wd, "ptr", SAVEWD_CHDIR_NOFOLLOW, r), -1);
  CHECK_INT (r[0], -1);
  CHECK_INT (r[1], ENOTDIR);
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (chdir_unreadable_dir_falls_back_to_chdir)
{
  base_init ();
  need_non_root ();
  make_dir ("wx", 0300);
  struct savewd wd;
  savewd_init (&wd);
  int r[2] = { 8, 8 };
  CHECK_INT (savewd_chdir (&wd, "wx", SAVEWD_CHDIR_SKIP_READABLE, r), 0);
  CHECK_INT (r[0], -1);
  CHECK_INT (r[1], EACCES);
  CHECK (cwd_is (in_base ("wx")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  savewd_restore (&wd, 0);
  CHECK (cwd_is (BASE));
  savewd_finish (&wd);
}

TEST (chdir_unreadable_nofollow_without_result)
{
  base_init ();
  need_non_root ();
  make_dir ("xo", 0100);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "xo", SAVEWD_CHDIR_NOFOLLOW, NULL), 0);
  CHECK (cwd_is (in_base ("xo")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (chdir_inaccessible_dir_fails_with_eacces)
{
  base_init ();
  need_non_root ();
  make_dir ("wo", 0200);
  struct savewd wd;
  savewd_init (&wd);
  int r[2];
  errno = 0;
  CHECK_INT (savewd_chdir (&wd, "wo", SAVEWD_CHDIR_NOFOLLOW, r), -1);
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
  make_dir ("rx", 0500);
  struct savewd wd;
  savewd_init (&wd);
  int r[2];
  CHECK_INT (savewd_chdir (&wd, "rx", SAVEWD_CHDIR_SKIP_READABLE, r), 0);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, INITIAL_STATE);
  CHECK (fd_is (r[0], in_base ("rx")));
  close (r[0]);
  CHECK_INT (savewd_restore (&wd, 0), 0);
}

TEST (chdir_skip_readable_nofollow_closes_descriptor)
{
  base_init ();
  make_dir ("rx", 0500);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "rx",
                           SAVEWD_CHDIR_NOFOLLOW | SAVEWD_CHDIR_SKIP_READABLE,
                           NULL), 0);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, INITIAL_STATE);
  for (int fd = 3; fd < 24; fd++)
    CHECK (!fd_open (fd));
}

TEST (chdir_skip_readable_without_open_is_plain_chdir)
{
  base_init ();
  make_dir ("rwx", 0700);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "rwx", SAVEWD_CHDIR_SKIP_READABLE, NULL), 0);
  CHECK (cwd_is (in_base ("rwx")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (chdir_in_error_state_still_changes_dir)
{
  base_init ();
  make_dir ("e", 0700);
  struct savewd wd;
  wd.state = ERROR_STATE;
  wd.val.errnum = ENOSPC;
  CHECK_INT (savewd_chdir (&wd, "e", SAVEWD_CHDIR_NOFOLLOW, NULL), 0);
  CHECK (cwd_is (in_base ("e")));
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), ENOSPC);
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (ENOSPC);
  CHECK (cwd_is (in_base ("e")));
}

TEST (chdir_in_final_state_still_changes_dir)
{
  base_init ();
  make_dir ("f", 0700);
  make_dir ("f/g", 0700);
  struct savewd wd;
  savewd_init (&wd);
  savewd_finish (&wd);
  CHECK_INT (savewd_chdir (&wd, "f/g", 0, NULL), 0);
  CHECK (cwd_is (in_base ("f/g")));
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (savewd_errno (&wd), 0);
}

TEST (chdir_after_fork_failure_runs_in_error_state)
{
  base_init ();
  make_dir ("nofork", 0700);
  unreadable_cwd ();
  forbid_fork ();
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "nofork", 0, NULL), 0);
  CHECK (cwd_is (in_base ("nofork")));
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), EAGAIN);
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (EAGAIN);
}

TEST (chdir_unreadable_cwd_forks)
{
  base_init ();
  make_dir ("kid", 0700);
  unreadable_cwd ();
  struct savewd wd;
  savewd_init (&wd);
  pid_t me = getpid ();
  int r = savewd_chdir (&wd, "kid", SAVEWD_CHDIR_SKIP_READABLE, NULL);
  if (getpid () != me)
    {
      bool ok = r == 0 && cwd_is (in_base ("kid")) && wd.state == FORKING_STATE
                && wd.val.child == 0;
      UNIT_EXIT (ok ? 5 : 1);
    }
  CHECK_INT (r, -2);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK (wd.val.child > 0);
  CHECK_INT (savewd_restore (&wd, 0), 5);
  CHECK_INT (wd.val.child, -1);
  savewd_finish (&wd);
}

TEST (chdir_fork_parent_closes_open_result)
{
  base_init ();
  make_dir ("kid", 0700);
  unreadable_cwd ();
  struct savewd wd;
  savewd_init (&wd);
  pid_t me = getpid ();
  int r[2] = { -4, -4 };
  int res = savewd_chdir (&wd, "kid", 0, r);
  if (getpid () != me)
    {
      bool ok = res == 0 && fd_open (r[0]) && fd_is (r[0], in_base ("kid"))
                && cwd_is (in_base ("kid"));
      UNIT_EXIT (ok ? 6 : 1);
    }
  CHECK_INT (res, -2);
  CHECK (r[0] >= 0);
  CHECK (!fd_open (r[0]));
  CHECK_INT (savewd_restore (&wd, 0), 6);
}

TEST (chdir_in_forking_child_state)
{
  base_init ();
  make_dir ("c", 0700);
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = 0;
  CHECK_INT (savewd_chdir (&wd, "c", SAVEWD_CHDIR_NOFOLLOW, NULL), 0);
  CHECK (cwd_is (in_base ("c")));
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK_INT (wd.val.child, 0);
}

TEST (chdir_in_forking_parent_aborts)
{
  make_dir ("c", 0700);
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = 4040;
  CHECK_SIGNAL (SIGABRT, savewd_chdir (&wd, "c", SAVEWD_CHDIR_NOFOLLOW, NULL));
}

/* ---- savewd_restore ---- */

TEST (restore_initial_and_fd_states_are_noops)
{
  base_init ();
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_restore (&wd, 3), 0);
  CHECK_INT (wd.state, INITIAL_STATE);
  savewd_save (&wd);
  CHECK_INT (savewd_restore (&wd, 250), 0);
  CHECK_INT (wd.state, FD_STATE);
  CHECK (cwd_is (BASE));
  savewd_finish (&wd);
}

TEST (restore_fchdir_failure_becomes_error_state)
{
  base_init ();
  need_non_root ();
  make_dir ("away", 0700);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "away", 0, NULL), 0);
  int fd = wd.val.fd;
  CHECK (chmod (BASE, 0400) == 0);
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (EACCES);
  chmod (BASE, 0700);
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), EACCES);
  CHECK (!fd_open (fd));
  CHECK (cwd_is (in_base ("away")));
  for (int i = 0; i < 2; i++)
    {
      errno = 0;
      CHECK_INT (savewd_restore (&wd, 0), -1);
      CHECK_ERRNO (EACCES);
    }
  savewd_finish (&wd);
  CHECK_INT (savewd_errno (&wd), EACCES);
}

TEST (restore_closed_saved_descriptor_is_ebadf)
{
  base_init ();
  make_dir ("away", 0700);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "away", SAVEWD_CHDIR_NOFOLLOW, NULL), 0);
  close (wd.val.fd);
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (EBADF);
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), EBADF);
  CHECK (cwd_is (in_base ("away")));
}

TEST (restore_error_state_sets_errno)
{
  struct savewd wd;
  wd.state = ERROR_STATE;
  wd.val.errnum = EXDEV;
  errno = 0;
  CHECK_INT (savewd_restore (&wd, 0), -1);
  CHECK_ERRNO (EXDEV);
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), EXDEV);
}

TEST (restore_forking_without_child_returns_zero)
{
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = -1;
  CHECK_INT (savewd_restore (&wd, 23), 0);
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK_INT (wd.val.child, -1);
}

TEST (restore_in_child_exits_with_status)
{
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = 0;
  CHECK_EXITS (9, savewd_restore (&wd, 9));
  CHECK_EXITS (255, savewd_restore (&wd, 255));
  CHECK_EXITS (0, savewd_restore (&wd, 0));
}

TEST (restore_waits_for_child_and_returns_status)
{
  fflush (NULL);
  pid_t c = fork ();
  if (c == 0)
    {
      usleep (30000);
      UNIT_EXIT (8);
    }
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = c;
  CHECK_INT (savewd_restore (&wd, 1), 8);
  CHECK_INT (wd.val.child, -1);
  CHECK_INT (wd.state, FORKING_STATE);
  errno = 0;
  CHECK_INT (waitpid (c, NULL, WNOHANG), -1);
  CHECK_ERRNO (ECHILD);
}

TEST (restore_child_success_is_zero)
{
  fflush (NULL);
  pid_t c = fork ();
  if (c == 0)
    {
      usleep (10000);
      UNIT_EXIT (0);
    }
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = c;
  CHECK_INT (savewd_restore (&wd, 77), 0);
  CHECK_INT (wd.val.child, -1);
}

static void
restore_killed_child (void)
{
  fflush (NULL);
  pid_t c = fork ();
  if (c == 0)
    {
      signal (SIGUSR2, SIG_DFL);
      raise (SIGUSR2);
      UNIT_EXIT (0);
    }
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = c;
  savewd_restore (&wd, 0);
}

TEST (restore_reraises_child_signal)
{
  CHECK_SIGNAL (SIGUSR2, restore_killed_child ());
}

static volatile sig_atomic_t usr2_seen;
static void on_usr2 (int s) { (void) s; usr2_seen++; }

TEST (restore_child_signal_caught_by_parent_returns_zero)
{
  signal (SIGUSR2, on_usr2);
  fflush (NULL);
  pid_t c = fork ();
  if (c == 0)
    {
      signal (SIGUSR2, SIG_DFL);
      raise (SIGUSR2);
      UNIT_EXIT (0);
    }
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = c;
  CHECK_INT (savewd_restore (&wd, 5), 0);
  CHECK_INT (usr2_seen, 1);
  CHECK_INT (wd.val.child, -1);
}

static volatile sig_atomic_t alarms;
static void on_alarm (int s) { (void) s; alarms++; }

TEST (restore_retries_waitpid_after_eintr)
{
  struct sigaction sa;
  memset (&sa, 0, sizeof sa);
  sa.sa_handler = on_alarm;
  sigaction (SIGALRM, &sa, NULL);
  fflush (NULL);
  pid_t c = fork ();
  if (c == 0)
    {
      usleep (350000);
      UNIT_EXIT (10);
    }
  /* Two interruptions: 80 ms, then every 100 ms.  */
  struct itimerval it = { { 0, 100000 }, { 0, 80000 } };
  setitimer (ITIMER_REAL, &it, NULL);
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = c;
  CHECK_INT (savewd_restore (&wd, 0), 10);
  struct itimerval off = { { 0, 0 }, { 0, 0 } };
  setitimer (ITIMER_REAL, &off, NULL);
  CHECK (alarms >= 2);
  CHECK_INT (wd.val.child, -1);
}

TEST (restore_waitpid_error_aborts)
{
  /* waitpid fails with ECHILD (the parent is not our child).  */
  struct savewd wd;
  wd.state = FORKING_STATE;
  wd.val.child = getppid ();
  CHECK_SIGNAL (SIGABRT, savewd_restore (&wd, 0));
}

TEST (restore_final_or_invalid_state_aborts)
{
  struct savewd wd;
  savewd_init (&wd);
  savewd_save (&wd);
  savewd_finish (&wd);
  CHECK_SIGNAL (SIGABRT, savewd_restore (&wd, 4));
  wd.state = FINAL_STATE + 4;
  CHECK_SIGNAL (SIGABRT, savewd_restore (&wd, 0));
}
