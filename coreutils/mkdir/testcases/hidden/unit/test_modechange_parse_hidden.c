/* modechange.c (gnulib): mode_compile on symbolic mode strings (hidden dual of
   test_modechange_parse.c), checked at the level of the compiled change list
   (op, flag, affected, value, mentioned and the MODE_DONE sentinel): who
   letters, operators, permission letters, copy forms, octal after an operator,
   several operators per clause, comma lists, empty permission lists.  */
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
    { "u-w", U }, { "g-w", G }, { "o-w", O }, { "a-w", A },
    { "go-w", G | O }, { "ou-w", U | O }, { "gu-w", U | G }, { "oug-w", A },
    { "oo-w", O }, { "ogo-w", G | O }, { "aa-w", A }, { "oa-w", A },
    { "-w", 0 }, { "guo-w", A },
  };
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    {
      struct mode_change *m = mode_compile (t[i].s);
      CHECK (m);
      CHECK_INT (count_nodes (m), 1);
      CHECK_INT (m[0].affected, t[i].aff);
      CHECK_INT (m[0].op, '-');
      CHECK_INT (m[0].value, 0222);
      CHECK_INT (m[0].mentioned, t[i].aff ? t[i].aff & 0222 : 0222);
      free (m);
    }
}

TEST (operators)
{
  static char const ops[] = "=-+";
  for (int i = 0; i < 3; i++)
    {
      char s[4] = { 'o', ops[i], 'x', 0 };
      struct mode_change *m = mode_compile (s);
      CHECK_NODE (&m[0], ops[i], MODE_ORDINARY_CHANGE, O, 0111, 01);
      CHECK_INT (m[1].flag, MODE_DONE);
      free (m);
    }
}

TEST (perm_letters_values)
{
  static struct { char const *perm; mode_t val; char flag; } const t[] = {
    { "w", 0222, MODE_ORDINARY_CHANGE }, { "x", 0111, MODE_ORDINARY_CHANGE },
    { "r", 0444, MODE_ORDINARY_CHANGE }, { "t", 01000, MODE_ORDINARY_CHANGE },
    { "s", 06000, MODE_ORDINARY_CHANGE }, { "X", 0, MODE_X_IF_ANY_X },
    { "", 0, MODE_ORDINARY_CHANGE }, { "wxr", 0777, MODE_ORDINARY_CHANGE },
    { "tsrwx", 07777, MODE_ORDINARY_CHANGE }, { "Xw", 0222, MODE_X_IF_ANY_X },
    { "wX", 0222, MODE_X_IF_ANY_X }, { "XXX", 0, MODE_X_IF_ANY_X },
    { "www", 0222, MODE_ORDINARY_CHANGE }, { "Xx", 0111, MODE_X_IF_ANY_X },
    { "XtsxrwX", 07777, MODE_X_IF_ANY_X },
  };
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    {
      char s[16];
      snprintf (s, sizeof s, "-%s", t[i].perm);
      struct mode_change *m = mode_compile (s);
      if (!m)
        UNIT_FAIL ("%s rejected", s);
      CHECK_NODE (&m[0], '-', t[i].flag, 0, t[i].val, t[i].val);
      CHECK_INT (count_nodes (m), 1);
      free (m);
      /* With a who letter, 'mentioned' is restricted to the who bits. */
      snprintf (s, sizeof s, "g=%s", t[i].perm);
      m = mode_compile (s);
      CHECK_NODE (&m[0], '=', t[i].flag, G, t[i].val, G & t[i].val);
      free (m);
    }
}

TEST (copy_forms)
{
  static struct { char const *s; char op; mode_t aff, val, ment; } const t[] = {
    { "g=o", '=', G, 0007, 0 }, { "o+g", '+', O, 0070, 0 },
    { "u-o", '-', U, 0007, 0 }, { "a=g", '=', A, 0070, 0070 },
    { "=u", '=', 0, 0700, 0700 }, { "-g", '-', 0, 0070, 0070 },
    { "g=g", '=', G, 0070, 0070 }, { "uo=g", '=', U | O, 0070, 0 },
    { "go-o", '-', G | O, 0007, 0007 },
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
  CHECK_INVALID ("g=uu");
  CHECK_INVALID ("g=ou");
  CHECK_INVALID ("o=gw");
  CHECK_INVALID ("o=wg");
  CHECK_INVALID ("g=a");     /* 'a' is not a copy source */
  CHECK_INVALID ("o-gx");
  CHECK_VALID ("o=u-g");
  CHECK_VALID ("g=o,u=g");
  CHECK_VALID ("o=u+w");
}

TEST (octal_after_operator)
{
  struct mode_change *m = mode_compile ("=640");
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, A, 0640, A);
  CHECK_INT (count_nodes (m), 1);
  free (m);
  m = mode_compile ("+2000");
  CHECK_NODE (&m[0], '+', MODE_ORDINARY_CHANGE, A, 02000, A);
  free (m);
  m = mode_compile ("-7");
  CHECK_NODE (&m[0], '-', MODE_ORDINARY_CHANGE, A, 07, A);
  free (m);
  m = mode_compile ("=00000000077");
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, A, 077, A);
  free (m);
  m = mode_compile ("-7777");
  CHECK_NODE (&m[0], '-', MODE_ORDINARY_CHANGE, A, 07777, A);
  free (m);
  /* An earlier operator without a who list does not stop a later octal one. */
  m = mode_compile ("+w=640");
  CHECK_INT (count_nodes (m), 2);
  CHECK_NODE (&m[0], '+', MODE_ORDINARY_CHANGE, 0, 0222, 0222);
  CHECK_NODE (&m[1], '=', MODE_ORDINARY_CHANGE, A, 0640, A);
  free (m);
  m = mode_compile ("=600,g+r,-002");
  CHECK_INT (count_nodes (m), 3);
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, A, 0600, A);
  CHECK_NODE (&m[1], '+', MODE_ORDINARY_CHANGE, G, 0444, 040);
  CHECK_NODE (&m[2], '-', MODE_ORDINARY_CHANGE, A, 02, A);
  free (m);
}

