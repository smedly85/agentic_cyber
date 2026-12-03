/* Hidden duals of visible/contract/test_mode_adjust_octal.c: the same behaviours with other
   strings, modes, umasks and expected answers.  */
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
  static mode_t const um[] = { 077, 07000, 0, 0027, 05252 };
  for (unsigned v = 0; v <= 07777; v++)
    {
      char s[16];
      snprintf (s, sizeof s, "0%o", v);
      struct contract_mode_change *m = must_compile (s);
      for (mode_t old = 5; old <= 07777; old += 0251)
        CHECK_RAW (s, m, old, false, um[v % 5], v, 07777);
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
      snprintf (s, sizeof s, "%04o", v);
      struct contract_mode_change *m = must_compile (s);
      for (mode_t old = 07777; old >= 0123; old -= 0123)
        {
          mode_t keep = old & 06000 & ~v;
          CHECK_RAW (s, m, old, true, 077, keep | v, 01777 | (v & 06000));
        }
      mode_free (m);
    }
}

/* Five or more digits name every bit: a directory's set-ID bits are replaced
   too.  */
CONTRACT_TEST (adjust_octal_dir_long_replaces_all_bits, "mode_compile,mode_free,mode_adjust", "-m")
{
  for (unsigned v = 1; v <= 07777; v += 5)
    {
      char s[24];
      snprintf (s, sizeof s, "%011o", v);
      struct contract_mode_change *m = must_compile (s);
      for (mode_t old = 06000; old <= 07777; old += 0111)
        CHECK_RAW (s, m, old, true, 0777, v, 07777);
      mode_free (m);
    }
}

/* Hand-checked rows for directories (digit count, not value, decides).  */
CONTRACT_TEST (adjust_octal_dir_rows, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "640", 04700, D, 0, 04640, 01777 },
    { "0640", 02700, D, 0, 02640, 01777 },
    { "0", 04777, D, 077, 04000, 01777 },
    { "1700", 04000, D, 0, 05700, 01777 },
    { "750", 01777, D, 0, 0750, 01777 },       /* sticky is always named */
    { "4711", 02000, D, 0, 06711, 05777 },
    { "2711", 04000, D, 0, 06711, 03777 },
    { "6000", 0777, D, 0, 06000, 07777 },
    { "00640", 06000, D, 0, 0640, 07777 },
    { "0000000640", 04755, D, 0, 0640, 07777 },
    { "04711", 02777, D, 0, 04711, 07777 },    /* five digits, small value */
    { "000", 02000, D, 0, 02000, 01777 },      /* three zeros: still short */
    { "751", 04000, D, 077, 04751, 01777 },
    { "640", 04777, F, 0, 0640, 07777 },
    { "7", 06777, F, 022, 07, 07777 },
    { "2000", 04777, F, 0, 02000, 07777 },
  };
  ROWS (t);
}

/* The umask (argument) never filters an octal mode.  */
CONTRACT_TEST (adjust_octal_ignores_umask, "mode_compile,mode_free,mode_adjust", "-m")
{
  for (mode_t um = 07777; um >= 0123; um -= 0123)
    {
      CHECK_ADJ ("640", 07777, false, um, 0640, 07777);
      CHECK_ADJ ("751", 0777, true, um, 0751, 01777);
      CHECK_ADJ ("6777", 0, false, um, 06777, 07777);
      CHECK_ADJ ("00777", 04000, true, um, 0777, 07777);
    }
}

/* Octal digits after an operator: the value for every class, never filtered
   by the umask, and every bit is named (so directories do not keep set-ID
   bits).  +N sets, -N clears, =N replaces.  */
CONTRACT_TEST (adjust_octal_operand, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "-077", 0777, F, 0, 0700, 0077 },
    { "-077", 0777, F, 0777, 0700, 0077 },
    { "+2000", 0750, F, 0, 02750, 02000 },
    { "+2000", 0750, D, 0, 02750, 02000 },
    { "=640", 04777, D, 0, 0640, 07777 },      /* unlike whole-string "640" */
    { "=640", 02777, F, 022, 0640, 07777 },
    { "-w=751", 0, F, 0, 0751, 07777 },
    { "=600,g+r,-077", 0, F, 0, 0600, 07777 },
    { "g+s,=1", 07777, D, 0, 01, 07777 },
    { "-644", 0777, D, 077, 0133, 0644 },
    { "-0", 06000, D, 0, 06000, 0 },
    { "-4000", 06777, D, 0, 02777, 04000 },
  };
  ROWS (t);
  for (unsigned v = 7; v <= 07777; v += 0203)
    for (mode_t old = 3; old <= 07777; old += 0505)
      {
        char s[16];
        snprintf (s, sizeof s, "+%04o", v);
        CHECK_ADJ (s, old, false, 077, old | v, v);
        snprintf (s, sizeof s, "-%04o", v);
        CHECK_ADJ (s, old, false, 077, old & ~v, v);
        snprintf (s, sizeof s, "=%04o", v);
        CHECK_ADJ (s, old, false, 077, v, 07777);
      }
}
