/* Contract "mode_adjust": the result and the affected-bits mask for octal and
   symbolic modes, who lists versus the umask, X, s, t, permission copies,
   directory set-ID preservation.  Rows adapted from
   visible/unit/test_modechange_adjust.c and test_modechange_model.c.  */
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
      mode_t bits = 0123;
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
    { "700", 0777, D, 022, 0700, 01777 },
    { "0", 0777, D, 0, 0, 01777 },
    { "1777", 0, D, 077, 01777, 01777 },
    { "4755", 0, D, 022, 04755, 05777 },
    { "700", 02777, D, 022, 02700, 01777 },     /* dir keeps setgid */
    { "00700", 02777, D, 022, 0700, 07777 },    /* five digits clear it */
    { "700", 02777, F, 022, 0700, 07777 },      /* files do not keep it */
  };
  ROWS (t);
}

CONTRACT_TEST (adjust_who_ignores_umask, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "u+x", 0644, F, 022, 0744, 0100 },
    { "g+w", 0644, F, 0777, 0664, 0020 },
    { "a-rwx", 0777, D, 0, 0, 0777 },
    { "go-w", 0777, D, 022, 0755, 0022 },
    { "u=rw", 0777, F, 0, 0677, 04700 },
    { "o=", 0777, D, 0, 0770, 01007 },
  };
  ROWS (t);
}

CONTRACT_TEST (adjust_wholess_uses_umask, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "+x", 0644, F, 022, 0755, 0111 },
    { "-w", 0777, D, 022, 0577, 0200 },
    { "=rx", 0777, D, 022, 0555, 01777 },
    { "=rwx", 0, F, 027, 0750, 07777 },
    { "=", 0777, D, 022, 0, 01777 },
    { "+rwx", 0, F, 0777, 0, 0 },
  };
  ROWS (t);
}

CONTRACT_TEST (adjust_x_s_t_copy, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "a=X", 0777, D, 022, 0111, 07777 & ~06000 },
    { "a+X", 0644, F, 0, 0644, 0 },
    { "a+X", 0744, F, 0, 0755, 0111 },
    { "g+s", 0777, D, 022, 02777, 02000 },
    { "a+t", 0777, D, 022, 01777, 01000 },
    { "+t", 0777, D, 022, 01777, 01000 },
    { "o=u", 0750, D, 0, 0757, 01007 },
    { "u=rw,g=u", 0777, D, 022, 0667, 0770 },
  };
  ROWS (t);
}

CONTRACT_TEST (adjust_only_permission_bits_and_null_mask, "mode_compile,mode_free,mode_adjust", "-m")
{
  struct contract_mode_change *m = mode_compile ("u+w");
  CHECK (m != NULL);
  CHECK_MODE (mode_adjust (S_IFDIR | 0555, true, 022, m, NULL), 0755);
  mode_free (m);
}
