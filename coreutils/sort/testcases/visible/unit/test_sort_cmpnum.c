/* sort.c numeric comparisons: traverse_raw_number, find_unit_order,
   human_numcompare (-h), numcompare (-n), nan_compare and general_numcompare
   (-g).  decimal_point and thousands_sep are set the way main sets them from
   the locale (cmp_locale), or directly to model a locale with other
   separators (the images only have C, C.utf8 and POSIX, all with '.' and no
   thousands separator).  */
#define main sort_main
#include "sort.c"
#undef main
#include <float.h>
#include <math.h>
#include "unit.h"
#include "test_compare_util.h"

SIGNATURE (traverse_raw_number, char, char const **);
SIGNATURE (find_unit_order, int, char const *);
SIGNATURE (human_numcompare, int, char const *, char const *);
SIGNATURE (numcompare, int, char const *, char const *);
SIGNATURE (nan_compare, int, long double, long double);
SIGNATURE (general_numcompare, int, char const *, char const *);

/* traverse_raw_number on S: check the returned max digit and how far it
   scanned.  */
#define TRAVERSE(s, max, stop)                                              \
  do { char const *s_ = (s), *p_ = s_;                                      \
       char m_ = traverse_raw_number (&p_);                                 \
       CHECK_INT (m_, (max));                                               \
       CHECK_INT (p_ - s_, (stop)); } while (0)

/* ---- traverse_raw_number ---- */

TEST (traverse_digits_then_other)
{
  cmp_locale ("C");
  TRAVERSE ("123abc", '3', 3);
  TRAVERSE ("917", '9', 3);
  TRAVERSE ("0000", '0', 4);
  TRAVERSE ("5", '5', 1);
}

TEST (traverse_no_digits)
{
  cmp_locale ("C");
  TRAVERSE ("", '\0', 0);
  TRAVERSE ("abc", '\0', 0);
  TRAVERSE ("-1", '\0', 0);        /* the sign is find_unit_order's job */
  TRAVERSE (" 1", '\0', 0);        /* so are leading blanks */
  TRAVERSE ("K", '\0', 0);
}

TEST (traverse_decimal_point)
{
  cmp_locale ("C");
  TRAVERSE ("1.59K", '9', 4);
  TRAVERSE ("0.0", '0', 3);
  TRAVERSE ("0.007M", '7', 5);
  TRAVERSE (".5", '5', 2);         /* no integer part */
  TRAVERSE ("1.K", '1', 2);        /* decimal point at the end: unit follows */
  TRAVERSE ("1..2E", '1', 2);      /* second decimal point stops the scan */
  TRAVERSE ("1.2.3", '2', 3);
  TRAVERSE (".", '\0', 1);
}

TEST (traverse_no_thousands_sep_in_c_locale)
{
  cmp_locale ("C");
  CHECK_INT (thousands_sep, NON_CHAR);
  TRAVERSE ("1,234K", '1', 1);
}

TEST (traverse_thousands_sep)
{
  cmp_locale ("C");
  thousands_sep = ',';
  TRAVERSE ("1,234K", '4', 5);
  TRAVERSE ("12,345,678", '8', 10);
  TRAVERSE ("1,K", '1', 1);        /* separator not followed by a digit */
  TRAVERSE ("12,,3", '2', 2);      /* only one separator is skipped */
  TRAVERSE ("1,", '1', 1);
  TRAVERSE ("1,5.75", '7', 6);
  TRAVERSE ("1,.5", '1', 1);       /* separator then decimal point */
  TRAVERSE (",5", '\0', 0);        /* a leading separator is not a number */
}

TEST (traverse_european_separators)
{
  cmp_locale ("C");
  decimal_point = ',';
  thousands_sep = '.';
  TRAVERSE ("1.234,5K", '5', 7);
  TRAVERSE ("3,9", '9', 3);
  TRAVERSE ("3.9", '9', 3);        /* '.' is a thousands separator here */
}

