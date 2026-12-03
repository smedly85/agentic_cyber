/* Contract "mode_adjust" (with "mode_compile"): numeric modes.  A
   whole-string octal mode replaces every bit of a non-directory; on a
   directory, one to four digits keep the set-ID bits they do not set, five or
   more replace them; the umask is never applied; octal operands after an
   operator (=N, +N, -N) name every bit.  Adapted from
   visible/unit/test_modechange_octal.c and test_modechange_adjust.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

static struct contract_mode_change *
must_compile (char const *s)
{
  struct contract_mode_change *m = mode_compile (s);
  if (!m)
    UNIT_FAIL ("mode_compile (\"%.200s\") == NULL, expected a handle", s);
  return m;
}

#define EXPECT_VALID(s) mode_free (must_compile (s))
#define EXPECT_INVALID(s)                                                   \
  do { char const *s_ = (s);                                                \
       struct contract_mode_change *m_ = mode_compile (s_);                 \
       if (m_) UNIT_FAIL ("mode_compile (\"%.200s\") != NULL, expected NULL", s_); \
     } while (0)

/* Apply the compiled M (from string S) and compare mode and affected bits;
   the bits output starts out as garbage so that it must be written.  */
#define CHECK_RAW(s, m, old, dir, um, emode, ebits)                         \
  do { mode_t b_ = 0123;                                                    \
       mode_t r_ = mode_adjust ((old), (dir), (um), (m), &b_);              \
       if (r_ != (mode_t) (emode) || b_ != (mode_t) (ebits))                \
         UNIT_FAIL ("\"%.60s\" on 0%o (%s, umask 0%o): mode 0%o bits 0%o, " \
                    "expected mode 0%o bits 0%o", (s), (unsigned) (old),    \
                    (dir) ? "dir" : "file", (unsigned) (um), (unsigned) r_,  \
                    (unsigned) b_, (unsigned) (emode), (unsigned) (ebits));  \
     } while (0)

/* Compile S, check one application, release the handle.  */
#define CHECK_ADJ(s, old, dir, um, emode, ebits)                            \
  do { struct contract_mode_change *h_ = must_compile (s);                  \
       CHECK_RAW ((s), h_, (old), (dir), (um), (emode), (ebits));           \
       mode_free (h_); } while (0)

enum { F = 0, D = 1 };
struct row { char const *s; mode_t old; bool dir; mode_t um; mode_t mode, bits; };

static void
check_rows (struct row const *t, size_t n)
{
  for (size_t i = 0; i < n; i++)
    CHECK_ADJ (t[i].s, t[i].old, t[i].dir, t[i].um, t[i].mode, t[i].bits);
}
#define ROWS(t) check_rows (t, sizeof t / sizeof *t)

/* -- tests -- */

/* A whole-string octal mode on a non-directory replaces every mode bit,
   whatever the old mode and the umask; the affected mask is 07777.  */
CONTRACT_TEST (adjust_octal_file_replaces_all_bits, "mode_compile,mode_free,mode_adjust", "-m")
{
  static mode_t const um[] = { 0, 022, 0777, 07777 };
  for (unsigned v = 0; v <= 07777; v++)
    {
      char s[16];
      snprintf (s, sizeof s, "%o", v);
      struct contract_mode_change *m = must_compile (s);
      for (mode_t old = 0; old <= 07777; old += 0177)
        CHECK_RAW (s, m, old, false, um[v % 4], v, 07777);
      mode_free (m);
    }
}

/* With one to four digits, a directory keeps the set-user-ID and
   set-group-ID bits the digits do not set; digits that set them do.  The
   sticky bit and the permission bits are always replaced.  */
CONTRACT_TEST (adjust_octal_dir_short_keeps_setid, "mode_compile,mode_free,mode_adjust", "-m")
{
  for (unsigned v = 0; v <= 07777; v++)
    {
      char s[16];
      snprintf (s, sizeof s, "%o", v);
      struct contract_mode_change *m = must_compile (s);
      for (mode_t old = 0; old <= 07777; old += 0321)
        {
          mode_t keep = old & 06000 & ~v;
          CHECK_RAW (s, m, old, true, 022, keep | v, 01777 | (v & 06000));
        }
      mode_free (m);
    }
}

