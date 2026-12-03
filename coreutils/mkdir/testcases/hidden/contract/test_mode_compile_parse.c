/* Hidden duals of visible/contract/test_mode_compile_parse.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"

static void
valid (char const *s)
{
  struct contract_mode_change *m = mode_compile (s);
  if (!m)
    UNIT_FAIL ("mode_compile (\"%s\") == NULL, expected a handle", s);
  mode_free (m);
}

static void
invalid (char const *s)
{
  struct contract_mode_change *m = mode_compile (s);
  if (m)
    UNIT_FAIL ("mode_compile (\"%s\") != NULL, expected NULL", s);
}

CONTRACT_TEST (compile_valid_octal, "mode_compile,mode_free", "-m")
{
  valid ("1");
  valid ("644");
  valid ("0751");
  valid ("4000");
  valid ("000000");
}

CONTRACT_TEST (compile_invalid_octal, "mode_compile", "-m")
{
  invalid ("9");
  invalid ("0778");
  invalid ("10000");
  invalid ("644 ");
  invalid ("+0x1ff");
}

CONTRACT_TEST (compile_valid_symbolic, "mode_compile,mode_free", "-m")
{
  valid ("ug=rx,o=");
  valid ("o+t");
  valid ("-x");
  valid ("g=");
  valid ("a=");
  valid ("u=g");
  valid ("g+s,u-w");
  valid ("u=rwx,g=rx,o=");
  valid ("a+r-w=x");
  valid ("go=X");
  valid ("=640");
}

CONTRACT_TEST (compile_invalid_symbolic, "mode_compile", "-m")
{
  invalid ("g");
  invalid ("ugo");
  invalid ("r");
  invalid ("o+y");
  invalid ("a=r,,");
  invalid (",u+x");
  invalid ("x-r");
}

CONTRACT_TEST (compile_handle_reusable, "mode_compile,mode_free,mode_adjust", "-m")
{
  struct contract_mode_change *m = mode_compile ("o-rwx");
  CHECK (m != NULL);
  CHECK_MODE (mode_adjust (0777, true, 022, m, NULL), 0770);
  CHECK_MODE (mode_adjust (0755, true, 0, m, NULL), 0750);
  CHECK_MODE (mode_adjust (0700, true, 077, m, NULL), 0700);
  mode_free (m);
}
