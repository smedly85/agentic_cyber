/* savewd.c (gnulib) smoke test (hidden dual of test_savewd_smoke.c);
   savewd_init and savewd_errno are the savewd.h inlines.  */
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
  memset (&wd, 0x5a, sizeof wd);
  savewd_init (&wd);
  CHECK_INT (wd.state, INITIAL_STATE);
  CHECK_INT (savewd_errno (&wd), 0);
  CHECK (!savewd_delegating (&wd));
  savewd_finish (&wd);
  CHECK_INT (wd.state, FINAL_STATE);
}
