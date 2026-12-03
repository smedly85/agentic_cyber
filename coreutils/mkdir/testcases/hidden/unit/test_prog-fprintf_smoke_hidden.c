/* Hidden dual of visible/unit/test_prog-fprintf_smoke.c.  */
#include "prog-fprintf.c"
#include "unit.h"

SIGNATURE (prog_fprintf, void, FILE *, char const *, ...);

TEST (smoke_prog_fprintf_prefixes_program_name)
{
  FILE *f = fopen ("log.txt", "w");
  CHECK (f);
  prog_fprintf (f, "%s<%d>", "count", -31);
  CHECK_INT (fclose (f), 0);
  char *s = read_file ("log.txt");
  CHECK_STR (s, "mkdir: count<-31>\n");
  free (s);
}
