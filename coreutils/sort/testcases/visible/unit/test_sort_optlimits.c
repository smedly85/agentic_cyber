/* sort.c: the option-value parsers specify_nmerge, specify_sort_size and
   specify_nthreads, default_sort_size, sort_buffer_size's default bound,
   and the parts of main that depend on the host: the locale's decimal point
   and thousands separator, locale month names, and closing stdin.

   What they read from the system is wrapped at compile time in this test
   TU only (the same technique as mkdir's test_savewd_inject.c):
   getrlimit, physmem_total, physmem_available, localeconv, nl_langinfo and
   fclose.  By default each wrapper calls the real function; a test sets
   the t_* variables to inject a value or a failure.  This makes
   default_sort_size exact, and reaches the getrlimit failure, '%' overflow,
   locale and close-failure branches the image's C locales cannot.  */
#define getrlimit t_getrlimit
#define physmem_total t_physmem_total
#define physmem_available t_physmem_available
#define localeconv t_localeconv
#define rpl_nl_langinfo t_nl_langinfo
#define rpl_fclose t_fclose
#define main sort_main
#include "sort.c"
#undef main
#undef getrlimit
#undef physmem_total
#undef physmem_available
#undef localeconv
#undef rpl_nl_langinfo
#undef rpl_fclose
/* The real functions, whose declarations were renamed above.  */
double physmem_total (void);
double physmem_available (void);
struct lconv *localeconv (void);
char *rpl_nl_langinfo (nl_item);
int rpl_fclose (FILE *);
#include "unit.h"
#include "test_options_util.h"
#include <malloc.h>

SIGNATURE (specify_nmerge, void, int, char, char const *);
SIGNATURE (specify_sort_size, void, int, char, char const *);
SIGNATURE (specify_nthreads, size_t, int, char, char const *);
SIGNATURE (default_sort_size, size_t, void);
SIGNATURE (sort_buffer_size, size_t, FILE *const *, size_t, char *const *, size_t, size_t);
SIGNATURE (inittables, void, void);
SIGNATURE (sort_main, int, int, char **);

/* ---------- wrappers ---------- */

/* Per resource: 0 = real value, 1 = fail with EPERM, 2 = report t_rlim.  */
enum { T_RES = 16 };
static int t_rmode[T_RES];
static rlim_t t_rlim[T_RES];
static int t_rcalls[T_RES];

int
t_getrlimit (__rlimit_resource_t res, struct rlimit *rl)
{
  t_rcalls[res]++;
  switch (t_rmode[res])
    {
    case 1:
      errno = EPERM;
      return -1;
    case 2:
      rl->rlim_cur = rl->rlim_max = t_rlim[res];
      return 0;
    default:
      return prlimit (0, res, NULL, rl);
    }
}

static void
inject_rlimit (int res, rlim_t v)
{
  t_rmode[res] = 2;
  t_rlim[res] = v;
}

static double t_total = -1, t_avail = -1;   /* < 0: real */

double
t_physmem_total (void)
{
  return t_total < 0 ? physmem_total () : t_total;
}

double
t_physmem_available (void)
{
  return t_avail < 0 ? physmem_available () : t_avail;
}

static char const *t_decimal, *t_thousands;  /* NULL: real */

struct lconv *
t_localeconv (void)
{
  static struct lconv l;
  l = *localeconv ();
  if (t_decimal)
    l.decimal_point = (char *) t_decimal;
  if (t_thousands)
    l.thousands_sep = (char *) t_thousands;
  return &l;
}

static char const *const *t_abmon;        /* NULL: real */

char *
t_nl_langinfo (nl_item item)
{
  if (t_abmon && ABMON_1 <= item && item <= ABMON_12)
    return (char *) t_abmon[item - ABMON_1];
  return rpl_nl_langinfo (item);
}

static int t_fclose_stdin_errno;          /* nonzero: fclose (stdin) fails */

int
t_fclose (FILE *fp)
{
  int r = rpl_fclose (fp);
  if (fp == stdin && t_fclose_stdin_errno)
    {
      errno = t_fclose_stdin_errno;
      return EOF;
    }
  return r;
}

/* Index of long option NAME in long_options (main passes it as OI).  */
static int
oi_of (char const *name)
{
  for (int i = 0; long_options[i].name; i++)
    if (strcmp (long_options[i].name, name) == 0)
      return i;
  UNIT_FAIL ("no option %s", name);
}

