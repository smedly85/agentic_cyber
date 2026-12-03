/* mkdir-p.c (gnulib) smoke test (hidden dual of test_mkdir-p_smoke.c).  */
#include "mkdir-p.c"
#include "unit.h"

SIGNATURE (make_dir_parents, bool, char *, struct savewd *,
           int (*) (char const *, char const *, void *), void *, mode_t,
           void (*) (char const *, void *), mode_t, uid_t, gid_t, bool);

static int announced;
static void
announce (char const *dir, void *options)
{
  (void) dir; (void) options;
  announced++;
}

TEST (smoke_make_dir_parents_single)
{
  umask (077);
  struct savewd wd;
  savewd_init (&wd);
  char dir[] = "solo";
  CHECK (make_dir_parents (dir, &wd, NULL, NULL, 0700, announce, 0, -1, -1, true));
  CHECK (S_ISDIR (file_mode ("solo")));
  CHECK_INT (file_mode ("solo") & 07777, 0700);
  CHECK_INT (announced, 1);
  savewd_finish (&wd);
}
