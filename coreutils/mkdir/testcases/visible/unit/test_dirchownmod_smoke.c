/* dirchownmod.c (gnulib) smoke test.  */
#include "dirchownmod.c"
#include "unit.h"

SIGNATURE (dirchownmod, int, int, char const *, mode_t, uid_t, gid_t, mode_t, mode_t);

TEST (smoke_dirchownmod_sets_mode)
{
  make_dir ("d", 0700);
  CHECK_INT (dirchownmod (-1, "d", 0700, -1, -1, 0750, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 0750);
}