TEST (traverse_blank_thousands_sep)
{
  /* A blank thousands separator (as in sv_SE) may also be the column
     separator, so only one is skipped and a unit in the next column is not
     taken: "1 M" has no unit, "4 003" is one number.  */
  cmp_locale ("C");
  thousands_sep = ' ';
  TRAVERSE ("4 003 x", '4', 5);
  TRAVERSE ("1 M", '1', 1);
  CHECK_INT (find_unit_order ("1 M"), 0);
  CHECK_INT (find_unit_order ("4 003k"), 1);
}

/* ---- find_unit_order ---- */

TEST (unit_order_every_byte)
{
  cmp_locale ("C");
  static char const units[] = "KMGTPEZYRQ";
  for (int c = 0; c < 256; c++)
    {
      char s[3] = { '1', (char) c, '\0' };
      int expected = 0;
      char const *u = c ? strchr (units, c) : NULL;
      if (u)
        expected = u - units + 1;
      if (c == 'k')
        expected = 1;
      if (find_unit_order (s) != expected)
        UNIT_FAIL ("find_unit_order (\"1\\x%02x\") == %d, expected %d", c,
                   find_unit_order (s), expected);
      s[0] = '-';
      char n[4] = { '-', '1', (char) c, '\0' };
      CHECK_INT (find_unit_order (n), -expected);
    }
}

TEST (unit_order_zero_and_missing_numbers)
{
  cmp_locale ("C");
  CHECK_INT (find_unit_order ("0K"), 0);
  CHECK_INT (find_unit_order ("000.000M"), 0);
  CHECK_INT (find_unit_order ("-0G"), 0);
  CHECK_INT (find_unit_order ("K"), 0);
  CHECK_INT (find_unit_order ("-K"), 0);
  CHECK_INT (find_unit_order (""), 0);
  CHECK_INT (find_unit_order ("-"), 0);
  CHECK_INT (find_unit_order ("0.001G"), 3);
  CHECK_INT (find_unit_order ("-.5T"), -4);
  CHECK_INT (find_unit_order ("1.E"), 6);
  CHECK_INT (find_unit_order ("1..2E"), 0);
  CHECK_INT (find_unit_order ("1 K"), 0);
  CHECK_INT (find_unit_order ("--1K"), 0);
  CHECK_INT (find_unit_order ("1Ki"), 1);
  CHECK_INT (find_unit_order ("1m"), 0);   /* only k is accepted in lower case */
}

TEST (unit_order_thousands_sep)
{
  cmp_locale ("C");
  thousands_sep = ',';
  CHECK_INT (find_unit_order ("1,000K"), 1);
  CHECK_INT (find_unit_order ("1,K"), 0);
  CHECK_INT (find_unit_order ("-2,500,000M"), -2);
}

/* ---- human_numcompare ---- */

TEST (human_orders_by_unit_first)
{
  cmp_locale ("C");
  CHECK_INT (human_numcompare ("1K", "1023"), 1);
  CHECK_INT (human_numcompare ("1023", "1K"), -1);
  CHECK_INT (human_numcompare ("1G", "1023M"), 1);
  CHECK_INT (human_numcompare ("1GiB", "1030MiB"), 1);
  CHECK_INT (human_numcompare ("1Q", "-1Q"), 20);   /* the order difference */
  CHECK_INT (human_numcompare ("-1Q", "1Q"), -20);
  CHECK_INT (human_numcompare ("-1K", "-1M"), 1);
  CHECK_INT (human_numcompare ("1E", "1P"), 1);
  CHECK_INT (human_numcompare ("1R", "1Y"), 1);
}

