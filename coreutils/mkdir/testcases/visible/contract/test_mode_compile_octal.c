/* Contract "mode_compile" (with "mode_adjust" to observe what was compiled):
   numeric (octal) -m arguments.  Every value 0..07777 with leading zeros,
   values above 07777 (including ones that would wrap a 32- or 64-bit
   accumulator), non-octal characters anywhere, and very long zero padding.
   Adapted from visible/unit/test_modechange_octal.c; only the contract's
   observable results (handle or NULL, new mode, affected bits) are checked.  */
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
  static int const pads[] = { 0, 1, 2, 3 };
  for (size_t p = 0; p < sizeof pads / sizeof *pads; p++)
    for (unsigned v = 0; v <= 07777; v++)
      {
        char s[64];
        snprintf (s, sizeof s, "%.*s%o", pads[p], "0000000000", v);
        CHECK_ADJ (s, 07777 & ~v, false, 0777, v, 07777);
      }
}

/* Values above 07777 are invalid, however they are written; no wrap-around
   of the accumulated value.  */
CONTRACT_TEST (compile_octal_above_07777_invalid, "mode_compile,mode_free,mode_adjust", "-m")
{
  static char const *const bad[] = {
    "10000", "17777", "77777", "010000", "0000000010000",
    "7777777777777777777777777777",     /* overflows any integer type */
    "40000000000",                      /* 2^32: wraps a 32-bit value to 0 */
    "40000000755",                      /* 2^32 + 0755 */
    "2000000000000000000000",           /* 2^64 */
    "100000000000",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    EXPECT_INVALID (bad[i]);
  for (unsigned v = 010000; v <= 017777; v += 0111)
    {
      char s[16];
      snprintf (s, sizeof s, "%o", v);
      EXPECT_INVALID (s);
    }
  /* The boundary itself is valid. */
  CHECK_ADJ ("07777", 0, false, 0, 07777, 07777);
  CHECK_ADJ ("0000000000000000000000000007777", 0, false, 0, 07777, 07777);
}

/* An octal mode is digits 0-7 and nothing else.  */
CONTRACT_TEST (compile_octal_non_octal_characters_invalid, "mode_compile", "-m")
{
  static char const *const bad[] = {
    "8", "9", "78", "7558", "7559", "755a", "755 ", " 755", "755,", "755,u+x",
    "75-5", "755=", "0x1ff", "0o755", "7.5", "1e3", "755\n", "0u", "0,",
    "00,0", "07777a", "0\t", "644r", "755+", "7 5 5", "0755\r",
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
      CHECK_ADJ (s, 07777, false, 0, (mode_t) (c - '0'), 07777);
      CHECK_ADJ (s, 0, false, 0777, (mode_t) (c - '0'), 07777);
    }
}

/* Very long zero padding is still one valid octal mode (and five or more
   digits on a directory clear its set-ID bits).  */
CONTRACT_TEST (compile_octal_long_zero_padding, "mode_compile,mode_free,mode_adjust", "-m")
{
  char *s = repeat ("0", 100000);
  CHECK_ADJ (s, 07777, true, 0, 0, 07777);
  s[99999] = '7';
  CHECK_ADJ (s, 0, false, 0, 07, 07777);
  free (s);
  s = repeat ("0", 100000);
  s[99999] = '8';
  EXPECT_INVALID (s);
  free (s);
}
