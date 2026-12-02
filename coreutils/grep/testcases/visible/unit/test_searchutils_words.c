/* src/searchutils.c: the matchers' helpers.  wordchar, wordinit, kwsinit,
   mb_goback (UTF-8 and the forward scan of other multibyte encodings),
   wordchars_count, wordchars_size, wordchar_next and wordchar_prev, in the C,
   C.UTF-8, a private GBK locale and a private Latin-5 locale
   (test_matchers_util.h).  */
#include "searchutils.c"
#include "unit.h"
#include "test_matchers_util.h"
#include <ctype.h>

SIGNATURE (wordchar, bool, wint_t);
SIGNATURE (wordinit, void, void);
SIGNATURE (kwsinit, kwset_t, bool);
SIGNATURE (mb_goback, ptrdiff_t, const char **, idx_t *, const char *, const char *);
SIGNATURE (wordchars_count, idx_t, const char *, const char *, bool);
SIGNATURE (wordchars_size, idx_t, const char *, const char *);
SIGNATURE (wordchar_next, idx_t, const char *, const char *);
SIGNATURE (wordchar_prev, idx_t, const char *, const char *, const char *);

/* ---- wordchar, wordinit ---- */

TEST (searchutils_wordchar_c_locale)
{
  use_locale ("C");
  CHECK (wordchar (L'_'));
  CHECK (wordchar (L'a') && wordchar (L'Z') && wordchar (L'0') && wordchar (L'9'));
  CHECK (!wordchar (L'-') && !wordchar (L' ') && !wordchar (L'\0'));
  CHECK (!wordchar (L'\n') && !wordchar (L'$'));
  CHECK (!wordchar (WEOF));
}

TEST (searchutils_wordchar_utf8_locale)
{
  use_locale ("C.UTF-8");
  CHECK (wordchar (0xE9));                 /* é */
  CHECK (wordchar (0x3042));               /* hiragana a */
  CHECK (wordchar (0x0661));               /* arabic-indic digit one */
  CHECK (!wordchar (0x20AC));              /* euro sign */
  CHECK (!wordchar (0x00A0));              /* no-break space */
  CHECK (!wordchar (0x2014));              /* em dash */
  CHECK (wordchar (L'_'));
  CHECK (!wordchar (WEOF));
}

TEST (searchutils_wordinit_single_byte_table)
{
  use_locale ("C");
  for (int i = 0; i < NCHAR; i++)
    CHECK_INT (sbwordchar[i], i < 0x80 && (i == '_' || isalnum (i)));
}

TEST (searchutils_wordinit_follows_locale_change)
{
  use_locale ("C");
  CHECK (sbwordchar['a']);
  /* In UTF-8, bytes 0x80..0xFF are never single-byte characters.  */
  use_locale ("C.UTF-8");
  for (int i = 0x80; i < NCHAR; i++)
    CHECK (!sbwordchar[i]);
  CHECK (sbwordchar['a'] && sbwordchar['_'] && !sbwordchar['.']);
  use_mb_locale ();
  for (int i = 0x80; i < NCHAR; i++)
    CHECK (!sbwordchar[i]);
  CHECK (sbwordchar['Q'] && !sbwordchar['\\']);
}

/* A unibyte locale with letters above 0x7F: the whole table follows
   wordchar (localeinfo.sbctowc[i]), up to and including byte 0xFF.  */
TEST (searchutils_wordinit_unibyte_high_letters)
{
  use_sb_locale ();
  for (int i = 0; i < NCHAR; i++)
    CHECK_INT (sbwordchar[i],
               i == '_' || (i < 0x80 && isalnum (i))
               || i == 0xe0 || i == 0xfd || i == 0xff);
  char const *t = mkbuf ("\xff\xe0-\xa7\n", 5);
  CHECK_INT (wordchar_next (t, t + 4), 1);
  CHECK_INT (wordchars_size (t, t + 4), 2);
  CHECK_INT (wordchar_prev (t, t + 1, t + 4), 1);
  CHECK_INT (wordchar_next (t + 3, t + 4), 0);   /* section sign */
}

/* ---- kwsinit ---- */

static bool
kws_finds (kwset_t kws, char const *word, char const *text)
{
  kwsincr (kws, word, strlen (word));
  kwsprep (kws);
  struct kwsmatch m;
  bool found = 0 <= kwsexec (kws, text, strlen (text), &m, true);
  kwsfree (kws);
  return found;
}

