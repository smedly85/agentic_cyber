/* grep.c matcher selection: setmatcher () (-E/-F/-G/-P/-X), the -F <-> -G
   conversions fgrep_to_grep_pattern () and try_fgrep_pattern (), their
   helpers setup_ok_fold (), fgrep_icase_charlen (), fgrep_icase_available ()
   and contains_encoding_error (), and the choice main () makes between them
   (checked through the EXECUTE pointer it leaves behind).  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_options_util.h"

SIGNATURE (setmatcher, int, const char *, int);
SIGNATURE (contains_encoding_error, bool, const char *, idx_t);
SIGNATURE (setup_ok_fold, void, void);
SIGNATURE (fgrep_icase_charlen, ptrdiff_t, const char *, idx_t, mbstate_t *);
SIGNATURE (fgrep_icase_available, bool, const char *, idx_t);
SIGNATURE (fgrep_to_grep_pattern, void, char **, idx_t *);
SIGNATURE (try_fgrep_pattern, int, int, char *, idx_t *);

#define UTF8 "C.UTF-8"

/* ---- setmatcher ---- */

TEST (setmatcher_names)
{
  CHECK_INT (setmatcher ("grep", -1), G_MATCHER_INDEX);
  CHECK_INT (setmatcher ("egrep", -1), E_MATCHER_INDEX);
  CHECK_INT (setmatcher ("fgrep", -1), F_MATCHER_INDEX);
  CHECK_INT (setmatcher ("awk", -1), 3);
  CHECK_INT (setmatcher ("gawk", -1), 4);
  CHECK_INT (setmatcher ("posixawk", -1), 5);
  CHECK_INT (setmatcher ("perl", -1), 6);
  CHECK (matchers[6].compile == Pcompile && matchers[6].execute == Pexecute);
  CHECK (matchers[F_MATCHER_INDEX].compile == Fcompile);
  CHECK (matchers[E_MATCHER_INDEX].syntax == RE_SYNTAX_EGREP);
  CHECK (matchers[G_MATCHER_INDEX].syntax == RE_SYNTAX_GREP);
  CHECK (matchers[3].syntax == RE_SYNTAX_AWK);
  CHECK (matchers[4].syntax == RE_SYNTAX_GNU_AWK);
  CHECK (matchers[5].syntax == RE_SYNTAX_POSIX_AWK);
  CHECK_INT (sizeof matchers / sizeof *matchers, 7);
}

TEST (setmatcher_same_matcher_again_is_fine)
{
  for (int i = 0; i < 7; i++)
    CHECK_INT (setmatcher (matchers[i].name, i), i);
}

static void
check_setmatcher_dies (char const *m, int prev, char const *msg)
{
  capture (stderr, "err");
  CHECK_EXITS (2, setmatcher (m, prev));
  CHECK_STR (read_file ("err"), msg);
}

TEST (setmatcher_conflict)
{
  check_setmatcher_dies ("egrep", G_MATCHER_INDEX, "grep: conflicting matchers specified\n");
}
TEST (setmatcher_conflict_perl)
{
  check_setmatcher_dies ("perl", F_MATCHER_INDEX, "grep: conflicting matchers specified\n");
}
TEST (setmatcher_unknown)
{
  check_setmatcher_dies ("pcre", -1, "grep: invalid matcher pcre\n");
}
TEST (setmatcher_unknown_is_checked_before_conflict)
{
  check_setmatcher_dies ("GREP", E_MATCHER_INDEX, "grep: invalid matcher GREP\n");
}
TEST (setmatcher_empty_name)
{
  check_setmatcher_dies ("", -1, "grep: invalid matcher \n");
}

/* ---- contains_encoding_error ---- */

TEST (encoding_error_c_locale_never)
{
  opt_locale ("C");
  CHECK (!contains_encoding_error ("abc", 3));
  CHECK (!contains_encoding_error ("\xff\x80\xc3", 3));
  CHECK (!contains_encoding_error ("", 0));
}

