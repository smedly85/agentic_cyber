/* prog-fprintf.c smoke test.  */
#include "prog-fprintf.c"
#include "unit.h"

SIGNATURE (prog_fprintf, void, FILE *, char const *, ...);

TEST (smoke_prog_fprintf_prefixes_program_name)
{
  FILE *f = fopen ("out", "w");
  CHECK (f);
  prog_fprintf (f, "x=%d", 7);
  CHECK_INT (fclose (f), 0);
  char *s = read_file ("out");
  CHECK_STR (s, "mkdir: x=7\n");
  free (s);
}
