/* sort.c: the --debug helpers debug_width, mark_key, debug_key, debug_line
   and key_warnings, called directly and through main.  The main cases at
   the end are the warnings of upstream's tests/sort/sort-debug-warn.sh,
   with the output of GNU 9.11.  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_options_util.h"

SIGNATURE (debug_width, size_t, char const *, char const *);
SIGNATURE (mark_key, void, size_t, size_t);
SIGNATURE (key_numeric, bool, struct keyfield const *);
SIGNATURE (debug_key, void, struct line const *, struct keyfield const *);
SIGNATURE (debug_line, void, struct line const *);
SIGNATURE (key_warnings, void, struct keyfield const *, bool);

static size_t
dw (char const *s)
{
  return debug_width (s, s + strlen (s));
}

/* ---------- debug_width ---------- */

TEST (debug_width_c_locale)
{
  setlocale (LC_ALL, "C");
  CHECK_INT (dw (""), 0);
  CHECK_INT (dw ("abc"), 3);
  CHECK_INT (dw (" "), 1);
  /* a tab counts as one; other control characters as zero */
  CHECK_INT (dw ("\t"), 1);
  CHECK_INT (dw ("a\tb\t"), 4);
  CHECK_INT (dw ("\001\033\r"), 0);
  CHECK_INT (dw ("a\177b"), 2);
  /* in "C", bytes >= 0x80 are one column each */
  CHECK_INT (dw ("\xc3\xa9"), 2);
  /* only [TEXT, LIM) is measured */
  char const *s = "abcdef";
  CHECK_INT (debug_width (s + 1, s + 4), 3);
  CHECK_INT (debug_width (s, s), 0);
  /* embedded NUL bytes */
  char z[] = { 'a', 0, 'b' };
  CHECK_INT (debug_width (z, z + 3), 2);
}

TEST (debug_width_utf8_locale)
{
  if (!setlocale (LC_ALL, "C.UTF-8"))
    SKIP ("no C.UTF-8 locale");
  CHECK_INT (dw ("\xc3\xa9"), 1);            /* e acute: one column */
  CHECK_INT (dw ("\xe4\xb8\xad"), 2);        /* CJK: two columns */
  CHECK_INT (dw ("a\t\xe4\xb8\xad"), 4);
  CHECK_INT (dw ("\xff"), 1);                /* an invalid byte: one column */
  CHECK_INT (dw ("\xcc\x81"), 0);            /* a combining mark: none */
}

/* ---------- mark_key ---------- */

TEST (mark_key_output)
{
  int rc;
  RUN_FN (rc, mark_key (0, 1));
  CHECK_INT (rc, 0);
  CHECK_STR (run_out, "_\n");
  RUN_FN (rc, mark_key (3, 2));
  CHECK_STR (run_out, "   __\n");
  RUN_FN (rc, mark_key (0, 0));
  CHECK_STR (run_out, "^ no match for key\n");
  RUN_FN (rc, mark_key (2, 0));
  CHECK_STR (run_out, "  ^ no match for key\n");
  RUN_FN (rc, mark_key (1, 40));
  CHECK_STR (run_out, " ________________________________________\n");
  CHECK_STR (run_err, "");
}

/* ---------- debug_key ---------- */

/* debug_key's output for TEXT with KEY (NULL: whole line).  */
static char const *
dk (char const *text, struct keyfield const *key)
{
  struct line l = mkline (text);
  int rc;
  RUN_FN (rc, debug_key (&l, key));
  if (rc != 0)
    UNIT_FAIL ("debug_key exit %d", rc);
  /* debug_key restores the byte it NUL-terminates temporarily */
  if (strcmp (l.text, text) != 0)
    UNIT_FAIL ("line changed");
  return run_out;
}

static struct keyfield
kk (size_t sword, size_t schar, size_t eword, size_t echar, char const *opts)
{
  struct keyfield k = mkkey (sword, schar, eword, echar);
  set_ordering (opts, &k, bl_both);
  return k;
}

TEST (debug_key_whole_line)
{
  setlocale (LC_ALL, "C");
  inittables ();
  CHECK_STR (dk ("abc", NULL), "___\n");
  CHECK_STR (dk ("", NULL), "^ no match for key\n");
  CHECK_STR (dk ("a\tb", NULL), "___\n");
  CHECK_STR (dk ("  x ", NULL), "____\n");
}

