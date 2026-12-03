/* mkancesdirs.c (gnulib) smoke test (hidden dual of
   test_mkancesdirs_smoke.c).  */
#include "mkancesdirs.c"
#include "unit.h"

SIGNATURE (mkancesdirs, ptrdiff_t, char *, struct savewd *,
           int (*) (char const *, char const *, void *), void *);

static int
mk (char const *dir, char const *component, void *arg)
{
  (void) dir; (void) arg;
  return mkdir (component, 0777);
}

TEST (smoke_mkancesdirs_creates_ancestors)
{
  struct savewd wd;
  savewd_init (&wd);
  char file[] = "x/yy/z/w";
  /* The prefix already made is "x/yy/z/", entered.  */
  CHECK_INT (mkancesdirs (file, &wd, mk, NULL), 7);
  CHECK_STR (file, "x/yy/z/w");
  CHECK (!exists ("w") && !exists ("x"));
  CHECK_INT (savewd_restore (&wd, 0), 0);
  savewd_finish (&wd);
  CHECK (S_ISDIR (file_mode ("x/yy/z")));
  CHECK (!exists ("x/yy/z/w"));
}