TEST (searchutils_kwsinit_case_sensitive_without_icase)
{
  use_locale ("C");
  match_icase = false;
  CHECK (kws_finds (kwsinit (false), "abc", "xabcx"));
  CHECK (!kws_finds (kwsinit (false), "abc", "xABCx"));
  CHECK (!kws_finds (kwsinit (true), "abc", "xABCx"));
}

TEST (searchutils_kwsinit_icase_unibyte_folds)
{
  use_locale ("C");
  match_icase = true;
  CHECK (kws_finds (kwsinit (false), "abc", "xAbCx"));
  CHECK (kws_finds (kwsinit (true), "ABC", "xabcx"));
  /* toupper in C folds only ASCII letters.  */
  CHECK (!kws_finds (kwsinit (false), "\xe9", "\xc9"));
}

/* The -i table is toupper, not tolower: in a locale where toupper maps
   dotless i (0xFD) to 'I' but tolower maps 'I' to 'i' (glibc's i18n
   LC_CTYPE), "i", "I" and dotless i all fold together.  */
TEST (searchutils_kwsinit_icase_table_is_toupper)
{
  use_sb_locale ();
  match_icase = true;
  CHECK (kws_finds (kwsinit (false), "i", "x\xfdx"));
  CHECK (kws_finds (kwsinit (false), "\xfd", "xix"));
  CHECK (kws_finds (kwsinit (true), "I", "x\xfdx"));
  /* Letters with no uppercase in the charset fold only to themselves.  */
  CHECK (kws_finds (kwsinit (false), "\xe0", "x\xe0x"));
  CHECK (!kws_finds (kwsinit (false), "\xe0", "xAx"));
  match_icase = false;
  CHECK (!kws_finds (kwsinit (false), "i", "x\xfdx"));
}

TEST (searchutils_kwsinit_icase_multibyte_needs_mb_trans)
{
  use_locale ("C.UTF-8");
  match_icase = true;
  /* MB_CUR_MAX > 1: a table only when the caller asks for one.  */
  CHECK (!kws_finds (kwsinit (false), "abc", "xABCx"));
  CHECK (kws_finds (kwsinit (true), "abc", "xABCx"));
}

/* ---- mb_goback ---- */

TEST (searchutils_mb_goback_cur_not_after_start)
{
  use_locale ("C.UTF-8");
  char const *buf = mkbuf ("abc\n", 4);
  char const *start = buf + 2;
  idx_t mbclen = 99;
  CHECK_INT (mb_goback (&start, &mbclen, buf + 2, buf + 3), 0);
  CHECK (start == buf + 2);
  CHECK_INT (mb_goback (&start, &mbclen, buf, buf + 3), -2);
  CHECK (start == buf + 2);
  CHECK_INT (mbclen, 99);                  /* untouched */
}

TEST (searchutils_mb_goback_utf8)
{
  use_locale ("C.UTF-8");
  /* a é € 😀 b */
  char const text[] = "a\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80" "b\n";
  char const *buf = mkbuf (text, sizeof text - 1);
  char const *end = buf + sizeof text - 2;
  idx_t mbclen = 99;
  struct { int cur, ret, start; } cases[] = {
    { 1, 0, 1 },                           /* boundary: lead byte of é */
    { 2, 1, 3 },                           /* inside é */
    { 3, 0, 3 },
    { 4, 1, 6 }, { 5, 2, 6 },              /* inside € */
    { 7, 1, 10 }, { 8, 2, 10 }, { 9, 3, 10 }, /* inside 😀 */
    { 10, 0, 10 },
  };
  for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++)
    {
      char const *start = buf;
      CHECK_INT (mb_goback (&start, &mbclen, buf + cases[i].cur, end),
                 cases[i].ret);
      CHECK_INT (start - buf, cases[i].start);
    }
  CHECK_INT (mbclen, 99);                  /* UTF-8 never sets it */
}

