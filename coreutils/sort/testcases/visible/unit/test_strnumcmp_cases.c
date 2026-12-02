/* strnumcmp.c (gnulib) and strnumcmp-in.h: strnumcmp, numcompare (the
   four-argument one sort -n and -h end in) and fraccompare.  Every branch:
   signs, leading zeros, thousands separators, decimal points inside and
   outside the char range, and fractions.  Return values are checked
   exactly where the code returns a digit difference.  */
#include "strnumcmp.c"
#include <limits.h>
#include "unit.h"

SIGNATURE (strnumcmp, int, char const *, char const *, int, int);
SIGNATURE (fraccompare, int, char const *, char const *, char);
SIGNATURE (numcompare, int, char const *, char const *, int, int);

enum { NOSEP = CHAR_MAX + 1 };   /* as sort passes "no thousands separator" */

/* numcompare and strnumcmp must agree; return the value.  */
static int
nc (char const *a, char const *b, int dp, int ts)
{
  int r = numcompare (a, b, dp, ts);
  if (strnumcmp (a, b, dp, ts) != r)
    UNIT_FAIL ("strnumcmp (\"%s\", \"%s\") != numcompare", a, b);
  return r;
}
#define N(a, b) nc ((a), (b), '.', NOSEP)
#define NT(a, b) nc ((a), (b), '.', ',')
#define SGN(x) (((x) > 0) - ((x) < 0))

/* ---- fraccompare ---- */

TEST (frac_both_fractions)
{
  CHECK_INT (fraccompare (".5", ".5", '.'), 0);
  CHECK_INT (fraccompare (".5", ".4", '.'), 1);
  CHECK_INT (fraccompare (".9", ".1", '.'), 8);     /* the digit difference */
  CHECK_INT (fraccompare (".1", ".9", '.'), -8);
  CHECK_INT (fraccompare (".5", ".50", '.'), 0);    /* trailing zeros */
  CHECK_INT (fraccompare (".50", ".5", '.'), 0);
  CHECK_INT (fraccompare (".500x", ".5", '.'), 0);
  CHECK_INT (fraccompare (".51", ".5", '.'), 1);
  CHECK_INT (fraccompare (".5", ".51", '.'), -1);
  CHECK_INT (fraccompare (".5001", ".5", '.'), 1);
  CHECK_INT (fraccompare (".5x", ".5y", '.'), 0);   /* non-digits end it */
  CHECK_INT (fraccompare (".5", ".5x", '.'), 0);
  CHECK_INT (fraccompare (".", ".", '.'), 0);
  CHECK_INT (fraccompare (".", ".0", '.'), 0);
  CHECK_INT (fraccompare (".", ".7", '.'), -1);
}

TEST (frac_one_fraction)
{
  CHECK_INT (fraccompare (".001", "x", '.'), 1);
  CHECK_INT (fraccompare (".000", "", '.'), 0);
  CHECK_INT (fraccompare (".", "", '.'), 0);
  CHECK_INT (fraccompare ("", ".3", '.'), -1);
  CHECK_INT (fraccompare ("q", ".0", '.'), 0);
  CHECK_INT (fraccompare ("q", ".0009", '.'), -1);
}

TEST (frac_neither_fraction)
{
  CHECK_INT (fraccompare ("1", "2", '.'), 0);
  CHECK_INT (fraccompare ("", "", '.'), 0);
  CHECK_INT (fraccompare (",5", ".5", '.'), -1);  /* only b is a fraction */
}

TEST (frac_other_decimal_point)
{
  CHECK_INT (fraccompare (",5", ",4", ','), 1);
  CHECK_INT (fraccompare (".5", ".4", ','), 0);
}

/* ---- numcompare / strnumcmp: positive numbers ---- */

TEST (num_positive)
{
  CHECK_INT (N ("10", "9"), 1);
  CHECK_INT (N ("9", "10"), -1);
  CHECK_INT (N ("5", "3"), 2);           /* first differing digit */
  CHECK_INT (N ("3", "5"), -2);
  CHECK_INT (N ("12", "13"), -1);
  CHECK_INT (N ("129", "123"), 6);
  CHECK_INT (N ("007", "7"), 0);
  CHECK_INT (N ("0", "000"), 0);
  CHECK_INT (N ("", ""), 0);
  CHECK_INT (N ("abc", "xyz"), 0);       /* no number: zero */
  CHECK_INT (N ("", "0"), 0);
  CHECK_INT (N ("1", ""), 1);
  CHECK_INT (N ("", "1"), -1);
  CHECK_INT (N ("+5", "3"), -1);         /* '+' is not part of a number */
  CHECK_INT (N (" 5", "3"), -1);         /* nor is a blank */
  CHECK_INT (N ("12abc", "12xyz"), 0);
}

