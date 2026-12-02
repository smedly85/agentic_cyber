/* sort.c key comparison: keycompare (every ordering option per key: -b -d
   -f -i -n -g -h -M -V -R -r, field and character offsets, -t, empty and
   inverted keys, several keys) and diff_reversed.  Keys are parsed from
   -k specs with sort.c's own parser (cmp_key), and lines are laid out as
   fillbuf leaves them (cmp_line), which also checks that keycompare puts
   back every byte it temporarily overwrites.  */
#define main sort_main
#include "sort.c"
#undef main
#include <limits.h>
#include "unit.h"
#include "test_compare_util.h"

SIGNATURE (diff_reversed, int, int, bool);
SIGNATURE (keycompare, int, struct line const *, struct line const *);

#define KC(a, b) cmp_lines (keycompare, (a), (b))

/* ---- diff_reversed ---- */

TEST (diff_reversed_values)
{
  CHECK_INT (diff_reversed (5, false), 5);
  CHECK_INT (diff_reversed (-7, false), -7);
  CHECK_INT (diff_reversed (0, false), 0);
  CHECK_INT (diff_reversed (5, true), -1);
  CHECK_INT (diff_reversed (-7, true), 1);
  CHECK_INT (diff_reversed (0, true), 0);
  CHECK_INT (diff_reversed (INT_MIN, true), 1);   /* not -INT_MIN */
  CHECK_INT (diff_reversed (INT_MIN, false), INT_MIN);
  CHECK_INT (diff_reversed (INT_MAX, true), -1);
}

/* ---- plain byte keys (C locale) ---- */

TEST (key_whole_line_bytes)
{
  cmp_locale ("C");
  cmp_key ("1");
  CHECK_INT (keylist->sword, SIZE_MAX);
  CHECK_INT (keylist->eword, SIZE_MAX);
  CHECK_INT (KC ("abc", "abd"), -1);
  CHECK_INT (KC ("abd", "abc"), 1);
  CHECK_INT (KC ("ab", "abc"), -1);      /* length breaks the tie */
  CHECK_INT (KC ("abc", "ab"), 1);
  CHECK_INT (KC ("abc", "abc"), 0);
  CHECK_INT (KC ("", ""), 0);
  CHECK_INT (KC ("", "a"), -1);
  CHECK_INT (KC ("a", ""), 1);
  CHECK_INT (KC ("\xff", "a"), 1);       /* unsigned bytes */
  CHECK_INT (KC ("B", "a"), -1);         /* no folding */
}

TEST (key_exact_diff_values)
{
  /* Without options the byte difference comes from memcmp; the sign is
     what matters, and a length tie gives exactly -1 / 1.  */
  cmp_locale ("C");
  cmp_key ("1");
  struct line x, y;
  char bx[8], by[8];
  cmp_line (&x, bx, "ab");
  cmp_line (&y, by, "abc");
  CHECK_INT (keycompare (&x, &y), -1);
  CHECK_INT (keycompare (&y, &x), 1);
}

TEST (key_embedded_nul_bytes)
{
  cmp_locale ("C");
  cmp_key ("1");
  struct line x, y;
  char bx[8], by[8];
  cmp_line_mem (&x, bx, "a\0b", 3);
  cmp_line_mem (&y, by, "a\0c", 3);
  CHECK (keycompare (&x, &y) < 0);
  cmp_line_mem (&y, by, "a", 1);
  CHECK (keycompare (&x, &y) > 0);
}

TEST (key_fold_case)
{
  cmp_locale ("C");
  struct keyfield *k = cmp_key ("1f");
  CHECK (k->translate == fold_toupper);
  CHECK (!k->ignore);
  CHECK_INT (KC ("abc", "ABD"), -1);
  CHECK_INT (KC ("a", "A"), 0);
  CHECK_INT (KC ("Hello", "hELLO"), 0);
  CHECK_INT (KC ("[", "a"), 1);          /* 'A' < '[' after folding */
  CHECK_INT (KC ("_", "Z"), 1);
  CHECK_INT (KC ("\xe9", "z"), 1);       /* high bytes unsigned */
  CHECK_INT (KC ("", "a"), -1);
  CHECK_INT (KC ("ab", "AB "), -1);
  CHECK_INT (KC ("", ""), 0);
}