TEST (debug_key_fields)
{
  setlocale (LC_ALL, "C");
  inittables ();
  tab = TAB_DEFAULT;
  struct keyfield k = kk (1, 0, 1, 0, "");
  CHECK_STR (dk ("ab cd ef", &k), "  ___\n");
  k = kk (SIZE_MAX, 0, 0, 0, "");                /* -k1,1 */
  CHECK_STR (dk ("ab cd ef", &k), "__\n");
  k = kk (1, 0, SIZE_MAX, 0, "");                /* -k2: to end of line */
  CHECK_STR (dk ("ab cd ef", &k), "  ______\n");
  k = kk (0, 1, 0, 2, "");                       /* -k1.2,1.2 */
  CHECK_STR (dk ("abc", &k), " _\n");
  k = kk (5, 0, 5, 0, "");                       /* no such field */
  CHECK_STR (dk ("ab cd", &k), "     ^ no match for key\n");
  /* end before start: an empty key at the start */
  k = kk (2, 0, 0, 0, "");
  CHECK_STR (dk ("ab cd ef", &k), "     ^ no match for key\n");
  /* tabs widen the offset by one each */
  k = kk (1, 0, 1, 0, "");
  CHECK_STR (dk ("a\tb", &k), " __\n");
  tab = ':';
  k = kk (1, 0, 1, 0, "");
  CHECK_STR (dk ("a:bc:d", &k), "  __\n");
  k = kk (1, 0, 1, 0, "");
  CHECK_STR (dk ("a::d", &k), "  ^ no match for key\n");
}

TEST (debug_key_skip_blanks_without_start_field)
{
  setlocale (LC_ALL, "C");
  inittables ();
  tab = TAB_DEFAULT;
  /* -b on a whole-line key: leading blanks are not underlined */
  struct keyfield k = kk (SIZE_MAX, 0, SIZE_MAX, 0, "b");
  CHECK_STR (dk ("  ab c", &k), "  ____\n");
  CHECK_STR (dk ("   ", &k), "   ^ no match for key\n");
  /* with a start field, begfield has already skipped them */
  k = kk (1, 0, 1, 0, "b");
  CHECK_STR (dk ("x   ab c", &k), "    __\n");
  /* without -b they are part of the key */
  k = kk (1, 0, 1, 0, "");
  CHECK_STR (dk ("x   ab c", &k), " _____\n");
}

TEST (debug_key_numeric)
{
  setlocale (LC_ALL, "C");
  inittables ();
  decimal_point = '.';
  thousands_sep = NON_CHAR;
  tab = TAB_DEFAULT;
  struct keyfield k = kk (SIZE_MAX, 0, SIZE_MAX, 0, "n");
  CHECK_STR (dk ("12abc", &k), "__\n");
  CHECK_STR (dk ("  -1.50x", &k), "  _____\n");
  CHECK_STR (dk ("-", &k), "^ no match for key\n");
  CHECK_STR (dk ("abc", &k), "^ no match for key\n");
  CHECK_STR (dk ("+1", &k), "^ no match for key\n");    /* no '+' for -n */
  CHECK_STR (dk (".5", &k), "__\n");
  CHECK_STR (dk ("1K", &k), "_\n");                    /* -n: no unit */
  /* the key limit bounds the number */
  k = kk (SIZE_MAX, 0, 0, 2, "n");
  CHECK_STR (dk ("1234", &k), "__\n");
  /* -h takes one unit letter */
  k = kk (SIZE_MAX, 0, SIZE_MAX, 0, "h");
  CHECK_STR (dk ("12Kb", &k), "___\n");
  CHECK_STR (dk ("12k", &k), "___\n");
  CHECK_STR (dk ("12x", &k), "__\n");
  CHECK_STR (dk ("-3.5Q", &k), "_____\n");
  CHECK_STR (dk ("K", &k), "^ no match for key\n");
  /* a thousands separator in the number */
  thousands_sep = ',';
  k = kk (SIZE_MAX, 0, SIZE_MAX, 0, "n");
  CHECK_STR (dk ("1,234,", &k), "_____\n");
  /* -g uses strtold */
  k = kk (SIZE_MAX, 0, SIZE_MAX, 0, "g");
  CHECK_STR (dk (" 1e3x", &k), " ___\n");
  CHECK_STR (dk ("+inf", &k), "____\n");
  CHECK_STR (dk ("0x1p3 ", &k), "_____\n");
  CHECK_STR (dk ("nan", &k), "___\n");
  CHECK_STR (dk ("x", &k), "^ no match for key\n");
}

