/* savewd.c (gnulib): the state machine outside chdir/restore (hidden dual
   of test_savewd_state.c) -- savewd_init and savewd_errno, savewd_save,
   savewd_finish and savewd_delegating in every state, including the fork
   fallback when "." cannot be opened and the assure() aborts.  */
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

SIGNATURE (savewd_init, void, struct savewd *);
SIGNATURE (savewd_errno, int, struct savewd const *);
SIGNATURE (savewd_save, bool, struct savewd *);
SIGNATURE (savewd_finish, void, struct savewd *);
SIGNATURE (savewd_delegating, bool, struct savewd const *);

static struct savewd
wd_in (int state, int val)
{
  struct savewd wd;
  memset (&wd, 0, sizeof wd);
  wd.state = state;
  wd.val.errnum = val;
  return wd;
}

/* ---- savewd_init / savewd_errno ---- */

TEST (init_sets_initial_state_over_garbage)
{
  struct savewd wd;
  memset (&wd, 0x3c, sizeof wd);
  savewd_init (&wd);
  CHECK_INT (wd.state, INITIAL_STATE);
  CHECK_INT (savewd_errno (&wd), 0);
  CHECK (!savewd_delegating (&wd));
}

TEST (errno_is_zero_before_error_state)
{
  int states[] = { FORKING_STATE, FD_POST_CHDIR_STATE, FD_STATE, INITIAL_STATE };
  for (size_t i = 0; i < sizeof states / sizeof *states; i++)
    {
      struct savewd wd = wd_in (states[i], ENOSPC);
      CHECK_INT (savewd_errno (&wd), 0);
    }
}

TEST (errno_reports_errnum_in_error_and_final)
{
  struct savewd wd = wd_in (ERROR_STATE, EROFS);
  CHECK_INT (savewd_errno (&wd), EROFS);
  wd = wd_in (FINAL_STATE, EPERM);
  CHECK_INT (savewd_errno (&wd), EPERM);
  wd = wd_in (ERROR_STATE, ENOTDIR);
  CHECK_INT (savewd_errno (&wd), ENOTDIR);
  wd = wd_in (FINAL_STATE, 0);
  CHECK_INT (savewd_errno (&wd), 0);
}

/* ---- savewd_save ---- */

TEST (save_initial_opens_working_directory)
{
  base_init ();
  make_dir ("here", 0711);
  CHECK (chdir ("here") == 0);
  struct savewd wd;
  savewd_init (&wd);
  CHECK (!savewd_save (&wd));
  CHECK_INT (wd.state, FD_STATE);
  CHECK (fd_open (wd.val.fd));
  CHECK (fd_is (wd.val.fd, in_base ("here")));
  CHECK_INT (fcntl (wd.val.fd, F_GETFL) & O_ACCMODE, O_RDONLY);
  CHECK_INT (fcntl (wd.val.fd, F_GETFD) & FD_CLOEXEC, 0);
  CHECK_INT (savewd_errno (&wd), 0);
  int fd = wd.val.fd;
  savewd_finish (&wd);
  CHECK (!fd_open (fd));
}

TEST (save_fd_is_never_a_standard_stream)
{
  /* Both stdin and stdout closed: neither slot is handed out.  */
  fflush (stdout);
  close (0);
  close (1);
  struct savewd wd;
  savewd_init (&wd);
  CHECK (!savewd_save (&wd));
  CHECK_INT (wd.state, FD_STATE);
  CHECK (wd.val.fd > 2);
  CHECK (!fd_open (0));
  CHECK (!fd_open (1));
}

TEST (save_is_idempotent_once_saved)
{
  struct savewd wd;
  savewd_init (&wd);
  CHECK (!savewd_save (&wd));
  int fd = wd.val.fd;
  for (int i = 0; i < 3; i++)
    {
      CHECK (!savewd_save (&wd));
      CHECK_INT (wd.state, FD_STATE);
      CHECK_INT (wd.val.fd, fd);
    }
  CHECK (!fd_open (fd + 1));
}

TEST (save_other_states_change_nothing)
{
  int states[] = { FINAL_STATE, ERROR_STATE, FD_POST_CHDIR_STATE, FD_STATE };
  for (size_t i = 0; i < sizeof states / sizeof *states; i++)
    {
      struct savewd wd = wd_in (states[i], 54321);
      CHECK (!savewd_save (&wd));
      CHECK_INT (wd.state, states[i]);
      CHECK_INT (wd.val.errnum, 54321);
    }
}

TEST (save_forking_with_child_does_not_fork_again)
{
  pid_t me = getpid ();
  struct savewd wd = wd_in (FORKING_STATE, 0);
  wd.val.child = 0;
  CHECK (!savewd_save (&wd));
  CHECK_INT (wd.val.child, 0);
  wd.val.child = 777777;
  CHECK (!savewd_save (&wd));
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK_INT (wd.val.child, 777777);
  CHECK_INT (getpid (), me);
  errno = 0;
  CHECK_INT (waitpid (-1, NULL, WNOHANG), -1);
  CHECK_ERRNO (ECHILD);
}

TEST (save_forking_without_child_forks)
{
  struct savewd wd = wd_in (FORKING_STATE, 0);
  wd.val.child = -1;
  pid_t me = getpid ();
  bool parent = savewd_save (&wd);
  if (!parent)
    UNIT_EXIT (getpid () != me && wd.state == FORKING_STATE
               && wd.val.child == 0 ? 43 : 1);
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK (wd.val.child > 0);
  CHECK (savewd_delegating (&wd));
  CHECK_INT (wait_status (wd.val.child), 43);
}

