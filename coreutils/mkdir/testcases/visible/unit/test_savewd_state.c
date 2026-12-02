/* savewd.c (gnulib): the state machine outside chdir/restore --
   savewd_init and savewd_errno (savewd.h inlines), savewd_save,
   savewd_finish and savewd_delegating, in every state, including the
   fork fallback when "." cannot be opened and the assure() aborts.  */
#include <config.h>
#include <unistd.h>
#ifdef UNIT_COVERAGE
/* savewd_restore ends a child with _exit; keep its coverage counters.  */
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
  memset (&wd, 0xa5, sizeof wd);
  savewd_init (&wd);
  CHECK_INT (wd.state, INITIAL_STATE);
  CHECK_INT (savewd_errno (&wd), 0);
}

TEST (errno_is_zero_before_error_state)
{
  /* val is a union; whatever it holds, states below ERROR_STATE report 0.  */
  int states[] = { INITIAL_STATE, FD_STATE, FD_POST_CHDIR_STATE, FORKING_STATE };
  for (size_t i = 0; i < sizeof states / sizeof *states; i++)
    {
      struct savewd wd = wd_in (states[i], EIO);
      CHECK_INT (savewd_errno (&wd), 0);
    }
}

TEST (errno_reports_errnum_in_error_and_final)
{
  struct savewd wd = wd_in (ERROR_STATE, EIO);
  CHECK_INT (savewd_errno (&wd), EIO);
  wd = wd_in (FINAL_STATE, ENOMEM);
  CHECK_INT (savewd_errno (&wd), ENOMEM);
  wd = wd_in (FINAL_STATE, 0);
  CHECK_INT (savewd_errno (&wd), 0);
}

/* ---- savewd_save ---- */

TEST (save_initial_opens_working_directory)
{
  struct savewd wd;
  savewd_init (&wd);
  CHECK (!savewd_save (&wd));
  CHECK_INT (wd.state, FD_STATE);
  CHECK (fd_open (wd.val.fd));
  CHECK (fd_is (wd.val.fd, "."));
  /* O_SEARCH is O_RDONLY here; the descriptor is not close-on-exec.  */
  CHECK_INT (fcntl (wd.val.fd, F_GETFL) & O_ACCMODE, O_RDONLY);
  CHECK_INT (fcntl (wd.val.fd, F_GETFD) & FD_CLOEXEC, 0);
  CHECK_INT (savewd_errno (&wd), 0);
  int fd = wd.val.fd;
  savewd_finish (&wd);
  CHECK (!fd_open (fd));
}

TEST (save_fd_is_never_a_standard_stream)
{
  /* GNULIB_FCNTL_SAFER: open_safer never hands out 0, 1 or 2.  */
  close (0);
  struct savewd wd;
  savewd_init (&wd);
  CHECK (!savewd_save (&wd));
  CHECK_INT (wd.state, FD_STATE);
  CHECK (wd.val.fd > 2);
  CHECK (!fd_open (0));
}

TEST (save_is_idempotent_once_saved)
{
  struct savewd wd;
  savewd_init (&wd);
  CHECK (!savewd_save (&wd));
  int fd = wd.val.fd;
  CHECK (!savewd_save (&wd));
  CHECK_INT (wd.state, FD_STATE);
  CHECK_INT (wd.val.fd, fd);
  CHECK (!fd_open (fd + 1));      /* no second descriptor was opened */
}

TEST (save_other_states_change_nothing)
{
  int states[] = { FD_STATE, FD_POST_CHDIR_STATE, ERROR_STATE, FINAL_STATE };
  for (size_t i = 0; i < sizeof states / sizeof *states; i++)
    {
      struct savewd wd = wd_in (states[i], 12345);
      CHECK (!savewd_save (&wd));
      CHECK_INT (wd.state, states[i]);
      CHECK_INT (wd.val.errnum, 12345);
    }
}

TEST (save_forking_with_child_does_not_fork_again)
{
  /* val.child > 0: a parent that already has a child; 0: the child.  */
  pid_t me = getpid ();
  struct savewd wd = wd_in (FORKING_STATE, 0);
  wd.val.child = 999999;
  CHECK (!savewd_save (&wd));
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK_INT (wd.val.child, 999999);
  wd.val.child = 0;
  CHECK (!savewd_save (&wd));
  CHECK_INT (wd.val.child, 0);
  CHECK_INT (getpid (), me);
  errno = 0;
  CHECK_INT (waitpid (-1, NULL, WNOHANG), -1);    /* no child was created */
  CHECK_ERRNO (ECHILD);
}