TEST (encoding_error_utf8)
{
  opt_locale (UTF8);
  CHECK (!contains_encoding_error ("abc", 3));
  CHECK (!contains_encoding_error ("\xc3\xa9t\xc3\xa9", 6));
  CHECK (!contains_encoding_error ("a\0b", 3));
  CHECK (contains_encoding_error ("a\xff", 2));
  CHECK (contains_encoding_error ("\x80", 1));
  CHECK (contains_encoding_error ("\xc3(", 2));
  /* A truncated sequence at the end counts too.  */
  CHECK (contains_encoding_error ("ab\xe2\x82", 4));
  /* The length bounds the scan.  */
  CHECK (!contains_encoding_error ("ab\xff", 2));
  CHECK (!contains_encoding_error ("\xff", 0));
}

/* ---- setup_ok_fold ---- */

TEST (ok_fold_c_locale_all_single_byte)
{
  opt_locale ("C");
  memset (ok_fold, 0, sizeof ok_fold);
  setup_ok_fold ();
  for (int i = 0; i < NCHAR; i++)
    if (localeinfo.sbctowc[i] != WEOF)
      CHECK_INT (ok_fold[i], 1);
    else
      CHECK_INT (ok_fold[i], 0);
  CHECK_INT (ok_fold['a'], 1);
  CHECK_INT (ok_fold['s'], 1);
}

TEST (ok_fold_utf8_multibyte_counterparts)
{
  opt_locale (UTF8);
  memset (ok_fold, 0x55, sizeof ok_fold);
  setup_ok_fold ();
  CHECK_INT (ok_fold['a'], 1);
  CHECK_INT (ok_fold['A'], 1);
  CHECK_INT (ok_fold['k'], 1);   /* U+212A KELVIN SIGN is not a counterpart */
  CHECK_INT (ok_fold['0'], 1);
  CHECK_INT (ok_fold['\n'], 1);
  /* U+017F LONG S and U+0131 DOTLESS I fold with s/S and i/I.  */
  CHECK_INT (ok_fold['s'], -1);
  CHECK_INT (ok_fold['S'], -1);
  CHECK_INT (ok_fold['i'], -1);
  CHECK_INT (ok_fold['I'], -1);
  /* Bytes that are not characters are left alone.  */
  CHECK_INT (ok_fold[0x80], 0x55);
  CHECK_INT (ok_fold[0xff], 0x55);
}

/* ---- fgrep_icase_charlen / fgrep_icase_available ---- */

static ptrdiff_t
charlen (char const *s, idx_t n)
{
  mbstate_t mbs; mbszero (&mbs);
  return fgrep_icase_charlen (s, n, &mbs);
}

TEST (icase_charlen_c_locale)
{
  opt_locale ("C");
  setup_ok_fold ();
  CHECK_INT (charlen ("a", 1), 1);
  CHECK_INT (charlen ("Sx", 2), 1);
  CHECK_INT (charlen ("\n", 1), 1);
  if (localeinfo.sbctowc[0xff] != WEOF)
    CHECK_INT (charlen ("\xff", 1), 1);
}

TEST (icase_charlen_utf8)
{
  opt_locale (UTF8);
  setup_ok_fold ();
  CHECK_INT (charlen ("a", 1), 1);
  CHECK_INT (charlen ("k", 1), 1);
  CHECK_INT (charlen ("s", 1), -1);
  /* A multibyte character without case counterparts: its length.  */
  CHECK_INT (charlen ("\xe2\x82\xac", 3), 3);          /* EURO SIGN */
  CHECK_INT (charlen ("\xe2\x82\xac" "abc", 6), 3);
  CHECK_INT (charlen ("\xf0\x9f\x98\x80", 4), 4);      /* an emoji */
  /* One with counterparts: no.  */
  CHECK_INT (charlen ("\xc3\xa9", 2), -1);             /* e acute */
  CHECK_INT (charlen ("\xc3\x89", 2), -1);             /* E acute */
  CHECK_INT (charlen ("\xc5\xbf", 2), -1);             /* LONG S */
  /* U+212A KELVIN SIGN lowercases to k, but k uppercases to K, so
     case_folded_counterparts finds nothing for it: -F can take it.  */
  CHECK_INT (charlen ("\xe2\x84\xaa", 3), 3);
  /* Encoding errors and truncated characters: no.  */
  CHECK_INT (charlen ("\xff", 1), -1);
  CHECK_INT (charlen ("\x80", 1), -1);
  CHECK_INT (charlen ("\xe2\x82", 2), -1);
  CHECK_INT (charlen ("\xc3(", 2), -1);
}

