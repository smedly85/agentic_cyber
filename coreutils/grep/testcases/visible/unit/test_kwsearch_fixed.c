/* src/kwsearch.c: the -F matcher.  Fcompile (pattern lists, -x framing with
   '\n' and NUL end-of-line bytes, -i tables) and Fexecute (whole lines,
   exact matches for -o/--color, -x, -w with its shorter-match retry and its
   regex fallback, -z, the non-UTF-8 multibyte check), with hand-made cases and
   a comparison against a naive reference over pseudo-random inputs.  */
#include "kwsearch.c"
#include "unit.h"
#include "test_matchers_util.h"
#include <ctype.h>
#include <malloc.h>

SIGNATURE (Fcompile, void *, char *, idx_t, reg_syntax_t, bool);
SIGNATURE (Fexecute, ptrdiff_t, void *, const char *, idx_t, idx_t *, const char *);

static void
setup (char const *locale, bool icase, bool words, bool lines, char eol)
{
  use_locale (locale);
  match_icase = icase;
  match_words = words;
  match_lines = lines;
  eolbyte = eol;
}

static struct kwsearch *
fcomp (char const *pat)
{
  idx_t len = strlen (pat);
  return Fcompile (mkpat (pat, len), len, 0, false);
}

/* Fexecute over a buffer TEXT (NUL-terminated C string, lines ending in
   eolbyte); return the offset and set *SIZE.  */
static ptrdiff_t
fexec (void *c, char const *text, idx_t *size)
{
  idx_t len = strlen (text);
  char *buf = mkbuf_eol (text, len, eolbyte);
  return Fexecute (c, buf, len, size, NULL);
}

/* The single exact match from START in LINE, as -o asks for it.  */
static ptrdiff_t
fexec_at (void *c, char const *line, idx_t start, idx_t *size)
{
  idx_t len = strlen (line);
  char *buf = mkbuf_eol (line, len, eolbyte);
  return Fexecute (c, buf, len, size, buf + start);
}

/* ---- Fcompile ---- */

TEST (kwsearch_Fcompile_records_pattern_and_words)
{
  setup ("C", false, false, false, '\n');
  char *pat = mkpat ("foo\nbar\nbaz", 11);
  struct kwsearch *k = Fcompile (pat, 11, 0, false);
  CHECK (k != NULL);
  CHECK (k->pattern == pat);
  CHECK_INT (k->size, 11);
  CHECK_INT (k->words, 3);
  CHECK_INT (kwswords (k->kwset), 3);
  CHECK (k->re == NULL);
}

TEST (kwsearch_Fcompile_single_and_empty_patterns)
{
  setup ("C", false, false, false, '\n');
  CHECK_INT (fcomp ("x")->words, 1);
  CHECK_INT (fcomp ("")->words, 1);
  CHECK_INT (fcomp ("a\n\nb")->words, 3);
  CHECK_INT (fcomp ("\n")->words, 2);
}

TEST (kwsearch_Fcompile_line_framing_with_newline)
{
  /* With -x each word is framed by end-of-line bytes; the first one through
     a buffer, the others in place (the '\n' before and after them).  */
  setup ("C", false, false, true, '\n');
  struct kwsearch *k = fcomp ("ab\ncde\n");
  CHECK_INT (k->words, 3);
  struct kwsmatch m;
  CHECK_INT (kwsexec (k->kwset, "x\nab\ny", 6, &m, true), 1);
  CHECK_INT (m.size, 4);
  CHECK_INT (kwsexec (k->kwset, "x\ncde\n", 6, &m, true), 1);
  CHECK_INT (m.size, 5);
  CHECK_INT (kwsexec (k->kwset, "x\n\nq", 4, &m, true), 1);   /* "" framed */
  CHECK_INT (m.size, 2);
  CHECK_INT (kwsexec (k->kwset, "xabx", 4, &m, true), -1);
}

