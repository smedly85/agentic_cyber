/* sort.c line comparison: compare, which tries the keys and then, unless
   -s or -u, falls back to the last-resort comparison of whole lines (bytes
   in the C locale, the locale's collation otherwise), reversed by -r.  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_compare_util.h"

SIGNATURE (compare, int, struct line const *, struct line const *);

#define LC(a, b) cmp_lines (compare, (a), (b))

TEST (line_no_keys_bytes)
{
  cmp_locale ("C");
  CHECK (!keylist);
  CHECK_INT (LC ("a", "b"), -1);
  CHECK_INT (LC ("b", "a"), 1);
  CHECK_INT (LC ("ab", "abc"), -1);
  CHECK_INT (LC ("abc", "ab"), 1);
  CHECK_INT (LC ("same", "same"), 0);
  CHECK_INT (LC ("", "a"), -1);
  CHECK_INT (LC ("a", ""), 1);
  CHECK_INT (LC ("", ""), 0);
  CHECK_INT (LC ("B", "a"), -1);
  CHECK_INT (LC ("\x80", "\x7f"), 1);    /* unsigned bytes */
  CHECK_INT (LC (" b", "a"), -1);        /* blanks are data */
}

TEST (line_exact_values)
{
  /* Empty lines and length ties give exactly -1 / 1.  */
  cmp_locale ("C");
  struct line x, y;
  char bx[8], by[8];
  cmp_line (&x, bx, "");
  cmp_line (&y, by, "zz");
  CHECK_INT (compare (&x, &y), -1);
  CHECK_INT (compare (&y, &x), 1);
  cmp_line (&x, bx, "z");
  CHECK_INT (compare (&x, &y), -1);
  CHECK_INT (compare (&y, &x), 1);
}

TEST (line_embedded_nul)
{
  cmp_locale ("C");
  struct line x, y;
  char bx[8], by[8];
  cmp_line_mem (&x, bx, "a\0b", 3);
  cmp_line_mem (&y, by, "a\0c", 3);
  CHECK (compare (&x, &y) < 0);
  cmp_line_mem (&y, by, "a", 1);
  CHECK (compare (&x, &y) > 0);
  cmp_line_mem (&y, by, "a\0b", 3);
  CHECK_INT (compare (&x, &y), 0);
}

TEST (line_reverse)
{
  cmp_locale ("C");
  reverse = true;
  CHECK_INT (LC ("a", "b"), 1);
  CHECK_INT (LC ("b", "a"), -1);
  CHECK_INT (LC ("", "a"), 1);
  CHECK_INT (LC ("a", ""), -1);
  CHECK_INT (LC ("x", "x"), 0);
}

TEST (line_hard_locale_collation)
{
  cmp_locale ("C.UTF-8");
  CHECK (hard_LC_COLLATE);
  CHECK (LC ("a", "b") < 0);
  CHECK (LC ("B", "a") < 0);            /* code point order */
  CHECK (LC ("\xc3\xa9", "z") > 0);
  CHECK_INT (LC ("", "a"), -1);
  CHECK_INT (LC ("a", ""), 1);
  CHECK_INT (LC ("", ""), 0);
  CHECK_INT (LC ("same", "same"), 0);
  struct line x, y;
  char bx[8], by[8];
  cmp_line_mem (&x, bx, "a\0b", 3);
  cmp_line_mem (&y, by, "a\0c", 3);
  CHECK (compare (&x, &y) < 0);
  reverse = true;
  CHECK (compare (&x, &y) > 0);
  CHECK_INT (LC ("", "a"), 1);
}

TEST (line_key_decides)
{
  cmp_locale ("C");
  cmp_key ("2,2");
  CHECK_INT (LC ("b x", "a y"), -1);     /* key 2 decides */
  CHECK_INT (LC ("a y", "b x"), 1);
  /* The global -r does not reverse a key's result (main copies it into
     keys that have no options of their own).  */
  reverse = true;
  CHECK_INT (LC ("b x", "a y"), -1);
}

TEST (line_last_resort_after_equal_keys)
{
  cmp_locale ("C");
  cmp_key ("2,2");
  CHECK_INT (LC ("b x", "a x"), 1);      /* keys equal: whole lines */
  CHECK_INT (LC ("a x", "b x"), -1);
  CHECK_INT (LC ("a x", "a x"), 0);
  reverse = true;
  CHECK_INT (LC ("b x", "a x"), -1);     /* the last resort is reversed */
}

TEST (line_stable_skips_last_resort)
{
  cmp_locale ("C");
  cmp_key ("2,2");
  stable = true;
  CHECK_INT (LC ("b x", "a x"), 0);
  CHECK_INT (LC ("b x", "a y"), -1);
  reverse = true;
  CHECK_INT (LC ("b x", "a x"), 0);
}

TEST (line_unique_skips_last_resort)
{
  cmp_locale ("C");
  cmp_key ("1,1f");
  unique = true;
  CHECK_INT (LC ("abc 1", "ABC 2"), 0);
  CHECK_INT (LC ("abc", "abd"), -1);
}

TEST (line_reversed_key_and_last_resort)
{
  cmp_locale ("C");
  cmp_key ("1,1nr");
  CHECK_INT (LC ("10 a", "9 a"), -1);    /* the key is reversed */
  CHECK_INT (LC ("010 b", "10 a"), -1);  /* equal keys: "0" < "1" */
}

TEST (line_last_resort_hard_locale_with_keys)
{
  cmp_locale ("C.UTF-8");
  cmp_key ("1,1n");
  CHECK (LC ("1 b", "01 a") > 0);       /* equal keys, then collation */
  CHECK_INT (LC ("1 a", "1 a"), 0);
  unique = true;
  CHECK_INT (LC ("1 b", "01 a"), 0);
}

TEST (line_unique_or_stable_without_keys_compare_lines)
{
  /* -u and -s only cut the last resort short after keys: without keys
     the whole lines are still compared.  */
  cmp_locale ("C");
  unique = true;
  CHECK_INT (LC ("a", "b"), -1);
  CHECK_INT (LC ("b", "a"), 1);
  CHECK_INT (LC ("a", "a"), 0);
  unique = false;
  stable = true;
  CHECK_INT (LC ("a", "b"), -1);
  CHECK_INT (LC ("", "b"), -1);
}
