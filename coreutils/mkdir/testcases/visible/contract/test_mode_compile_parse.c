/* Contract "mode_compile": which -m arguments are valid; handles are freeable
   and reusable.  Adapted from visible/unit/test_modechange_parse.c and
   test_modechange_octal.c.  */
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
  valid ("0");
  valid ("755");
  valid ("0700");
  valid ("7777");
  valid ("00755");
}

CONTRACT_TEST (compile_invalid_octal, "mode_compile", "-m")
{
  invalid ("8");
  invalid ("789");
  invalid ("17777");
  invalid ("755x");
  invalid ("+0778");
}

CONTRACT_TEST (compile_valid_symbolic, "mode_compile,mode_free", "-m")
{
  valid ("u=rwx,go=");
  valid ("a+t");
  valid ("+t");
  valid ("o=");
  valid ("=");
  valid ("g=u");
  valid ("u+s,g-x");
  valid ("a-w,u+w");
  valid ("u-r+w");
  valid ("a=X");
  valid ("-755");           /* an operator with octal digits and no who */
}

CONTRACT_TEST (compile_invalid_symbolic, "mode_compile", "-m")
{
  invalid ("");
  invalid ("u");
  invalid ("rwx");
  invalid ("u+q");
  invalid ("u=rwx,");
  invalid (",");
  invalid ("z+r");
}

CONTRACT_TEST (compile_handle_reusable, "mode_compile,mode_free,mode_adjust", "-m")
{
  struct contract_mode_change *m = mode_compile ("go-w");
  CHECK (m != NULL);
  CHECK_MODE (mode_adjust (0777, true, 022, m, NULL), 0755);
  CHECK_MODE (mode_adjust (0777, true, 0, m, NULL), 0755);
  CHECK_MODE (mode_adjust (0700, true, 077, m, NULL), 0700);
  mode_free (m);
}