TEST (searchutils_mb_goback_utf8_invalid_sequences)
{
  use_locale ("C.UTF-8");
  struct { char const *text; int cur; } cases[] = {
    { "a\x80" "b\n", 1 },                  /* stray continuation after ASCII */
    { "\xc3\x80\x80\n", 2 },               /* lead too short to reach CUR */
    { "\xe0\x80\x80\n", 2 },               /* long enough, but overlong */
    { "\x80\x80\x80\x80\n", 3 },           /* no lead within 3 bytes */
    { "\xe2\x82\n", 1 },                   /* truncated by the newline */
  };
  for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++)
    {
      idx_t len = strlen (cases[i].text);
      char const *buf = mkbuf (cases[i].text, len);
      char const *start = buf;
      CHECK_INT (mb_goback (&start, NULL, buf + cases[i].cur, buf + len - 1), 0);
      CHECK (start == buf + cases[i].cur);
    }
}

TEST (searchutils_mb_goback_unibyte_locale)
{
  use_locale ("C");
  char const *buf = mkbuf ("ab\xff\xfe\n", 5);
  char const *start = buf;
  idx_t mbclen = 0;
  CHECK_INT (mb_goback (&start, &mbclen, buf + 3, buf + 4), 0);
  CHECK (start == buf + 3);
  CHECK_INT (mbclen, 1);
}

TEST (searchutils_mb_goback_non_utf8_multibyte)
{
  use_mb_locale ();
  CHECK (localeinfo.multibyte && !localeinfo.using_utf8);
  /* x, a two-byte ideograph (0x81 0x41), A, an encoding error (0xFF), y.  */
  char const text[] = "x\x81\x41" "A\xffy\n";
  char const *buf = mkbuf (text, sizeof text - 1);
  char const *end = buf + sizeof text - 2;
  struct { int cur, ret, start, mbclen; } cases[] = {
    { 1, 0, 1, 1 },                        /* boundary after 'x' */
    { 2, 1, 3, 2 },                        /* the 'A' that is a trail byte */
    { 3, 0, 3, 2 },
    { 4, 0, 4, 1 },
    { 5, 0, 5, 1 },                        /* after the error byte */
  };
  for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++)
    {
      char const *start = buf;
      idx_t mbclen = 99;
      CHECK_INT (mb_goback (&start, &mbclen, buf + cases[i].cur, end),
                 cases[i].ret);
      CHECK_INT (start - buf, cases[i].start);
      CHECK_INT (mbclen, cases[i].mbclen);
    }
  /* A null MBCLEN is allowed.  */
  char const *start = buf;
  CHECK_INT (mb_goback (&start, NULL, buf + 2, end), 1);
  /* Resuming from an updated *MB_START scans only forward from there.  */
  start = buf + 3;
  CHECK_INT (mb_goback (&start, NULL, buf + 5, end), 0);
  CHECK (start == buf + 5);
}

TEST (searchutils_mb_goback_non_utf8_truncated_character)
{
  use_mb_locale ();
  /* A lead byte cut off by END: an incomplete character counts as one byte. */
  char const *buf = mkbuf ("\x81\x30\x81\x41\n", 5);
  char const *start = buf;
  idx_t mbclen = 0;
  CHECK_INT (mb_goback (&start, &mbclen, buf + 1, buf + 1), 0);
  CHECK (start == buf + 1);
  CHECK_INT (mbclen, 1);
  /* With the whole buffer, 0x81 0x30 is invalid (0x30 is no trail byte):
     one byte, and the state is reset, so '0' and then 0x81 0x41 follow.  */
  start = buf;
  CHECK_INT (mb_goback (&start, &mbclen, buf + 3, buf + 4), 1);
  CHECK (start == buf + 4);
  CHECK_INT (mbclen, 2);
}

/* ---- wordchars_count, wordchars_size, wordchar_next ---- */

TEST (searchutils_wordchars_c_locale)
{
  use_locale ("C");
  char const s[] = "ab_9-x";
  char const *e = s + 6;
  CHECK_INT (wordchars_count (s, e, true), 4);
  CHECK_INT (wordchars_count (s, e, false), 1);
  CHECK_INT (wordchars_size (s, e), 4);
  CHECK_INT (wordchar_next (s, e), 1);
  CHECK_INT (wordchars_size (s + 4, e), 0);
  CHECK_INT (wordchar_next (s + 4, e), 0);
  CHECK_INT (wordchars_size (s + 5, e), 1);
  CHECK_INT (wordchars_size (s, s), 0);
  CHECK_INT (wordchar_next (s, s), 0);
  CHECK_INT (wordchars_size (s, s + 2), 2);   /* stops at END */
  CHECK_INT (wordchars_size ("\xe9t\xe9", (char const *) "\xe9t\xe9" + 3), 0);
}

