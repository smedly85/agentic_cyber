/* lib/localeinfo.c smoke test: the signature of every function in it, and one call.  */
#include "localeinfo.c"
#include "unit.h"

/* lib/localeinfo.c */
SIGNATURE (case_folded_counterparts, int, wint_t, char32_t *);
SIGNATURE (init_localeinfo, void, struct localeinfo *);
SIGNATURE (is_using_utf8, bool, void);
SIGNATURE (using_simple_locale, bool, bool);

TEST (smoke_localeinfo_c_locale)
{
  setlocale (LC_ALL, "C");
  struct localeinfo li;
  init_localeinfo (&li);
  CHECK (!li.multibyte);
  CHECK (!li.using_utf8);
  CHECK_INT (li.sbclen['a'], 1);
  CHECK_INT (li.sbctowc['a'], L'a');
}
