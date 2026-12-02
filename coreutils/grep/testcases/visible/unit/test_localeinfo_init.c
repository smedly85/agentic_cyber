/* lib/localeinfo.c: init_localeinfo, is_using_utf8, using_simple_locale,
   case_folded_counterparts in the C locale and C.UTF-8 (the two locales the
   agent-c image has).  */
#include "localeinfo.c"
#include "unit.h"

#include <ctype.h>
#include <wctype.h>

SIGNATURE (init_localeinfo, void, struct localeinfo *);
SIGNATURE (is_using_utf8, bool, void);
SIGNATURE (using_simple_locale, bool, bool);
SIGNATURE (case_folded_counterparts, int, wint_t, char32_t *);

static void
use (char const *name)
{
  if (!setlocale (LC_ALL, name))
    SKIP ("locale %s is not installed", name);
}

/* ---- is_using_utf8 ---- */

TEST (is_using_utf8_by_locale)
{
  use ("C");
  CHECK (!is_using_utf8 ());
  use ("POSIX");
  CHECK (!is_using_utf8 ());
  use ("C.UTF-8");
  CHECK (is_using_utf8 ());
  /* Only LC_CTYPE matters.  */
  use ("C");
  if (!setlocale (LC_CTYPE, "C.UTF-8"))
    SKIP ("C.UTF-8 missing");
  CHECK (is_using_utf8 ());
}

/* ---- using_simple_locale ---- */

TEST (using_simple_locale_c)
{
  use ("C");
  CHECK (using_simple_locale (false));
  /* A multibyte locale is never simple, whatever its collation.  */
  CHECK (!using_simple_locale (true));
}

TEST (using_simple_locale_c_utf8)
{
  use ("C.UTF-8");
  CHECK (!using_simple_locale (true));
  /* The collation of C.UTF-8 is byte order, so only multibyteness makes
     it non-simple.  */
  CHECK (using_simple_locale (false));
}

TEST (using_simple_locale_depends_on_collation)
{
  /* LC_COLLATE alone decides the strcoll heuristic.  */
  use ("C");
  if (!setlocale (LC_COLLATE, "C.UTF-8"))
    SKIP ("C.UTF-8 missing");
  CHECK (using_simple_locale (false));
}

/* ---- init_localeinfo ---- */

TEST (init_localeinfo_c_locale)
{
  use ("C");
  struct localeinfo li;
  memset (&li, 0xa5, sizeof li);
  init_localeinfo (&li);
  CHECK (!li.multibyte);
  CHECK (li.simple);
  CHECK (!li.using_utf8);
  for (int b = 0; b <= UCHAR_MAX; b++)
    {
      CHECK_INT (li.sbclen[b], 1);
      CHECK (li.sbctowc[b] != WEOF);
    }
  /* gnulib's mbrtoc32 makes every C-locale byte the character with the
     same value (glibc's own would fail on bytes 80..FF).  */
  for (int b = 0; b <= UCHAR_MAX; b++)
    CHECK_INT (li.sbctowc[b], b);
}

TEST (init_localeinfo_c_utf8)
{
  use ("C.UTF-8");
  struct localeinfo li;
  memset (&li, 0, sizeof li);
  init_localeinfo (&li);
  CHECK (li.multibyte);
  CHECK (!li.simple);
  CHECK (li.using_utf8);
  for (int b = 0; b < 0x80; b++)
    {
      CHECK_INT (li.sbclen[b], 1);
      CHECK_INT (li.sbctowc[b], b);
    }
  for (int b = 0x80; b <= UCHAR_MAX; b++)
    {
      /* Lead bytes are incomplete characters (-2); continuation bytes,
         C0, C1, FE and FF are errors (-1).  glibc still treats F5..FD
         as leads of (obsolete) longer sequences.  */
      int want = 0xc2 <= b && b <= 0xfd ? -2 : -1;
      if (li.sbclen[b] != want)
        UNIT_FAIL ("sbclen[0x%02x] == %d, expected %d", b, li.sbclen[b], want);
      CHECK (li.sbctowc[b] == WEOF);
    }
}

TEST (init_localeinfo_follows_lc_ctype)
{
  use ("C.UTF-8");
  if (!setlocale (LC_CTYPE, "C"))
    SKIP ("C missing");
  struct localeinfo li;
  init_localeinfo (&li);
  CHECK (!li.multibyte);
  CHECK (!li.using_utf8);
  CHECK (li.simple);
}