TEST (save_forking_without_child_forks)
{
  struct savewd wd = wd_in (FORKING_STATE, 0);
  wd.val.child = -1;
  pid_t me = getpid ();
  bool parent = savewd_save (&wd);
  if (!parent)
    {
      /* The child: state FORKING with val.child == 0.  */
      UNIT_EXIT (getpid () != me && wd.state == FORKING_STATE
                 && wd.val.child == 0 ? 42 : 1);
    }
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK (wd.val.child > 0);
  CHECK_INT (wait_status (wd.val.child), 42);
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
               && wd.val.child == 0 && savewd_errno (&wd) == 0 ? 7 : 1);
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK (wd.val.child > 0);
  CHECK (savewd_delegating (&wd));
  CHECK_INT (savewd_errno (&wd), 0);
  CHECK_INT (savewd_restore (&wd, 0), 7);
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
  /* Already in ERROR_STATE: no further attempt.  */
  CHECK (!savewd_save (&wd));
  CHECK_INT (savewd_errno (&wd), EAGAIN);
  savewd_finish (&wd);
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (savewd_errno (&wd), EAGAIN);
}

TEST (save_open_failure_other_than_eacces_is_error_state)
{
  /* EMFILE is neither EACCES nor ESTALE: no fork, ERROR_STATE.  */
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
  struct savewd wd = wd_in (FINAL_STATE + 1, 0);
  CHECK_SIGNAL (SIGABRT, savewd_save (&wd));
}

/* ---- savewd_finish ---- */

TEST (finish_initial)
{
  struct savewd wd;
  savewd_init (&wd);
  wd.val.errnum = EIO;
  savewd_finish (&wd);
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (wd.val.errnum, 0);
  CHECK_INT (savewd_errno (&wd), 0);
}

TEST (finish_fd_state_closes_descriptor)
{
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
  make_dir ("sub", 0755);
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "sub", 0, NULL), 0);
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  int fd = wd.val.fd;
  savewd_finish (&wd);
  CHECK (!fd_open (fd));
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (savewd_errno (&wd), 0);
  CHECK (cwd_is (in_base ("sub")));       /* finish does not chdir back */
}

TEST (finish_error_state_keeps_errnum)
{
  struct savewd wd = wd_in (ERROR_STATE, EACCES);
  savewd_finish (&wd);
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (savewd_errno (&wd), EACCES);
}

TEST (finish_forking_without_child)
{
  struct savewd wd = wd_in (FORKING_STATE, 0);
  wd.val.child = -1;
  savewd_finish (&wd);
  CHECK_INT (wd.state, FINAL_STATE);
  CHECK_INT (savewd_errno (&wd), 0);
}

TEST (finish_forking_with_child_aborts)
{
  struct savewd wd = wd_in (FORKING_STATE, 0);
  wd.val.child = 0;
  CHECK_SIGNAL (SIGABRT, savewd_finish (&wd));
  wd.val.child = 4242;
  CHECK_SIGNAL (SIGABRT, savewd_finish (&wd));
}

TEST (finish_twice_aborts)
{
  struct savewd wd;
  savewd_init (&wd);
  savewd_finish (&wd);
  CHECK_SIGNAL (SIGABRT, savewd_finish (&wd));
  struct savewd bad = wd_in (FINAL_STATE + 7, 0);
  CHECK_SIGNAL (SIGABRT, savewd_finish (&bad));
}

/* ---- savewd_delegating ---- */

TEST (delegating_only_in_forking_parent_with_child)
{
  struct savewd wd = wd_in (FORKING_STATE, 0);
  wd.val.child = 1234;
  CHECK (savewd_delegating (&wd));
  wd.val.child = 1;
  CHECK (savewd_delegating (&wd));
  wd.val.child = 0;
  CHECK (!savewd_delegating (&wd));
  wd.val.child = -1;
  CHECK (!savewd_delegating (&wd));
  int states[] = { INITIAL_STATE, FD_STATE, FD_POST_CHDIR_STATE, ERROR_STATE, FINAL_STATE };
  for (size_t i = 0; i < sizeof states / sizeof *states; i++)
    {
      struct savewd o = wd_in (states[i], 1234);   /* val would be a pid */
      CHECK (!savewd_delegating (&o));
    }
}