TEST (kwsearch_Fcompile_line_framing_with_nul)
{
  /* -z: every word goes through the framing buffer, which grows for a
     longer word and is reused for a shorter one.  */
  setup ("C", false, false, true, '\0');
  struct kwsearch *k = fcomp ("a\nlonger-word\nbc");
  CHECK_INT (k->words, 3);
  struct kwsmatch m;
  CHECK_INT (kwsexec (k->kwset, "z\0longer-word\0", 14, &m, true), 1);
  CHECK_INT (m.size, 13);
  CHECK_INT (kwsexec (k->kwset, "\0a\0", 3, &m, true), 0);
  CHECK_INT (kwsexec (k->kwset, "\0bc\0", 4, &m, true), 0);
  CHECK_INT (kwsexec (k->kwset, "\nbc\n", 4, &m, true), -1);
}

/* Fcompile frees its -x framing buffer: a thousand compilations, each
   kwset and descriptor then freed, use no more memory than a few.  */
TEST (kwsearch_Fcompile_frees_framing_buffer)
{
  for (int eol = 0; eol < 2; eol++)
    {
      setup ("C", false, false, true, eol ? '\n' : '\0');
      size_t used[2];
      for (int round = 0; round < 1010; round++)
        {
          if (round == 10 || round == 1009)
            used[round == 1009] = mallinfo2 ().uordblks;
          char *pat = mkpat ("first\nsecond-longer\nx", 22);
          struct kwsearch *k = Fcompile (pat, 22, 0, false);
          kwsfree (k->kwset);
          free (k);
          free (pat);
        }
      if (used[1] > used[0] + 1024)
        UNIT_FAIL ("eol %d: %zu bytes more after 1000 compilations", eol,
                   used[1] - used[0]);
    }
}

TEST (kwsearch_Fcompile_icase_tables)
{
  setup ("C", true, false, false, '\n');
  idx_t size;
  CHECK_INT (fexec (fcomp ("HeLLo"), "x\nsay hello\n", &size), 2);
  /* Fcompile asks kwsinit for a table even in a multibyte locale.  */
  setup ("C.UTF-8", true, false, false, '\n');
  CHECK_INT (fexec (fcomp ("abc"), "x\nABC\n", &size), 2);
}

/* ---- Fexecute: plain ---- */

TEST (kwsearch_Fexecute_returns_whole_line)
{
  setup ("C", false, false, false, '\n');
  struct kwsearch *k = fcomp ("needle");
  idx_t size = 0;
  CHECK_INT (fexec (k, "hay\nhay needle hay\nneedle\n", &size), 4);
  CHECK_INT (size, 15);
  CHECK_INT (fexec (k, "hay\nhay\n", &size), -1);
  CHECK_INT (fexec (k, "needle\n", &size), 0);
  CHECK_INT (size, 7);
  /* A match running to the end of a buffer with no final newline.  */
  CHECK_INT (fexec (k, "x\nneedle", &size), 2);
  CHECK_INT (size, 6);
}

TEST (kwsearch_Fexecute_multiple_patterns_first_line_wins)
{
  setup ("C", false, false, false, '\n');
  struct kwsearch *k = fcomp ("zzz\nbb\naaaa");
  idx_t size;
  CHECK_INT (fexec (k, "q\nxbbx\naaaa\n", &size), 2);
  CHECK_INT (size, 5);
}

TEST (kwsearch_Fexecute_empty_pattern_matches_every_line)
{
  setup ("C", false, false, false, '\n');
  struct kwsearch *k = fcomp ("");
  idx_t size;
  CHECK_INT (fexec (k, "abc\n\n", &size), 0);
  CHECK_INT (size, 4);
  /* grep's skip_empty_lines probe: a one-byte buffer holding the eol.  */
  char eolbytes[3] = { 0, '\n', 0 };
  CHECK_INT (Fexecute (k, eolbytes + 1, 1, &size, NULL), 0);
  CHECK_INT (size, 1);
  setup ("C", false, false, false, '\n');
  k = fcomp ("x");
  CHECK_INT (Fexecute (k, eolbytes + 1, 1, &size, NULL), -1);
}