/* ---------- specify_nmerge ---------- */

static int
nmerge_rc (char const *s)
{
  int rc;
  initialize_exit_failure (SORT_FAILURE);
  RUN_FN (rc, specify_nmerge (oi_of ("batch-size"), (char) NMERGE_OPTION, s));
  return rc;
}

TEST (specify_nmerge_accepts)
{
  inject_rlimit (RLIMIT_NOFILE, 1024);
  specify_nmerge (oi_of ("batch-size"), (char) NMERGE_OPTION, "2");
  CHECK_INT (nmerge, 2);
  specify_nmerge (oi_of ("batch-size"), (char) NMERGE_OPTION, "1021");
  CHECK_INT (nmerge, 1021);
  specify_nmerge (oi_of ("batch-size"), (char) NMERGE_OPTION, "0017");
  CHECK_INT (nmerge, 17);
  specify_nmerge (oi_of ("batch-size"), (char) NMERGE_OPTION, "+5");
  CHECK_INT (nmerge, 5);
  CHECK_INT (t_rcalls[RLIMIT_NOFILE], 4);   /* asked every time */
}

TEST (specify_nmerge_below_minimum)
{
  static char const *const v[] = { "1", "0", "00" };
  for (size_t i = 0; i < countof (v); i++)
    {
      CHECK_INT (nmerge_rc (v[i]), 2);
      char want[160];
      snprintf (want, sizeof want, "sort: invalid --batch-size argument '%s'\n"
                "sort: minimum --batch-size argument is '2'\n", v[i]);
      CHECK_STR (run_err, want);
      CHECK_STR (run_out, "");
    }
}

TEST (specify_nmerge_rlimit_bound)
{
  inject_rlimit (RLIMIT_NOFILE, 10);
  specify_nmerge (oi_of ("batch-size"), (char) NMERGE_OPTION, "7");
  CHECK_INT (nmerge, 7);
  CHECK_INT (nmerge_rc ("8"), 2);
  CHECK_STR (run_err, "sort: --batch-size argument '8' too large\n"
             "sort: maximum --batch-size argument with current rlimit is 7\n");
  /* the real limit, lowered with setrlimit */
  t_rmode[RLIMIT_NOFILE] = 0;
  struct rlimit rl = { 20, 20 };
  CHECK (setrlimit (RLIMIT_NOFILE, &rl) == 0);
  CHECK_INT (nmerge_rc ("18"), 2);
  CHECK_STR (run_err, "sort: --batch-size argument '18' too large\n"
             "sort: maximum --batch-size argument with current rlimit is 17\n");
  CHECK_INT (nmerge_rc ("17"), 0);
}

TEST (specify_nmerge_getrlimit_failure_uses_open_max)
{
  t_rmode[RLIMIT_NOFILE] = 1;
  CHECK_INT (OPEN_MAX, 20);
  specify_nmerge (oi_of ("batch-size"), (char) NMERGE_OPTION, "17");
  CHECK_INT (nmerge, 17);
  CHECK_INT (nmerge_rc ("18"), 2);
  CHECK_STR (run_err, "sort: --batch-size argument '18' too large\n"
             "sort: maximum --batch-size argument with current rlimit is 17\n");
}

TEST (specify_nmerge_overflow)
{
  inject_rlimit (RLIMIT_NOFILE, 1024);
  /* larger than unsigned int (nmerge's type), and larger than uintmax_t */
  static char const *const v[] = { "4294967298", "4294967296",
                                   "99999999999999999999999" };
  for (size_t i = 0; i < countof (v); i++)
    {
      CHECK_INT (nmerge_rc (v[i]), 2);
      char want[200];
      snprintf (want, sizeof want, "sort: --batch-size argument '%s' too large\n"
                "sort: maximum --batch-size argument with current rlimit is 1021\n",
                v[i]);
      CHECK_STR (run_err, want);
    }
}

TEST (specify_nmerge_huge_and_tiny_rlimits)
{
  /* RLIM_INFINITY - 3 is truncated to unsigned int */
  inject_rlimit (RLIMIT_NOFILE, RLIM_INFINITY);
  specify_nmerge (oi_of ("batch-size"), (char) NMERGE_OPTION, "4294967292");
  CHECK (nmerge == 4294967292u);
  CHECK_INT (nmerge_rc ("4294967293"), 2);
  CHECK_STR (run_err, "sort: --batch-size argument '4294967293' too large\n"
             "sort: maximum --batch-size argument with current rlimit is 4294967292\n");
  /* a limit below 3 wraps around: no bound */
  inject_rlimit (RLIMIT_NOFILE, 2);
  specify_nmerge (oi_of ("batch-size"), (char) NMERGE_OPTION, "4294967295");
  CHECK (nmerge == 4294967295u);
}

