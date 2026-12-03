/* Hidden duals of visible/contract/test_mode_compile_symbolic.c: the same behaviours with other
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

/* Any non-empty list of who letters (repeats and any order allowed) followed
   by an operation is valid; the letters select the union of their classes.  */
CONTRACT_TEST (compile_who_letter_lists, "mode_compile,mode_free,mode_adjust", "-m")
{
  static char const who[] = "aogu";
  static mode_t const mask[] = { 07777, 01007, 02070, 04700 };
  for (int len = 1; len <= 4; len++)
    {
      int idx[4] = { 0 };
      for (;;)
        {
          char s[16];
          mode_t sel = 0;
          for (int i = 0; i < len; i++)
            s[i] = who[idx[i]], sel |= mask[idx[i]];
          strcpy (s + len, "-wx");
          CHECK_ADJ (s, 07777, true, 0, 07777 & ~(sel & 0333), sel & 0333);
          int i = 0;
          while (i < len && ++idx[i] == 4)
            idx[i++] = 0;
          if (i == len)
            break;
        }
    }
}

/* Any sequence of permission letters from rwxXst, including none, is a valid
   operand of an operator, with or without who letters.  */
CONTRACT_TEST (compile_permission_letter_sequences, "mode_compile,mode_free", "-m")
{
  static char const perm[] = "tsXxwr";
  for (int len = 0; len <= 4; len++)
    {
      int idx[4] = { 0 };
      for (;;)
        {
          char p[8], s[16];
          for (int i = 0; i < len; i++)
            p[i] = perm[idx[i]];
          p[len] = '\0';
          snprintf (s, sizeof s, "-%s", p);
          EXPECT_VALID (s);
          snprintf (s, sizeof s, "ga+%s", p);
          EXPECT_VALID (s);
          snprintf (s, sizeof s, "u=%s,o-%s", p, p);
          EXPECT_VALID (s);
          int i = 0;
          while (i < len && ++idx[i] == 6)
            idx[i++] = 0;
          if (i == len)
            break;
        }
    }
}

/* A copy operand is exactly one of u, g, o, possibly followed by more
   operations or another clause.  */
CONTRACT_TEST (compile_copy_operands, "mode_compile,mode_free", "-m")
{
  static char const *const ok[] = {
    "g=o", "o+u", "u-g", "a+g", "-u", "=g", "o=o", "ug=o", "go-u", "g=u-o",
    "o=g,g=u", "g=o+w", "-g-", "u+o=u-g",
  };
  for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
    EXPECT_VALID (ok[i]);
  static char const *const bad[] = {
    "g=uu", "o+ug", "g-ux", "g=wu", "o=a", "a=ua", "+oo", "g=o5", "-gs",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    EXPECT_INVALID (bad[i]);
}

/* Octal digits after an operator: only without who letters, and only as the
   end of the clause; value at most 07777.  */
CONTRACT_TEST (compile_octal_operand, "mode_compile,mode_free", "-m")
{
  static char const *const ok[] = {
    "=640", "-2000", "+0", "=00000000017", "-7777", "-w+644", "u+r,=600,+t",
    "+711", "=1,g=s",
  };
  for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
    EXPECT_VALID (ok[i]);
  static char const *const bad[] = {
    "g=640", "o-1", "ua+7", "u=0",            /* octal with a who list */
    "=640w", "=640-w", "=6+", "=6g",           /* octal must end the clause */
    "-20000", "=17777", "+000000077777", "-1000000000000000000000",
    "=9", "-8", "=69", "g=w=6", "= 6", "=6,", "-w6",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    EXPECT_INVALID (bad[i]);
}

/* Several operations in one clause and empty permission lists are valid.  */
CONTRACT_TEST (compile_operation_sequences, "mode_compile,mode_free", "-m")
{
  static char const *const ok[] = {
    "g-x+r=w", "uo-=+", "o=g-X+u", "o=", "g+", "ug-", "+,-", "=+-", "a=,u+,g-",
    "--", "==", "o-t+s=X-w+x=r", "g=,o=,u=",
  };
  for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
    EXPECT_VALID (ok[i]);
}

/* Clauses are separated by single commas; no empty clause anywhere, no
   spaces.  */
CONTRACT_TEST (compile_comma_separated_clauses, "mode_compile,mode_free,mode_adjust", "-m")
{
  EXPECT_VALID ("g=r,o=rw,u=");
  EXPECT_VALID ("o-x,-r");
  static char const *const bad[] = {
    ",,,", "g-w,", ",o=", "g-w,,o=x", " ,", "g-w, o=x", "g-w\t,o=x",
    "o=rw,", "u=x,,,g=x", ",g-x", "g-w,\n",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    EXPECT_INVALID (bad[i]);
  /* Many clauses. */
  char *s = repeat ("o+x,", 3000);
  s[strlen (s) - 1] = '\0';
  CHECK_ADJ (s, 0640, false, 0777, 0641, 0001);
  free (s);
}

/* Who letters need an operator; unknown letters and stray characters are
   invalid wherever they appear.  */
CONTRACT_TEST (compile_invalid_letters, "mode_compile", "-m")
{
  static char const *const bad[] = {
    "y", "g", "go", "uog", "w", "X", "t", "rws", "G+w", "g+W", "g+R", "g+X+K",
    "g+s S", "g+wy", "gy+w", "g+w y", "g =w", "g= w", "g+w\r", " g+w",
    "c+w", "f=w", "o+a", "g+o+a", "g^w", "g&w", "g?w", "g;w", "g+$",
    "-\xfe", "\xfeg-w", "g-w\x81", "g+m", "g+M", "g-+w,", "=g w", "-gw", "g+k",
    "y-w", "O+w", "g+t r", "+o+k", "-wg",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    EXPECT_INVALID (bad[i]);
}

/* Inserting or substituting an invalid character at any position of a valid
   mode makes it invalid.  */
CONTRACT_TEST (compile_invalid_character_at_every_position, "mode_compile,mode_free", "-m")
{
  static char const *const good[] = {
    "g=rx,o=,u=rwx", "o-X", "o+t,ug-s", "=0640", "uo+rw-x=g", "-w=711,g+x",
  };
  for (size_t g = 0; g < sizeof good / sizeof *good; g++)
    {
      EXPECT_VALID (good[g]);
      size_t n = strlen (good[g]);
      for (size_t i = 0; i <= n; i++)
        for (char const *bad = "y\t9#\x80"; *bad; bad++)
          {
            char s[64];
            snprintf (s, sizeof s, "%.*s%c%s", (int) i, good[g], *bad, good[g] + i);
            EXPECT_INVALID (s);
            if (i < n)
              {
                snprintf (s, sizeof s, "%.*s%c%s", (int) i, good[g], *bad, good[g] + i + 1);
                EXPECT_INVALID (s);
              }
          }
    }
}

/* Long expressions: tens of thousands of operations in one clause.  */
CONTRACT_TEST (compile_long_operation_chains, "mode_compile,mode_free,mode_adjust", "-m")
{
  char *s = repeat ("-x=w+r", 25000);
  CHECK_ADJ (s, 0, false, 077, 0600, 07777);
  free (s);
  s = repeat ("+", 120000);
  CHECK_ADJ (s, 0750, false, 0, 0750, 0);
  free (s);
  s = repeat ("g-w", 40000);
  s[1] = '*';
  EXPECT_INVALID (s);
  free (s);
}