TEST (kwsearch_Fexecute_nul_eol)
{
  setup ("C", false, false, false, '\0');
  struct kwsearch *k = fcomp ("b\nc");
  char text[] = "a\nb\0c\0";
  char *buf = mkbuf_eol (text, 6, '\0');
  idx_t size;
  CHECK_INT (Fexecute (k, buf, 6, &size, NULL), 0);     /* "a\nb" is one record */
  CHECK_INT (size, 4);
  CHECK_INT (Fexecute (k, buf + 4, 2, &size, NULL), 0);
  CHECK_INT (size, 2);
}

TEST (kwsearch_Fexecute_start_ptr_exact_match)
{
  setup ("C", false, false, false, '\n');
  struct kwsearch *k = fcomp ("ab\nabcd\nc");
  idx_t size;
  /* Leftmost, then longest.  */
  CHECK_INT (fexec_at (k, "xabcdabx\n", 0, &size), 1);
  CHECK_INT (size, 4);
  CHECK_INT (fexec_at (k, "xabcdabx\n", 4, &size), 5);
  CHECK_INT (size, 2);
  CHECK_INT (fexec_at (k, "xabcdabx\n", 6, &size), -1);
  CHECK_INT (fexec_at (k, "xabcdabx\n", 3, &size), 3);   /* "c" inside */
  CHECK_INT (size, 1);
}

/* ---- -x ---- */

TEST (kwsearch_Fexecute_match_lines)
{
  setup ("C", false, false, true, '\n');
  struct kwsearch *k = fcomp ("abc\nde");
  idx_t size;
  CHECK_INT (fexec (k, "abcd\nxabc\nabc\nde\n", &size), 10);
  CHECK_INT (size, 4);
  CHECK_INT (fexec (k, "abcd\n", &size), -1);
  /* The first line: the byte before the buffer is the eol.  */
  CHECK_INT (fexec (k, "de\n", &size), 0);
  CHECK_INT (size, 3);
  /* With a start pointer, the line without its eol.  */
  CHECK_INT (fexec_at (k, "abc\n", 0, &size), 0);
  CHECK_INT (size, 3);
}

TEST (kwsearch_Fexecute_match_lines_empty_pattern)
{
  setup ("C", false, false, true, '\n');
  struct kwsearch *k = fcomp ("");
  idx_t size;
  CHECK_INT (fexec (k, "a\n\nb\n", &size), 2);
  CHECK_INT (size, 1);
  CHECK_INT (fexec (k, "a\nb\n", &size), -1);
}

TEST (kwsearch_Fexecute_match_lines_icase_and_nul)
{
  setup ("C", true, false, true, '\0');
  struct kwsearch *k = fcomp ("AbC");
  char text[] = "abcd\0aBc\0";
  idx_t size;
  CHECK_INT (Fexecute (k, mkbuf_eol (text, 10, '\0'), 10, &size, NULL), 5);
  CHECK_INT (size, 4);
}

/* ---- -w ---- */

TEST (kwsearch_Fexecute_words_simple)
{
  setup ("C.UTF-8", false, true, false, '\n');
  struct kwsearch *k = fcomp ("foo");
  idx_t size;
  CHECK_INT (fexec (k, "foobar\nbarfoo\nx foo-y\n", &size), 14);
  CHECK_INT (size, 8);
  CHECK_INT (fexec (k, "foobar\n_foo\nfoo1\n", &size), -1);
  CHECK_INT (fexec (k, "foo\n", &size), 0);
  /* The second occurrence on a line is a word; the first is not.  */
  CHECK_INT (fexec (k, "foox foo\n", &size), 0);
  CHECK_INT (size, 9);
}