TEST (specify_nmerge_syntax_errors)
{
  static struct { char const *v, *err; } const t[] = {
    { "x", "sort: invalid --batch-size argument 'x'\n" },
    { "", "sort: invalid --batch-size argument ''\n" },
    { "-2", "sort: invalid --batch-size argument '-2'\n" },
    { "2k", "sort: invalid suffix in --batch-size argument '2k'\n" },
    { "2 ", "sort: invalid suffix in --batch-size argument '2 '\n" },
    { "0x10", "sort: invalid suffix in --batch-size argument '0x10'\n" },
  };
  for (size_t i = 0; i < countof (t); i++)
    {
      CHECK_INT (nmerge_rc (t[i].v), 2);
      CHECK_STR (run_err, t[i].err);
    }
}

/* ---------- specify_sort_size ---------- */

static int
size_rc (int oi, char const *s)
{
  int rc;
  initialize_exit_failure (SORT_FAILURE);
  RUN_FN (rc, specify_sort_size (oi, 'S', s));
  return rc;
}

static size_t
size_of (char const *s)
{
  sort_size = 0;
  specify_sort_size (-1, 'S', s);
  return sort_size;
}

TEST (specify_sort_size_units)
{
  CHECK_INT (size_of ("1"), 1024);              /* KiB by default */
  CHECK_INT (size_of ("1k"), 1024);
  CHECK_INT (size_of ("1K"), 1024);
  CHECK_INT (size_of ("3m"), 3 << 20);
  CHECK_INT (size_of ("3M"), 3 << 20);
  CHECK_INT (size_of ("2g"), (size_t) 2 << 30);
  CHECK_INT (size_of ("2G"), (size_t) 2 << 30);
  CHECK_INT (size_of ("5t"), (size_t) 5 << 40);
  CHECK_INT (size_of ("5T"), (size_t) 5 << 40);
  CHECK_INT (size_of ("7P"), (size_t) 7 << 50);
  CHECK_INT (size_of ("15E"), (size_t) 15 << 60);
  CHECK_INT (size_of ("1000b"), 1000);
  CHECK_INT (size_of ("0001000b"), 1000);
  CHECK_INT (size_of (" 2"), 2048);
  CHECK_INT (size_of ("18014398509481983"), (size_t) 18014398509481983 * 1024);
}

TEST (specify_sort_size_minimum)
{
  /* raised to nmerge * MIN_MERGE_BUFFER_SIZE */
  CHECK_INT (MIN_MERGE_BUFFER_SIZE, 34);
  CHECK_INT (size_of ("1b"), 544);
  CHECK_INT (size_of ("0"), 544);
  CHECK_INT (size_of ("544b"), 544);
  CHECK_INT (size_of ("545b"), 545);
  nmerge = 100;
  CHECK_INT (size_of ("1b"), 3400);
  nmerge = 2;
  CHECK_INT (size_of ("1b"), 68);
}

TEST (specify_sort_size_keeps_maximum)
{
  sort_size = 0;
  specify_sort_size (-1, 'S', "2k");
  CHECK_INT (sort_size, 2048);
  specify_sort_size (-1, 'S', "1k");
  CHECK_INT (sort_size, 2048);
  specify_sort_size (-1, 'S', "2048b");
  CHECK_INT (sort_size, 2048);
  specify_sort_size (-1, 'S', "3k");
  CHECK_INT (sort_size, 3072);
  /* a smaller value returns before the minimum is applied again */
  nmerge = 1000;
  specify_sort_size (-1, 'S', "1b");
  CHECK_INT (sort_size, 3072);
  specify_sort_size (-1, 'S', "3072b");
  CHECK_INT (sort_size, 34000);
}