TEST (key_dictionary_order)
{
  cmp_locale ("C");
  struct keyfield *k = cmp_key ("1d");
  CHECK (k->ignore == nondictionary);
  CHECK_INT (KC ("a-b", "ab"), 0);
  CHECK_INT (KC ("a b", "ab"), -1);      /* blanks are kept */
  CHECK_INT (KC ("--", ""), 0);          /* all ignored */
  CHECK_INT (KC ("-a", ""), 1);
  CHECK_INT (KC ("", "!?b"), -1);
  CHECK_INT (KC ("x.1", "x0"), 1);
  CHECK_INT (KC ("B", "a"), -1);
  CHECK_INT (KC ("\xe9", "a"), -1);      /* not alphanumeric in C: ignored */
}

TEST (key_ignore_nonprinting)
{
  cmp_locale ("C");
  struct keyfield *k = cmp_key ("1i");
  CHECK (k->ignore == nonprinting);
  CHECK_INT (KC ("a\001b", "ab"), 0);
  CHECK_INT (KC ("a\177", "a"), 0);
  CHECK_INT (KC ("a-b", "ab"), -1);      /* punctuation is printable */
  CHECK_INT (KC ("\t", ""), 0);
}

TEST (key_dictionary_and_fold)
{
  cmp_locale ("C");
  struct keyfield *k = cmp_key ("1df");
  CHECK (k->ignore && k->translate);
  CHECK_INT (KC ("A-b", "a-B"), 0);
  CHECK_INT (KC ("a!c", "AB"), 1);
  CHECK_INT (KC ("a!", "AB"), -1);
}

TEST (key_i_does_not_override_d)
{
  cmp_locale ("C");
  struct keyfield *k = cmp_key ("1di");
  CHECK (k->ignore == nondictionary);
  k = cmp_key ("1id");
  CHECK (k->ignore == nondictionary);
}

/* ---- numeric, month, version and random keys ---- */

TEST (key_numeric)
{
  cmp_locale ("C");
  cmp_key ("1n");
  CHECK (KC ("10", "9") > 0);
  CHECK (KC ("-1", "1") < 0);
  CHECK_INT (KC ("  5", "5"), 0);
  CHECK_INT (KC ("abc", "-0"), 0);
  CHECK_INT (KC ("", ""), 0);
}

TEST (key_numeric_field_restores_bytes)
{
  /* The key is NUL-terminated in place; the following byte must be put
     back (cmp_lines checks it).  */
  cmp_locale ("C");
  cmp_key ("2,2n");
  CHECK (KC ("x 10 z", "y 9 a") > 0);
  CHECK (KC ("x 9 z", "y 10 a") < 0);
  CHECK_INT (KC ("x 09 z", "y 9 a"), 0);
}

TEST (key_general_numeric)
{
  cmp_locale ("C");
  cmp_key ("1g");
  CHECK_INT (KC ("1e3", "999"), 1);
  CHECK_INT (KC ("abc", "nan"), -1);
  CHECK_INT (KC ("nan", "-inf"), -1);
  CHECK_INT (KC ("0x10", "15"), 1);
}

TEST (key_human_numeric)
{
  cmp_locale ("C");
  cmp_key ("1h");
  CHECK (KC ("1K", "1023") > 0);
  CHECK (KC ("2M", "3K") > 0);
  CHECK_INT (KC ("1k", "1K"), 0);
}

TEST (key_month)
{
  cmp_locale ("C");
  cmp_key ("1M");
  CHECK_INT (KC ("jan", "feb"), -1);
  CHECK_INT (KC ("dec", "jan"), 1);
  struct line x, y;
  char bx[8], by[8];
  cmp_line (&x, bx, "dec");
  cmp_line (&y, by, "jan");
  CHECK_INT (keycompare (&x, &y), 11);   /* the getmonth difference */
  CHECK_INT (KC ("foo", "jan"), -1);
  CHECK_INT (KC (" Mar", "MARCH"), 0);
  CHECK_INT (KC ("", "x"), 0);
}

