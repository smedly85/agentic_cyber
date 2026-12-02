/* modechange.c (gnulib): mode_compile on symbolic mode strings, checked at the
   level of the compiled change list (op, flag, affected, value, mentioned and
   the MODE_DONE sentinel): who letters, operators, permission letters, copy
   forms, octal after an operator, several operators per clause, comma lists,
   empty permission lists.  */
#include "modechange.c"
#include "unit.h"
#include "test_modechange_util.h"

SIGNATURE (mode_compile, struct mode_change *, char const *);

enum { U = 04700, G = 02070, O = 01007, A = 07777 };

static size_t
count_nodes (struct mode_change const *m)
{
  size_t n = 0;
  while (m[n].flag != MODE_DONE)
    n++;
  return n;
}

TEST (who_letters_affected_bits)
{
  static struct { char const *s; mode_t aff; } const t[] = {
    { "u+r", U }, { "g+r", G }, { "o+r", O }, { "a+r", A },
    { "ug+r", U | G }, { "uo+r", U | O }, { "go+r", G | O }, { "ugo+r", A },
    { "uu+r", U }, { "gug+r", U | G }, { "aaaa+r", A }, { "ua+r", A },
    { "+r", 0 }, { "ogu+r", A },
  };
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    {
      struct mode_change *m = mode_compile (t[i].s);
      CHECK (m);
      CHECK_INT (count_nodes (m), 1);
      CHECK_INT (m[0].affected, t[i].aff);
      CHECK_INT (m[0].op, '+');
      CHECK_INT (m[0].value, 0444);
      CHECK_INT (m[0].mentioned, t[i].aff ? t[i].aff & 0444 : 0444);
      free (m);
    }
}

TEST (operators)
{
  static char const ops[] = "+-=";
  for (int i = 0; i < 3; i++)
    {
      char s[4] = { 'g', ops[i], 'w', 0 };
      struct mode_change *m = mode_compile (s);
      CHECK_NODE (&m[0], ops[i], MODE_ORDINARY_CHANGE, G, 0222, 020);
      CHECK_INT (m[1].flag, MODE_DONE);
      free (m);
    }
}

TEST (perm_letters_values)
{
  static struct { char const *perm; mode_t val; char flag; } const t[] = {
    { "r", 0444, MODE_ORDINARY_CHANGE }, { "w", 0222, MODE_ORDINARY_CHANGE },
    { "x", 0111, MODE_ORDINARY_CHANGE }, { "s", 06000, MODE_ORDINARY_CHANGE },
    { "t", 01000, MODE_ORDINARY_CHANGE }, { "X", 0, MODE_X_IF_ANY_X },
    { "", 0, MODE_ORDINARY_CHANGE }, { "rwx", 0777, MODE_ORDINARY_CHANGE },
    { "rwxst", 07777, MODE_ORDINARY_CHANGE }, { "Xr", 0444, MODE_X_IF_ANY_X },
    { "rX", 0444, MODE_X_IF_ANY_X }, { "XX", 0, MODE_X_IF_ANY_X },
    { "rrr", 0444, MODE_ORDINARY_CHANGE }, { "xX", 0111, MODE_X_IF_ANY_X },
    { "tsxwrX", 07777, MODE_X_IF_ANY_X },
  };
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    {
      char s[16];
      snprintf (s, sizeof s, "+%s", t[i].perm);
      struct mode_change *m = mode_compile (s);
      if (!m)
        UNIT_FAIL ("%s rejected", s);
      CHECK_NODE (&m[0], '+', t[i].flag, 0, t[i].val, t[i].val);
      CHECK_INT (count_nodes (m), 1);
      free (m);
      /* With a who letter, 'mentioned' is restricted to the who bits. */
      snprintf (s, sizeof s, "o=%s", t[i].perm);
      m = mode_compile (s);
      CHECK_NODE (&m[0], '=', t[i].flag, O, t[i].val, O & t[i].val);
      free (m);
    }
}

TEST (copy_forms)
{
  static struct { char const *s; char op; mode_t aff, val, ment; } const t[] = {
    { "u=g", '=', U, 0070, 0 }, { "g+u", '+', G, 0700, 0 },
    { "o-g", '-', O, 0070, 0 }, { "a=u", '=', A, 0700, 0700 },
    { "=o", '=', 0, 0007, 0007 }, { "+u", '+', 0, 0700, 0700 },
    { "u=u", '=', U, 0700, 0700 }, { "go=u", '=', G | O, 0700, 0 },
    { "ug-g", '-', U | G, 0070, 0070 },
  };
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    {
      struct mode_change *m = mode_compile (t[i].s);
      if (!m)
        UNIT_FAIL ("%s rejected", t[i].s);
      CHECK_NODE (&m[0], t[i].op, MODE_COPY_EXISTING, t[i].aff, t[i].val, t[i].ment);
      CHECK_INT (count_nodes (m), 1);
      free (m);
    }
}

