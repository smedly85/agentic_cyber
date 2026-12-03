/* Hidden dual of visible/unit/test_selinux_smoke.c (no-SELinux, no-smack stub
   build).  */
#include "selinux.c"
#include <selinux/selinux.h>
#include "smack.h"
#include "unit.h"

#if HAVE_SELINUX_LABEL_H || defined HAVE_SMACK
# error "these tests describe the no-SELinux, no-smack stub build"
#endif

SIGNATURE (ignorable_ctx_err, bool, int);
SIGNATURE (restorecon, bool, struct selabel_handle *, char const *, bool);
SIGNATURE (defaultcon, int, struct selabel_handle *, char const *, mode_t);
SIGNATURE (is_smack_enabled, bool, void);
SIGNATURE (smack_set_label_for_self, int, char const *);
SIGNATURE (smack_new_label_from_self, ssize_t, char **);
SIGNATURE (setfscreatecon, int, char const *);

TEST (smoke_defaultcon_stub)
{
  errno = EIO;
  CHECK_INT (defaultcon (NULL, "sub/target", S_IFDIR | 0750), -1);
  CHECK_ERRNO (ENOTSUP);
  CHECK (ignorable_ctx_err (errno));
  CHECK (!exists ("sub"));
}