TEST (key_month_field_and_blanks)
{
  cmp_locale ("C");
  cmp_key ("2,2M");
  CHECK_INT (KC ("1 feb x", "2 jan y"), 1);
  CHECK_INT (KC ("1   aug", "2 Aug"), 0);
}

TEST (key_version)
{
  cmp_locale ("C");
  cmp_key ("1V");
  CHECK (KC ("a2", "a10") < 0);
  CHECK (KC ("1.10", "1.9") > 0);
  CHECK_INT (KC ("x", "x"), 0);
  CHECK (KC ("", "a") < 0);
  CHECK (KC ("a.tar.gz", "a-1.tar.gz") < 0);   /* suffixes cut first */
}

TEST (key_version_folded)
{
  cmp_locale ("C");
  cmp_key ("1Vf");
  CHECK_INT (KC ("A2", "a2"), 0);
  CHECK (KC ("a~", "a") < 0);
}

TEST (key_random_matches_compare_random)
{
  cmp_locale ("C");
  write_file ("seed", "0123456789abcdef", 0644);
  random_md5_state_init ("seed");
  cmp_key ("2,2R");
  char const *w[] = { "x apple y", "x banana y", "x cherry z", "x  apple q" };
  char const *k[] = { " apple", " banana", " cherry", "  apple" };
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++)
      {
        char a[16], b[16];
        strcpy (a, k[i]);
        strcpy (b, k[j]);
        int exp = cmp_sign (compare_random (a, strlen (a), b, strlen (b)));
        CHECK_INT (KC (w[i], w[j]), exp);
      }
}

TEST (key_random_folded_hashes_folded_key)
{
  cmp_locale ("C");
  write_file ("seed", "fedcba9876543210", 0644);
  random_md5_state_init ("seed");
  cmp_key ("1Rf");
  CHECK_INT (KC ("Apple", "aPPLE"), 0);
  char a[] = "APPLE", b[] = "BANANA";
  CHECK_INT (KC ("apple", "banana"), cmp_sign (compare_random (a, 5, b, 6)));
}

TEST (key_random_dictionary_hashes_kept_bytes)
{
  cmp_locale ("C");
  write_file ("seed", "fedcba9876543210", 0644);
  random_md5_state_init ("seed");
  cmp_key ("1Rd");
  CHECK_INT (KC ("a-b", "ab"), 0);
  char a[] = "ab", b[] = "ba";
  CHECK_INT (KC ("a.b", "b,a"), cmp_sign (compare_random (a, 2, b, 2)));
}

TEST (key_long_translated_key_uses_heap)
{
  /* A translated or ignored key copy larger than the 4000-byte stack
     buffer is xmalloc'ed.  */
  cmp_locale ("C");
  cmp_key ("1nf");
  size_t n = 3000;
  char *a = malloc (n + 1), *b = malloc (n + 1);
  memset (a, '7', n); a[n] = 0;
  memset (b, '7', n); b[n] = 0;
  b[n - 1] = '8';
  CHECK_INT (KC (a, b), -1);
  CHECK_INT (KC (b, a), 1);
  CHECK_INT (KC (a, a), 0);
  free (a);
  free (b);
}

/* ---- the locale's collation (hard LC_COLLATE) ---- */

TEST (key_hard_locale_collates)
{
  cmp_locale ("C.UTF-8");
  CHECK (hard_LC_COLLATE);
  cmp_key ("1");
  CHECK_INT (KC ("", "a"), -1);
  CHECK_INT (KC ("a", ""), 1);
  CHECK_INT (KC ("", ""), 0);
  CHECK (KC ("a", "b") < 0);
  CHECK (KC ("b\xc3\xa9", "bz") > 0);    /* U+00E9 after 'z' in C.UTF-8 */
  CHECK_INT (KC ("same", "same"), 0);
}

TEST (key_hard_locale_field_restores_bytes)
{
  cmp_locale ("C.UTF-8");
  cmp_key ("2,2");
  CHECK (KC ("1 b 9", "2 a 0") > 0);
  CHECK_INT (KC ("1 a 9", "2 a 0"), 0);
}