TEST (human_same_unit_compares_numbers)
{
  cmp_locale ("C");
  CHECK (human_numcompare ("2K", "1K") > 0);
  CHECK (human_numcompare ("1.25K", "1.5K") < 0);
  CHECK_INT (human_numcompare ("1K", "1k"), 0);
  CHECK_INT (human_numcompare ("1M", "1.0M"), 0);
  CHECK (human_numcompare ("02", "1") > 0);
  CHECK (human_numcompare ("Y", "1") < 0);       /* no number: zero, no unit */
  CHECK (human_numcompare ("0K", "-1") > 0);     /* zero has order 0 */
  CHECK_INT (human_numcompare ("", ""), 0);
  CHECK (human_numcompare ("1.E", "2.M") > 0);
  CHECK (human_numcompare ("1..2E", "2..2M") < 0);
}

TEST (human_skips_leading_blanks)
{
  cmp_locale ("C");
  CHECK_INT (human_numcompare ("  1M", "2K"), 1);
  CHECK_INT (human_numcompare ("\t1M", " \t2G"), -1);
  CHECK_INT (human_numcompare ("\n5K", "5K"), 0);   /* '\n' counts as blank */
  CHECK (human_numcompare ("\v5K", "5") < 0);      /* '\v' is not blank: no number */
}

TEST (human_thousands_sep)
{
  cmp_locale ("C");
  thousands_sep = ',';
  CHECK (human_numcompare ("1,000K", "999K") > 0);
  CHECK (human_numcompare ("1,K", "2") < 0);     /* "1," has no unit */
}

/* ---- numcompare (sort -n) ---- */

TEST (numcompare_basic)
{
  cmp_locale ("C");
  CHECK (numcompare ("10", "9") > 0);
  CHECK (numcompare ("-10", "-9") < 0);
  CHECK (numcompare ("-1", "0") < 0);
  CHECK_INT (numcompare ("-0", "0"), 0);
  CHECK_INT (numcompare ("007", "7.000"), 0);
  CHECK_INT (numcompare ("abc", ""), 0);
  CHECK (numcompare (".5", "0.49") > 0);
  CHECK (numcompare ("1e3", "2") < 0);           /* no exponents */
  CHECK (numcompare ("1K", "2") < 0);            /* no units */
  CHECK (numcompare ("+1", "0") == 0);           /* no plus sign */
}

TEST (numcompare_skips_leading_blanks)
{
  cmp_locale ("C");
  CHECK (numcompare (" 10", "9") > 0);
  CHECK (numcompare ("\t-5", "  -6") > 0);
  CHECK_INT (numcompare ("\n\t 42", "42"), 0);
  CHECK (numcompare ("\f42", "1") < 0);          /* '\f' is not blank */
}

TEST (numcompare_uses_locale_separators)
{
  cmp_locale ("C");
  CHECK_INT (decimal_point, '.');
  CHECK_INT (numcompare ("1,5", "1,4"), 0);      /* ',' ends the number */
  decimal_point = ',';
  CHECK (numcompare ("1,5", "1,4") > 0);
  CHECK_INT (numcompare ("1.5", "1.4"), 0);
  decimal_point = '.';
  thousands_sep = ',';
  CHECK (numcompare ("1,000", "999") > 0);
  CHECK_INT (numcompare ("1,000", "1000"), 0);
}

TEST (numcompare_c_utf8_locale)
{
  cmp_locale ("C.UTF-8");
  CHECK_INT (decimal_point, '.');
  CHECK_INT (thousands_sep, NON_CHAR);
  CHECK (numcompare ("2.5", "2.25") > 0);
}

/* ---- nan_compare ---- */

TEST (nan_compare_by_text)
{
  CHECK_INT (nan_compare (NAN, NAN), 0);
  CHECK (nan_compare (-NAN, NAN) < 0);           /* "-nan" < "nan" */
  CHECK (nan_compare (NAN, -NAN) > 0);
  CHECK_INT (nan_compare (-NAN, -NAN), 0);
  CHECK_INT (nan_compare (__builtin_nanl ("1"), __builtin_nanl ("2")), 0);  /* payloads not printed */
  /* It compares the "%Lf" text, not the values.  */
  CHECK (nan_compare (10.0L, 9.0L) < 0);
  CHECK_INT (nan_compare (0.0L, 0.0L), 0);
  CHECK (nan_compare (-0.0L, 0.0L) < 0);
  /* Text longer than the buffer is truncated, not overflowed.  */
  CHECK_INT (nan_compare (LDBL_MAX, LDBL_MAX), 0);
  CHECK_INT (nan_compare (-LDBL_MAX, -LDBL_MAX), 0);
}