TEST (copy_form_takes_exactly_one_letter)
{
  CHECK_INVALID ("u=gg");
  CHECK_INVALID ("u=go");
  CHECK_INVALID ("u=gr");
  CHECK_INVALID ("u=rg");
  CHECK_INVALID ("u=a");     /* 'a' is not a copy source */
  CHECK_INVALID ("u+ux");
  CHECK_VALID ("u=g+o");
  CHECK_VALID ("u=g,o=u");
  CHECK_VALID ("u=g-r");
}

TEST (octal_after_operator)
{
  struct mode_change *m = mode_compile ("=755");
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, A, 0755, A);
  CHECK_INT (count_nodes (m), 1);
  free (m);
  m = mode_compile ("+4000");
  CHECK_NODE (&m[0], '+', MODE_ORDINARY_CHANGE, A, 04000, A);
  free (m);
  m = mode_compile ("-0");
  CHECK_NODE (&m[0], '-', MODE_ORDINARY_CHANGE, A, 0, A);
  free (m);
  m = mode_compile ("-0000000022");
  CHECK_NODE (&m[0], '-', MODE_ORDINARY_CHANGE, A, 022, A);
  free (m);
  m = mode_compile ("=7777");
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, A, 07777, A);
  free (m);
  /* An earlier operator without a who list does not stop a later octal one. */
  m = mode_compile ("+r=755");
  CHECK_INT (count_nodes (m), 2);
  CHECK_NODE (&m[0], '+', MODE_ORDINARY_CHANGE, 0, 0444, 0444);
  CHECK_NODE (&m[1], '=', MODE_ORDINARY_CHANGE, A, 0755, A);
  free (m);
  m = mode_compile ("=644,u+x,-022");
  CHECK_INT (count_nodes (m), 3);
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, A, 0644, A);
  CHECK_NODE (&m[1], '+', MODE_ORDINARY_CHANGE, U, 0111, 0100);
  CHECK_NODE (&m[2], '-', MODE_ORDINARY_CHANGE, A, 022, A);
  free (m);
}

TEST (octal_after_operator_invalid)
{
  static char const *const bad[] = {
    "u=755", "a+7", "ugo-1", "o=0",           /* octal with a who list */
    "=755r", "=755+r", "=7-", "=7u",           /* octal must end the clause */
    "=10000", "+77777", "-0000010000", "=7777777777777777777777",
    "=8", "+9", "=78", "u=r=7", "=7 ",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    CHECK_INVALID (bad[i]);
}

TEST (several_operators_in_clause)
{
  struct mode_change *m = mode_compile ("u+r-w=x");
  CHECK_INT (count_nodes (m), 3);
  CHECK_NODE (&m[0], '+', MODE_ORDINARY_CHANGE, U, 0444, 0400);
  CHECK_NODE (&m[1], '-', MODE_ORDINARY_CHANGE, U, 0222, 0200);
  CHECK_NODE (&m[2], '=', MODE_ORDINARY_CHANGE, U, 0111, 0100);
  free (m);
  m = mode_compile ("go=+-");    /* three empty operations */
  CHECK_INT (count_nodes (m), 3);
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, G | O, 0, 0);
  CHECK_NODE (&m[1], '+', MODE_ORDINARY_CHANGE, G | O, 0, 0);
  CHECK_NODE (&m[2], '-', MODE_ORDINARY_CHANGE, G | O, 0, 0);
  free (m);
  m = mode_compile ("a=u+X-o");
  CHECK_INT (count_nodes (m), 3);
  CHECK_NODE (&m[0], '=', MODE_COPY_EXISTING, A, 0700, 0700);
  CHECK_NODE (&m[1], '+', MODE_X_IF_ANY_X, A, 0, 0);
  CHECK_NODE (&m[2], '-', MODE_COPY_EXISTING, A, 0007, 0007);
  free (m);
}

