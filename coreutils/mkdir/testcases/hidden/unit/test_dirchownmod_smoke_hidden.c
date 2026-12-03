/* dirchownmod.c (gnulib) smoke test (hidden dual of
   test_dirchownmod_smoke.c).  */
#include "dirchownmod.c"
#include "unit.h"

SIGNATURE (dirchownmod, int, int, char const *, mode_t, uid_t, gid_t, mode_t, mode_t);

TEST (smoke_dirchownmod_sets_mode)
{
  make_dir ("dd", 0711);
  CHECK_INT (dirchownmod (-1, "dd", 0711, -1, -1, 01705, 07777), 0);
  CHECK_INT (file_mode ("dd") & 07777, 01705);
}
