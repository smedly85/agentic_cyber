/* strnumcmp.c (gnulib) smoke test; fraccompare and numcompare come from
   strnumcmp-in.h, which strnumcmp.c includes.  */
#include "strnumcmp.c"
#include "unit.h"

SIGNATURE (strnumcmp, int, char const *, char const *, int, int);
SIGNATURE (fraccompare, int, char const *, char const *, char);
SIGNATURE (numcompare, int, char const *, char const *, int, int);

TEST (smoke_strnumcmp_orders_numbers)
{
  CHECK (strnumcmp ("9", "10", '.', ',') < 0);
  CHECK (strnumcmp ("-1,000.5", "-999", '.', ',') < 0);
  CHECK_INT (strnumcmp ("007", "7.000", '.', ','), 0);
}