TEST (icase_available)
{
  opt_locale (UTF8);
  setup_ok_fold ();
  CHECK (fgrep_icase_available ("", 0));
  CHECK (fgrep_icase_available ("abc\nxyz", 7));
  CHECK (fgrep_icase_available ("\xe2\x82\xac" "1\n2", 6));
  CHECK (!fgrep_icase_available ("abs", 3));
  CHECK (!fgrep_icase_available ("ab\n\xc3\xa9", 5));
  CHECK (!fgrep_icase_available ("ab\xff", 3));
  /* The length bounds the scan.  */
  CHECK (fgrep_icase_available ("abs", 2));
  opt_locale ("C");
  setup_ok_fold ();
  CHECK (fgrep_icase_available ("abs\nISK", 7));
}

/* ---- fgrep_to_grep_pattern ---- */

static void
check_to_grep (char const *in, idx_t inlen, char const *out, idx_t outlen)
{
  char *keys = xmalloc (inlen + 1);
  memcpy (keys, in, inlen);
  keys[inlen] = '\n';
  idx_t len = inlen;
  fgrep_to_grep_pattern (&keys, &len);
  if (len != outlen || memcmp (keys, out, outlen) != 0)
    UNIT_FAIL ("fgrep_to_grep_pattern: got %td bytes \"%.*s\", expected \"%s\"",
               len, (int) len, keys, out);
  CHECK_INT (keys[len], '\n');
  free (keys);
}
#define TO_GREP(in, out) check_to_grep (in, sizeof in - 1, out, sizeof out - 1)

TEST (to_grep_escapes_bre_specials)
{
  opt_locale ("C");
  TO_GREP ("a.b*c[d\\e^f$g", "a\\.b\\*c\\[d\\\\e\\^f\\$g");
  /* Characters that are literal in a BRE are left alone.  */
  TO_GREP ("+?{}()|]-", "+?{}()|]-");
  TO_GREP ("a.\nb*", "a\\.\nb\\*");
  TO_GREP ("", "");
  TO_GREP ("\\", "\\\\");
  TO_GREP ("a\0.", "a\0\\.");
  TO_GREP ("\xff.", "\xff\\.");
}

TEST (to_grep_utf8_characters)
{
  opt_locale (UTF8);
  /* Multibyte characters are copied whole; an encoding error byte is
     copied (and checked for specials) alone, and the shift state reset.  */
  TO_GREP ("\xc3\xa9.", "\xc3\xa9\\.");
  TO_GREP ("\xff*\xc3\xa9", "\xff\\*\xc3\xa9");
  TO_GREP ("\xe2.", "\xe2\\.");
  /* A truncated character at the end is copied as is.  */
  TO_GREP ("a.\xe2\x82", "a\\.\xe2\x82");
  TO_GREP ("\xc3", "\xc3");
}

TEST (to_grep_grows_buffer_worst_case)
{
  opt_locale ("C");
  enum { N = 5000 };
  char *in = xmalloc (N), *out = xmalloc (2 * N);
  for (int i = 0; i < N; i++)
    in[i] = "$*.[\\^"[i % 6], out[2 * i] = '\\', out[2 * i + 1] = in[i];
  check_to_grep (in, N, out, 2 * N);
}

/* ---- try_fgrep_pattern ---- */

/* Run try_fgrep_pattern (MATCHER) on IN; expect RESULT and, when converted,
   OUT (the keys are rewritten in place only when they shrink).  */
