/* src/searchutils.c smoke test: the signature of every function in it, and one call.  */
#include "searchutils.c"
#include "unit.h"

/* src/searchutils.c */
SIGNATURE (kwsinit, kwset_t, bool);
SIGNATURE (mb_goback, ptrdiff_t, const char **, idx_t *, const char *, const char *);
SIGNATURE (wordchar, bool, wint_t);
SIGNATURE (wordchar_next, idx_t, const char *, const char *);
SIGNATURE (wordchar_prev, idx_t, const char *, const char *, const char *);
SIGNATURE (wordchars_count, idx_t, const char *, const char *, bool);
SIGNATURE (wordchars_size, idx_t, const char *, const char *);
SIGNATURE (wordinit, void, void);

TEST (smoke_searchutils_word_characters)
{
  init_localeinfo (&localeinfo);
  wordinit ();
  char const s[] = "a_1 !";
  CHECK_INT (wordchar_next (s, s + 5), 1);
  CHECK_INT (wordchars_size (s, s + 5), 3);
  CHECK_INT (wordchar_next (s + 3, s + 5), 0);
  CHECK_INT (wordchar_prev (s, s + 3, s + 5), 1);
}