TEST (kwsearch_Fexecute_words_shorter_match_multibyte_locale)
{
  /* In a multibyte locale the retry uses kwsexec on a shortened window:
     "foobar" is not a word in "foobarx", but "foo" ... is not either; "ab"
     in "ab-" after "abc" fails.  */
  setup ("C.UTF-8", false, true, false, '\n');
  struct kwsearch *k = fcomp ("ab\nabc");
  idx_t size;
  CHECK_INT (fexec (k, "abcd\nab-\n", &size), 5);
  CHECK_INT (size, 4);
  CHECK_INT (fexec (k, "abcd\n", &size), -1);
  /* The longest is not a word ("abc" followed by 'd'); a shorter one at the
     same place is not either ('c' follows "ab").  */
  k = fcomp ("abc\nab");
  CHECK_INT (fexec (k, "abcd\n", &size), -1);
  /* The longest is not a word, but the shorter is: "a" then "-".  */
  k = fcomp ("a\na-b");
  CHECK_INT (fexec (k, "a-bc\n", &size), 0);
  CHECK_INT (size, 5);
  /* With an empty word too: the retry reaches length 0 and stops; the only
     word match left is the empty one at the very end of the buffer, which
     grepbuf ignores ("the empty line at the end of the buffer").  */
  k = fcomp ("x\n");
  CHECK_INT (fexec (k, "xy\n", &size), 3);
  CHECK_INT (size, 0);
}

TEST (kwsearch_Fexecute_words_start_ptr)
{
  setup ("C", false, true, false, '\n');
  struct kwsearch *k = fcomp ("ab\nabc");
  idx_t size;
  CHECK_INT (fexec_at (k, "abcd ab abc\n", 0, &size), 5);
  CHECK_INT (size, 2);
  CHECK_INT (fexec_at (k, "abcd ab abc\n", 6, &size), 8);
  CHECK_INT (size, 3);
  CHECK_INT (fexec_at (k, "abcd\n", 0, &size), -1);
}

TEST (kwsearch_Fexecute_words_regex_fallback_unibyte)
{
  /* In a unibyte locale, a word-constituent after the longest match makes
     Fexecute compile the patterns as a -G regex (once) and run EGexecute on
     the rest of the line.  */
  setup ("C", false, true, false, '\n');
  struct kwsearch *k = fcomp ("a.b\nx*");
  CHECK (k->re == NULL);
  idx_t size;
  CHECK_INT (fexec (k, "a.bc\nq a.b\n", &size), 5);
  CHECK_INT (size, 6);
  CHECK (k->re != NULL);
  /* The patterns were converted to -G syntax (specials escaped; the size
     grows from 6 to 8).  The converted copy itself cannot be inspected:
     GEAcompile frees its PATTERN argument when -w or -x applies and no
     pattern has a back-reference (dfasearch.c:342, "buf != pattern" once
     PATTERN points to the -w wrapper), and grep never uses it again.  */
  CHECK_INT (k->size, 8);
  /* So "." is literal: "axb" after "a.bc" is no match.  */
  CHECK_INT (fexec (k, "a.bc axb\n", &size), -1);
  CHECK_INT (fexec (k, "a.bc x*\n", &size), 0);
  void *re = k->re;
  /* A failing fallback skips the rest of the line.  */
  CHECK_INT (fexec (k, "a.bc\nzzz\n", &size), -1);
  CHECK (k->re == re);                     /* compiled once */
}

/* -o and --color call Fexecute with START_PTR just past the previous match.
   When the next match starts exactly there, Fexecute checks the character
   before it with wordchar_prev (mb_start, beg, ...), but mb_start was
   initialised to START_PTR == beg (kwsearch.c:117), so wordchar_prev returns
   0 at once (searchutils.c:211) and the preceding word character is never
   looked at.  So in "a-", after the word "a", "-" is reported as a word
   although 'a' precedes it: GNU grep 3.12 prints both lines for
   printf 'a-\n' | grep -oFw -e a -e -   (verified with the oracle binary),
   while -E, -P and -F without -o agree that "-" is not a word there.  */
TEST_XFAIL (kwsearch_Fexecute_words_start_ptr_checks_preceding_char,
            "src/kwsearch.c:117,172: with START_PTR, a match starting at "
            "START_PTR skips the -w check of the preceding character")
{
  setup ("C", false, true, false, '\n');
  struct kwsearch *k = fcomp ("a\n-");
  idx_t size;
  CHECK_INT (fexec_at (k, "a-\n", 0, &size), 0);
  CHECK_INT (size, 1);
  CHECK_INT (fexec_at (k, "a-\n", 1, &size), -1);
}