/* ---- general_numcompare (sort -g) ---- */

TEST (general_conversion_errors_first)
{
  cmp_locale ("C");
  CHECK_INT (general_numcompare ("abc", "def"), 0);
  CHECK_INT (general_numcompare ("", "x"), 0);
  CHECK_INT (general_numcompare ("abc", "-1e308"), -1);
  CHECK_INT (general_numcompare ("1", "abc"), 1);
  CHECK_INT (general_numcompare ("abc", "nan"), -1);
  CHECK_INT (general_numcompare ("nan", "abc"), 1);
  CHECK_INT (general_numcompare ("-", "0"), -1);
  CHECK_INT (general_numcompare (".", "0"), -1);
}

TEST (general_numbers)
{
  cmp_locale ("C");
  CHECK_INT (general_numcompare ("1", "2"), -1);
  CHECK_INT (general_numcompare ("2", "1"), 1);
  CHECK_INT (general_numcompare ("-0", "0"), 0);
  CHECK_INT (general_numcompare ("1e3", "999"), 1);
  CHECK_INT (general_numcompare ("1E-3", "0.001"), 0);
  CHECK_INT (general_numcompare ("0x10", "15"), 1);
  CHECK_INT (general_numcompare ("inf", "1e308"), 1);
  CHECK_INT (general_numcompare ("-INFINITY", "-1e308"), -1);
  CHECK_INT (general_numcompare ("inf", "inf"), 0);
  CHECK_INT (general_numcompare (" 5", "5"), 0);     /* strtold skips spaces */
  CHECK_INT (general_numcompare ("+5", "5"), 0);
  CHECK_INT (general_numcompare ("12abc", "12xyz"), 0);  /* trailing text ignored */
  CHECK_INT (general_numcompare ("1e99999", "inf"), 0);  /* overflow is inf */
  CHECK_INT (general_numcompare ("1e-99999", "0"), 0);   /* underflow is 0 */
  /* long double: 2^53 + 1 is distinct from 2^53.  */
  CHECK_INT (general_numcompare ("9007199254740993", "9007199254740992"), 1);
}

TEST (general_nans_between_errors_and_numbers)
{
  cmp_locale ("C");
  CHECK_INT (general_numcompare ("nan", "-inf"), -1);
  CHECK_INT (general_numcompare ("-inf", "nan"), 1);
  CHECK_INT (general_numcompare ("nan", "nan"), 0);
  CHECK_INT (general_numcompare ("NaN(123)", "nan"), 0);
  CHECK (general_numcompare ("-nan", "nan") < 0);
  CHECK (general_numcompare ("nan", "-nan") > 0);
}

TEST (general_uses_locale_decimal_point)
{
  cmp_locale ("C.UTF-8");
  CHECK_INT (general_numcompare ("1.5", "1.25"), 1);
  CHECK_INT (general_numcompare ("1,5", "1"), 0);    /* ',' is not a decimal point */
}

TEST (human_uses_locale_decimal_point)
{
  /* With a ',' decimal point the fraction decides between equal units.  */
  cmp_locale ("C");
  decimal_point = ',';
  CHECK (human_numcompare ("1,5K", "1,4K") > 0);
  CHECK (human_numcompare ("1,4K", "1,5K") < 0);
  CHECK_INT (human_numcompare ("1.5K", "1.4K"), 0);  /* '.' is not one here */
  CHECK_INT (find_unit_order ("1,5K"), 1);
}
