/* modechange.c (gnulib) smoke test.  */
#include "modechange.c"
#include "unit.h"

SIGNATURE (octal_to_mode, mode_t, unsigned int);
SIGNATURE (make_node_op_equals, struct mode_change *, mode_t, mode_t);
SIGNATURE (mode_compile, struct mode_change *, char const *);
SIGNATURE (mode_create_from_ref, struct mode_change *, char const *);
SIGNATURE (mode_adjust, mode_t, mode_t, bool, mode_t, struct mode_change const *, mode_t *);

TEST (smoke_mode_compile_octal)
{
  struct mode_change *m = mode_compile ("750");
  CHECK (m);
  mode_t bits = 0;
  CHECK_INT (mode_adjust (0, true, 0, m, &bits), 0750);
  free (m);
}
