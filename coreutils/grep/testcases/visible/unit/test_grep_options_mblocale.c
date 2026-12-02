/* The -F / -G conversions in a multibyte locale that is not UTF-8 (a private
   GBK locale, see opt_gbk_locale): trail bytes that look like ASCII letters or
   backslashes must stay part of their character.  Also setup_ok_fold () in a
   private unibyte ISO-8859-1 locale (opt_latin_locale), where a character's
   only case counterpart can be one the charset cannot encode.  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_options_util.h"
#include <wctype.h>

SIGNATURE (fgrep_icase_charlen, ptrdiff_t, const char *, idx_t, mbstate_t *);
SIGNATURE (fgrep_icase_available, bool, const char *, idx_t);
SIGNATURE (fgrep_to_grep_pattern, void, char **, idx_t *);
SIGNATURE (try_fgrep_pattern, int, int, char *, idx_t *);
SIGNATURE (contains_encoding_error, bool, const char *, idx_t);

SIGNATURE (setup_ok_fold, void, void);

static execute_fp_t expect_execute;
static void
after_execute (int rc)
{
  (void) rc;
  CHECK (execute == expect_execute);
}


/* Build and select a private unibyte locale "yy" with glibc's ISO-8859-1
   converter: ASCII plus 0xB5 (U+00B5 MICRO SIGN), whose only uppercase
   counterpart U+039C (GREEK CAPITAL LETTER MU) is not in the charset, as in a
   real Latin-1 locale (the agent-c image has no locale sources).  */
static void
opt_latin_locale (void)
{
  FILE *f = fopen ("yy.charmap", "w");
  fprintf (f, "<code_set_name> ISO-8859-1\n<escape_char> /\n<comment_char> %%\n"
           "<mb_cur_min> 1\n<mb_cur_max> 1\nCHARMAP\n");
  for (int i = 0; i < 0x80; i++)
    fprintf (f, "<U%04X> /x%02x\n", i, i);
  fprintf (f, "<U00B5> /xb5\nEND CHARMAP\n");
  fclose (f);
  f = fopen ("yy.src", "w");
  fprintf (f, "LC_CTYPE\nupper <U0041>..<U005A>\nlower <U0061>..<U007A>;<U00B5>\n"
           "alpha <U0041>..<U005A>;<U0061>..<U007A>;<U00B5>\ndigit <U0030>..<U0039>\n"
           "space <U0020>;<U000A>;<U0009>\nblank <U0020>;<U0009>\ntoupper ");
  for (int c = 'a'; c <= 'z'; c++)
    fprintf (f, "(<U%04X>,<U%04X>);", c, c - 32);
  fprintf (f, "(<U00B5>,<U039C>)\ntolower ");
  for (int c = 'A'; c <= 'Z'; c++)
    fprintf (f, "%s(<U%04X>,<U%04X>)", c == 'A' ? "" : ";", c, c + 32);
  fprintf (f, "\nEND LC_CTYPE\n");
  fclose (f);
  mkdir ("loc", 0700);
  if (system ("localedef -c -f ./yy.charmap -i ./yy.src ./loc/yy >/dev/null 2>&1") < 0
      || !exists ("loc/yy/LC_CTYPE"))
    SKIP ("localedef cannot build the test locale");
  char dir[4096];
  if (!getcwd (dir, sizeof dir - 8))
    UNIT_FAIL ("getcwd: %s", strerror (errno));
  strcat (dir, "/loc");
  setenv ("LOCPATH", dir, 1);
  setenv ("LC_ALL", "yy", 1);
  if (!setlocale (LC_ALL, "yy") || MB_CUR_MAX != 1)
    SKIP ("the test locale does not load");
  if (btowc (0xb5) != 0xb5 || towupper (0xb5) != 0x39c)
    SKIP ("glibc's ISO-8859-1 converter or the case mapping is not available");
  init_localeinfo (&localeinfo);
}

/* ok_fold[C] is -1 as soon as one counterpart of C is not single-byte, even
   when it is C's only one (U+039C for U+00B5 here).  */
TEST (latin_ok_fold_sole_unencodable_counterpart)
{
  opt_latin_locale ();
  CHECK (!localeinfo.multibyte);
  memset (ok_fold, 0x55, sizeof ok_fold);
  setup_ok_fold ();
  CHECK_INT (ok_fold[0xb5], -1);
  CHECK_INT (ok_fold['a'], 1);
  CHECK_INT (ok_fold['A'], 1);
  CHECK_INT (ok_fold['0'], 1);
  /* The converter decodes every byte; 0xB6 (U+00B6) has no case.  */
  CHECK_INT (ok_fold[0xb6], 1);
}

/* Through main: -i with two patterns, one of them the micro sign, is not
   switched to -F (try_fgrep_pattern () fails on it); without it, it is.  */
TEST (latin_main_icase_patterns_not_switched_to_fgrep)
{
  opt_latin_locale ();
  write_file ("f", "\xb5\nx\nX\ny\n", 0644);
  expect_execute = EGexecute;
  struct run r = RUN_AFTER (after_execute, "-i", "-e", "\xb5", "-e", "x", "f");
  CHECK_INT (r.status, 0);
  CHECK (strcmp (r.out, "\xb5\nx\nX\n") == 0);
  expect_execute = Fexecute;
  CHECK_RUN (RUN_AFTER (after_execute, "-i", "-e", "y", "-e", "x", "f"), 0, "x\nX\ny\n", "");
}

