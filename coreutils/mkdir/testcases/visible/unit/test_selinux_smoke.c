/* selinux.c smoke test. This build has no libselinux and no smack, so selinux.c
   compiles to nothing and mkdir uses the stubs from selinux.h, smack.h and
   gnulib's <selinux/selinux.h>; those stubs are this TU's functions.  */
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
  errno = 0;
  CHECK_INT (defaultcon (NULL, "x", S_IFDIR), -1);
  CHECK_ERRNO (ENOTSUP);
  CHECK (ignorable_ctx_err (errno));
}