TEST (key_hard_locale_fold_and_ignore)
{
  cmp_locale ("C.UTF-8");
  cmp_key ("1f");
  CHECK_INT (KC ("abc", "ABC"), 0);
  CHECK (KC ("abc", "ABD") < 0);
  keylist = NULL;
  cmp_key ("1d");
  CHECK_INT (KC ("a-b", "ab"), 0);
  CHECK_INT (KC ("--", ""), 0);           /* both keys empty after ignoring */
  CHECK_INT (KC ("-", "a"), -1);
  CHECK_INT (KC ("a", "!"), 1);
  keylist = NULL;
  cmp_key ("1i");
  CHECK_INT (KC ("a\001b", "ab"), 0);
}

TEST (key_hard_locale_embedded_nul)
{
  cmp_locale ("C.UTF-8");
  cmp_key ("1");
  struct line x, y;
  char bx[8], by[8];
  cmp_line_mem (&x, bx, "a\0b", 3);
  cmp_line_mem (&y, by, "a\0c", 3);
  CHECK (keycompare (&x, &y) < 0);
  cmp_line_mem (&y, by, "a\0b", 3);
  CHECK_INT (keycompare (&x, &y), 0);
}

/* ---- fields, characters, separators and blanks ---- */

TEST (key_field_positions)
{
  cmp_locale ("C");
  cmp_key ("2,2");
  /* Without -t the leading blanks belong to the field.  */
  CHECK_INT (KC ("a  b", "z c"), -1);    /* "  b" < " c" */
  CHECK_INT (KC ("a b", "z b"), 0);
  CHECK_INT (KC ("a b c", "z b d"), 0);  /* field 3 is not in the key */
  CHECK_INT (KC ("one", "two"), 0);      /* no field 2: both empty */
  CHECK_INT (KC ("one", "two x"), -1);
}

TEST (key_field_skip_blanks)
{
  cmp_locale ("C");
  cmp_key ("2b,2");
  CHECK_INT (KC ("a  b", "z c"), -1);
  CHECK_INT (KC ("a    c", "z c"), 0);
  keylist = NULL;
  cmp_key ("1b");                 /* whole line, leading blanks skipped */
  CHECK_INT (KC ("   x", "x"), 0);
  CHECK_INT (KC ("\t x y", "x y"), 0);
}

TEST (key_tab_separator)
{
  cmp_locale ("C");
  tab = ':';
  cmp_key ("2,2");
  CHECK_INT (KC ("a:b:c", "a:a:z"), 1);
  CHECK_INT (KC ("x:same:1", "y:same:2"), 0);
  CHECK_INT (KC ("x::1", "y:a:2"), -1);  /* empty field */
  CHECK_INT (KC ("x", "y:"), 0);         /* missing field vs empty field */
  CHECK_INT (KC (": b", ":b"), -1);      /* with -t blanks are data */
}

TEST (key_char_offsets)
{
  cmp_locale ("C");
  cmp_key ("1.2,1.3");
  CHECK_INT (KC ("xabz", "yabq"), 0);
  CHECK_INT (KC ("xacz", "yabq"), 1);
  CHECK_INT (KC ("x", "y"), 0);          /* offsets past the end: empty */
  keylist = NULL;
  cmp_key ("2.2,2.2");
  CHECK_INT (KC ("a xb", "z yc"), -1);   /* " xb": char 2 is 'x' */
  CHECK_INT (KC ("a xb", "z xc"), 0);
}

TEST (key_char_offsets_skip_blanks)
{
  cmp_locale ("C");
  cmp_key ("2.2b,2.2b");
  /* -b on both ends: the field starts at its first non-blank.  */
  CHECK_INT (KC ("a  xb", "z yc"), -1);  /* 'b' vs 'c' */
  CHECK_INT (KC ("a  xb", "z yb"), 0);
  CHECK_INT (KC ("a  xb", "z\t\tyb"), 0);
}

TEST (key_end_before_start_is_empty)
{
  cmp_locale ("C");
  struct keyfield *k = cmp_key ("1.3,1.1");
  CHECK_INT (k->schar, 2);
  CHECK_INT (k->echar, 1);
  CHECK_INT (KC ("abcdef", "abzzzz"), 0);
  CHECK_INT (KC ("", "abc"), 0);
  keylist = NULL;
  cmp_key ("3,2");
  CHECK_INT (KC ("a b c", "a b d"), 0);
}

