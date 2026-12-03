/* Contract "mode_compile": which symbolic -m arguments are valid (the chmod
   grammar of GNU Coreutils 9.11): who lists, permission letters, copy
   operands, octal operands after an operator, operation sequences, comma
   lists, invalid characters at every position, very long expressions.
   Adapted from visible/unit/test_modechange_parse.c; validity is observed
   through the handle or NULL, and (where noted) the compiled meaning through
   mode_adjust.  */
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
  static char const who[] = "ugoa";
  static mode_t const mask[] = { 04700, 02070, 01007, 07777 };
  for (int len = 1; len <= 4; len++)
    {
      int idx[4] = { 0 };
      for (;;)
        {
          char s[16];
          mode_t sel = 0;
          for (int i = 0; i < len; i++)
            s[i] = who[idx[i]], sel |= mask[idx[i]];
          strcpy (s + len, "+r");
          CHECK_ADJ (s, 0, false, 0777, sel & 0444, sel & 0444);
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
  static char const perm[] = "rwxXst";
  for (int len = 0; len <= 4; len++)
    {
      int idx[4] = { 0 };
      for (;;)
        {
          char p[8], s[16];
          for (int i = 0; i < len; i++)
            p[i] = perm[idx[i]];
          p[len] = '\0';
          snprintf (s, sizeof s, "+%s", p);
          EXPECT_VALID (s);
          snprintf (s, sizeof s, "o=%s", p);
          EXPECT_VALID (s);
          snprintf (s, sizeof s, "ug-%s", p);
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
    "u=g", "g+u", "o-g", "a=u", "=o", "+u", "u=u", "go=u", "ug-g", "u=g+o",
    "u=g,o=u", "u=g-r", "+u+", "a-o=g+u",
  };
  for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
    EXPECT_VALID (ok[i]);
  static char const *const bad[] = {
    "u=gg", "u=go", "u=gr", "u=rg", "u=a", "u+ux", "=ua", "u=g7", "+uX",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    EXPECT_INVALID (bad[i]);
}

/* Octal digits after an operator: only without who letters, and only as the
   end of the clause; value at most 07777.  */
CONTRACT_TEST (compile_octal_operand, "mode_compile,mode_free", "-m")
{
  static char const *const ok[] = {
    "=755", "+4000", "-0", "-0000000022", "=7777", "+r=755", "=644,u+x,-022",
    "-755", "=0,u=rwx",
  };
  for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
    EXPECT_VALID (ok[i]);
  static char const *const bad[] = {
    "u=755", "a+7", "ugo-1", "o=0",           /* octal with a who list */
    "=755r", "=755+r", "=7-", "=7u",           /* octal must end the clause */
    "=10000", "+77777", "-0000010000", "=7777777777777777777777",
    "=8", "+9", "=78", "u=r=7", "=7 ", "=7,", "+r7",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    EXPECT_INVALID (bad[i]);
}

/* Several operations in one clause and empty permission lists are valid.  */
CONTRACT_TEST (compile_operation_sequences, "mode_compile,mode_free", "-m")
{
  static char const *const ok[] = {
    "u+r-w=x", "go=+-", "a=u+X-o", "=", "+", "-", "u=", "a-", "ugo+", "=,=",
    "-+=", "u+r-w=x+X-s=t", "o=,u=,g=",
  };
  for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
    EXPECT_VALID (ok[i]);
}

/* Clauses are separated by single commas; no empty clause anywhere, no
   spaces.  */
CONTRACT_TEST (compile_comma_separated_clauses, "mode_compile,mode_free,mode_adjust", "-m")
{
  EXPECT_VALID ("u=rwx,g=rx,o=");
  EXPECT_VALID ("u+r,+w");
  static char const *const bad[] = {
    "", ",", ",u+r", "u+r,", "u+r,,g+w", ",,", "u+r, g+w", "u+r ,g+w",
    "u=rwx,", "a=r,,", ",u+x",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    EXPECT_INVALID (bad[i]);
  /* Many clauses. */
  char *s = repeat ("a-w,", 5000);
  s[strlen (s) - 1] = '\0';
  CHECK_ADJ (s, 0777, false, 0, 0555, 0222);
  free (s);
}

/* Who letters need an operator; unknown letters and stray characters are
   invalid wherever they appear.  */
CONTRACT_TEST (compile_invalid_letters, "mode_compile", "-m")
{
  static char const *const bad[] = {
    "z", "u", "ug", "ugo", "r", "x", "s", "rwx", "U+r", "u+R", "u+W", "u+S",
    "u+T", "u+x X", "u+xz", "uz+r", "u+r z", "u =r", "u= r", "u+r\n", "\tu+r",
    "b+r", "e=r", "a+a", "u+g+a", "u!r", "u*r", "u~r", "u:r", "u+%", "+\xff",
    "\xffu+r", "u+r\x80", "u+l", "u+L", "u+-x,", "=u r", "+ur", "u+q", "z+r",
    "A+r", "u+X x", "-u-k", "+ru",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    EXPECT_INVALID (bad[i]);
}

/* Inserting or substituting an invalid character at any position of a valid
   mode makes it invalid.  */
CONTRACT_TEST (compile_invalid_character_at_every_position, "mode_compile,mode_free", "-m")
{
  static char const *const good[] = {
    "u=rwx,g=rx,o=", "a+X", "ug+s,o-t", "=755", "go-wx+r=u", "+r=644,o-x",
  };
  for (size_t g = 0; g < sizeof good / sizeof *good; g++)
    {
      EXPECT_VALID (good[g]);
      size_t n = strlen (good[g]);
      for (size_t i = 0; i <= n; i++)
        for (char const *bad = "z !8\x7f"; *bad; bad++)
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
  char *s = repeat ("+r-w=x", 20000);
  CHECK_ADJ (s, 0777, false, 022, 0111, 07777);
  free (s);
  s = repeat ("=", 100000);
  CHECK_ADJ (s, 0777, false, 0, 0, 07777);
  free (s);
  s = repeat ("u+r", 30000);
  s[strlen (s) - 1] = 'q';
  EXPECT_INVALID (s);
  free (s);
}
