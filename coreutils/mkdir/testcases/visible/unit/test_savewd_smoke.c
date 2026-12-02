/* savewd.c (gnulib) smoke test; savewd_init and savewd_errno are the inline
   functions from savewd.h, which savewd.c instantiates.  */
#include "savewd.c"
#include "unit.h"

SIGNATURE (savewd_init, void, struct savewd *);
SIGNATURE (savewd_errno, int, struct savewd const *);
SIGNATURE (savewd_save, bool, struct savewd *);
SIGNATURE (savewd_chdir, int, struct savewd *, char const *, int, int[2]);
SIGNATURE (savewd_restore, int, struct savewd *, int);
SIGNATURE (savewd_finish, void, struct savewd *);
SIGNATURE (savewd_delegating, bool, struct savewd const *);
SIGNATURE (savewd_process_files, int, int, char **,
           int (*) (char *, struct savewd *, void *), void *);

TEST (smoke_savewd_init_state)
{
  struct savewd wd;
  savewd_init (&wd);
  CHECK_INT (wd.state, INITIAL_STATE);
  CHECK_INT (savewd_errno (&wd), 0);
  savewd_finish (&wd);
}