TEST (key_end_char_zero_means_field_end)
{
  cmp_locale ("C");
  cmp_key ("1,1.0");
  CHECK_INT (KC ("ab cd", "ab ce"), 0);
  keylist = NULL;
  cmp_key ("1,2.0");
  CHECK_INT (KC ("ab cd", "ab ce"), -1);
}

/* ---- reversal and several keys ---- */

TEST (key_reverse)
{
  cmp_locale ("C");
  cmp_key ("1,1r");
  CHECK_INT (KC ("a", "b"), 1);
  CHECK_INT (KC ("b", "a"), -1);
  CHECK_INT (KC ("a", "a"), 0);
  keylist = NULL;
  cmp_key ("1,1nr");
  CHECK_INT (KC ("10", "9"), -1);
}

TEST (key_second_key_breaks_ties)
{
  cmp_locale ("C");
  cmp_key ("2,2");
  cmp_key ("1,1n");
  CHECK_INT (KC ("10 b", "9 b"), 1);
  CHECK_INT (KC ("9 a", "10 b"), -1);
  CHECK_INT (KC ("09 b", "9 b"), 0);     /* all keys equal */
}

TEST (key_only_deciding_key_reverse_counts)
{
  cmp_locale ("C");
  cmp_key ("1,1r");
  cmp_key ("2,2");
  CHECK_INT (KC ("a x", "a y"), -1);     /* decided by key 2, not reversed */
  CHECK_INT (KC ("a x", "b x"), 1);      /* decided by key 1, reversed */
  keylist = NULL;
  cmp_key ("1,1");
  cmp_key ("2,2r");
  CHECK_INT (KC ("a x", "a y"), 1);
  CHECK_INT (KC ("a x", "b x"), -1);
}

TEST (key_later_key_to_end_of_line)
{
  cmp_locale ("C");
  cmp_key ("1,1");
  cmp_key ("2");                         /* eword unset: to end of line */
  CHECK_INT (KC ("a b c", "a b d"), -1);
  CHECK_INT (KC ("a b", "a b"), 0);
}

TEST (key_later_key_whole_line)
{
  cmp_locale ("C");
  cmp_key ("2,2");
  cmp_key ("1");                         /* sword and eword unset */
  CHECK_INT (KC ("  b x", "a x"), -1);   /* leading blanks compared */
  keylist = NULL;
  cmp_key ("2,2");
  cmp_key ("1b");                        /* skip leading blanks */
  CHECK_INT (KC ("  b x", "a x"), 1);
  CHECK_INT (KC ("   ", "   "), 0);      /* all blanks */
  keylist = NULL;
  cmp_key ("2,2");
  cmp_key ("1b,1");                      /* eword set, sword unset */
  CHECK_INT (KC ("  b x", "a x"), 1);
}

TEST (key_later_key_char_offset)
{
  cmp_locale ("C");
  cmp_key ("1,1");
  cmp_key ("1.3");                       /* sword 0 with schar: begfield */
  CHECK_INT (KC ("abc", "abd"), -1);     /* key 1 ("abc" vs "abd") decides */
  CHECK_INT (KC ("abc", "abc"), 0);
  keylist = NULL;
  cmp_key ("2,2");
  cmp_key ("1.2,1.2");
  CHECK_INT (KC ("xa q", "yb q"), -1);
  CHECK_INT (KC ("xa q", "ya q"), 0);
}

TEST (key_mixed_orderings_per_key)
{
  cmp_locale ("C");
  tab = ',';
  cmp_key ("1,1M");
  cmp_key ("2,2nr");
  cmp_key ("3,3f");
  cmp_key ("4,4V");
  CHECK_INT (KC ("jan,5,a,1", "feb,1,a,1"), -1);
  CHECK_INT (KC ("jan,5,a,1", "jan,10,a,1"), 1);
  CHECK_INT (KC ("jan,5,a,1", "jan,5,B,1"), -1);
  CHECK_INT (KC ("jan,5,A,v10", "jan,5,a,v9"), 1);
  CHECK_INT (KC ("JAN,05,A,v9", "jan,5,a,v9"), 0);
}