/* The same in a multibyte locale (no regex fallback there).  */
TEST_XFAIL (kwsearch_Fexecute_words_start_ptr_checks_preceding_char_utf8,
            "src/kwsearch.c:117,172: with START_PTR, a match starting at "
            "START_PTR skips the -w check of the preceding character")
{
  setup ("C.UTF-8", false, true, false, '\n');
  struct kwsearch *k = fcomp ("b\n-");
  idx_t size;
  CHECK_INT (fexec_at (k, "xb b-\n", 0, &size), 3);
  CHECK_INT (fexec_at (k, "xb b-\n", 4, &size), -1);
}

TEST (kwsearch_Fexecute_words_preceding_word_char)
{
  setup ("C", false, true, false, '\n');
  struct kwsearch *k = fcomp ("bar");
  idx_t size;
  /* A word constituent before the match: skip the whole run of them.  */
  CHECK_INT (fexec (k, "foobar barbar\nzz\n", &size), -1);
  CHECK_INT (fexec (k, "foobar bar\n", &size), 0);
  /* The preceding byte is on the previous line (the eol is not a word
     constituent).  */
  CHECK_INT (fexec (k, "xx\nbar\n", &size), 3);
  CHECK_INT (size, 4);
}

TEST (kwsearch_Fexecute_words_icase)
{
  setup ("C.UTF-8", true, true, false, '\n');
  struct kwsearch *k = fcomp ("Foo");
  idx_t size;
  CHECK_INT (fexec (k, "FOOD\nthe fOO.\n", &size), 5);
}

/* ---- non-UTF-8 multibyte: the match must start on a character ---- */

TEST (kwsearch_Fexecute_rejects_match_inside_character)
{
  use_mb_locale ();
  match_icase = match_words = match_lines = false;
  eolbyte = '\n';
  struct kwsearch *k = fcomp ("A");
  idx_t size;
  /* 0x81 0x41 is one character whose second byte is 'A'.  */
  CHECK_INT (fexec (k, "\x81\x41\n", &size), -1);
  CHECK_INT (fexec (k, "\x81\x41" "A\n", &size), 0);
  CHECK_INT (size, 4);
  CHECK_INT (fexec (k, "\x81\x41\nA\n", &size), 3);
  /* With a start pointer: the real 'A' only.  */
  CHECK_INT (fexec_at (k, "\x81\x41x\x81\x41" "A\n", 0, &size), 5);
  CHECK_INT (size, 1);
}

TEST (kwsearch_Fexecute_words_non_utf8_multibyte)
{
  use_mb_locale ();
  match_icase = match_lines = false;
  match_words = true;
  eolbyte = '\n';
  idx_t size;
  /* "D" after the ideograph 0x81 0x41: the preceding character is a word
     character (the byte 'A' says nothing).  After HORIZONTAL BAR (0xA8 0x44)
     it is not.  The previous character is found through mbclen.  */
  struct kwsearch *k = fcomp ("D");
  CHECK_INT (fexec (k, "\x81\x41" "D\n", &size), -1);
  CHECK_INT (fexec (k, "\xa8\x44" "D\n", &size), 0);
  CHECK_INT (size, 4);
  /* A byte 'D' that is itself a trail byte never matches.  */
  CHECK_INT (fexec (k, "\xa8\x44\n", &size), -1);
  /* An ideograph after the match is a word character.  */
  CHECK_INT (fexec (k, "D\x81\x41\n-D-\n", &size), 4);
  CHECK_INT (size, 4);
}

/* In a non-UTF-8 multibyte locale Fexecute asks kwsexec for the leftmost
   longest match even without -w or -o (mb_check makes LONGEST true): the
   first match to end, "A" inside the character 0x81 0x41, would be rejected
   and the search would resume after that character, missing the valid
   longer match "\x81AB" that starts before it.  */
TEST (kwsearch_Fexecute_non_utf8_multibyte_prefers_leftmost_longest)
{
  use_mb_locale ();
  match_icase = match_words = match_lines = false;
  eolbyte = '\n';
  struct kwsearch *k = fcomp ("\x81\x41" "B\nA");
  idx_t size;
  CHECK_INT (fexec (k, "\x81\x41" "B\n", &size), 0);
  CHECK_INT (size, 4);
  CHECK_INT (fexec (k, "q\n\x81\x41" "Bz\n", &size), 2);
  CHECK_INT (size, 5);
}