TEST (debug_key_zero_and_blank_after_char_offset)
{
  setlocale (LC_ALL, "C");
  inittables ();
  decimal_point = '.';
  thousands_sep = NON_CHAR;
  tab = TAB_DEFAULT;
  /* numbers whose largest digit is '0' still match */
  struct keyfield k = kk (SIZE_MAX, 0, SIZE_MAX, 0, "n");
  CHECK_STR (dk ("0x", &k), "_\n");
  CHECK_STR (dk ("-00.0 ", &k), "_____\n");
  k = kk (SIZE_MAX, 0, SIZE_MAX, 0, "h");
  CHECK_STR (dk ("0K", &k), "__\n");
  /* -k2.2b: begfield skips the blanks, then the character offset may
     land on a blank, which a non-numeric key keeps */
  k = kk (1, 1, SIZE_MAX, 0, "b");
  CHECK_STR (dk ("x  a b", &k), "    __\n");
}

TEST (debug_key_month)
{
  setlocale (LC_ALL, "C");
  inittables ();
  tab = TAB_DEFAULT;
  struct keyfield k = kk (SIZE_MAX, 0, SIZE_MAX, 0, "M");
  CHECK_STR (dk ("jan", &k), "___\n");
  CHECK_STR (dk ("  February", &k), "  ___\n");
  CHECK_STR (dk ("xyz", &k), "^ no match for key\n");
  CHECK_STR (dk ("ja", &k), "^ no match for key\n");
  /* bounded by the key end */
  k = kk (SIZE_MAX, 0, 0, 2, "M");
  CHECK_STR (dk ("jan", &k), "^ no match for key\n");
  /* the second field */
  k = kk (1, 0, 1, 0, "M");
  CHECK_STR (dk ("x  dec y", &k), "   ___\n");
}

TEST (debug_key_other_orderings_use_the_full_key)
{
  setlocale (LC_ALL, "C");
  inittables ();
  tab = TAB_DEFAULT;
  static char const *const opts[] = { "", "d", "f", "i", "R", "V", "r" };
  for (size_t i = 0; i < countof (opts); i++)
    {
      struct keyfield k = kk (1, 0, 1, 0, opts[i]);
      CHECK_STR (dk ("a  12x b", &k), " _____\n");
    }
}

/* ---------- debug_line ---------- */

static char const *
dl (char const *text)
{
  struct line l = mkline (text);
  int rc;
  RUN_FN (rc, debug_line (&l));
  if (rc != 0)
    UNIT_FAIL ("debug_line exit %d", rc);
  return run_out;
}

TEST (debug_line_no_keys)
{
  setlocale (LC_ALL, "C");
  inittables ();
  CHECK_STR (dl ("abc"), "___\n");
  stable = true;
  CHECK_STR (dl ("abc"), "___\n");
}

TEST (debug_line_keys_then_last_resort)
{
  setlocale (LC_ALL, "C");
  inittables ();
  tab = TAB_DEFAULT;
  struct keyfield a = kk (SIZE_MAX, 0, 0, 0, ""), b = kk (1, 0, 1, 0, "");
  insertkey (&a);
  insertkey (&b);
  /* each key, then the whole line for the last-resort comparison */
  CHECK_STR (dl ("x yy"), "_\n ___\n____\n");
  /* -s or -u: no last-resort comparison */
  stable = true;
  CHECK_STR (dl ("x yy"), "_\n ___\n");
  stable = false;
  unique = true;
  CHECK_STR (dl ("x yy"), "_\n ___\n");
}

/* ---------- key_warnings ---------- */

static struct keyfield gk;

/* key_warnings (&gk, ONLY) with stderr captured.  */
static char const *
kw (bool only)
{
  int rc;
  RUN_FN (rc, key_warnings (&gk, only));
  if (rc != 0)
    UNIT_FAIL ("key_warnings exit %d", rc);
  if (*run_out)
    UNIT_FAIL ("key_warnings wrote to stdout");
  return run_err;
}

static void
setup (void)
{
  setlocale (LC_ALL, "C");
  inittables ();
  tab = TAB_DEFAULT;
  decimal_point = '.';
  thousands_sep = NON_CHAR;
  thousands_sep_ignored = false;
  keylist = NULL;
  stable = unique = false;
  gk = kk (SIZE_MAX, 0, SIZE_MAX, 0, "");
}