TEST (octal_after_operator_invalid)
{
  static char const *const bad[] = {
    "g=640", "o+5", "ug-2", "a=0",             /* octal with a who list */
    "=640w", "=640-w", "=6+", "=6g",           /* octal must end the clause */
    "=20000", "-70000", "+0000020000", "=1777777777777777777777",
    "=9", "-8", "=68", "g=w=6", "=6\t",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    CHECK_INVALID (bad[i]);
}

TEST (several_operators_in_clause)
{
  struct mode_change *m = mode_compile ("g-x=r+w");
  CHECK_INT (count_nodes (m), 3);
  CHECK_NODE (&m[0], '-', MODE_ORDINARY_CHANGE, G, 0111, 010);
  CHECK_NODE (&m[1], '=', MODE_ORDINARY_CHANGE, G, 0444, 040);
  CHECK_NODE (&m[2], '+', MODE_ORDINARY_CHANGE, G, 0222, 020);
  free (m);
  m = mode_compile ("ou-=+");    /* three empty operations */
  CHECK_INT (count_nodes (m), 3);
  CHECK_NODE (&m[0], '-', MODE_ORDINARY_CHANGE, U | O, 0, 0);
  CHECK_NODE (&m[1], '=', MODE_ORDINARY_CHANGE, U | O, 0, 0);
  CHECK_NODE (&m[2], '+', MODE_ORDINARY_CHANGE, U | O, 0, 0);
  free (m);
  m = mode_compile ("o=g-X+u");
  CHECK_INT (count_nodes (m), 3);
  CHECK_NODE (&m[0], '=', MODE_COPY_EXISTING, O, 0070, 0);
  CHECK_NODE (&m[1], '-', MODE_X_IF_ANY_X, O, 0, 0);
  CHECK_NODE (&m[2], '+', MODE_COPY_EXISTING, O, 0700, 0);
  free (m);
}

TEST (comma_lists)
{
  struct mode_change *m = mode_compile ("u=rw,g=r,o=x");
  CHECK_INT (count_nodes (m), 3);
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, U, 0666, 0600);
  CHECK_NODE (&m[1], '=', MODE_ORDINARY_CHANGE, G, 0444, 040);
  CHECK_NODE (&m[2], '=', MODE_ORDINARY_CHANGE, O, 0111, 01);
  free (m);
  /* The who list does not carry over a comma. */
  m = mode_compile ("g-w,-x");
  CHECK_NODE (&m[1], '-', MODE_ORDINARY_CHANGE, 0, 0111, 0111);
  free (m);
  /* Many clauses. */
  char *s = repeat_str ("o-w,", 4000);
  s[strlen (s) - 1] = '\0';
  m = mode_compile (s);
  CHECK (m);
  CHECK_INT (count_nodes (m), 4000);
  for (size_t i = 0; i < 4000; i++)
    CHECK_NODE (&m[i], '-', MODE_ORDINARY_CHANGE, O, 0222, 02);
  free (m);
  free (s);
}

TEST (comma_list_invalid)
{
  static char const *const bad[] = {
    "", ",", ",g-w", "g-w,", "g-w,,o+r", ",,,", "g-w,\to+r", "g-w\t,o+r",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    CHECK_INVALID (bad[i]);
}

TEST (empty_perms)
{
  static char const *const ok[] = { "-", "=", "+", "o-", "a=", "gu+", "-,-", "+=-" };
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
  char *s = repeat_str ("-w=x+r", 15000);
  struct mode_change *m = mode_compile (s);
  CHECK (m);
  CHECK_INT (count_nodes (m), 45000);
  CHECK_NODE (&m[44999], '+', MODE_ORDINARY_CHANGE, 0, 0444, 0444);
  free (m);
  free (s);
  s = repeat_str ("+", 120000);
  m = mode_compile (s);
  CHECK_INT (count_nodes (m), 120000);
  free (m);
  free (s);
}

TEST (invalid_letters_everywhere)
{
  static char const *const bad[] = {
    "q", "g", "uo", "w", "X", "t", "wr", "G+w", "o+R", "g+W", "o+S", "g+T",
    "o+x t", "o+xq", "oq+w", "o+w q", "g =w", "g= w", "g+w\r", "\ng+w",
    "c+w", "f=w", "a-a", "o+u+a", "g?w", "g/w", "g^w", "g;w", "g+#",
    "-\xfe", "\xfeg+w", "g+w\x81", "g+m", "g+M", "g-+w,", "=g w", "-gw",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    CHECK_INVALID (bad[i]);
  /* A copy letter followed by an operator with no permissions is fine. */
  CHECK_VALID ("-g-");
}

TEST (invalid_at_every_position)
{
  /* Replace each character of a valid string by an invalid one, and insert an
     invalid character at each position: always rejected. */
  static char const *const good[] = {
    "u=rw,g=r,o=x", "o-X", "go+s,u-t", "=640", "ug-rw+x=o", "+w=600,g-r",
  };
  for (size_t g = 0; g < sizeof good / sizeof *good; g++)
    {
      CHECK_VALID (good[g]);
      size_t n = strlen (good[g]);
      for (size_t i = 0; i <= n; i++)
        for (char const *bad = "q\t#8\x01"; *bad; bad++)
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
  for (int i = 0; i < 1200; i++)
    {
      CHECK_INVALID ("o-w,u+q");
      CHECK_INVALID ("=6000y");
    }
  CHECK_VALID ("g-w");
}