TEST (specify_sort_size_percent)
{
  t_total = 1e9;
  CHECK_INT (size_of ("10%"), 100000000);
  CHECK_INT (size_of ("100%"), 1000000000);
  CHECK_INT (size_of ("1%"), 10000000);
  CHECK_INT (size_of ("0%"), 544);
  CHECK_INT (size_of ("250%"), 2500000000);
  t_total = 999;
  CHECK_INT (size_of ("50%"), 544);              /* 499.5 -> 499 -> minimum */
  /* the fraction is truncated */
  t_total = 1999;
  CHECK_INT (size_of ("50%"), 999);
}

TEST (specify_sort_size_percent_overflow)
{
  t_total = 1e30;
  CHECK_INT (size_rc (-1, "50%"), 2);
  CHECK_STR (run_err, "sort: -S argument '50%' too large\n");
  /* the product is computed in double: n * total may exceed uintmax */
  t_total = 1e9;
  CHECK_INT (size_rc (-1, "99999999999999999%"), 2);
  CHECK_STR (run_err, "sort: -S argument '99999999999999999%' too large\n");
}

TEST (specify_sort_size_percent_exactly_two_to_the_64_is_too_large)
{
  /* "<", not "<=": a product equal to (double) UINTMAX_MAX, i.e. 2**64,
     does not fit and is too large.  */
  t_total = 18446744073709551616.0;
  CHECK_INT (size_rc (-1, "100%"), 2);
  CHECK_STR (run_err, "sort: -S argument '100%' too large\n");
  /* just below it fits */
  t_total = 18446744073709549568.0;   /* the double before 2**64 */
  CHECK_INT (size_of ("100%"), (size_t) 18446744073709549568u);
}

TEST (specify_sort_size_errors_short_and_long_names)
{
  static struct { char const *v, *err; } const t[] = {
    { "x", "invalid -S argument 'x'" },
    { "", "invalid -S argument ''" },
    { "-1", "invalid -S argument '-1'" },
    { "%", "invalid -S argument '%'" },
    { "b", "invalid -S argument 'b'" },
    { "1x", "invalid suffix in -S argument '1x'" },
    { "1e", "invalid suffix in -S argument '1e'" },
    { "1kb", "invalid suffix in -S argument '1kb'" },
    { "1KB", "invalid suffix in -S argument '1KB'" },
    { "1bb", "invalid suffix in -S argument '1bb'" },
    { "1b%", "invalid suffix in -S argument '1b%'" },
    { "1%%", "invalid suffix in -S argument '1%%'" },
    { "1 ", "invalid suffix in -S argument '1 '" },
    { "1Z", "-S argument '1Z' too large" },
    { "1Y", "-S argument '1Y' too large" },
    { "1R", "-S argument '1R' too large" },
    { "1Q", "-S argument '1Q' too large" },
    { "16E", "-S argument '16E' too large" },
    { "18014398509481984", "-S argument '18014398509481984' too large" },
    { "99999999999999999999999", "-S argument '99999999999999999999999' too large" },
    /* GNU's "invalid suffix" is a bug (the XFAIL below); any other tree must say
       "too large" */
    { "99999999999999999999999b",
      GNU_BUG ("invalid suffix in -S argument '99999999999999999999999b'",
               "-S argument '99999999999999999999999b' too large") },
    { "99999999999999999999999%",
      GNU_BUG ("invalid suffix in -S argument '99999999999999999999999%'",
               "-S argument '99999999999999999999999%' too large") },
  };
  for (size_t i = 0; i < countof (t); i++)
    {
      CHECK_INT (size_rc (-1, t[i].v), 2);
      char want[160];
      snprintf (want, sizeof want, "sort: %s\n", t[i].err);
      if (strcmp (run_err, want) != 0)
        UNIT_FAIL ("-S %s: \"%s\", expected \"%s\"", t[i].v, run_err, want);
    }
  /* with the long option's index, the long name is used */
  CHECK_INT (size_rc (oi_of ("buffer-size"), "x"), 2);
  CHECK_STR (run_err, "sort: invalid --buffer-size argument 'x'\n");
  CHECK_INT (size_rc (oi_of ("buffer-size"), "1Q"), 2);
  CHECK_STR (run_err, "sort: --buffer-size argument '1Q' too large\n");
}

TEST_XFAIL (specify_sort_size_overflow_with_b_or_percent_is_too_large,
            "an overflowing number with the valid suffix 'b' or '%' is "
            "reported as 'invalid suffix' (-S 99999999999999999999999b), while "
            "the same number with 'k' or no suffix is 'too large': xstrtoumax "
            "returns LONGINT_OVERFLOW | LONGINT_INVALID_SUFFIX_CHAR, and the "
            "'b'/'%' handling at sort.c:1503 only matches "
            "LONGINT_INVALID_SUFFIX_CHAR alone")
{
  CHECK_INT (size_rc (-1, "99999999999999999999999b"), 2);
  CHECK_STR (run_err, "sort: -S argument '99999999999999999999999b' too large\n");
}