static void
key (size_t sword, size_t schar, size_t eword, size_t echar, char const *opts,
     bool trad)
{
  struct keyfield k = kk (sword, schar, eword, echar, "");
  /* -k: 'b' before the comma is start-only, after it end-only; here
     "<" and ">" select one, any other letters go through set_ordering */
  for (char const *o = opts; *o; o++)
    if (*o == '<')
      k.skipsblanks = true;
    else if (*o == '>')
      k.skipeblanks = true;
    else
      {
        char s[2] = { *o, 0 };
        set_ordering (s, &k, bl_both);
      }
  k.traditional_used = trad;
  insertkey (&k);
}

TEST (key_warnings_nothing_to_say)
{
  setup ();
  CHECK_STR (kw (false), "");
  CHECK_STR (kw (true), "");
  key (SIZE_MAX, 0, 0, 0, "<", false);        /* -k1b,1 */
  CHECK_STR (kw (false), "");
  /* -t: leading blanks never warn */
  key (1, 0, 1, 0, "", false);
  tab = ':';
  CHECK_STR (kw (false), "");
}

TEST (key_warnings_zero_width)
{
  setup ();
  key (1, 0, 0, 0, "<", false);               /* -k2b,1 */
  CHECK_STR (kw (false), "sort: key 1 has zero width and will be ignored\n");
  key (3, 0, 2, 0, "<", false);
  CHECK_STR (kw (false), "sort: key 1 has zero width and will be ignored\n"
             "sort: key 2 has zero width and will be ignored\n");
  /* a key starting at the line start is never zero width */
  setup ();
  keylist = NULL;
  key (SIZE_MAX, 0, 0, 0, "<", false);
  CHECK_STR (kw (false), "");
  /* zero width suppresses the leading-blank warning, even for gkey_only */
  keylist = NULL;
  key (1, 0, 0, 0, "", false);
  CHECK_STR (kw (false), "sort: key 1 has zero width and will be ignored\n");
  CHECK_STR (kw (true), "sort: key 1 has zero width and will be ignored\n");
}

TEST (key_warnings_leading_blanks)
{
  static char const msg[] = "sort: leading blanks are significant in key 1; "
                            "consider also specifying 'b'\n";
  setup ();
  key (1, 0, 1, 0, "", false);                 /* -k2,2 */
  CHECK_STR (kw (false), msg);
  CHECK_STR (kw (true), "");                   /* not for the global key */
  keylist = NULL;
  key (1, 0, 1, 0, "n", false);                /* numeric skips blanks */
  CHECK_STR (kw (false), "sort: numbers use '.' as a decimal point in this locale\n");
  keylist = NULL;
  key (1, 0, 1, 0, "M", false);                /* so does a month */
  CHECK_STR (kw (false), "");
  keylist = NULL;
  key (1, 2, SIZE_MAX, 0, "M", false);         /* -k2.3M: a char offset */
  CHECK_STR (kw (false), msg);
  keylist = NULL;
  key (1, 2, SIZE_MAX, 0, "<M", false);        /* -k2.3bM */
  CHECK_STR (kw (false), "");
  keylist = NULL;
  key (1, 0, 2, 3, "<M", false);               /* -k2bM,3.3: end char offset */
  CHECK_STR (kw (false), msg);
  keylist = NULL;
  key (1, 0, 2, 3, "<>M", false);
  CHECK_STR (kw (false), "");
  keylist = NULL;
  key (0, 1, 0, 3, "", false);                 /* -k1.2,1.3: within field 1 */
  CHECK_STR (kw (false), "");
  keylist = NULL;
  key (SIZE_MAX, 0, 0, 3, "", false);          /* -k1,1.3 */
  CHECK_STR (kw (false), "");
  keylist = NULL;
  key (SIZE_MAX, 0, 1, 3, "", false);          /* -k1,2.3 */
  CHECK_STR (kw (false), msg);
  /* key numbers count from 1 in list order */
  keylist = NULL;
  key (SIZE_MAX, 0, 0, 0, "<", false);
  key (1, 0, 1, 0, "", false);
  CHECK_STR (kw (false), "sort: leading blanks are significant in key 2; "
             "consider also specifying 'b'\n");
}