static void
check_try (int matcher, char const *in, idx_t inlen, int result,
           char const *out, idx_t outlen)
{
  char *keys = xmalloc (inlen + 1);
  memcpy (keys, in, inlen);
  keys[inlen] = '\n';
  idx_t len = inlen;
  int r = try_fgrep_pattern (matcher, keys, &len);
  if (r != result)
    UNIT_FAIL ("try_fgrep_pattern (%d, \"%s\") = %d, expected %d", matcher, in, r, result);
  if (r != F_MATCHER_INDEX)
    {
      CHECK_INT (len, inlen);
      CHECK (memcmp (keys, in, inlen) == 0);
      CHECK_INT (keys[inlen], '\n');
    }
  else
    {
      if (len != outlen || memcmp (keys, out, outlen) != 0)
        UNIT_FAIL ("try_fgrep_pattern (\"%s\"): got \"%.*s\", expected \"%s\"", in,
                   (int) len, keys, out);
      CHECK_INT (keys[len], '\n');
    }
  free (keys);
}
#define TRY(m, in, res, out) check_try (m, in, sizeof in - 1, res, out, sizeof out - 1)
enum { G = G_MATCHER_INDEX, E = E_MATCHER_INDEX, F = F_MATCHER_INDEX };

TEST (try_fgrep_plain_strings)
{
  opt_locale ("C");
  TRY (G, "abc\ndef", F, "abc\ndef");
  TRY (E, "abc\ndef", F, "abc\ndef");
  TRY (G, "", F, "");
  TRY (G, "a\n\nb", F, "a\n\nb");
  TRY (G, "]-,=/", F, "]-,=/");
}

TEST (try_fgrep_always_special)
{
  opt_locale ("C");
  static char const *const specials[] = { "a$", "*", "a.b", "[x", "^a", nullptr };
  for (char const *const *s = specials; *s; s++)
    {
      check_try (G, *s, strlen (*s), G, "", 0);
      check_try (E, *s, strlen (*s), E, "", 0);
    }
}

TEST (try_fgrep_ere_operators)
{
  opt_locale ("C");
  /* ERE operators fail for -E but are literal in a BRE.  */
  static char const *const ops[] = { "a(b", "a+", "a?", "a{1", "a|b", nullptr };
  for (char const *const *s = ops; *s; s++)
    {
      check_try (E, *s, strlen (*s), E, "", 0);
      check_try (G, *s, strlen (*s), F, *s, strlen (*s));
    }
  /* ")" alone is literal in an ERE.  */
  TRY (E, "a)b", F, "a)b");
  /* The awk matchers are treated like -E.  */
  check_try (3, "a+", 2, 3, "", 0);
}

TEST (try_fgrep_backslash_escapes)
{
  opt_locale ("C");
  /* An escaped ordinary or special character becomes that character.  */
  TRY (G, "a\\.b", F, "a.b");
  TRY (G, "\\*\\[\\$\\^\\\\", F, "*[$^\\");
  TRY (E, "\\+\\?\\{\\|\\(\\)", F, "+?{|()");
  TRY (G, "x\\-y\\n", F, "x-yn");
  /* In a BRE, \( \) \+ \? \{ \| are operators.  */
  static char const *const bre_ops[] = { "\\(", "\\)", "\\+", "\\?", "\\{", "\\|", nullptr };
  for (char const *const *s = bre_ops; *s; s++)
    check_try (G, *s, 2, G, "", 0);
  /* GNU extensions and back-references.  */
  static char const *const ext[] = { "\\B", "\\S", "\\W", "\\'", "\\<", "\\b", "\\s",
                                     "\\w", "\\`", "\\>", "\\1", "\\2", "\\3", "\\4",
                                     "\\5", "\\6", "\\7", "\\8", "\\9", nullptr };
  for (char const *const *s = ext; *s; s++)
    {
      check_try (G, *s, 2, G, "", 0);
      check_try (E, *s, 2, E, "", 0);
    }
  /* A backslash at the end of a pattern that is followed by another.  */
  TRY (G, "a\\\nb", G, "");
  /* \0 is not a back-reference.  */
  TRY (G, "\\0", F, "0");
}

