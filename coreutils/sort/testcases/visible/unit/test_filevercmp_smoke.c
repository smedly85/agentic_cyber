/* filevercmp.c (gnulib) smoke test.  */
#include "filevercmp.c"
#include "unit.h"

SIGNATURE (file_prefixlen, idx_t, char const *, ptrdiff_t *);
SIGNATURE (order, int, char const *, idx_t, idx_t);
SIGNATURE (verrevcmp, int, char const *, idx_t, char const *, idx_t);
SIGNATURE (filevercmp, int, char const *, char const *);
SIGNATURE (filenvercmp, int, char const *, ptrdiff_t, char const *, ptrdiff_t);

TEST (smoke_filevercmp_orders_versions)
{
  CHECK (filevercmp ("a-1.2.9", "a-1.2.10") < 0);
  CHECK (filevercmp ("a-1.2.10", "a-1.2.9") > 0);
  CHECK_INT (filevercmp ("x", "x"), 0);
}