TEST (key_warnings_numeric_spans_fields)
{
  setup ();
  key (SIZE_MAX, 0, SIZE_MAX, 0, "<>n", false);   /* -k1bn: to the line end */
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: numbers use '.' as a decimal point in this locale\n");
  /* the global key is not reported */
  CHECK_STR (kw (true), "sort: numbers use '.' as a decimal point in this locale\n");
  keylist = NULL;
  key (0, 0, 1, 0, "<>g", false);                 /* -k1,2g */
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: numbers use '.' as a decimal point in this locale\n");
  keylist = NULL;
  key (SIZE_MAX, 0, 0, 0, "<>h", false);          /* -k1,1h: one field */
  CHECK_STR (kw (false), "sort: numbers use '.' as a decimal point in this locale\n");
  keylist = NULL;
  key (2, 0, 2, 0, "<>n", false);
  CHECK_STR (kw (false), "sort: numbers use '.' as a decimal point in this locale\n");
  keylist = NULL;
  key (2, 0, 1, 0, "<>n", false);                 /* zero width, not spanning */
  CHECK_STR (kw (false), "sort: key 1 has zero width and will be ignored\n"
             "sort: numbers use '.' as a decimal point in this locale\n");
}

TEST (key_warnings_separator_meets_number_syntax)
{
  setup ();
  key (SIZE_MAX, 0, SIZE_MAX, 0, "n", false);     /* -t. -k1n */
  tab = '.';
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: field separator '.' is treated as a decimal point in numbers\n");
  tab = '-';
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: field separator '-' is treated as a minus sign in numbers\n"
             "sort: numbers use '.' as a decimal point in this locale\n");
  tab = '+';                                      /* -n has no plus sign */
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: numbers use '.' as a decimal point in this locale\n");
  tab = ',';
  thousands_sep = ',';
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: field separator ',' is treated as a group separator in numbers\n");
  /* blank-separated fields and a blank group separator */
  tab = TAB_DEFAULT;
  thousands_sep = ' ';
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: field separator ' ' is treated as a group separator in numbers\n");
  thousands_sep = 'x';
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: numbers use '.' as a decimal point in this locale\n");
  /* -g: no group separator, but '+' */
  setup ();
  key (SIZE_MAX, 0, SIZE_MAX, 0, "g", false);
  tab = '+';
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: field separator '+' is treated as a plus sign in numbers\n"
             "sort: numbers use '.' as a decimal point in this locale\n");
  tab = ',';
  thousands_sep = ',';
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: numbers use '.' as a decimal point in this locale\n");
  tab = '.';
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: field separator '.' is treated as a decimal point in numbers\n");
  /* both a group and a decimal warning (a locale where they are equal) */
  setup ();
  key (SIZE_MAX, 0, SIZE_MAX, 0, "n", false);
  tab = ',';
  thousands_sep = ',';
  decimal_point = ',';
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: field separator ',' is treated as a group separator in numbers\n"
             "sort: field separator ',' is treated as a decimal point in numbers\n");
}

TEST (key_warnings_blank_decimal_point_with_group_separator)
{
  setup ();
  key (SIZE_MAX, 0, SIZE_MAX, 0, "g", false);
  decimal_point = ' ';
  thousands_sep = '\'';
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: field separator ' ' is treated as a decimal point in numbers\n");
}

TEST_XFAIL (key_warnings_blank_decimal_point_without_group_separator,
            "with blank-separated fields and a blank decimal point, the "
            "'treated as a decimal point' warning also requires a thousands "
            "separator (thousands_sep != NON_CHAR at sort.c:2712, copied from the group-separator test at sort.c:2699), which has no "
            "bearing on the decimal point; the locale then gets 'numbers use "
            "' ' as a decimal point' instead")
{
  setup ();
  key (SIZE_MAX, 0, SIZE_MAX, 0, "g", false);
  decimal_point = ' ';
  CHECK_STR (kw (false), "sort: key 1 is numeric and spans multiple fields\n"
             "sort: field separator ' ' is treated as a decimal point in numbers\n");
}

TEST (key_warnings_decimal_point_and_group_separator_notes)
{
  setup ();
  key (SIZE_MAX, 0, 0, 0, "n", false);
  decimal_point = ',';
  CHECK_STR (kw (false), "sort: numbers use ',' as a decimal point in this locale\n");
  /* an unsupported multibyte group separator, for -n and -h only */
  thousands_sep_ignored = true;
  CHECK_STR (kw (false), "sort: numbers use ',' as a decimal point in this locale\n"
             "sort: the multi-byte number group separator in this locale "
             "is not supported\n");
  keylist = NULL;
  key (SIZE_MAX, 0, 0, 0, "g", false);
  CHECK_STR (kw (false), "sort: numbers use ',' as a decimal point in this locale\n");
  keylist = NULL;
  key (SIZE_MAX, 0, 0, 0, "h", false);
  CHECK_STR (kw (false), "sort: numbers use ',' as a decimal point in this locale\n"
             "sort: the multi-byte number group separator in this locale "
             "is not supported\n");
  keylist = NULL;
  key (SIZE_MAX, 0, 0, 0, "M", false);
  CHECK_STR (kw (false), "");
}