static ptrdiff_t
charlen (char const *s, idx_t n)
{
  mbstate_t mbs; mbszero (&mbs);
  return fgrep_icase_charlen (s, n, &mbs);
}

TEST (gbk_icase_charlen_trail_bytes)
{
  opt_gbk_locale ();
  setup_ok_fold ();
  CHECK (localeinfo.multibyte && !localeinfo.using_utf8);
  CHECK (localeinfo.sbctowc[0x81] == WEOF);
  /* A trail byte without case is fine.  */
  CHECK_INT (charlen ("\x81\x5c", 2), 2);
  CHECK_INT (charlen ("\x81\x40", 2), 2);
  /* Trail byte 'a' would be changed by toupper: -F cannot.  */
  CHECK_INT (charlen ("\x81\x61", 2), -1);
  CHECK_INT (charlen ("\x81", 1), -1);
  CHECK_INT (charlen ("a", 1), 1);
  CHECK (fgrep_icase_available ("x\x81\x5cy", 4));
  CHECK (!fgrep_icase_available ("x\x81\x61y", 4));
}

TEST (gbk_encoding_errors)
{
  opt_gbk_locale ();
  CHECK (!contains_encoding_error ("\x81\x41\x81\x5c", 4));
  CHECK (contains_encoding_error ("a\x81", 2));
  CHECK (contains_encoding_error ("\x81\x0a", 2));
}

TEST (gbk_to_grep_keeps_trail_backslash)
{
  opt_gbk_locale ();
  char *keys = xstrdup ("\x81\x5c.\x81\x5c");
  idx_t len = 5;
  fgrep_to_grep_pattern (&keys, &len);
  CHECK_INT (len, 6);
  CHECK (memcmp (keys, "\x81\x5c\\.\x81\x5c\n", 7) == 0);
}

TEST (gbk_try_fgrep_trail_backslash)
{
  opt_gbk_locale ();
  /* The lead byte is not special, and the character is copied whole.  */
  char keys[] = "\x81\x5c" "a\nx\n";
  idx_t len = 5;
  CHECK_INT (try_fgrep_pattern (G_MATCHER_INDEX, keys, &len), F_MATCHER_INDEX);
  CHECK_INT (len, 5);
  CHECK (memcmp (keys, "\x81\x5c" "a\nx\n", 6) == 0);
  /* With -i, the 'a'-trailed character stops the conversion.  */
  setup_ok_fold ();
  match_icase = true;
  char k2[] = "\x81\x61\nx\n";
  len = 4;
  CHECK_INT (try_fgrep_pattern (G_MATCHER_INDEX, k2, &len), G_MATCHER_INDEX);
}

TEST (gbk_main_fgrep_icase_switch)
{
  opt_gbk_locale ();
  write_file ("f", "\x81\x61\n\x81\x41\nA\n", 0644);
  expect_execute = EGexecute;
  CHECK_RUN (RUN_AFTER (after_execute, "-F", "-i", "\x81\x61", "f"), 0, "\x81\x61\n", "");
  expect_execute = Fexecute;
  CHECK_RUN (RUN_AFTER (after_execute, "-F", "-i", "a", "f"), 0, "A\n", "");
  /* Without -i the trail bytes are compared exactly.  */
  CHECK_RUN (RUN_AFTER (after_execute, "-F", "\x81\x41", "f"), 0, "\x81\x41\n", "");
  /* -F -w is not switched in a multibyte locale.  */
  CHECK_RUN (RUN_AFTER (after_execute, "-F", "-w", "A", "f"), 0, "A\n", "");
}

/* fgrep_icase_charlen () lets -F -i handle a multibyte character when
   "toupper translates none of its encoding's bytes" (grep.c:2307-2318), so
   0x81 0x41 (trail byte 'A') passes.  But -F -i folds the searched text with
   toupper too (kwsinit's translation table), so the different character
   0x81 0x61 (trail byte 'a') in the text becomes 0x81 0x41 and matches.
   -G -i with the same single pattern matches only 0x81 0x41; with a second
   pattern try_fgrep_pattern () switches -G to -F and the false match appears
   there too.  /opt/gnu/bin/grep in the oracle image, with the same locale,
   behaves the same way.  The check should also reject trail bytes that
   tolower changes.  */
TEST_XFAIL (gbk_icase_charlen_rejects_uppercase_trail_byte,
            "grep.c:2313-2318 checks only toupper (c) != c on trail bytes; an "
            "uppercase trail byte lets -F -i fold a different character onto it")
{
  opt_gbk_locale ();
  setup_ok_fold ();
  CHECK_INT (charlen ("\x81\x41", 2), -1);
}

TEST_XFAIL (gbk_main_fgrep_icase_no_false_match,
            "grep.c:2313-2318: grep -F -i $'\\x81A' matches $'\\x81a', a different "
            "GBK character; grep -i (-G) does not")
{
  opt_gbk_locale ();
  write_file ("f", "\x81\x61\n\x81\x41\nA\n", 0644);
  /* -G -i, one pattern: right.  (strcmp, so that a failure message does not
     print the raw GBK bytes.)  */
  struct run r = RUN ("-i", "\x81\x41", "f");
  CHECK (r.status == 0 && strcmp (r.out, "\x81\x41\n") == 0);
  r = RUN ("-F", "-i", "\x81\x41", "f");
  CHECK (r.status == 0 && strcmp (r.out, "\x81\x41\n") == 0);
  r = RUN ("-i", "-e", "\x81\x41", "-e", "zz", "f");
  CHECK (r.status == 0 && strcmp (r.out, "\x81\x41\n") == 0);
}