/* -w in a non-UTF-8 multibyte locale, a match at the very start of the
   buffer: mb_goback returns at once there (CUR is not after MB_START) and
   leaves MBCLEN 0, so the preceding character is the eol byte before the
   buffer, not the match's own first character.  */
TEST (kwsearch_Fexecute_words_non_utf8_multibyte_buffer_start)
{
  use_mb_locale ();
  match_icase = match_lines = false;
  match_words = true;
  eolbyte = '\n';
  idx_t size;
  struct kwsearch *k = fcomp ("D");
  CHECK_INT (fexec (k, "D-\n", &size), 0);
  CHECK_INT (size, 3);
  k = fcomp ("\x81\x41");
  CHECK_INT (fexec (k, "\x81\x41 \n", &size), 0);
  CHECK_INT (size, 4);
}

/* The shorter-match retry of -w (multibyte locales) accepts only a shorter
   keyword that starts at the same place: in "a-xyzq" the longest match
   "a-xyz" is followed by 'q', and the shorter keyword "x" found inside it at
   offset 2 must not be taken as a match of length 1 at offset 0 (which
   would be followed by '-' and so look like a word).  */
TEST (kwsearch_Fexecute_words_shorter_match_must_start_at_match)
{
  setup ("C.UTF-8", false, true, false, '\n');
  struct kwsearch *k = fcomp ("a-xyz\nx");
  idx_t size;
  CHECK_INT (fexec (k, "a-xyzq\n", &size), -1);
  CHECK_INT (fexec (k, "a-xyzq\nx\n", &size), 7);
  CHECK_INT (size, 2);
}

/* -x and -w together with a start pointer (-o, --color): the match is the
   line without its end-of-line byte (unlike EGexecute, see
   test_dfasearch_execute.c).  GNU grep 3.12 prints "ab" once for
   echo ab | LC_ALL=C.UTF-8 grep -xwoF ab.  */
TEST (kwsearch_Fexecute_lines_and_words_start_ptr)
{
  setup ("C.UTF-8", false, true, true, '\n');
  struct kwsearch *k = fcomp ("ab\ncd");
  idx_t size;
  CHECK_INT (fexec_at (k, "ab\n", 0, &size), 0);
  CHECK_INT (size, 2);
  CHECK_INT (fexec_at (k, "abc\n", 0, &size), -1);
  /* Without a start pointer: the whole line with its eol.  */
  CHECK_INT (fexec (k, "x\ncd\n", &size), 2);
  CHECK_INT (size, 3);
}

/* ---- comparison with a naive reference ---- */

static bool
is_word (unsigned char c)
{
  return c == '_' || isalnum (c);
}

static bool
eq (char const *a, char const *b, idx_t n, bool icase)
{
  for (idx_t i = 0; i < n; i++)
    if (icase ? toupper ((unsigned char) a[i]) != toupper ((unsigned char) b[i])
        : a[i] != b[i])
      return false;
  return true;
}

/* Longest pattern occurring at S in LINE[0..LEN) that satisfies -w/-x, or -1. */
static idx_t
ref_at (char **pats, int np, char const *line, idx_t len, idx_t s,
        bool icase, bool words, bool lines, bool check_prev)
{
  idx_t best = -1;
  for (int i = 0; i < np; i++)
    {
      idx_t pl = strlen (pats[i]);
      if (len - s < pl || !eq (line + s, pats[i], pl, icase))
        continue;
      if (lines && (s != 0 || pl != len))
        continue;
      if (words && ((check_prev && s && is_word (line[s - 1]))
                    || (s + pl < len && is_word (line[s + pl]))))
        continue;
      if (best < pl)
        best = pl;
    }
  return best;
}