TEST (key_warnings_obsolescent_keys)
{
  setup ();
  key (1, 0, SIZE_MAX, 0, "", true);              /* +1 */
  CHECK_STR (kw (true), "sort: obsolescent key '+1' used; consider '-k 2' instead\n");
  keylist = NULL;
  key (SIZE_MAX, 0, SIZE_MAX, 0, "", true);       /* +0 */
  CHECK_STR (kw (true), "sort: obsolescent key '+0' used; consider '-k 1' instead\n");
  keylist = NULL;
  key (1, 0, 1, 0, "", true);                     /* +1 -2 */
  CHECK_STR (kw (true), "sort: obsolescent key '+1 -2' used; consider '-k 2,2' instead\n");
  keylist = NULL;
  key (1, 2, 2, 3, "", true);                     /* +1.2 -2.3: offsets dropped */
  CHECK_STR (kw (true), "sort: obsolescent key '+1 -3' used; consider '-k 2,3' instead\n");
  keylist = NULL;
  key (1, 0, 2, SIZE_MAX, "", true);              /* +1 -2.<huge> */
  CHECK_STR (kw (true), "sort: obsolescent key '+1 -3' used; consider '-k 2,4' instead\n");
  keylist = NULL;
  key (SIZE_MAX - 1, 0, SIZE_MAX - 1, 0, "", true);
  CHECK_STR (kw (true), "sort: obsolescent key '+18446744073709551614 "
             "-18446744073709551615' used; consider '-k 18446744073709551615,"
             "18446744073709551615' instead\n");
  /* reported before the other warnings of the same key */
  keylist = NULL;
  key (2, 0, 0, 0, "", true);                     /* +2 -1 */
  CHECK_STR (kw (false), "sort: obsolescent key '+2 -1' used; consider '-k 3,1' instead\n"
             "sort: key 1 has zero width and will be ignored\n");
}

TEST (key_warnings_ignored_global_options)
{
  setup ();
  set_ordering ("n", &gk, bl_both);
  key (SIZE_MAX, 0, 0, 0, "<", false);
  CHECK_STR (kw (false), "sort: option '-n' is ignored\n");
  setup ();
  keylist = NULL;
  set_ordering ("bghMRV", &gk, bl_both);
  key (SIZE_MAX, 0, 0, 0, "n", false);
  CHECK_STR (kw (false), "sort: numbers use '.' as a decimal point in this locale\n"
             "sort: options '-bghMRV' are ignored\n");
  /* an option the key also has is not ignored; -b needs both halves */
  setup ();
  keylist = NULL;
  set_ordering ("bdf", &gk, bl_both);
  key (SIZE_MAX, 0, 0, 0, "<d", false);
  CHECK_STR (kw (false), "sort: options '-bf' are ignored\n");
  setup ();
  keylist = NULL;
  set_ordering ("b", &gk, bl_both);
  key (SIZE_MAX, 0, 0, 0, "<", false);
  key (SIZE_MAX, 0, 0, 0, ">", false);
  CHECK_STR (kw (false), "sort: leading blanks are significant in key 2; "
             "consider also specifying 'b'\n");
  /* -f in a key uses the same table: not ignored */
  setup ();
  set_ordering ("fn", &gk, bl_both);
  key (SIZE_MAX, 0, 0, 0, "<f", false);
  CHECK_STR (kw (false), "sort: option '-n' is ignored\n");
  /* -i is ignored when the keys use -d, and the other way round */
  setup ();
  keylist = NULL;
  set_ordering ("i", &gk, bl_both);
  key (SIZE_MAX, 0, 0, 0, "<d", false);
  CHECK_STR (kw (false), "sort: option '-i' is ignored\n");
  /* the global key in the list (gkey_only): nothing is ignored */
  setup ();
  keylist = NULL;
  set_ordering ("bnr", &gk, bl_both);
  insertkey (&gk);
  CHECK_STR (kw (true), "sort: numbers use '.' as a decimal point in this locale\n");
}