TEST (try_fgrep_multibyte)
{
  opt_locale (UTF8);
  TRY (G, "\xc3\xa9t\xc3\xa9\nx", F, "\xc3\xa9t\xc3\xa9\nx");
  TRY (G, "\\\xc3\xa9", F, "\xc3\xa9");
  /* Encoding errors cannot be handled by -F in a multibyte locale.  */
  TRY (G, "a\xff\nb", G, "");
  TRY (G, "a\nb\xe2\x82", G, "");
}

TEST (try_fgrep_ignore_case)
{
  opt_locale (UTF8);
  setup_ok_fold ();
  match_icase = true;
  TRY (G, "abc\nxyz", F, "abc\nxyz");
  TRY (G, "abc\nxyz\\.", F, "abc\nxyz.");
  TRY (G, "abc\nsx", G, "");                 /* s folds to LONG S */
  TRY (G, "\xe2\x82\xac\nk", F, "\xe2\x82\xac\nk");
  TRY (G, "\xc3\xa9\nk", G, "");
  opt_locale ("C");
  setup_ok_fold ();
  TRY (E, "abc\nsx", F, "abc\nsx");
}

/* A pattern that ends in a lone backslash is an error ("Trailing
   backslash") when it is the only pattern or is followed by another one, but
   when it is the last of several patterns try_fgrep_pattern () takes the
   backslash as a literal character: the last pattern has no '\n' after it
   (main strips it), so "if (1 < len)" at grep.c:2419 is false and the
   backslash is copied.  So 'grep -e "b\" -e x' fails while 'grep -e x -e "b\"'
   searches for "b\" (/opt/gnu/bin/grep in the oracle image does the same).  */
TEST_XFAIL (try_fgrep_trailing_backslash_is_not_converted,
            "grep.c:2418-2419 copies a final lone backslash as a literal, so "
            "-e x -e 'b\\' succeeds while -e 'b\\' -e x reports Trailing backslash")
{
  opt_locale ("C");
  TRY (G, "x\nb\\", G, "");
}

TEST_XFAIL (main_trailing_backslash_independent_of_pattern_order,
            "grep.c:2418-2419: the order of -e options decides whether a trailing "
            "backslash is an error")
{
  write_file ("f", "b\\\nx\n", 0644);
  CHECK_RUN (RUN ("-e", "b\\", "-e", "x", "f"), 2, "", "grep: Trailing backslash\n");
  CHECK_RUN (RUN ("-e", "x", "-e", "b\\", "f"), 2, "", "grep: Trailing backslash\n");
}

/* A stray backslash before an ordinary character draws a warning ("stray \
   before n") from the regex compilers, but when there are several patterns and
   try_fgrep_pattern () can turn them into fixed strings it drops the
   backslash silently (grep.c:2437-2439), so 'grep "\n"' warns and
   'grep -e "\n" -e x' does not.  */
TEST_XFAIL (main_stray_backslash_warning_independent_of_other_patterns,
            "grep.c:2437-2439 try_fgrep_pattern drops a stray backslash without the "
            "warning GEAcompile gives for the same pattern")
{
  write_file ("f", "n\nx\n", 0644);
  CHECK_RUN (RUN ("\\n", "f"), 0, "n\n", "grep: warning: stray \\ before n\n");
  CHECK_RUN (RUN ("-e", "\\n", "-e", "x*", "f"), 0, "n\nx\n",
             "grep: warning: stray \\ before n\n");
  CHECK_RUN (RUN ("-e", "\\n", "-e", "x", "f"), 0, "n\nx\n",
             "grep: warning: stray \\ before n\n");
}

/* ---- the matcher main () ends up with ---- */

static execute_fp_t expect_execute;
static void
after_execute (int rc)
{
  (void) rc;
  if (execute != expect_execute)
    UNIT_FAIL ("execute is %s",
               execute == EGexecute ? "EGexecute" : execute == Fexecute ? "Fexecute"
               : execute == Pexecute ? "Pexecute" : "unknown");
}

