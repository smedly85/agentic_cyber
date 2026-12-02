/* grep.c context_length_arg () and get_nondigit_option (): the -A/-B/-C
   arguments and the -NUM options, with their overflow, leading-zero and
   too-many-digits handling.  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_options_util.h"

SIGNATURE (context_length_arg, void, const char *, intmax_t *);
SIGNATURE (get_nondigit_option, int, int, char *const *, intmax_t *);

/* ---- context_length_arg ---- */

static void
check_len (char const *arg, intmax_t expected)
{
  intmax_t v = -12345;
  context_length_arg (arg, &v);
  if (v != expected)
    UNIT_FAIL ("context_length_arg (\"%s\") = %jd, expected %jd", arg, v, expected);
}

TEST (context_length_valid)
{
  check_len ("0", 0);
  check_len ("7", 7);
  check_len ("007", 7);
  check_len ("+7", 7);
  check_len (" 7", 7);
  check_len ("\t\n7", 7);
  check_len ("-0", 0);
  check_len ("9223372036854775807", INTMAX_MAX);
}

TEST (context_length_overflow_is_ceiled)
{
  check_len ("9223372036854775808", INTMAX_MAX);
  check_len ("99999999999999999999999999999999", INTMAX_MAX);
}

static void
check_bad_len (char const *arg)
{
  capture (stderr, "err");
  intmax_t v = 99;
  CHECK_EXITS (2, context_length_arg (arg, &v));
  CHECK_INT (v, 99);
  char expect[256];
  snprintf (expect, sizeof expect, "grep: %s: invalid context length argument\n", arg);
  CHECK_STR (read_file ("err"), expect);
}

TEST (context_length_negative) { check_bad_len ("-1"); }
TEST (context_length_negative_overflow) { check_bad_len ("-99999999999999999999999"); }
TEST (context_length_empty) { check_bad_len (""); }
TEST (context_length_not_a_number) { check_bad_len ("x"); }
TEST (context_length_trailing_garbage) { check_bad_len ("7x"); }
TEST (context_length_trailing_space) { check_bad_len ("7 "); }
TEST (context_length_suffix_k) { check_bad_len ("1k"); }
TEST (context_length_hex_is_not_accepted) { check_bad_len ("0x10"); }
TEST (context_length_exponent) { check_bad_len ("1e3"); }
TEST (context_length_sign_only) { check_bad_len ("+"); }

/* ---- get_nondigit_option ---- */

/* Run get_nondigit_option over ARGS (argv[0] "grep" prepended) in a child,
   as main does; the returned options must spell OPTS (letters; '#' for a
   long-only option, '?' for an error), and the context must end as CTX
   (-1 when no -NUM was seen).  Operands left: REST.  */
static void
scan (char const *const *args, char const *opts, intmax_t ctx, int rest)
{
  fflush (nullptr);
  pid_t pid = fork ();
  if (pid == 0)
    {
      capture (stderr, "scan-err");
      int argc = 1;
      char *argv[32] = { (char *) "grep" };
      for (; args[argc - 1]; argc++)
        argv[argc] = strdup (args[argc - 1]);
      argv[argc] = nullptr;
      intmax_t context = -1;
      char got[64] = "";
      int n = 0;
      for (int opt; (opt = get_nondigit_option (argc, argv, &context)) != -1; )
        got[n++] = opt < 128 ? opt : '#';
      got[n] = '\0';
      if (strcmp (got, opts) != 0 || context != ctx || argc - optind != rest)
        {
          FILE *e = fopen ("scan-fail", "w");
          fprintf (e, "options \"%s\" (expected \"%s\"), context %jd (expected %jd), "
                   "%d operands (expected %d)", got, opts, context, ctx,
                   argc - optind, rest);
          fclose (e);
          UNIT_EXIT (1);
        }
      UNIT_EXIT (0);
    }
  int w;
  waitpid (pid, &w, 0);
  if (!WIFEXITED (w) || WEXITSTATUS (w) != 0)
    UNIT_FAIL ("scan: %s", exists ("scan-fail") ? read_file ("scan-fail") : "crashed");
}
#define ARGV(...) ((char const *const[]) { __VA_ARGS__, nullptr })

TEST (nondigit_plain_options_pass_through)
{
  scan (ARGV ("-c", "-v", "x", "f"), "cv", -1, 2);
  scan (ARGV ("-cv", "x"), "cv", -1, 1);
  scan (ARGV ("--count", "--color=always", "x"), "c#", -1, 1);
  scan (ARGV ("-A", "5", "-B5", "--context=4", "x"), "ABC", -1, 1);
  scan (ARGV ("x"), "", -1, 1);
  scan (ARGV ("-Y", "x"), "?", -1, 1);
}