/* ---------- specify_nthreads ---------- */

static int
threads_rc (char const *s)
{
  int rc;
  initialize_exit_failure (SORT_FAILURE);
  RUN_FN (rc, specify_nthreads (oi_of ("parallel"), (char) PARALLEL_OPTION, s));
  return rc;
}

TEST (specify_nthreads_values)
{
  int oi = oi_of ("parallel");
  CHECK_INT (specify_nthreads (oi, (char) PARALLEL_OPTION, "1"), 1);
  CHECK_INT (specify_nthreads (oi, (char) PARALLEL_OPTION, "8"), 8);
  CHECK_INT (specify_nthreads (oi, (char) PARALLEL_OPTION, "1000"), 1000);
  CHECK_INT (specify_nthreads (oi, (char) PARALLEL_OPTION, "+3"), 3);
  CHECK (specify_nthreads (oi, (char) PARALLEL_OPTION, "18446744073709551615") == SIZE_MAX);
  /* overflow is not an error: SIZE_MAX */
  CHECK (specify_nthreads (oi, (char) PARALLEL_OPTION, "18446744073709551616") == SIZE_MAX);
  CHECK (specify_nthreads (oi, (char) PARALLEL_OPTION, "99999999999999999999999") == SIZE_MAX);
}

TEST (specify_nthreads_errors)
{
  CHECK_INT (threads_rc ("0"), 2);
  CHECK_STR (run_err, "sort: number in parallel must be nonzero\n");
  CHECK_INT (threads_rc ("000"), 2);
  CHECK_STR (run_err, "sort: number in parallel must be nonzero\n");
  CHECK_INT (threads_rc ("x"), 2);
  CHECK_STR (run_err, "sort: invalid --parallel argument 'x'\n");
  CHECK_INT (threads_rc (""), 2);
  CHECK_STR (run_err, "sort: invalid --parallel argument ''\n");
  CHECK_INT (threads_rc ("-1"), 2);
  CHECK_STR (run_err, "sort: invalid --parallel argument '-1'\n");
  CHECK_INT (threads_rc ("2k"), 2);
  CHECK_STR (run_err, "sort: invalid suffix in --parallel argument '2k'\n");
  /* an overflowing value with a suffix is still an error */
  CHECK_INT (threads_rc ("99999999999999999999999x"), 2);
  CHECK_STR (run_err, "sort: invalid suffix in --parallel argument "
             "'99999999999999999999999x'\n");
}

/* ---------- default_sort_size ---------- */

static void
limits (rlim_t data, rlim_t as, rlim_t rss, double total, double avail)
{
  inject_rlimit (RLIMIT_DATA, data);
  inject_rlimit (RLIMIT_AS, as);
  inject_rlimit (RLIMIT_RSS, rss);
  t_total = total;
  t_avail = avail;
}

TEST (default_sort_size_available_memory)
{
  /* no limits: the available memory, or 1/8 of the total if larger */
  limits (RLIM_INFINITY, RLIM_INFINITY, RLIM_INFINITY, 8e9, 2e9);
  CHECK_INT (default_sort_size (), 2000000000);
  limits (RLIM_INFINITY, RLIM_INFINITY, RLIM_INFINITY, 8e9, 1e8);
  CHECK_INT (default_sort_size (), 1000000000);
  /* but at most 3/4 of the total */
  limits (RLIM_INFINITY, RLIM_INFINITY, RLIM_INFINITY, 8e9, 7e9);
  CHECK_INT (default_sort_size (), 6000000000);
  CHECK_INT (t_rcalls[RLIMIT_DATA], 3);
  CHECK_INT (t_rcalls[RLIMIT_AS], 3);
  CHECK_INT (t_rcalls[RLIMIT_RSS], 3);
}