static void
fuzz (char const *locale, int seed, int rounds, bool icase, bool words,
      bool lines)
{
  static char const alpha[] = "aAb_ -";
  rng_seed (seed);
  for (int round = 0; round < rounds; round++)
    {
      setup (locale, icase, words, lines, '\n');
      int np = 1 + rng_below (4);
      char *pats[4];
      char joined[64] = "";
      for (int i = 0; i < np; i++)
        {
          int pl = rng_below (4);
          pats[i] = calloc (8, 1);
          for (int j = 0; j < pl; j++)
            pats[i][j] = alpha[rng_below (sizeof alpha - 1)];
          if (i)
            strcat (joined, "\n");
          strcat (joined, pats[i]);
        }
      struct kwsearch *k = fcomp (joined);
      char text[256];
      idx_t tlen = 0;
      int nlines = 1 + rng_below (6);
      idx_t starts[8];
      for (int l = 0; l < nlines; l++)
        {
          starts[l] = tlen;
          int ll = rng_below (9);
          for (int j = 0; j < ll; j++)
            text[tlen++] = alpha[rng_below (sizeof alpha - 1)];
          text[tlen++] = '\n';
        }
      starts[nlines] = tlen;
      bool hit[8];
      exec_lines (Fexecute, k, text, tlen, '\n', hit, 8);
      for (int l = 0; l < nlines; l++)
        {
          char const *line = text + starts[l];
          idx_t len = starts[l + 1] - starts[l] - 1;
          bool want = false;
          for (idx_t s = 0; s <= len && !want; s++)
            want = 0 <= ref_at (pats, np, line, len, s, icase, words, lines,
                                true);
          if (hit[l] != want)
            UNIT_FAIL ("%s seed %d round %d: patterns \"%s\", line \"%.*s\": "
                       "matched %d, expected %d", locale, seed, round, joined,
                       (int) len, line, hit[l], want);
          /* -o: leftmost-longest nonempty matches, left to right.  The
             character before the point where each search starts is not
             checked for -w (see the XFAIL tests above).  */
          idx_t got[16][2];
          int ng = exec_only (Fexecute, k, line, len + 1, got, 16);
          int nw = 0;
          for (idx_t s = 0, cur = 0; s < len; )
            {
              idx_t m = ref_at (pats, np, line, len, s, icase, words, lines,
                                s != cur);
              if (m == 0)
                cur = s + 1;
              if (m <= 0)
                {
                  s++;
                  continue;
                }
              if (nw < ng && (got[nw][0] != s || got[nw][1] != m))
                UNIT_FAIL ("%s seed %d round %d: patterns \"%s\", line "
                           "\"%.*s\": -o match %d is [%td,+%td), expected "
                           "[%td,+%td)", locale, seed, round, joined, (int) len,
                           line, nw, (ptrdiff_t) got[nw][0],
                           (ptrdiff_t) got[nw][1], (ptrdiff_t) s, (ptrdiff_t) m);
              nw++;
              s += m;
              cur = s;
            }
          if (ng != nw)
            UNIT_FAIL ("%s seed %d round %d: patterns \"%s\", line \"%.*s\": "
                       "%d -o matches, expected %d; first [%td,+%td) last "
                       "[%td,+%td)", locale, seed, round, joined,
                       (int) len, line, ng, nw, (ptrdiff_t) got[0][0],
                       (ptrdiff_t) got[0][1], (ptrdiff_t) got[ng - 1][0],
                       (ptrdiff_t) got[ng - 1][1]);
        }
    }
}

TEST (kwsearch_Fexecute_matches_reference_plain)
{
  fuzz ("C", 11, 400, false, false, false);
  fuzz ("C", 12, 400, true, false, false);
  fuzz ("C.UTF-8", 13, 400, false, false, false);
}

TEST (kwsearch_Fexecute_matches_reference_lines)
{
  fuzz ("C", 21, 400, false, false, true);
  fuzz ("C.UTF-8", 22, 400, true, false, true);
}

TEST (kwsearch_Fexecute_matches_reference_words)
{
  fuzz ("C", 31, 600, false, true, false);
  fuzz ("C", 32, 600, true, true, false);
  fuzz ("C.UTF-8", 33, 600, false, true, false);
  fuzz ("C.UTF-8", 34, 600, true, true, false);
}