/* Five or more digits name every bit: a directory's set-ID bits are replaced
   too.  */
CONTRACT_TEST (adjust_octal_dir_long_replaces_all_bits, "mode_compile,mode_free,mode_adjust", "-m")
{
  for (unsigned v = 0; v <= 07777; v += 3)
    {
      char s[16];
      snprintf (s, sizeof s, "%05o", v);
      struct contract_mode_change *m = must_compile (s);
      for (mode_t old = 0; old <= 07777; old += 01011)
        CHECK_RAW (s, m, old, true, 0, v, 07777);
      mode_free (m);
    }
}

/* Hand-checked rows for directories (digit count, not value, decides).  */
CONTRACT_TEST (adjust_octal_dir_rows, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "755", 06777, D, 0, 06755, 01777 },
    { "0755", 06777, D, 0, 06755, 01777 },
    { "000", 06777, D, 0, 06000, 01777 },
    { "1755", 06000, D, 0, 07755, 01777 },
    { "0755", 01000, D, 0, 0755, 01777 },      /* sticky is always named */
    { "2755", 04000, D, 0, 06755, 03777 },
    { "4755", 02000, D, 0, 06755, 05777 },
    { "6755", 0, D, 0, 06755, 07777 },
    { "00755", 06777, D, 0, 0755, 07777 },
    { "000755", 06777, D, 0, 0755, 07777 },
    { "02755", 04777, D, 0, 02755, 07777 },    /* five digits, small value */
    { "0000", 06777, D, 0, 06000, 01777 },     /* four zeros: still short */
    { "700", 02777, D, 022, 02700, 01777 },
    { "755", 06777, F, 0, 0755, 07777 },
    { "0", 07777, F, 0, 0, 07777 },
    { "4000", 0, F, 0, 04000, 07777 },
  };
  ROWS (t);
}

/* The umask (argument) never filters an octal mode.  */
CONTRACT_TEST (adjust_octal_ignores_umask, "mode_compile,mode_free,mode_adjust", "-m")
{
  for (mode_t um = 0; um <= 07777; um += 0111)
    {
      CHECK_ADJ ("777", 0, false, um, 0777, 07777);
      CHECK_ADJ ("777", 0, true, um, 0777, 01777);
      CHECK_ADJ ("7777", 0, false, um, 07777, 07777);
      CHECK_ADJ ("01777", 06000, true, um, 01777, 07777);
    }
}

/* Octal digits after an operator: the value for every class, never filtered
   by the umask, and every bit is named (so directories do not keep set-ID
   bits).  +N sets, -N clears, =N replaces.  */
CONTRACT_TEST (adjust_octal_operand, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "-022", 0777, F, 0, 0755, 0022 },
    { "-022", 0777, F, 0777, 0755, 0022 },
    { "+4000", 0755, F, 0, 04755, 04000 },
    { "+4000", 0755, D, 0, 04755, 04000 },
    { "=755", 06777, D, 0, 0755, 07777 },      /* unlike whole-string "755" */
    { "=755", 06777, F, 077, 0755, 07777 },
    { "+r=755", 0, F, 0, 0755, 07777 },
    { "=644,u+x,-022", 0, F, 0, 0744, 07777 },
    { "u+s,=0", 07777, D, 0, 0, 07777 },
    { "-755", 0777, D, 022, 0022, 0755 },
    { "+0", 0644, D, 0, 0644, 0 },
    { "-6000", 06777, D, 0, 0777, 06000 },
  };
  ROWS (t);
  for (unsigned v = 0; v <= 07777; v += 0101)
    for (mode_t old = 0; old <= 07777; old += 0707)
      {
        char s[16];
        snprintf (s, sizeof s, "+%o", v);
        CHECK_ADJ (s, old, true, 0777, old | v, v);
        snprintf (s, sizeof s, "-%o", v);
        CHECK_ADJ (s, old, true, 0777, old & ~v, v);
        snprintf (s, sizeof s, "=%o", v);
        CHECK_ADJ (s, old, true, 0777, v, 07777);
      }
}
