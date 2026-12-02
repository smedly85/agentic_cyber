/* mkancesdirs.c (gnulib) smoke test.  */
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
  char file[] = "a/b/c";
  /* Returns the length of the prefix already made ("a/b/"), with the
     working directory changed into it.  */
  CHECK_INT (mkancesdirs (file, &wd, mk, NULL), 4);
  CHECK_STR (file, "a/b/c");
  CHECK (!exists ("c") && !exists ("a"));
  CHECK_INT (savewd_restore (&wd, 0), 0);
  savewd_finish (&wd);
  CHECK (S_ISDIR (file_mode ("a/b")));
  CHECK (!exists ("a/b/c"));
}
