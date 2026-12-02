/* savewd.c (gnulib): savewd_save's ESTALE fallback.  open (".") failing
   with ESTALE (a stale NFS handle) cannot be produced on a local file
   system, so savewd.c's open (open_safer, via fcntl--.h) is wrapped at
   compile time in this test TU only; every other call goes to the real
   function.  */
#include <config.h>
#include <stdarg.h>
#include <unistd.h>
#ifdef UNIT_COVERAGE
extern void __gcov_dump (void);
# define _exit(s) (__gcov_dump (), _exit (s))
#endif
#define open_safer t_open_safer
#include "savewd.c"
#undef open_safer
#undef _exit
#include "fcntl-safer.h"
#include "unit.h"
#include "test_mkdirp_util.h"

SIGNATURE (savewd_save, bool, struct savewd *);

static int fail_errno;     /* nonzero: open (".") fails with this errno */
static int calls;
/* Nonnull: once this name has been opened, rename it to "moved" and put a
   symlink to "other" in its place (a racing process swapping it).  */
static char const *swap_name;

int
t_open_safer (char const *file, int flags, ...)
{
  mode_t mode = 0;
  if (flags & O_CREAT)
    {
      va_list ap;
      va_start (ap, flags);
      mode = va_arg (ap, int);
      va_end (ap);
    }
  calls++;
  if (fail_errno && strcmp (file, ".") == 0)
    {
      errno = fail_errno;
      return -1;
    }
  int fd = open_safer (file, flags, mode);
  if (0 <= fd && swap_name && strcmp (file, swap_name) == 0)
    {
      if (rename (file, "moved") != 0 || symlink ("other", file) != 0)
        UNIT_FAIL ("swap: %s", strerror (errno));
      swap_name = NULL;
    }
  return fd;
}

TEST (save_estale_forks_like_eacces)
{
  fail_errno = ESTALE;
  struct savewd wd;
  savewd_init (&wd);
  pid_t me = getpid ();
  bool parent = savewd_save (&wd);
  if (!parent)
    UNIT_EXIT (getpid () != me && wd.state == FORKING_STATE
               && wd.val.child == 0 ? 11 : 1);
  CHECK_INT (calls, 1);
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK (wd.val.child > 0);
  CHECK_INT (savewd_restore (&wd, 0), 11);
}

TEST (save_other_open_errors_do_not_fork)
{
  int errs[] = { ENOENT, EIO, ENOMEM, ENFILE, ELOOP };
  for (size_t i = 0; i < sizeof errs / sizeof *errs; i++)
    {
      fail_errno = errs[i];
      struct savewd wd;
      savewd_init (&wd);
      CHECK (!savewd_save (&wd));
      CHECK_INT (wd.state, ERROR_STATE);
      CHECK_INT (savewd_errno (&wd), errs[i]);
      errno = 0;
      CHECK_INT (savewd_restore (&wd, 0), -1);
      CHECK_ERRNO (errs[i]);
    }
  errno = 0;
  CHECK_INT (waitpid (-1, NULL, WNOHANG), -1);
  CHECK_ERRNO (ECHILD);
}

TEST (chdir_with_estale_cwd_delegates)
{
  base_init ();
  make_dir ("d", 0755);
  fail_errno = ESTALE;
  struct savewd wd;
  savewd_init (&wd);
  pid_t me = getpid ();
  int r = savewd_chdir (&wd, "d", 0, NULL);
  if (getpid () != me)
    UNIT_EXIT (r == 0 && cwd_is (in_base ("d")) ? 12 : 1);
  CHECK_INT (r, -2);
  CHECK (cwd_is (BASE));
  CHECK_INT (savewd_restore (&wd, 0), 12);
}

TEST (chdir_uses_the_opened_directory_not_the_name)
{
  /* With a descriptor (NOFOLLOW or OPEN_RESULT, no SKIP_READABLE), the
     directory entered is the one opened (fchdir), even if the name now
     leads elsewhere.  */
  base_init ();
  make_dir ("d", 0755);
  make_dir ("other", 0755);
  swap_name = "d";
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (savewd_chdir (&wd, "d", SAVEWD_CHDIR_NOFOLLOW, NULL), 0);
  CHECK (cwd_is (in_base ("moved")));
  CHECK_INT (savewd_restore (&wd, 0), 0);
  savewd_finish (&wd);
  /* Again through OPEN_RESULT, following symlinks.  */
  CHECK (unlink ("d") == 0 && rename ("moved", "d") == 0);
  swap_name = "d";
  savewd_init (&wd);
  int r[2];
  CHECK_INT (savewd_chdir (&wd, "d", 0, r), 0);
  CHECK (cwd_is (in_base ("moved")));
  CHECK (fd_is (r[0], in_base ("moved")));
  close (r[0]);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}