static struct run
run_expect (execute_fp_t ex, char const *const *args)
{
  expect_execute = ex;
  return run_grep_opts (&(struct run_opts) { .after = after_execute }, args);
}
#define SELECTS(ex, ...) run_expect (ex, OPT_ARGS (__VA_ARGS__))

TEST (main_matcher_options)
{
  write_file ("f", "a+b\naab\nab\n", 0644);
  CHECK_RUN (SELECTS (EGexecute, "a+b", "f"), 0, "a+b\n", "");
  CHECK_RUN (SELECTS (EGexecute, "-G", "a\\+b", "f"), 0, "aab\nab\n", "");
  CHECK_RUN (SELECTS (EGexecute, "-E", "a+b", "f"), 0, "aab\nab\n", "");
  CHECK_RUN (SELECTS (EGexecute, "--extended-regexp", "^a{2}", "f"), 0, "aab\n", "");
  CHECK_RUN (SELECTS (Fexecute, "-F", "a+b", "f"), 0, "a+b\n", "");
  CHECK_RUN (SELECTS (Fexecute, "--fixed-strings", "a.", "f"), 1, "", "");
  CHECK_RUN (SELECTS (Pexecute, "-P", "a(?=b)", "f"), 0, "aab\nab\n", "");
  CHECK_RUN (SELECTS (Pexecute, "--perl-regexp", "^a{2}", "f"), 0, "aab\n", "");
  CHECK_RUN (SELECTS (EGexecute, "--basic-regexp", "a+b", "f"), 0, "a+b\n", "");
  /* The same option twice is not a conflict.  */
  CHECK_RUN (SELECTS (EGexecute, "-E", "-E", "a+b", "f"), 0, "aab\nab\n", "");
}

TEST (main_matcher_conflicts)
{
  static char const *const pairs[][2] = {
    { "-E", "-F" }, { "-F", "-G" }, { "-G", "-P" }, { "-P", "-E" }, { "-E", "-G" },
    { "-F", "-P" } };
  for (int i = 0; i < 6; i++)
    CHECK_RUN (RUN (pairs[i][0], pairs[i][1], "x"), 2, "",
               "grep: conflicting matchers specified\n");
  CHECK_RUN (RUN ("-E", "-X", "grep", "x"), 2, "", "grep: conflicting matchers specified\n");
}

TEST (main_undocumented_x_option)
{
  write_file ("f", "a+b\naab\nab\nab]\n", 0644);
  CHECK_RUN (SELECTS (EGexecute, "-X", "grep", "a+b", "f"), 0, "a+b\n", "");
  CHECK_RUN (SELECTS (EGexecute, "-X", "egrep", "-E", "^a{2}", "f"), 0, "aab\n", "");
  CHECK_RUN (SELECTS (Fexecute, "-X", "fgrep", "-F", "a+", "f"), 0, "a+b\n", "");
  CHECK_RUN (SELECTS (EGexecute, "-X", "awk", "^a+b$", "f"), 0, "aab\nab\n", "");
  CHECK_RUN (SELECTS (EGexecute, "-X", "gawk", "^a+b$", "f"), 0, "aab\nab\n", "");
  CHECK_RUN (SELECTS (EGexecute, "-X", "posixawk", "^a{2}", "f"), 0, "aab\n", "");
  CHECK_RUN (SELECTS (Pexecute, "-X", "perl", "-P", "\\]$", "f"), 0, "ab]\n", "");
  CHECK_RUN (RUN ("-X", "pcre", "x"), 2, "", "grep: invalid matcher pcre\n");
  CHECK_RUN (RUN ("-X", "", "x"), 2, "", "grep: invalid matcher \n");
}