TEST (save_unreadable_cwd_forks_a_child)
{
  base_init ();
  unreadable_cwd ();
  struct savewd wd;
  savewd_init (&wd);
  pid_t me = getpid ();
  bool parent = savewd_save (&wd);
  if (!parent)
    UNIT_EXIT (getpid () != me && wd.state == FORKING_STATE
               && wd.val.child == 0 && savewd_errno (&wd) == 0
               && !savewd_delegating (&wd) ? 17 : 1);
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK (wd.val.child > 0);
  CHECK (savewd_delegating (&wd));
  CHECK_INT (savewd_errno (&wd), 0);
  CHECK_INT (savewd_restore (&wd, 0), 17);
  CHECK_INT (wd.val.child, -1);
  CHECK (!savewd_delegating (&wd));
  savewd_finish (&wd);
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (savewd_errno (&wd), 0);
}

TEST (save_unreadable_cwd_fork_failure_is_error_state)
{
  base_init ();
  unreadable_cwd ();
  forbid_fork ();
  struct savewd wd;
  savewd_init (&wd);
  CHECK (!savewd_save (&wd));
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), EAGAIN);
  for (int i = 0; i < 2; i++)
    {
      CHECK (!savewd_save (&wd));
      CHECK_INT (savewd_errno (&wd), EAGAIN);
    }
  savewd_finish (&wd);
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (savewd_errno (&wd), EAGAIN);
}

TEST (save_open_failure_other_than_eacces_is_error_state)
{
  make_dir ("deep", 0700);
  CHECK (chdir ("deep") == 0);
  rlim_t old = exhaust_fds ();
  struct savewd wd;
  savewd_init (&wd);
  CHECK (!savewd_save (&wd));
  restore_fds (old);
  CHECK_INT (wd.state, ERROR_STATE);
  CHECK_INT (savewd_errno (&wd), EMFILE);
  errno = 0;
  CHECK_INT (waitpid (-1, NULL, WNOHANG), -1);
  CHECK_ERRNO (ECHILD);
}

TEST (save_invalid_state_aborts)
{
  struct savewd wd = wd_in (FINAL_STATE + 5, 0);
  CHECK_SIGNAL (SIGABRT, savewd_save (&wd));
}

/* ---- savewd_finish ---- */

TEST (finish_initial)
{
  struct savewd wd;
  savewd_init (&wd);
  wd.val.errnum = ENOSPC;
  savewd_finish (&wd);
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (wd.val.errnum, 0);
  CHECK_INT (savewd_errno (&wd), 0);
}

TEST (finish_fd_state_closes_descriptor)
{
  make_dir ("w", 0700);
  CHECK (chdir ("w") == 0);
  struct savewd wd;
  savewd_init (&wd);
  savewd_save (&wd);
  int fd = wd.val.fd;
  CHECK (fd_open (fd));
  savewd_finish (&wd);
  CHECK (!fd_open (fd));
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (savewd_errno (&wd), 0);
}

TEST (finish_post_chdir_closes_without_restoring)
{
  base_init ();
  make_dir ("inner", 0755);
  make_dir ("inner/deeper", 0700);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "inner", 0, NULL), 0);
  CHECK_INT (savewd_chdir (&wd, "deeper", 0, NULL), 0);
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  int fd = wd.val.fd;
  savewd_finish (&wd);
  CHECK (!fd_open (fd));
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (savewd_errno (&wd), 0);
  CHECK (cwd_is (in_base ("inner/deeper")));
}

TEST (finish_error_state_keeps_errnum)
{
  struct savewd wd = wd_in (ERROR_STATE, EROFS);
  savewd_finish (&wd);
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (savewd_errno (&wd), EROFS);
}

TEST (finish_forking_without_child)
{
  struct savewd wd = wd_in (FORKING_STATE, 0);
  wd.val.child = -1;
  savewd_finish (&wd);
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (savewd_errno (&wd), 0);
  CHECK (!savewd_delegating (&wd));
}

TEST (finish_forking_with_child_aborts)
{
  struct savewd wd = wd_in (FORKING_STATE, 0);
  wd.val.child = 9999;
  CHECK_SIGNAL (SIGABRT, savewd_finish (&wd));
  wd.val.child = 0;
  CHECK_SIGNAL (SIGABRT, savewd_finish (&wd));
}

TEST (finish_twice_aborts)
{
  struct savewd wd;
  savewd_init (&wd);
  savewd_save (&wd);
  savewd_finish (&wd);
  CHECK_SIGNAL (SIGABRT, savewd_finish (&wd));
  struct savewd bad = wd_in (FINAL_STATE + 11, 0);
  CHECK_SIGNAL (SIGABRT, savewd_finish (&bad));
}

/* ---- savewd_delegating ---- */

TEST (delegating_only_in_forking_parent_with_child)
{
  struct savewd wd = wd_in (FORKING_STATE, 0);
  wd.val.child = 99;
  CHECK (savewd_delegating (&wd));
  wd.val.child = 1;                     /* the smallest pid is a child too */
  CHECK (savewd_delegating (&wd));
  wd.val.child = -1;
  CHECK (!savewd_delegating (&wd));
  wd.val.child = 0;
  CHECK (!savewd_delegating (&wd));
  int states[] = { FINAL_STATE, ERROR_STATE, FD_POST_CHDIR_STATE, FD_STATE, INITIAL_STATE };
  for (size_t i = 0; i < sizeof states / sizeof *states; i++)
    {
      struct savewd o = wd_in (states[i], 4321);
      CHECK (!savewd_delegating (&o));
    }
}
