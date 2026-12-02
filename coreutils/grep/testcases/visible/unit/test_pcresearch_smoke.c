/* src/pcresearch.c smoke test: the signature of every function in it, and one call.  */
#include "pcresearch.c"
#include "unit.h"

/* src/pcresearch.c */
SIGNATURE (bad_utf8_from_pcre2, bool, int);
SIGNATURE (jit_exec, int, struct pcre_comp *, const char *, idx_t, idx_t, int);
SIGNATURE (Pcompile, void *, char *, idx_t, reg_syntax_t, bool);
SIGNATURE (Pexecute, ptrdiff_t, void *, const char *, idx_t, idx_t *, const char *);
SIGNATURE (Pprint_version, void, void);
SIGNATURE (private_free, void, void *, void *);
SIGNATURE (private_malloc, void *, size_t, void *);

TEST (smoke_pcresearch_finds_perl_regexp)
{
  eolbyte = '\n';
  setlocale (LC_ALL, "C");
  init_localeinfo (&localeinfo);
  /* As grep passes them: newline-terminated, the size excluding the newline.  */
  char pattern[] = "\\d+(?=z)\n";
  void *compiled = Pcompile (pattern, sizeof pattern - 2, 0, false);
  CHECK (compiled != NULL);
  char buf[] = "\nab1\nx12z\nq\n";
  idx_t size = 0;
  CHECK_INT (Pexecute (compiled, buf + 1, sizeof buf - 2, &size, NULL), 4);
  CHECK_INT (size, 5);
  char none[] = "\n12\n";
  CHECK_INT (Pexecute (compiled, none + 1, sizeof none - 2, &size, NULL), -1);
}