/* ---- case_folded_counterparts ---- */

static int
folds (wint_t c, char32_t *out)
{
  char32_t buf[CASE_FOLDED_BUFSIZE];
  for (int i = 0; i < CASE_FOLDED_BUFSIZE; i++)
    buf[i] = 0xdeadbeef;
  int n = case_folded_counterparts (c, buf);
  CHECK (0 <= n && n <= CASE_FOLDED_BUFSIZE);
  for (int i = n; i < CASE_FOLDED_BUFSIZE; i++)
    CHECK (buf[i] == 0xdeadbeef);           /* nothing written past N */
  memcpy (out, buf, sizeof buf);
  return n;
}

TEST (case_folded_counterparts_c_locale)
{
  use ("C");
  char32_t f[CASE_FOLDED_BUFSIZE];
  CHECK_INT (folds (L'a', f), 1);
  CHECK_INT (f[0], L'A');
  CHECK_INT (folds (L'Z', f), 1);
  CHECK_INT (f[0], L'z');
  CHECK_INT (folds (L'5', f), 0);
  CHECK_INT (folds (L'_', f), 0);
  CHECK_INT (folds (WEOF, f), 0);
  /* Every ASCII letter has exactly its other case.  */
  for (int c = 0; c < 128; c++)
    {
      int n = folds (c, f);
      if (isalpha (c))
        {
          CHECK_INT (n, 1);
          CHECK_INT (f[0], isupper (c) ? tolower (c) : toupper (c));
        }
      else
        CHECK_INT (n, 0);
    }
}

TEST (case_folded_counterparts_utf8)
{
  use ("C.UTF-8");
  char32_t f[CASE_FOLDED_BUFSIZE];
  /* Plain letters.  */
  CHECK_INT (folds (L'k', f), 1);
  CHECK_INT (f[0], L'K');
  CHECK_INT (folds (0xe9, f), 1);
  CHECK_INT (f[0], 0xc9);
  CHECK_INT (folds (0xc9, f), 1);
  CHECK_INT (f[0], 0xe9);
  /* Lone lower-case letters from the table: s, S and U+017F LONG S.  */
  CHECK_INT (folds (L's', f), 2);
  CHECK_INT (f[0], L'S');
  CHECK_INT (f[1], 0x17f);
  CHECK_INT (folds (L'S', f), 2);
  CHECK_INT (f[0], L's');
  CHECK_INT (f[1], 0x17f);
  CHECK_INT (folds (0x17f, f), 2);
  CHECK_INT (f[0], L'S');
  CHECK_INT (f[1], L's');
  /* MICRO SIGN: upper is GREEK CAPITAL MU, whose lower is small mu.  */
  CHECK_INT (folds (0xb5, f), 2);
  CHECK_INT (f[0], 0x39c);
  CHECK_INT (f[1], 0x3bc);
  CHECK_INT (folds (0x3bc, f), 2);
  CHECK_INT (f[0], 0x39c);
  CHECK_INT (f[1], 0xb5);
  /* Sigma: small, capital and final.  */
  CHECK_INT (folds (0x3c3, f), 2);
  CHECK_INT (f[0], 0x3a3);
  CHECK_INT (f[1], 0x3c2);
  CHECK_INT (folds (0x3a3, f), 2);
  CHECK_INT (f[0], 0x3c3);
  CHECK_INT (f[1], 0x3c2);
  /* i: I and U+0131 DOTLESS I (upper case I).  */
  CHECK_INT (folds (L'i', f), 2);
  CHECK_INT (f[0], L'I');
  CHECK_INT (f[1], 0x131);
  /* U+0130 CAPITAL I WITH DOT: its lower case 'i' upper-cases to 'I', not
     back to U+0130, so it has no counterparts.  */
  CHECK_INT (folds (0x130, f), 0);
  /* Title-case DŽ (U+01C5): upper U+01C4, lower U+01C6.  */
  CHECK_INT (folds (0x1c5, f), 2);
  CHECK_INT (f[0], 0x1c4);
  CHECK_INT (f[1], 0x1c6);
  /* No case.  */
  CHECK_INT (folds (0x20ac, f), 0);
  CHECK_INT (folds (L'7', f), 0);
  CHECK_INT (folds (WEOF, f), 0);
}

