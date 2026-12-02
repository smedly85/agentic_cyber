/* src/kwsearch.c smoke test: the signature of every function in it, and one call.  */
#include "kwsearch.c"
#include "unit.h"

/* src/kwsearch.c */
SIGNATURE (Fcompile, void *, char *, idx_t, reg_syntax_t, bool);
SIGNATURE (Fexecute, ptrdiff_t, void *, const char *, idx_t, idx_t *, const char *);

TEST (smoke_kwsearch_finds_fixed_string)
{
  eolbyte = '\n';
  init_localeinfo (&localeinfo);
  /* As grep passes them: newline-terminated, the size excluding the newline.  */
  char pattern[] = "bc\n";
  void *compiled = Fcompile (pattern, sizeof pattern - 2, 0, false);
  CHECK (compiled != NULL);
  char buf[] = "\nxyz\nabcd\nq\n";
  idx_t size = 0;
  CHECK_INT (Fexecute (compiled, buf + 1, sizeof buf - 2, &size, NULL), 4);
  CHECK_INT (size, 5);
}