TEST (key_warnings_h_R_V_in_the_key_are_not_ignored)
{
  /* a global ordering option that the key also has is not "ignored" */
  static struct { char const *opt, *err; } const t[] = {
    { "h", "sort: numbers use '.' as a decimal point in this locale\n" },
    { "R", "" }, { "V", "" }, { "M", "" },
    { "g", "sort: numbers use '.' as a decimal point in this locale\n" },
  };
  for (size_t i = 0; i < countof (t); i++)
    {
      setup ();
      set_ordering (t[i].opt, &gk, bl_both);
      char kopts[4] = { '<', t[i].opt[0], 0 };
      key (SIZE_MAX, 0, 0, 0, kopts, false);
      CHECK_STR (kw (false), t[i].err);
      /* and is reported when the key does not have it */
      keylist = NULL;
      key (SIZE_MAX, 0, 0, 0, "<", false);
      char want[64];
      snprintf (want, sizeof want, "sort: option '-%s' is ignored\n", t[i].opt);
      CHECK_STR (kw (false), want);
    }
}

TEST (key_warnings_reverse)
{
  /* -r with keys applies only to the last-resort comparison ... */
  setup ();
  set_ordering ("r", &gk, bl_both);
  key (SIZE_MAX, 0, 0, 0, "<n", false);
  CHECK_STR (kw (false), "sort: numbers use '.' as a decimal point in this locale\n"
             "sort: option '-r' only applies to last-resort comparison\n");
  /* ... with other ignored options, it is reported separately */
  setup ();
  keylist = NULL;
  set_ordering ("rbghMRV", &gk, bl_both);
  key (SIZE_MAX, 0, 0, 0, "n", false);
  CHECK_STR (kw (false), "sort: numbers use '.' as a decimal point in this locale\n"
             "sort: options '-bghMRV' are ignored\n"
             "sort: option '-r' only applies to last-resort comparison\n");
  /* ... with -s or -u there is none, so -r is simply ignored */
  stable = true;
  CHECK_STR (kw (false), "sort: numbers use '.' as a decimal point in this locale\n"
             "sort: options '-bghMRrV' are ignored\n");
  setup ();
  keylist = NULL;
  stable = false;
  unique = true;
  set_ordering ("r", &gk, bl_both);
  key (SIZE_MAX, 0, 0, 0, "<", false);
  CHECK_STR (kw (false), "sort: option '-r' is ignored\n");
  /* a key with its own -r: nothing to say */
  unique = false;
  keylist = NULL;
  key (SIZE_MAX, 0, 0, 0, "<r", false);
  CHECK_STR (kw (false), "");
  /* -r with no keys at all is fine */
  keylist = NULL;
  CHECK_STR (kw (false), "");
  stable = true;
  CHECK_STR (kw (false), "");
}

TEST (key_warnings_does_not_change_gkey_or_keys)
{
  setup ();
  set_ordering ("rbn", &gk, bl_both);
  key (1, 0, 1, 0, "", true);
  struct keyfield g0 = gk, k0 = *keylist;
  kw (false);
  capture (stderr, "err");
  key_warnings (&gk, false);   /* in this process too */
  CHECK (memcmp (&g0, &gk, sizeof gk) == 0);
  CHECK (memcmp (&k0, keylist, sizeof k0) == 0);
}

/* ---------- through main ---------- */

static char const lead[] = "sort: text ordering performed using simple byte comparison\n";