TEST (case_folded_counterparts_never_lists_itself)
{
  use ("C.UTF-8");
  char32_t f[CASE_FOLDED_BUFSIZE];
  for (wint_t c = 0; c < 0x2000; c++)
    {
      int n = folds (c, f);
      for (int i = 0; i < n; i++)
        {
          CHECK (f[i] != c);
          for (int j = i + 1; j < n; j++)
            CHECK (f[i] != f[j]);
          /* Every counterpart shares C's upper case.  */
          CHECK (towupper (f[i]) == towupper (c) || f[i] == towupper (c));
        }
    }
}

/* ---- non-UTF-8 multibyte locales ----
   The image has no such locale, so a minimal one is built with localedef
   in the test's directory (ASCII plus one character; glibc converts with
   the named charset's gconv module).  */

static void
use_built (char const *charset, int mb_cur_max)
{
  FILE *f = fopen ("cm", "w");
  if (!f)
    UNIT_FAIL ("cannot write cm");
  fprintf (f, "<comment_char> %%\n<escape_char> /\n<code_set_name> %s\n"
           "<mb_cur_min> 1\n<mb_cur_max> %d\nCHARMAP\n", charset, mb_cur_max);
  for (int i = 0; i < 128; i++)
    fprintf (f, "<U%04X> /x%02x\n", i, i);
  fputs ("END CHARMAP\n", f);
  fclose (f);
  f = fopen ("src", "w");
  if (!f)
    UNIT_FAIL ("cannot write src");
  fputs ("LC_CTYPE\nupper <U0041>..<U005A>\nlower <U0061>..<U007A>\n"
         "digit <U0030>..<U0039>\nspace <U0020>;<U000A>\n"
         "toupper (<U0061>,<U0041>)\ntolower (<U0041>,<U0061>)\n"
         "END LC_CTYPE\n", f);
  fclose (f);
  fflush (NULL);
  if (system ("mkdir -p loc && localedef -c -f cm -i src loc/xx"
              " >/dev/null 2>&1") < 0)
    SKIP ("cannot run localedef");
  char dir[4096];
  if (!getcwd (dir, sizeof dir - 8))
    UNIT_FAIL ("getcwd");
  strcat (dir, "/loc");
  setenv ("LOCPATH", dir, 1);
  if (!setlocale (LC_ALL, "xx") || MB_CUR_MAX != mb_cur_max)
    SKIP ("cannot build a %s locale with localedef", charset);
}

TEST (is_using_utf8_false_in_other_multibyte_locales)
{
  /* GB18030: C4 80 is a valid two-byte character, but not U+0100, so
     both halves of the test matter.  */
  use_built ("GB18030", 4);
  char32_t wc;
  mbstate_t mbs = { 0 };
  CHECK_INT (mbrtoc32 (&wc, "\xc4\x80", 2, &mbs), 2);
  CHECK (wc != 0x100);
  CHECK (!is_using_utf8 ());
  struct localeinfo li;
  init_localeinfo (&li);
  CHECK (li.multibyte);
  CHECK (!li.simple);
  CHECK (!li.using_utf8);
  CHECK_INT (li.sbclen['a'], 1);
  CHECK_INT (li.sbctowc['a'], L'a');
  CHECK_INT (li.sbclen[0xc4], -2);          /* a lead byte */
  CHECK (li.sbctowc[0xc4] == WEOF);
  CHECK_INT (li.sbclen[0x80], -1);          /* a lone 80 is invalid in glibc */
  CHECK_INT (li.sbclen[0xff], -1);          /* never valid */
  CHECK (li.sbctowc[0xff] == WEOF);
}

TEST (init_localeinfo_eucjp)
{
  use_built ("EUC-JP", 3);
  CHECK (!is_using_utf8 ());
  struct localeinfo li;
  init_localeinfo (&li);
  CHECK (li.multibyte);
  CHECK (!li.using_utf8);
  CHECK_INT (li.sbclen[0xa4], -2);          /* lead byte of a JIS X 0208 char */
  CHECK_INT (li.sbclen[0x8f], -2);          /* SS3: lead of a 3-byte char */
  CHECK (li.sbctowc[0xa4] == WEOF);
  for (int b = 0; b < 0x80; b++)
    {
      CHECK_INT (li.sbclen[b], 1);
      CHECK_INT (li.sbctowc[b], b);
    }
}
