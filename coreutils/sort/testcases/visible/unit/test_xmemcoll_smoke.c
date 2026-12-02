/* xmemcoll.c (gnulib) smoke test.  */
#include "xmemcoll.c"
#include "unit.h"

SIGNATURE (collate_error, void, int, char const *, size_t, char const *, size_t);
SIGNATURE (xmemcoll, int, char *, size_t, char *, size_t);
SIGNATURE (xmemcoll0, int, char const *, size_t, char const *, size_t);

TEST (smoke_xmemcoll_c_locale)
{
  char a[] = "same", b[] = "same";
  CHECK_INT (xmemcoll (a, 4, b, 4), 0);
  CHECK (xmemcoll0 ("a", 2, "b", 2) < 0);
}