TEST (searchutils_wordchars_utf8)
{
  use_locale ("C.UTF-8");
  char const s[] = "\xc3\xa9t\xc3\xa9\xe2\x82\xac" "a";   /* été€a */
  char const *e = s + sizeof s - 1;
  CHECK_INT (wordchar_next (s, e), 2);
  CHECK_INT (wordchars_size (s, e), 5);
  CHECK_INT (wordchar_next (s + 5, e), 0);   /* € */
  CHECK_INT (wordchars_size (s + 8, e), 1);
  /* An encoding-error byte (sbclen -1) and a truncated sequence.  */
  CHECK_INT (wordchars_size ("a\xff" "b", (char const *) "a\xff" "b" + 3), 1);
  CHECK_INT (wordchars_size ("ab\xc3", (char const *) "ab\xc3" + 3), 2);
  /* A lead byte followed by a non-continuation byte.  */
  CHECK_INT (wordchar_next ("\xc3" "a", (char const *) "\xc3" "a" + 2), 0);
}

TEST (searchutils_wordchars_non_utf8_multibyte)
{
  use_mb_locale ();
  char const s[] = "\x81\x41\x81\x5c" "z\xa8\x44" "q";
  char const *e = s + sizeof s - 1;
  CHECK_INT (wordchar_next (s, e), 2);       /* ideograph */
  CHECK_INT (wordchars_size (s, e), 5);
  CHECK_INT (wordchar_next (s + 5, e), 0);   /* horizontal bar */
  CHECK_INT (wordchars_size (s + 7, e), 1);
  /* 0x81 then a byte that is no trail byte: invalid, not a word char.  */
  CHECK_INT (wordchar_next ("\x81\x30", (char const *) "\x81\x30" + 2), 0);
  /* 0xFF is an encoding error; 0x80 is a single-byte punctuation char.  */
  CHECK_INT (wordchar_next ("\xff", (char const *) "\xff" + 1), 0);
  CHECK_INT (wordchar_next ("\x80", (char const *) "\x80" + 1), 0);
}

/* ---- wordchar_prev ---- */

TEST (searchutils_wordchar_prev_unibyte)
{
  use_locale ("C");
  char const s[] = "a-_\xe9";
  CHECK_INT (wordchar_prev (s, s, s + 4), 0);   /* nothing before */
  CHECK (wordchar_prev (s, s + 1, s + 4));
  CHECK (!wordchar_prev (s, s + 2, s + 4));
  CHECK (wordchar_prev (s, s + 3, s + 4));
  CHECK (!wordchar_prev (s, s + 4, s + 4));
}

TEST (searchutils_wordchar_prev_utf8)
{
  use_locale ("C.UTF-8");
  char const text[] = "x\xc3\xa9-\xe2\x82\xac" "b\n";
  char const *buf = mkbuf (text, sizeof text - 1);
  char const *end = buf + sizeof text - 2;
  CHECK (wordchar_prev (buf, buf + 1, end));          /* x: ASCII fast path */
  CHECK_INT (wordchar_prev (buf, buf + 3, end), 2);   /* é: goes back */
  CHECK (!wordchar_prev (buf, buf + 4, end));         /* - */
  CHECK_INT (wordchar_prev (buf, buf + 7, end), 0);   /* € */
  CHECK (wordchar_prev (buf, buf + 8, end));
}

TEST (searchutils_wordchar_prev_non_utf8_multibyte)
{
  use_mb_locale ();
  /* The byte before CUR is a letter in both ('A', 'D'), but in the second it
     is the trail byte of HORIZONTAL BAR, which is not a word char.  */
  char const t1[] = "-\x81\x41-\n", t2[] = "-\xa8\x44-\n";
  char const *b1 = mkbuf (t1, 5), *b2 = mkbuf (t2, 5);
  CHECK_INT (wordchar_prev (b1, b1 + 3, b1 + 4), 2);
  CHECK_INT (wordchar_prev (b2, b2 + 3, b2 + 4), 0);
  /* ASCII bytes still go through the multibyte path in such a locale.  */
  char const t3[] = "-a\n";
  char const *b3 = mkbuf (t3, 3);
  CHECK_INT (wordchar_prev (b3, b3 + 2, b3 + 2), 1);
  CHECK_INT (wordchar_prev (b3, b3 + 1, b3 + 2), 0);
}
