/* Hidden duals of visible/contract/test_mode_compile_octal.c: the same behaviours with other
   strings, modes, umasks and expected answers.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"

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

/* Compile S, apply it once, release the handle.  */
static mode_t
apply (char const *s, mode_t old, bool dir, mode_t um, mode_t *bits)
{
  struct contract_mode_change *m = must_compile (s);
  mode_t r = mode_adjust (old, dir, um, m, bits);
  mode_free (m);
  return r;
}

#define CHECK_ADJ(s, old, dir, um, emode, ebits)                            \
  do { mode_t b_ = 0123;                                                    \
       mode_t r_ = apply ((s), (old), (dir), (um), &b_);                    \
       if (r_ != (mode_t) (emode) || b_ != (mode_t) (ebits))                \
         UNIT_FAIL ("\"%.60s\" on 0%o (%s, umask 0%o): mode 0%o bits 0%o, " \
                    "expected mode 0%o bits 0%o", (s), (unsigned) (old),    \
                    (dir) ? "dir" : "file", (unsigned) (um), (unsigned) r_,  \
                    (unsigned) b_, (unsigned) (emode), (unsigned) (ebits));  \
     } while (0)

static char *
repeat (char const *unit, size_t times)
{
  size_t u = strlen (unit);
  char *s = malloc (u * times + 1);
  if (!s)
    UNIT_FAIL ("malloc");
  for (size_t i = 0; i < times; i++)
    memcpy (s + i * u, unit, u);
  s[u * times] = '\0';
  return s;
}

/* -- tests -- */

/* Every value written with PAD leading zeros is valid and, on a regular file,
   replaces every mode bit whatever the umask.  */
CONTRACT_TEST (compile_octal_every_value_padded, "mode_compile,mode_free,mode_adjust", "-m")
{
  static int const pads[] = { 4, 5, 7, 20 };
  for (size_t p = 0; p < sizeof pads / sizeof *pads; p++)
    for (unsigned v = 0; v <= 07777; v++)
      {
        char s[64];
        snprintf (s, sizeof s, "%.*s%o", pads[p], "00000000000000000000", v);
        CHECK_ADJ (s, (v * 5u + 03) & 07777, false, 022, v, 07777);
      }
}

/* Values above 07777 are invalid, however they are written; no wrap-around
   of the accumulated value.  */
CONTRACT_TEST (compile_octal_above_07777_invalid, "mode_compile,mode_free,mode_adjust", "-m")
{
  static char const *const bad[] = {
    "12345", "20000", "000000000000010001", "777777", "0010000",
    "37777777777",                      /* 2^32 - 1 */
    "40000000644",                      /* 2^32 + 0644 */
    "20000000000",                      /* 2^31 */
    "2000000000000000000644",           /* 2^64 + 0644 */
    "1777777777777777777777",           /* 2^64 - 1 */
    "123456701234567012345670123456701234567",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    EXPECT_INVALID (bad[i]);
  for (unsigned v = 020000; v <= 077777; v += 0333)
    {
      char s[16];
      snprintf (s, sizeof s, "%o", v);
      EXPECT_INVALID (s);
    }
  /* The boundary itself is valid. */
  CHECK_ADJ ("7777", 0, false, 0777, 07777, 07777);
  CHECK_ADJ ("000000000000000000000000000000001", 07777, false, 0, 01, 07777);
}

/* An octal mode is digits 0-7 and nothing else.  */
CONTRACT_TEST (compile_octal_non_octal_characters_invalid, "mode_compile", "-m")
{
  static char const *const bad[] = {
    "88", "98", "6408", "6409", "640b", "640\t", "\t640", "640,", "640,g+w",
    "64+0", "640-", "0X1A4", "0b101", "6.4", "2e2", "640\r", "1g", "1,",
    "01,1", "7777z", "1 ", "755o", "640=", "6 4 0", "0644\n", "0-",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    EXPECT_INVALID (bad[i]);
}

/* A single digit is a complete mode.  */
CONTRACT_TEST (compile_octal_single_digits, "mode_compile,mode_free,mode_adjust", "-m")
{
  for (char c = '0'; c <= '7'; c++)
    {
      char s[2] = { c, 0 };
      CHECK_ADJ (s, 0644, false, 077, (mode_t) (c - '0'), 07777);
      CHECK_ADJ (s, 04000, false, 0, (mode_t) (c - '0'), 07777);
    }
}

/* Very long zero padding is still one valid octal mode (and five or more
   digits on a directory clear its set-ID bits).  */
CONTRACT_TEST (compile_octal_long_zero_padding, "mode_compile,mode_free,mode_adjust", "-m")
{
  char *s = repeat ("0", 70000);
  memcpy (s + 70000 - 4, "0750", 4);
  CHECK_ADJ (s, 06000, true, 077, 0750, 07777);
  memcpy (s + 70000 - 4, "1644", 4);
  CHECK_ADJ (s, 0777, false, 0, 01644, 07777);
  free (s);
  s = repeat ("0", 70000);
  s[0] = '9';
  EXPECT_INVALID (s);
  free (s);
}
