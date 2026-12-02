/* sort.c month names (-M): getmonth and struct_month_cmp, the qsort
   comparator inittables uses to order a locale's month table.  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_compare_util.h"

SIGNATURE (struct_month_cmp, int, void const *, void const *);
SIGNATURE (getmonth, int, char const *, char **);

static char const *const c_months[] =
  { "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
    "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };

static void
check_monthtab_sorted (void)
{
  for (int i = 0; i + 1 < MONTHS_PER_YEAR; i++)
    if (! (struct_month_cmp (&monthtab[i], &monthtab[i + 1]) < 0))
      UNIT_FAIL ("monthtab[%d] \"%s\" not before \"%s\"", i, monthtab[i].name,
                 monthtab[i + 1].name);
  for (int v = 1; v <= MONTHS_PER_YEAR; v++)
    {
      int n = 0;
      for (int i = 0; i < MONTHS_PER_YEAR; i++)
        if (monthtab[i].val == v)
          {
            CHECK_STR (monthtab[i].name, c_months[v - 1]);
            n++;
          }
      CHECK_INT (n, 1);
    }
}

/* ---- struct_month_cmp ---- */

TEST (month_cmp_orders_by_name_only)
{
  struct month a = { "APR", 4 }, b = { "AUG", 8 }, a2 = { "APR", 99 };
  CHECK (struct_month_cmp (&a, &b) < 0);
  CHECK (struct_month_cmp (&b, &a) > 0);
  CHECK_INT (struct_month_cmp (&a, &a2), 0);   /* val is ignored */
  struct month p = { "MA", 0 }, q = { "MAY", 5 };
  CHECK (struct_month_cmp (&p, &q) < 0);
  /* strcmp compares unsigned bytes: a high byte sorts after ASCII.  */
  struct month hi = { "\xc9T\xc9", 6 }, lo = { "ZZZ", 7 };
  CHECK (struct_month_cmp (&hi, &lo) > 0);
}

TEST (month_cmp_sorts_table_with_qsort)
{
  struct month t[MONTHS_PER_YEAR];
  for (int i = 0; i < MONTHS_PER_YEAR; i++)
    t[i] = (struct month) { c_months[i], i + 1 };
  qsort (t, MONTHS_PER_YEAR, sizeof *t, struct_month_cmp);
  for (int i = 0; i < MONTHS_PER_YEAR; i++)
    {
      CHECK_STR (t[i].name, monthtab[i].name);
      CHECK_INT (t[i].val, monthtab[i].val);
    }
}

TEST (month_table_c_locale_is_builtin)
{
  cmp_locale ("C");
#if HAVE_NL_LANGINFO
  CHECK (!hard_LC_TIME);
#endif
  CHECK_STR (monthtab[0].name, "APR");
  check_monthtab_sorted ();
}

TEST (month_table_rebuilt_in_hard_locale)
{
  /* In C.UTF-8 LC_TIME is "hard": inittables reads the abbreviated month
     names with nl_langinfo, folds them to upper case and sorts them with
     struct_month_cmp.  */
  struct month const *before = monthtab;
  char const *old0 = monthtab[0].name;
  cmp_locale ("C.UTF-8");
#if HAVE_NL_LANGINFO
  CHECK (hard_LC_TIME);
  CHECK (monthtab[0].name != old0);   /* freshly allocated names */
#endif
  CHECK (monthtab == before);
  check_monthtab_sorted ();
  CHECK_INT (getmonth ("dec", NULL), 12);
}

/* ---- getmonth ---- */

TEST (getmonth_every_month_any_case)
{
  cmp_locale ("C");
  for (int i = 0; i < MONTHS_PER_YEAR; i++)
    {
      char up[4], low[4], mixed[4];
      strcpy (up, c_months[i]);
      for (int j = 0; j < 4; j++)
        {
          low[j] = tolower ((unsigned char) up[j]);
          mixed[j] = j == 1 ? low[j] : up[j];
        }
      CHECK_INT (getmonth (up, NULL), i + 1);
      CHECK_INT (getmonth (low, NULL), i + 1);
      CHECK_INT (getmonth (mixed, NULL), i + 1);
    }
}

TEST (getmonth_sets_end_pointer)
{
  cmp_locale ("C");
  char *end = NULL;
  char const *s = "  June 2024";
  CHECK_INT (getmonth (s, &end), 6);
  CHECK (end == s + 5);                      /* just after "Jun" */
  CHECK_STR (end, "e 2024");
  s = "sept";
  CHECK_INT (getmonth (s, &end), 9);
  CHECK (end == s + 3);
  s = "OCT";
  CHECK_INT (getmonth (s, &end), 10);
  CHECK (end == s + 3);
}

TEST (getmonth_end_pointer_untouched_on_failure)
{
  cmp_locale ("C");
  char sentinel;
  char *end = &sentinel;
  CHECK_INT (getmonth ("JA", &end), 0);
  CHECK (end == &sentinel);
  CHECK_INT (getmonth ("", &end), 0);
  CHECK (end == &sentinel);
}

TEST (getmonth_skips_blanks)
{
  cmp_locale ("C");
  CHECK_INT (getmonth (" \tfeb", NULL), 2);
  CHECK_INT (getmonth ("\nmar", NULL), 3);     /* '\n' is blank to sort */
  CHECK_INT (getmonth ("\vmar", NULL), 0);     /* '\v' is not */
  CHECK_INT (getmonth ("ma r", NULL), 0);      /* no blanks inside */
}

TEST (getmonth_rejects_non_months)
{
  cmp_locale ("C");
  char const *bad[] = { "", "JA", "MA", "MAX", "AAA", "ZZZ", "A", "Z", "1JAN",
                        "J AN", "\xff", "-JAN", "\xff\xfe" };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    if (getmonth (bad[i], NULL) != 0)
      UNIT_FAIL ("getmonth (\"%s\") != 0", bad[i]);
  /* Longer names match on their prefix.  */
  CHECK_INT (getmonth ("DECEMBER", NULL), 12);
  CHECK_INT (getmonth ("Mayday", NULL), 5);
}

TEST (getmonth_unsigned_bytes)
{
  /* A locale's month names may hold bytes above 0x7f; the binary search
     compares them as unsigned.  Install such a table (sorted as
     inittables would leave it).  */
  cmp_locale ("C");
  static struct month t[MONTHS_PER_YEAR] = {
    {"AVR", 4}, {"AO\xdb", 8}, {"D\xc9" "C", 12}, {"F\xc9V", 2}, {"JAN", 1},
    {"JUI", 7}, {"JUN", 6}, {"MAI", 5}, {"MAR", 3}, {"NOV", 11},
    {"OCT", 10}, {"SEP", 9} };
  qsort (t, MONTHS_PER_YEAR, sizeof *t, struct_month_cmp);
  memcpy (monthtab, t, sizeof t);
  CHECK_INT (getmonth ("F\xc9V", NULL), 2);
  CHECK_INT (getmonth ("f\xc9v", NULL), 2);   /* only ASCII folds in C */
  CHECK_INT (getmonth ("AO\xdb", NULL), 8);
  CHECK_INT (getmonth ("D\xc9" "C", NULL), 12);
  CHECK_INT (getmonth ("F\xe9V", NULL), 0);   /* not folded in the C locale */
  CHECK_INT (getmonth ("FEV", NULL), 0);
  CHECK_INT (getmonth ("SEP", NULL), 9);
  CHECK_INT (getmonth ("\xc9", NULL), 0);
}
