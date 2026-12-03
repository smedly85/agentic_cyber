/* Hidden duals of visible/contract/test_mode_adjust_rules.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"

enum { F = 0, D = 1 };
struct row { char const *s; mode_t old; bool dir; mode_t um; mode_t mode, bits; };

static void
check_rows (struct row const *t, size_t n)
{
  for (size_t i = 0; i < n; i++)
    {
      struct contract_mode_change *m = mode_compile (t[i].s);
      if (!m)
        UNIT_FAIL ("mode_compile (\"%s\") == NULL", t[i].s);
      mode_t bits = 0321;
      mode_t got = mode_adjust (t[i].old, t[i].dir, t[i].um, m, &bits);
      if (got != t[i].mode || bits != t[i].bits)
        UNIT_FAIL ("\"%s\" on 0%lo (%s) umask 0%lo: mode 0%lo bits 0%lo, expected mode 0%lo bits 0%lo",
                   t[i].s, (unsigned long) t[i].old, t[i].dir ? "dir" : "file",
                   (unsigned long) t[i].um, (unsigned long) got, (unsigned long) bits,
                   (unsigned long) t[i].mode, (unsigned long) t[i].bits);
      mode_free (m);
    }
}
#define ROWS(t) check_rows (t, sizeof t / sizeof *t)

CONTRACT_TEST (adjust_octal, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "751", 0777, D, 077, 0751, 01777 },
    { "000", 0700, D, 0, 0, 01777 },
    { "1700", 0, D, 022, 01700, 01777 },
    { "2711", 0, D, 077, 02711, 03777 },
    { "755", 04777, D, 0, 04755, 01777 },
    { "000755", 06777, D, 0, 0755, 07777 },
    { "640", 04777, F, 077, 0640, 07777 },
  };
  ROWS (t);
}

CONTRACT_TEST (adjust_who_ignores_umask, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "g+x", 0600, F, 077, 0610, 0010 },
    { "o+rw", 0700, F, 0777, 0706, 0006 },
    { "ug-rwx", 0777, D, 0, 0007, 0770 },
    { "o-rx", 0777, D, 027, 0772, 0005 },
    { "g=rx", 0777, F, 0, 0757, 02070 },
    { "u=", 0777, D, 022, 0077, 0700 },
  };
  ROWS (t);
}

CONTRACT_TEST (adjust_wholess_uses_umask, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "+w", 0444, F, 022, 0644, 0200 },
    { "-x", 0777, D, 077, 0677, 0100 },
    { "=r", 0777, D, 022, 0444, 01777 },
    { "=rw", 0, F, 0, 0666, 07777 },
    { "=", 0777, F, 077, 0, 07777 },
    { "-rwx", 0777, D, 0777, 0777, 0 },
  };
  ROWS (t);
}

CONTRACT_TEST (adjust_x_s_t_copy, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "u=X", 0777, D, 0, 0177, 0700 },
    { "o+X", 0600, F, 0, 0600, 0 },
    { "o+X", 0610, F, 0, 0611, 0001 },
    { "u+s", 0777, D, 077, 04777, 04000 },
    { "o+t", 0755, D, 0, 01755, 01000 },
    { "ug+s", 0750, D, 022, 06750, 06000 },
    { "g=o", 0705, D, 0, 0755, 0070 },
    { "a=r,u+w,o=u", 0777, D, 022, 0646, 01777 },
  };
  ROWS (t);
}

CONTRACT_TEST (adjust_only_permission_bits_and_null_mask, "mode_compile,mode_free,mode_adjust", "-m")
{
  struct contract_mode_change *m = mode_compile ("go+rx");
  CHECK (m != NULL);
  CHECK_MODE (mode_adjust (S_IFDIR | 0700, true, 077, m, NULL), 0755);
  mode_free (m);
}