TEST (num_positive_fractions)
{
  CHECK_INT (N ("1.5", "1.25"), 3);      /* fraccompare's digit difference */
  CHECK_INT (N ("1", "1.0"), 0);
  CHECK_INT (N ("1.0", "1"), 0);
  CHECK_INT (N ("1", "1.01"), -1);
  CHECK_INT (N ("1.01", "1"), 1);
  CHECK_INT (N (".5", "0.5"), 0);
  CHECK_INT (N ("0.5", ".4"), 1);
  CHECK_INT (N ("2.5", "10"), -1);       /* integer part first */
  CHECK_INT (N ("10.5", "10.5"), 0);
  CHECK_INT (N ("1.", "1"), 0);
  CHECK_INT (N ("1.2.3", "1.2"), 0);
}

TEST (num_long_numbers)
{
  char a[201], b[201];
  memset (a, '9', 200); a[200] = 0;
  memset (b, '9', 200); b[200] = 0;
  CHECK_INT (N (a, b), 0);
  b[199] = '8';
  CHECK_INT (N (a, b), 1);
  b[199] = '9';
  b[0] = '1';
  CHECK_INT (N (a, b), 8);
  a[199] = 0;                            /* 199 digits */
  CHECK_INT (N (a, b), -1);
}

/* ---- negative numbers ---- */

TEST (num_negative_vs_positive)
{
  CHECK_INT (N ("-5", "3"), -1);
  CHECK_INT (N ("-0", "0"), 0);
  CHECK_INT (N ("-0", "-0"), 0);
  CHECK_INT (N ("-000", ""), 0);
  CHECK_INT (N ("-0.0", "0.5"), -1);
  CHECK_INT (N ("-.0", ".0"), 0);
  CHECK_INT (N ("-.0", ".01"), -1);
  CHECK_INT (N ("-0", "1"), -1);
  CHECK_INT (N ("-0", "abc"), 0);
  CHECK_INT (N ("-", ""), 0);
  CHECK_INT (N ("-x", "0"), 0);
  CHECK_INT (N ("-.", "."), 0);
  CHECK_INT (N ("-0.001", "0"), -1);
}

TEST (num_positive_vs_negative)
{
  CHECK_INT (N ("3", "-5"), 1);
  CHECK_INT (N ("0", "-0"), 0);
  CHECK_INT (N ("0.5", "-0.0"), 1);
  CHECK_INT (N ("abc", "-0"), 0);
  CHECK_INT (N ("0", "-.5"), 1);
  CHECK_INT (N ("0", "-.000"), 0);
  CHECK_INT (N (".0", "-0.0"), 0);
  CHECK_INT (N ("0.0001", "-0"), 1);
  CHECK_INT (N ("", "-"), 0);
}

TEST (num_both_negative)
{
  CHECK_INT (N ("-5", "-3"), -2);
  CHECK_INT (N ("-3", "-5"), 2);
  CHECK_INT (N ("-10", "-9"), -1);
  CHECK_INT (N ("-9", "-10"), 1);
  CHECK_INT (N ("-12", "-13"), 1);
  CHECK_INT (N ("-1", "-1"), 0);
  CHECK_INT (N ("-", "-"), 0);
  CHECK_INT (N ("-007", "-7"), 0);
  CHECK_INT (N ("-1.5", "-1.25"), -3);   /* fraccompare (b, a) */
  CHECK_INT (N ("-1.25", "-1.5"), 3);
  CHECK_INT (N ("-1", "-1.0"), 0);
  CHECK_INT (N ("-1.0", "-1"), 0);
  CHECK_INT (N ("-1", "-1.01"), 1);
  CHECK_INT (N ("-.5", "-0.5"), 0);
  CHECK_INT (N ("-2.5", "-10"), 1);
}

/* ---- thousands separators ---- */