TEST (main_several_patterns_switch_to_fgrep)
{
  write_file ("f", "a.c\nabc\nx\n", 0644);
  CHECK_RUN (SELECTS (Fexecute, "-e", "a\\.c", "-e", "x", "f"), 0, "a.c\nx\n", "");
  CHECK_RUN (SELECTS (Fexecute, "-E", "-e", "x", "-e", "z", "f"), 0, "x\n", "");
  CHECK_RUN (SELECTS (EGexecute, "-e", "a.c", "-e", "x", "f"), 0, "a.c\nabc\nx\n", "");
  CHECK_RUN (SELECTS (EGexecute, "-E", "-e", "a|z", "-e", "x", "f"), 0,
             "a.c\nabc\nx\n", "");
  /* One pattern is never converted.  */
  CHECK_RUN (SELECTS (EGexecute, "-e", "x", "f"), 0, "x\n", "");
  /* Duplicates do not count as several patterns.  */
  CHECK_RUN (SELECTS (EGexecute, "-e", "x", "-e", "x", "f"), 0, "x\n", "");
  /* -i in the C locale.  */
  CHECK_RUN (SELECTS (Fexecute, "-i", "-e", "X", "-e", "Z", "f"), 0, "x\n", "");
  /* -P is never converted, and takes one pattern only.  */
  CHECK_RUN (RUN ("-P", "-e", "x", "-e", "z", "f"), 2, "",
             "grep: the -P option only supports a single pattern\n");
}

TEST (main_fgrep_word_switches_to_grep_in_unibyte)
{
  write_file ("f", "foo\nfoobar\n", 0644);
  CHECK_RUN (SELECTS (EGexecute, "-F", "-w", "foo", "f"), 0, "foo\n", "");
  CHECK_RUN (SELECTS (EGexecute, "-F", "-w", "a.b", "f"), 1, "", "");
  CHECK_RUN (SELECTS (Fexecute, "-F", "-w", "-e", "foo", "-e", "bar", "f"), 0, "foo\n", "");
  CHECK_RUN (SELECTS (Fexecute, "-F", "-x", "foo", "f"), 0, "foo\n", "");
  /* In a multibyte locale -w alone does not switch.  */
  setenv ("LC_ALL", UTF8, 1);
  CHECK_RUN (SELECTS (Fexecute, "-F", "-w", "foo", "f"), 0, "foo\n", "");
}

TEST (main_fgrep_switches_to_grep_in_multibyte)
{
  setenv ("LC_ALL", UTF8, 1);
  write_file ("f", "\xff.\n" "abc\n" "\xc5\xbf\n" "S\n" "\xc3\x89t\xc3\xa9\n", 0644);
  /* An encoding error in the patterns (-a: the file has one too).  */
  CHECK_RUN (SELECTS (EGexecute, "-a", "-F", "\xff.", "f"), 0, "\xff.\n", "");
  CHECK_RUN (SELECTS (EGexecute, "-a", "-F", "-e", "abc", "-e", "\xff", "f"), 0, "\xff.\nabc\n", "");
  /* -i with characters -F cannot fold.  */
  CHECK_RUN (SELECTS (EGexecute, "-a", "-F", "-i", "s", "f"), 0, "\xc5\xbf\nS\n", "");
  CHECK_RUN (SELECTS (EGexecute, "-a", "-F", "-i", "\xc3\xa9T\xc3\x89", "f"), 0,
             "\xc3\x89t\xc3\xa9\n", "");
  CHECK_RUN (SELECTS (Fexecute, "-a", "-F", "-i", "ABC", "f"), 0, "abc\n", "");
  /* The converted pattern keeps its specials literal.  */
  CHECK_RUN (SELECTS (EGexecute, "-a", "-F", "-i", "s.", "f"), 1, "", "");
  CHECK_RUN (SELECTS (Fexecute, "-a", "-F", "abc", "f"), 0, "abc\n", "");
  /* -G/-E with several patterns and -i do not switch to -F either.  */
  CHECK_RUN (SELECTS (EGexecute, "-a", "-i", "-e", "s", "-e", "zz", "f"), 0, "\xc5\xbf\nS\n", "");
  CHECK_RUN (SELECTS (Fexecute, "-a", "-i", "-e", "abc", "-e", "zz", "f"), 0, "abc\n", "");
}