TEST (nondigit_single_number)
{
  scan (ARGV ("-5", "x"), "", 5, 1);
  scan (ARGV ("-12", "x"), "", 12, 1);
  scan (ARGV ("-0"), "", 0, 0);
  scan (ARGV ("-9223372036854775807"), "", INTMAX_MAX, 0);
}

TEST (nondigit_number_mixed_with_letters)
{
  scan (ARGV ("-c5", "x"), "c", 5, 1);
  scan (ARGV ("-5c", "x"), "c", 5, 1);
  scan (ARGV ("-2A", "1", "x"), "A", 2, 1);
  /* Digits separated by a letter start a new number.  */
  scan (ARGV ("-1v2", "x"), "v", 2, 1);
  scan (ARGV ("-12v34n5"), "vn", 5, 0);
}

TEST (nondigit_later_number_wins)
{
  scan (ARGV ("-1", "-2", "x"), "", 2, 1);
  scan (ARGV ("-3", "-c", "-1"), "c", 1, 0);
  scan (ARGV ("-30", "-e", "x", "-4"), "e", 4, 0);
  scan (ARGV ("-1", "-v2"), "v", 2, 0);
}

TEST (nondigit_leading_zeros_are_dropped)
{
  scan (ARGV ("-05"), "", 5, 0);
  scan (ARGV ("-000"), "", 0, 0);
  scan (ARGV ("-0000000000000000000000000000000000000000007"), "", 7, 0);
  /* Zeros inside the number are kept.  */
  scan (ARGV ("-1000"), "", 1000, 0);
  scan (ARGV ("-0100"), "", 100, 0);
}

TEST (nondigit_overflow_is_ceiled)
{
  scan (ARGV ("-9223372036854775808"), "", INTMAX_MAX, 0);
  /* 21 digits still fit in the buffer.  */
  scan (ARGV ("-999999999999999999999"), "", INTMAX_MAX, 0);
}

TEST (nondigit_stops_at_double_dash_and_operands)
{
  scan (ARGV ("-4", "--", "-5"), "", 4, 1);
  scan (ARGV ("x", "-4", "f"), "", 4, 2);
  setenv ("POSIXLY_CORRECT", "1", 1);
  scan (ARGV ("x", "-4", "f"), "", -1, 3);
}

/* More than 21 digits: the first 21 and "..." are reported.  */
TEST (nondigit_too_many_digits)
{
  capture (stderr, "err");
  char *argv[] = { (char *) "grep", (char *) "-9999999999999999999999", (char *) "x",
                   nullptr };
  intmax_t ctx = -1;
  CHECK_EXITS (2, get_nondigit_option (3, argv, &ctx));
  CHECK_STR (read_file ("err"),
             "grep: 999999999999999999999...: invalid context length argument\n");
}

TEST (nondigit_too_many_digits_after_zeros)
{
  /* Leading zeros do not count: 23 digits of which 2 are leading zeros.  */
  scan (ARGV ("-00999999999999999999999"), "", INTMAX_MAX, 0);
  capture (stderr, "err");
  char *argv[] = { (char *) "grep", (char *) "-1000000000000000000000", nullptr };
  intmax_t ctx = -1;
  CHECK_EXITS (2, get_nondigit_option (2, argv, &ctx));
  CHECK_STR (read_file ("err"),
             "grep: 100000000000000000000...: invalid context length argument\n");
}

/* ---- through main ---- */

TEST (main_digit_context)
{
  write_file ("f", "1\n2\nm\n4\n5\n", 0644);
  CHECK_RUN (RUN ("-1", "m", "f"), 0, "2\nm\n4\n", "");
  CHECK_RUN (RUN ("-2", "-1", "m", "f"), 0, "2\nm\n4\n", "");
  CHECK_RUN (RUN ("-01", "m", "f"), 0, "2\nm\n4\n", "");
  CHECK_RUN (RUN ("-c1", "m", "f"), 0, "1\n", "");
  CHECK_RUN (RUN ("-1", "-A", "0", "m", "f"), 0, "2\nm\n", "");
  CHECK_RUN (RUN ("-9999999999999999999999", "m", "f"), 2, "",
             "grep: 999999999999999999999...: invalid context length argument\n");
}