TEST (comma_lists)
{
  struct mode_change *m = mode_compile ("u=rwx,g=rx,o=");
  CHECK_INT (count_nodes (m), 3);
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, U, 0777, 0700);
  CHECK_NODE (&m[1], '=', MODE_ORDINARY_CHANGE, G, 0555, 050);
  CHECK_NODE (&m[2], '=', MODE_ORDINARY_CHANGE, O, 0, 0);
  free (m);
  /* The who list does not carry over a comma. */
  m = mode_compile ("u+r,+w");
  CHECK_NODE (&m[1], '+', MODE_ORDINARY_CHANGE, 0, 0222, 0222);
  free (m);
  /* Many clauses. */
  char *s = repeat_str ("a+r,", 5000);
  s[strlen (s) - 1] = '\0';
  m = mode_compile (s);
  CHECK (m);
  CHECK_INT (count_nodes (m), 5000);
  for (size_t i = 0; i < 5000; i++)
    CHECK_NODE (&m[i], '+', MODE_ORDINARY_CHANGE, A, 0444, 0444);
  free (m);
  free (s);
}

TEST (comma_list_invalid)
{
  static char const *const bad[] = {
    "", ",", ",u+r", "u+r,", "u+r,,g+w", ",,", "u+r, g+w", "u+r ,g+w",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    CHECK_INVALID (bad[i]);
}

TEST (empty_perms)
{
  static char const *const ok[] = { "=", "+", "-", "u=", "a-", "ugo+", "=,=", "-+=" };
  for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
    {
      struct mode_change *m = mode_compile (ok[i]);
      if (!m)
        UNIT_FAIL ("\"%s\" rejected", ok[i]);
      for (size_t j = 0; m[j].flag != MODE_DONE; j++)
        {
          CHECK_INT (m[j].value, 0);
          CHECK_INT (m[j].mentioned, 0);
          CHECK_INT (m[j].flag, MODE_ORDINARY_CHANGE);
        }
      free (m);
    }
}

TEST (many_operators_one_clause)
{
  /* The result array is sized by counting operator characters. */
  char *s = repeat_str ("+r-w=x", 20000);
  struct mode_change *m = mode_compile (s);
  CHECK (m);
  CHECK_INT (count_nodes (m), 60000);
  CHECK_NODE (&m[59999], '=', MODE_ORDINARY_CHANGE, 0, 0111, 0111);
  free (m);
  free (s);
  s = repeat_str ("=", 100000);
  m = mode_compile (s);
  CHECK_INT (count_nodes (m), 100000);
  free (m);
  free (s);
}

TEST (invalid_letters_everywhere)
{
  static char const *const bad[] = {
    "z", "u", "ug", "r", "x", "s", "rwx", "U+r", "u+R", "u+W", "u+S", "u+T",
    "u+x X", "u+xz", "uz+r", "u+r z", "u =r", "u= r", "u+r\n", "\tu+r",
    "b+r", "e=r", "a+a", "u+g+a", "u!r", "u*r", "u~r", "u:r", "u+%",
    "+\xff", "\xffu+r", "u+r\x80", "u+l", "u+L", "u+-x,", "=u r", "+ur",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    CHECK_INVALID (bad[i]);
  /* A copy letter followed by an operator with no permissions is fine. */
  CHECK_VALID ("+u+");
}

TEST (invalid_at_every_position)
{
  /* Replace each character of a valid string by an invalid one, and insert an
     invalid character at each position: always rejected. */
  static char const *const good[] = {
    "u=rwx,g=rx,o=", "a+X", "ug+s,o-t", "=755", "go-wx+r=u", "+r=644,o-x",
  };
  for (size_t g = 0; g < sizeof good / sizeof *good; g++)
    {
      CHECK_VALID (good[g]);
      size_t n = strlen (good[g]);
      for (size_t i = 0; i <= n; i++)
        for (char const *bad = "z !8\x7f"; *bad; bad++)
          {
            char s[64];
            /* insertion */
            snprintf (s, sizeof s, "%.*s%c%s", (int) i, good[g], *bad, good[g] + i);
            CHECK_INVALID (s);
            /* replacement */
            if (i < n)
              {
                snprintf (s, sizeof s, "%.*s%c%s", (int) i, good[g], *bad, good[g] + i + 1);
                CHECK_INVALID (s);
              }
          }
    }
}

TEST (invalid_returns_null_without_leak_state)
{
  /* Invalid strings do not disturb later compilation. */
  for (int i = 0; i < 1000; i++)
    {
      CHECK_INVALID ("u+r,g+z");
      CHECK_INVALID ("=7777x");
    }
  CHECK_VALID ("u+r");
}
