/* memcoll.c (gnulib) smoke test.  */
#include "memcoll.c"
#include "unit.h"

SIGNATURE (strcoll_loop, int, char const *, size_t, char const *, size_t);
SIGNATURE (memcoll, int, char *, size_t, char *, size_t);
SIGNATURE (memcoll0, int, char const *, size_t, char const *, size_t);

TEST (smoke_memcoll_c_locale)
{
  char a[] = "abc", b[] = "abd";
  errno = 0;
  CHECK (memcoll (a, 3, b, 3) < 0);
  CHECK_INT (errno, 0);
  CHECK_STR (a, "abc");
  CHECK (memcoll0 ("b", 2, "a", 2) > 0);
}
