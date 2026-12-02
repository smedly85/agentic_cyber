/* mkdir-p.c (gnulib) smoke test.  */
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
  umask (022);
  struct savewd wd;
  savewd_init (&wd);
  char dir[] = "d";
  CHECK (make_dir_parents (dir, &wd, NULL, NULL, 0777, announce, 0, -1, -1, false));
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_INT (announced, 1);
  savewd_finish (&wd);
}