TEST (main_debug_warnings_like_upstream)
{
  static struct { char const *args[8]; char const *err; } const t[] = {
    { { "-s", "-k2,1" }, "sort: key 1 has zero width and will be ignored\n" },
    { { "-s", "-k2,1n" }, "sort: key 1 has zero width and will be ignored\n"
      "sort: numbers use '.' as a decimal point in this locale\n" },
    { { "-s", "-k1,2n" }, "sort: key 1 is numeric and spans multiple fields\n"
      "sort: numbers use '.' as a decimal point in this locale\n" },
    { { "-s", "-rRVMhgb", "-k1,1n" },
      "sort: numbers use '.' as a decimal point in this locale\n"
      "sort: options '-bghMRrV' are ignored\n" },
    { { "-rRVMhgb", "-k1,1n" },
      "sort: numbers use '.' as a decimal point in this locale\n"
      "sort: options '-bghMRV' are ignored\n"
      "sort: option '-r' only applies to last-resort comparison\n" },
    { { "-r", "-k1,1n" }, "sort: numbers use '.' as a decimal point in this locale\n"
      "sort: option '-r' only applies to last-resort comparison\n" },
    { { "-gbr", "-k1,1n", "-k1,1r" },
      "sort: leading blanks are significant in key 2; consider also specifying 'b'\n"
      "sort: numbers use '.' as a decimal point in this locale\n"
      "sort: options '-bg' are ignored\n" },
    { { "-b", "-k1b,1bn" }, "sort: numbers use '.' as a decimal point in this locale\n" },
    { { "-b", "-k1,1bn" }, "sort: numbers use '.' as a decimal point in this locale\n"
      "sort: option '-b' is ignored\n" },
    { { "-b", "-k1,1bn", "-k2b,2" },
      "sort: numbers use '.' as a decimal point in this locale\n" },
    { { "-r", "-k1,1r" },
      "sort: leading blanks are significant in key 1; consider also specifying 'b'\n" },
    { { "-i", "-k1,1i" },
      "sort: leading blanks are significant in key 1; consider also specifying 'b'\n" },
    { { "-d", "-k1,1b" },
      "sort: leading blanks are significant in key 1; consider also specifying 'b'\n"
      "sort: option '-d' is ignored\n" },
    { { "-i", "-k1,1d" },
      "sort: leading blanks are significant in key 1; consider also specifying 'b'\n"
      "sort: option '-i' is ignored\n" },
    { { "-r" }, "" },
    { { "-rM" }, "" },
    { { "-rM", "-k1,1" }, "" },
    { { "-rb", "-k2n", "+2.2", "-1b" },
      "sort: key 1 is numeric and spans multiple fields\n"
      "sort: obsolescent key '+2 -1' used; consider '-k 3,1' instead\n"
      "sort: key 2 has zero width and will be ignored\n"
      "sort: numbers use '.' as a decimal point in this locale\n"
      "sort: option '-b' is ignored\n"
      "sort: option '-r' only applies to last-resort comparison\n" },
    { { "-nk1", "-t." }, "sort: key 1 is numeric and spans multiple fields\n"
      "sort: field separator '.' is treated as a decimal point in numbers\n" },
    { { "-nk1", "-t-" }, "sort: key 1 is numeric and spans multiple fields\n"
      "sort: field separator '-' is treated as a minus sign in numbers\n"
      "sort: numbers use '.' as a decimal point in this locale\n" },
    { { "-gk1", "-t+" }, "sort: key 1 is numeric and spans multiple fields\n"
      "sort: field separator '+' is treated as a plus sign in numbers\n"
      "sort: numbers use '.' as a decimal point in this locale\n" },
  };
  for (size_t i = 0; i < countof (t); i++)
    {
      char const *a[11] = { "--debug" };
      int n = 1;
      for (int j = 0; t[i].args[j]; j++)
        a[n++] = t[i].args[j];
      a[n++] = "/dev/null";
      a[n] = NULL;
      int rc = run_sort_v (a);
      char want[1024];
      snprintf (want, sizeof want, "%s%s", lead, t[i].err);
      if (rc != 0 || strcmp (run_err, want) != 0)
        UNIT_FAIL ("case %zu (%s ...): exit %d, stderr \"%s\"", i, t[i].args[0],
                   rc, run_err);
      CHECK_STR (run_out, "");
    }
}

TEST (main_debug_annotates_output)
{
  run_stdin = "b 2\na 10\n";
  CHECK_INT (RUN ("--debug", "-k2n"), 0);
  CHECK_STR (run_err, "sort: text ordering performed using simple byte comparison\n"
             "sort: key 1 is numeric and spans multiple fields\n"
             "sort: numbers use '.' as a decimal point in this locale\n");
  CHECK_STR (run_out, "b 2\n  _\n___\na 10\n  __\n____\n");
  CHECK_INT (RUN ("--debug", "-s", "-k1,1"), 0);
  CHECK_STR (run_out, "a 10\n_\nb 2\n_\n");
  CHECK_INT (RUN ("--debug"), 0);
  CHECK_STR (run_out, "a 10\n____\nb 2\n___\n");
  /* -z: lines end in NUL, annotations still in newline-terminated text */
  run_stdin = "b";
  CHECK_INT (RUN ("--debug", "-z"), 0);
  CHECK_STR (run_out, "b\n_\n");
}

TEST (main_debug_utf8_widths)
{
  run_locale = "C.UTF-8";
  run_stdin = "\xc3\xa9t\xc3\xa9 x\n";
  CHECK_INT (RUN ("--debug", "-k2,2"), 0);
  CHECK_STR (run_out, "\xc3\xa9t\xc3\xa9 x\n   __\n_____\n");
}