TEST (default_sort_size_resource_limits)
{
  /* half the data or address-space limit, whichever is smaller */
  limits (100000000, RLIM_INFINITY, RLIM_INFINITY, 8e9, 2e9);
  CHECK_INT (default_sort_size (), 50000000);
  limits (100000000, 60000000, RLIM_INFINITY, 8e9, 2e9);
  CHECK_INT (default_sort_size (), 30000000);
  limits (RLIM_INFINITY, 60000001, RLIM_INFINITY, 8e9, 2e9);
  CHECK_INT (default_sort_size (), 30000000);
  /* 15/16 of the RSS limit */
  limits (RLIM_INFINITY, RLIM_INFINITY, 16000000, 8e9, 2e9);
  CHECK_INT (default_sort_size (), 15000000);
  limits (RLIM_INFINITY, RLIM_INFINITY, 15, 8e9, 2e9);
  CHECK_INT (default_sort_size (), 544);         /* 0, then the minimum */
  /* RSS applies after halving */
  limits (40000000, RLIM_INFINITY, 32000000, 8e9, 2e9);
  CHECK_INT (default_sort_size (), 20000000);
  limits (64000000, RLIM_INFINITY, 32000000, 8e9, 2e9);
  CHECK_INT (default_sort_size (), 30000000);
}

TEST (default_sort_size_each_bound_only_when_smaller)
{
  /* Each bound replaces SIZE only when it is smaller.  Here the halved
     data limit lies between candidate bounds, so the exact comparisons
     (15/16 of RSS, 3/4 of total memory) decide the result.  */
  limits (29000000, RLIM_INFINITY, 16000000, 8e9, 2e9);
  CHECK_INT (default_sort_size (), 14500000);     /* 15000000 is larger */
  limits (31000000, RLIM_INFINITY, 16000000, 8e9, 2e9);
  CHECK_INT (default_sort_size (), 15000000);     /* 15/16 of 16000000 */
  limits (RLIM_INFINITY, 31000000, 16000000, 8e9, 2e9);
  CHECK_INT (default_sort_size (), 15000000);
  /* 3/4 of the total, against a halved data limit above it */
  limits (14000000000, RLIM_INFINITY, RLIM_INFINITY, 8e9, 7.5e9);
  CHECK_INT (default_sort_size (), 6000000000);
  limits (10000000000, RLIM_INFINITY, RLIM_INFINITY, 8e9, 7.5e9);
  CHECK_INT (default_sort_size (), 5000000000);
  /* the available memory against a smaller limit, and the other way */
  limits (10000000000, RLIM_INFINITY, RLIM_INFINITY, 8e9, 4e9);
  CHECK_INT (default_sort_size (), 4000000000);
  limits (6000000000, RLIM_INFINITY, RLIM_INFINITY, 8e9, 4e9);
  CHECK_INT (default_sort_size (), 3000000000);
}

TEST (default_sort_size_minimum)
{
  limits (100, RLIM_INFINITY, RLIM_INFINITY, 8e9, 2e9);
  CHECK_INT (default_sort_size (), 544);
  nmerge = 100;
  CHECK_INT (default_sort_size (), 3400);
  nmerge = 16;
  limits (RLIM_INFINITY, RLIM_INFINITY, RLIM_INFINITY, 0, 0);
  CHECK_INT (default_sort_size (), 544);
  limits (RLIM_INFINITY, RLIM_INFINITY, RLIM_INFINITY, 1000, 100);
  CHECK_INT (default_sort_size (), 544);          /* 750 > 125: mem wins */
  limits (RLIM_INFINITY, RLIM_INFINITY, RLIM_INFINITY, 1e6, 999.9);
  CHECK_INT (default_sort_size (), 125000);
}

TEST (default_sort_size_getrlimit_failures)
{
  t_rmode[RLIMIT_DATA] = t_rmode[RLIMIT_AS] = t_rmode[RLIMIT_RSS] = 1;
  t_total = 8e9;
  t_avail = 2e9;
  CHECK_INT (default_sort_size (), 2000000000);
  /* one failing, the others limiting */
  inject_rlimit (RLIMIT_AS, 50000000);
  CHECK_INT (default_sort_size (), 25000000);
}

TEST (default_sort_size_real_system)
{
  /* the real values: at least the minimum, at most half of SIZE_MAX */
  size_t s = default_sort_size ();
  CHECK (544 <= s && s <= SIZE_MAX / 2);
  CHECK (s <= physmem_total () * 0.75 + 1 || s == 544);
}

