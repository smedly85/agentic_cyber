/* src/dfasearch.c smoke test: the signature of every function in it, and one call.  */
#include "dfasearch.c"
#include "unit.h"

/* src/dfasearch.c */
SIGNATURE (dfaerror, void, const char *);
SIGNATURE (dfawarn, void, const char *);
SIGNATURE (EGexecute, ptrdiff_t, void *, const char *, idx_t, idx_t *, const char *);
SIGNATURE (GEAcompile, void *, char *, idx_t, reg_syntax_t, bool);
SIGNATURE (kwsmusts, void, struct dfa_comp *);
SIGNATURE (possible_backrefs_in_pattern, bool, const char *, idx_t, bool);
SIGNATURE (regex_compile, bool, struct dfa_comp *, const char *, idx_t, idx_t, idx_t,
           reg_syntax_t, bool);

TEST (smoke_dfasearch_finds_matching_line)
{
  eolbyte = '\n';
  init_localeinfo (&localeinfo);
  /* As grep passes them: newline-terminated, the size excluding the newline.  */
  char pattern[] = "b.d\n";
  void *compiled = GEAcompile (pattern, sizeof pattern - 2, RE_SYNTAX_GREP, false);
  CHECK (compiled != NULL);
  /* grep keeps an end-of-line byte before the buffer and at its end.  */
  char buf[] = "\nxyz\nabcd\nq\n";
  idx_t size = 0;
  CHECK_INT (EGexecute (compiled, buf + 1, sizeof buf - 2, &size, NULL), 4);
  CHECK_INT (size, 5);
  char none[] = "\nxyz\n";
  CHECK_INT (EGexecute (compiled, none + 1, sizeof none - 2, &size, NULL), -1);
}
