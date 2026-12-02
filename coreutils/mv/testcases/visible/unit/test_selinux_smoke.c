/* Smoke test for selinux.c. Without libselinux (this build) the translation unit is
   empty and the functions mv's copy layer calls are the selinux.h stubs: the
   signature of each and one trivial test.  */
#include "selinux.c"
#include "unit.h"

SIGNATURE (ignorable_ctx_err, bool, int);
SIGNATURE (restorecon, bool, struct selabel_handle *, char const *, bool);
SIGNATURE (defaultcon, int, struct selabel_handle *, char const *, mode_t);

TEST (smoke_selinux_stubs)
{
  CHECK (ignorable_ctx_err (ENOTSUP));
  CHECK (ignorable_ctx_err (ENODATA));
  CHECK (!ignorable_ctx_err (EACCES));
  errno = 0;
  CHECK (!restorecon (NULL, "x", false));
  CHECK_ERRNO (ENOTSUP);
  errno = 0;
  CHECK_INT (defaultcon (NULL, "x", 0644), -1);
  CHECK_ERRNO (ENOTSUP);
}
