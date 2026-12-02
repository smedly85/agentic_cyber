/* Smoke test for force-link.c: the signature of every function in the translation
   unit and one trivial test.  */
#include "force-link.c"
#include "unit.h"

SIGNATURE (samedir_template, char *, char const *, char *);
SIGNATURE (try_link, int, char *, void *);
SIGNATURE (force_linkat, int, int, char const *, int, char const *, int, bool, int);
SIGNATURE (try_symlink, int, char *, void *);
SIGNATURE (force_symlinkat, int, char const *, int, char const *, bool, int);

TEST (smoke_force_linkat_replaces)
{
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  /* -1: linked, and the existing "b" was replaced.  */
  CHECK_INT (force_linkat (AT_FDCWD, "a", AT_FDCWD, "b", 0, true, -1), -1);
  CHECK_STR (read_file ("b"), "A");
}