TEST (num_thousands_separator)
{
  CHECK_INT (NT ("1,000", "999"), 1);
  CHECK_INT (N ("1,000", "999"), -1);    /* without one, ',' ends the number */
  CHECK_INT (NT ("1,000", "1000"), 0);
  CHECK_INT (NT ("1,,000", "1000"), 0);  /* repeated separators are skipped */
  CHECK_INT (NT (",,5", "5"), 0);        /* leading separators too */
  CHECK_INT (NT ("0,0,1", "1"), 0);
  CHECK_INT (NT ("1,000.5", "1000.4"), 1);
  CHECK_INT (NT ("-1,000", "-999"), -1);
  CHECK_INT (NT ("-1,000", "-1000"), 0);
  CHECK_INT (NT ("-,0,5", "-5"), 0);
  CHECK_INT (NT ("-0,0", "0,0"), 0);
  CHECK_INT (NT ("0,0", "-0,0"), 0);
  CHECK_INT (NT ("-0,0", "1"), -1);
  CHECK_INT (NT ("1", "-0,0"), 1);
  CHECK_INT (NT ("-1,5", "-1,6"), 1);
}

TEST (num_other_separators)
{
  /* A European locale: ',' decimal point, '.' thousands separator.  */
  CHECK_INT (nc ("1.234,5", "1234,4", ',', '.'), 1);
  CHECK_INT (nc ("3,9", "3,10", ',', '.'), 8);
  CHECK_INT (nc ("-3,9", "-3,10", ',', '.'), -8);
  /* A decimal point outside char range: there is none.  */
  CHECK_INT (nc ("1.5", "1.4", NOSEP, NOSEP), 0);
  CHECK_INT (nc ("-1.5", "-1.4", NOSEP, NOSEP), 0);
  CHECK_INT (nc ("0.5", "-0.4", NOSEP, NOSEP), 0);
  CHECK_INT (nc ("-0.5", "0.4", NOSEP, NOSEP), 0);
}

TEST (num_antisymmetric)
{
  char const *v[] = { "", "0", "-0", "1", "-1", "10", "-10", "1.5", "-1.5",
                      ".5", "-.5", "0.05", "-0.05", "1,000", "999", "abc", "-" };
  int n = sizeof v / sizeof *v;
  for (int i = 0; i < n; i++)
    for (int j = 0; j < n; j++)
      {
        int ab = SGN (NT (v[i], v[j])), ba = SGN (NT (v[j], v[i]));
        if (ab != -ba)
          UNIT_FAIL ("\"%s\" vs \"%s\": %d and %d", v[i], v[j], ab, ba);
      }
}

/* ---- gaps found by mutation testing ---- */

TEST (num_equal_leading_digits_keep_scanning)
{
  /* Equal digits (integer or fraction) do not decide: the scan goes on to
     the first digit that differs.  */
  CHECK_INT (N ("55", "56"), -1);
  CHECK_INT (N ("-55", "-56"), 1);
  CHECK_INT (N ("559", "551"), 8);
  CHECK_INT (N ("-559", "-551"), -8);
  CHECK_INT (N ("0.995", "0.996"), -1);
  CHECK_INT (N ("-0.995", "-0.996"), 1);
  CHECK_INT (fraccompare (".995", ".996", '.'), -1);
  CHECK_INT (fraccompare (".9959", ".9951", '.'), 8);
}

TEST (num_signless_integer_parts_compare_equal)
{
  /* Two negative "numbers" without digits are equal, whatever text
     follows the sign.  */
  CHECK_INT (N ("-x", "-y"), 0);
  CHECK_INT (N ("-y", "-x"), 0);
  CHECK_INT (N ("-a", "-"), 0);
  CHECK_INT (N ("-0x", "-0y"), 0);
}

TEST (num_separator_after_leading_zeros)
{
  /* A thousands separator among the leading zeros is skipped on either
     side, in every sign combination.  */
  CHECK_INT (NT ("-0", "0,5"), -1);
  CHECK_INT (NT ("0,5", "-0"), 1);
  CHECK_INT (NT ("-5", "-0,5"), 0);
  CHECK_INT (NT ("-0,5", "-5"), 0);
  CHECK_INT (NT ("0", "-0,5"), 1);
  CHECK_INT (NT ("-0,5", "0"), -1);
  CHECK_INT (NT ("5", "0,5"), 0);
  CHECK_INT (NT ("0,5", "5"), 0);
}

TEST (num_separator_while_counting_digits)
{
  /* After the first differing digit, separators are skipped while the
     remaining digits are counted, on both sides and for both signs.  */
  CHECK_INT (NT ("-1,000", "-2,000"), 1);
  CHECK_INT (NT ("-2,000", "-1,000"), -1);
  CHECK_INT (NT ("-1,000", "-2000"), 1);
  CHECK_INT (NT ("-1000", "-2,000"), 1);
  CHECK_INT (NT ("1,000", "2,000"), -1);
  CHECK_INT (NT ("1000", "2,000"), -1);
  CHECK_INT (NT ("2,000", "1000"), 1);
}