TEST (sort_buffer_size_default_bound)
{
  /* without -S the bound is default_sort_size (), computed once */
  limits (RLIM_INFINITY, RLIM_INFINITY, RLIM_INFINITY, 8e9, 10000);
  /* mem = 1e9 (total / 8) */
  int fd = open ("big", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK (ftruncate (fd, 100000000) == 0);
  close (fd);
  char *files[] = { (char *) "big" };
  CHECK_INT (sort_buffer_size (NULL, 0, files, 1, 48), 1000000000);
  CHECK_INT (t_rcalls[RLIMIT_DATA], 1);
  t_total = 16e9;
  CHECK_INT (sort_buffer_size (NULL, 0, files, 1, 48), 1000000000);
  CHECK_INT (t_rcalls[RLIMIT_DATA], 1);
  /* a small file fits under the bound */
  fd = open ("small", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK (ftruncate (fd, 10) == 0);
  close (fd);
  char *f2[] = { (char *) "small" };
  CHECK_INT (sort_buffer_size (NULL, 0, f2, 1, 48), 50 + 491);
}

/* ---------- main: locale numbers ---------- */

TEST (main_locale_decimal_point_and_thousands_sep)
{
  run_dump = true;
  static struct { char const *dp, *ts, *state; } const t[] = {
    { ".", "", "decimal=. thousands=128 ignored=0" },
    { ",", ".", "decimal=, thousands=46 ignored=0" },
    { "", "", "decimal=. thousands=128 ignored=0" },       /* none: '.' */
    { "\xd9\xab", "", "decimal=. thousands=128 ignored=0" }, /* multibyte */
    { ".", "\xe2\x80\xaf", "decimal=. thousands=128 ignored=1" },
    { ".", " ", "decimal=. thousands=32 ignored=0" },
    { ".", "\377", "decimal=. thousands=-1 ignored=0" },
  };
  for (size_t i = 0; i < countof (t); i++)
    {
      t_decimal = t[i].dp;
      t_thousands = t[i].ts;
      CHECK_INT (RUN0 (), 0);
      if (!strstr (run_state, t[i].state))
        UNIT_FAIL ("case %zu: state \"%s\", expected \"%s\"", i, run_state,
                   t[i].state);
    }
}

TEST (main_locale_numbers_change_sorting_and_debug)
{
  t_decimal = ",";
  t_thousands = ".";
  run_stdin = "1.000\n2,5\n2\n";
  CHECK_INT (RUN ("-n"), 0);
  CHECK_STR (run_out, "2\n2,5\n1.000\n");
  CHECK_INT (RUN ("--debug", "-k1,1n", "/dev/null"), 0);
  CHECK_STR (run_err, "sort: text ordering performed using simple byte comparison\n"
             "sort: numbers use ',' as a decimal point in this locale\n");
  CHECK_INT (RUN ("--debug", "-t,", "-k1n", "/dev/null"), 0);
  CHECK_STR (run_err, "sort: text ordering performed using simple byte comparison\n"
             "sort: key 1 is numeric and spans multiple fields\n"
             "sort: field separator ',' is treated as a decimal point in numbers\n");
  CHECK_INT (RUN ("--debug", "-t.", "-k1n", "/dev/null"), 0);
  CHECK_STR (run_err, "sort: text ordering performed using simple byte comparison\n"
             "sort: key 1 is numeric and spans multiple fields\n"
             "sort: field separator '.' is treated as a group separator in numbers\n");
  /* a multibyte group separator is not supported, and said so */
  t_decimal = ".";
  t_thousands = "\xe2\x80\xaf";
  CHECK_INT (RUN ("--debug", "-k1,1n", "/dev/null"), 0);
  CHECK_STR (run_err, "sort: text ordering performed using simple byte comparison\n"
             "sort: numbers use '.' as a decimal point in this locale\n"
             "sort: the multi-byte number group separator in this locale "
             "is not supported\n");
}

/* ---------- main / inittables: locale month names ---------- */

TEST (inittables_locale_month_names_drop_blanks)
{
  static char const *const names[12] = {
    " j a n", "Feb\t", "mär", "Apr", "Mai", "Jun", "Jul", "Aug", "Sep",
    "Okt", "Nov", "Dez" };
  t_abmon = names;
  setlocale (LC_ALL, "C");
  hard_LC_TIME = true;
  inittables ();
  static struct month const want[] = {
    {"APR", 4}, {"AUG", 8}, {"DEZ", 12}, {"FEB", 2}, {"JAN", 1},
    {"JUL", 7}, {"JUN", 6}, {"MAI", 5}, {"M\xc3\xa4R", 3}, {"NOV", 11},
    {"OKT", 10}, {"SEP", 9} };
  for (int i = 0; i < MONTHS_PER_YEAR; i++)
    {
      CHECK_STR (monthtab[i].name, want[i].name);
      CHECK_INT (monthtab[i].val, want[i].val);
    }
  CHECK_INT (getmonth ("okt", NULL), 10);
  CHECK_INT (getmonth ("oct", NULL), 0);
}

TEST (inittables_locale_month_names_are_nul_terminated)
{
  /* The names are built in fresh xmalloc'd buffers; with malloc filling
     new memory with garbage (M_PERTURB), only inittables's own
     terminating NUL ends a name whose blanks were dropped.  */
  static char const *const names[12] = {
    " j a n", "f e b", "m\ta r", "a p r", "m a y", "j u n", "j u l",
    "a u g", "s e p", "o c t", "n o v", "d e c" };
  CHECK (mallopt (M_PERTURB, 0x5a) == 1);
  t_abmon = names;
  setlocale (LC_ALL, "C");
  hard_LC_TIME = true;
  inittables ();
  mallopt (M_PERTURB, 0);
  static char const *const sorted[12] = {
    "APR", "AUG", "DEC", "FEB", "JAN", "JUL", "JUN", "MAR", "MAY", "NOV",
    "OCT", "SEP" };
  for (int i = 0; i < MONTHS_PER_YEAR; i++)
    CHECK_STR (monthtab[i].name, sorted[i]);
  CHECK_INT (getmonth ("mar", NULL), 3);
}

TEST (main_month_sort_uses_locale_names)
{
  static char const *const names[12] = {
    "Jan", "Feb", "Mrz", "Apr", "Mai", "Jun", "Jul", "Aug", "Sep", "Okt",
    "Nov", "Dez" };
  t_abmon = names;
  run_locale = "C.UTF-8";       /* hard LC_TIME: the names are read */
  run_stdin = "Dez\nOkt\nMrz\nMar\n";
  CHECK_INT (RUN ("-M"), 0);
  CHECK_STR (run_out, "Mar\nMrz\nOkt\nDez\n");
  run_locale = "C";             /* easy LC_TIME: the built-in names */
  CHECK_INT (RUN ("-M"), 0);
  CHECK_STR (run_out, "Dez\nMrz\nOkt\nMar\n");
}

/* ---------- main: closing stdin ---------- */

TEST (main_stdin_close_failure)
{
  t_fclose_stdin_errno = EIO;
  run_stdin = "b\na\n";
  CHECK_INT (RUN0 (), 2);
  CHECK_STR (run_out, "a\nb\n");
  CHECK_STR (run_err, "sort: close failed: -: Input/output error\n");
  /* stdin is closed only if it was read */
  write_file ("f", "z\n", 0644);
  CHECK_INT (RUN ("f"), 0);
  CHECK_STR (run_err, "");
  CHECK_INT (RUN ("f", "-"), 2);
  CHECK_STR (run_err, "sort: close failed: -: Input/output error\n");
  /* -m reads stdin through the same path */
  CHECK_INT (RUN ("-m"), 2);
  CHECK_STR (run_err, "sort: close failed: -: Input/output error\n");
  /* -c exits before main closes stdin */
  CHECK_INT (RUN ("-c"), 1);
  CHECK_STR (run_err, "sort: -:2: disorder: a\n");
}

/* ---------- main: --batch-size and -S with injected limits ---------- */

TEST (main_batch_size_rlimit)
{
  inject_rlimit (RLIMIT_NOFILE, 10);
  CHECK_INT (RUN ("--batch-size=8"), 2);
  CHECK_STR (run_err, "sort: --batch-size argument '8' too large\n"
             "sort: maximum --batch-size argument with current rlimit is 7\n");
  CHECK_INT (RUN ("--batch-size=7"), 0);
}

TEST (main_buffer_size_percent)
{
  t_total = 1e9;
  run_dump = true;
  CHECK_INT (RUN ("-S", "10%"), 0);
  CHECK_CONTAINS (run_state, "sort_size=100000000\n");
  t_total = 1e30;
  CHECK_INT (RUN ("--buffer-size=50%"), 2);
  CHECK_STR (run_err, "sort: --buffer-size argument '50%' too large\n");
}
