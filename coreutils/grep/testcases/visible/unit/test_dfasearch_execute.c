/* src/dfasearch.c: EGexecute.  The kwset prefilter (exact and inexact must
   strings, anchored ones, how far the DFA is then run), the superset DFA, the
   DFA itself, the regex fallback for back-references, -x and -w (with the
   shorter-match and look-further loops), the exact leftmost-longest search
   for -o/--color, -z, and the non-UTF-8 multibyte check; then a comparison
   with glibc's regex over pseudo-random -G and -E patterns and lines.  */
#include "dfasearch.c"
#include "unit.h"
#include "test_matchers_util.h"
#include "exitfail.h"
#include <sys/resource.h>

SIGNATURE (EGexecute, ptrdiff_t, void *, const char *, idx_t, idx_t *, const char *);

static void
setup (char const *locale, bool icase, bool words, bool lines, char eol)
{
  use_locale (locale);
  match_icase = icase;
  match_words = words;
  match_lines = lines;
  eolbyte = eol;
}

static struct dfa_comp *
gcomp (char const *pat, reg_syntax_t syntax, bool exact)
{
  idx_t len = strlen (pat);
  return GEAcompile (mkpat (pat, len), len, syntax, exact);
}

static ptrdiff_t
gexec (void *dc, char const *text, idx_t *size)
{
  idx_t len = strlen (text);
  return EGexecute (dc, mkbuf_eol (text, len, eolbyte), len, size, NULL);
}

static ptrdiff_t
gexec_at (void *dc, char const *line, idx_t start, idx_t *size)
{
  idx_t len = strlen (line);
  char *buf = mkbuf_eol (line, len, eolbyte);
  return EGexecute (dc, buf, len, size, buf + start);
}

/* ---- kwset prefilter ---- */

TEST (dfasearch_EGexecute_exact_kwset_match)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("needle", RE_SYNTAX_GREP, false);
  CHECK_INT (dc->kwset_exact_matches, 1);
  idx_t size;
  CHECK_INT (gexec (dc, "hay\nthe needle\nx\n", &size), 4);
  CHECK_INT (size, 11);
  CHECK_INT (gexec (dc, "hay\nneedl\n", &size), -1);     /* kwset says no */
  CHECK_INT (gexec (dc, "needle\n", &size), 0);
  CHECK_INT (size, 7);
}

TEST (dfasearch_EGexecute_anchored_kwset_match)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("^ab", RE_SYNTAX_GREP, false);
  CHECK (dc->begline);
  idx_t size;
  /* The kwset searches from the eol byte before the buffer.  */
  CHECK_INT (gexec (dc, "ab\n", &size), 0);
  CHECK_INT (size, 3);
  CHECK_INT (gexec (dc, "xab\nab\n", &size), 4);
  CHECK_INT (gexec (dc, "xab\n", &size), -1);
  dc = gcomp ("ab$", RE_SYNTAX_GREP, false);
  CHECK_INT (gexec (dc, "abx\nzab\n", &size), 4);
  CHECK_INT (size, 4);
}

TEST (dfasearch_EGexecute_inexact_kwset_then_dfa)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("x.*bcd", RE_SYNTAX_GREP, false);
  CHECK (dc->kwset && dc->kwset_exact_matches == 0);
  CHECK (dfaisfast (dc->dfa));
  idx_t size;
  /* The must string occurs on a line the DFA rejects, then on one it
     accepts.  */
  CHECK_INT (gexec (dc, "bcd\nqq xzbcd\n", &size), 4);
  CHECK_INT (size, 9);
  CHECK_INT (gexec (dc, "bcd\nbcdx\n", &size), -1);
}

TEST (dfasearch_EGexecute_dfa_window_after_kwset_match)
{
  /* After an inexact kwset match the DFA runs to the end of that line when
     the match is far from where the search began; otherwise, when the DFA
     is fast, over a window of about 4 * MAX (16, match - line start) bytes,
     or to the end of the buffer if that is closer.  */
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("x.*bcd", RE_SYNTAX_GREP, false);
  idx_t size;
  char text[4096];
  /* Far: 300 short lines first.  */
  text[0] = '\0';
  for (int i = 0; i < 300; i++)
    strcat (text, "l\n");
  strcat (text, "xbcd\n");
  CHECK_INT (gexec (dc, text, &size), 600);
  CHECK_INT (size, 5);
  /* Near the start of a long buffer: the window ends at a later line.  */
  strcpy (text, "bcd\n");
  for (int i = 0; i < 100; i++)
    strcat (text, "zzzz\n");
  strcat (text, "x bcd\n");
  CHECK_INT (gexec (dc, text, &size), 504);
  CHECK_INT (size, 6);
  /* Near the start of a short buffer: the window is the whole buffer.  */
  CHECK_INT (gexec (dc, "bcd\nq\nxbcd\n", &size), 6);
  CHECK_INT (gexec (dc, "bcd\nq\n", &size), -1);
}

TEST (dfasearch_EGexecute_multibyte_dfa_non_utf8)
{
  /* In a non-UTF-8 multibyte locale the DFA runs in multibyte mode behind a
     single-byte superset DFA (dfaexec_mb); an inexact kwset hit, then the
     superset, then the DFA.  In such a locale the DFA is not "fast" unless
     it has a superset; with a must string it always has one, so the
     !dfafast arm of EGexecute's window choice cannot be reached.  */
  use_mb_locale ();
  match_icase = match_words = match_lines = false;
  eolbyte = '\n';
  struct dfa_comp *dc = gcomp ("ab*cd", RE_SYNTAX_GREP, false);
  CHECK (dfasuperset (dc->dfa) != NULL);
  CHECK (dfaisfast (dc->dfa));
  CHECK (dc->kwset && !dc->kwset_exact_matches);
  idx_t size;
  CHECK_INT (gexec (dc, "cd\nabbcd\n", &size), 3);
  CHECK_INT (size, 6);
  CHECK_INT (gexec (dc, "cd\nxcd\n", &size), -1);
  /* "." alone: no superset, no kwset, a slow multibyte DFA.  It matches a
     whole two-byte character, but not an encoding error.  */
  dc = gcomp ("^.$", RE_SYNTAX_GREP, false);
  CHECK (!dfaisfast (dc->dfa));
  CHECK_INT (gexec (dc, "\xff\n\x81\x41\n", &size), 2);
  CHECK_INT (size, 3);
}

TEST (dfasearch_EGexecute_exact_kwset_match_inside_character)
{
  /* GBK: 'A' (0x41) is also the second byte of 0x81 0x41.  A kwset hit on
     that byte is no match; the DFA resumes at the next character.  */
  use_mb_locale ();
  match_icase = match_words = match_lines = false;
  eolbyte = '\n';
  struct dfa_comp *dc = gcomp ("A", RE_SYNTAX_GREP, false);
  CHECK_INT (dc->kwset_exact_matches, 1);
  idx_t size;
  CHECK_INT (gexec (dc, "\x81\x41\n", &size), -1);
  CHECK_INT (gexec (dc, "\x81\x41" "A\n", &size), 0);
  CHECK_INT (size, 4);
  CHECK_INT (gexec (dc, "\x81\x41\nxA\n", &size), 3);
  CHECK_INT (gexec (dc, "zA\n", &size), 0);              /* a real 'A' */
  /* The second line's hit is checked from that line's start.  */
  CHECK_INT (gexec (dc, "q\n\x81\x41\x81\x41" "A\n", &size), 2);
  CHECK_INT (size, 6);
}

/* ---- superset DFA ---- */

TEST (dfasearch_EGexecute_superset_with_backref)
{
  /* A back-reference: the superset DFA (with the back-reference relaxed)
     filters lines, then regex decides.  */
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("\\(a\\)\\1x", RE_SYNTAX_GREP, false);
  CHECK (dfasuperset (dc->dfa) != NULL);
  idx_t size;
  CHECK_INT (gexec (dc, "abx\nq\naax\n", &size), 6);
  CHECK_INT (size, 4);
  CHECK_INT (gexec (dc, "abx\nzz\n", &size), -1);         /* superset: no */
  CHECK_INT (gexec (dc, "abax\nbbx\n", &size), -1);       /* regex: no */
}

TEST (dfasearch_EGexecute_superset_finds_later_line)
{
  /* No must string, and a superset: its match on a later line narrows the
     DFA's search to that line (count != 0).  */
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("\\([ab]\\)\\1", RE_SYNTAX_GREP, false);
  CHECK (dc->kwset == NULL);
  CHECK (dfasuperset (dc->dfa) != NULL);
  idx_t size;
  CHECK_INT (gexec (dc, "x\ny\nab\nbb\n", &size), 7);
  CHECK_INT (size, 3);
}

TEST (dfasearch_EGexecute_utf8_multibyte_set)
{
  /* UTF-8 with a multibyte bracket: superset plus the multibyte DFA.  */
  setup ("C.UTF-8", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("[^a]x", RE_SYNTAX_GREP, false);
  CHECK (dfasuperset (dc->dfa) != NULL);
  CHECK (!dfasupported (dc->dfa));
  idx_t size;
  CHECK_INT (gexec (dc, "ax\nqq\n\xc3\xb6x\n", &size), 6);
  CHECK_INT (size, 4);
  CHECK_INT (gexec (dc, "ax\naax\n", &size), -1);
}

/* ---- DFA without kwset ---- */

TEST (dfasearch_EGexecute_dfa_only)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("a|b", RE_SYNTAX_EGREP, false);
  CHECK (dc->kwset == NULL);
  idx_t size;
  CHECK_INT (gexec (dc, "x\ny\nzb\n", &size), 4);
  CHECK_INT (size, 3);
  CHECK_INT (gexec (dc, "x\ny\n", &size), -1);
}

TEST (dfasearch_EGexecute_empty_pattern)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("", RE_SYNTAX_GREP, false);
  idx_t size;
  CHECK_INT (gexec (dc, "abc\n", &size), 0);
  CHECK_INT (size, 4);
  /* grep's skip_empty_lines probe.  */
  char eolbytes[3] = { 0, '\n', 0 };
  CHECK_INT (EGexecute (dc, eolbytes + 1, 1, &size, NULL), 0);
  /* An empty buffer.  */
  CHECK_INT (EGexecute (dc, eolbytes + 1, 0, &size, NULL), -1);
}

TEST (dfasearch_EGexecute_nul_eol)
{
  setup ("C", false, false, false, '\0');
  struct dfa_comp *dc = gcomp ("^b", RE_SYNTAX_GREP, false);
  char text[] = "ab\0b\nc\0";
  idx_t size;
  CHECK_INT (EGexecute (dc, mkbuf_eol (text, 7, '\0'), 7, &size, NULL), 3);
  CHECK_INT (size, 4);
}

/* ---- regex: back-references, several patterns ---- */

TEST (dfasearch_EGexecute_backref_lines)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("\\(ab*\\)c\\1", RE_SYNTAX_GREP, false);
  idx_t size;
  CHECK_INT (gexec (dc, "abcab\n", &size), 0);
  CHECK_INT (gexec (dc, "abbcab\nabbcabb\n", &size), 7);
  CHECK_INT (size, 8);
}

TEST (dfasearch_EGexecute_several_regex_patterns)
{
  setup ("C", false, false, false, '\n');
  /* Each pattern is tried in turn on the candidate line.  */
  struct dfa_comp *dc = gcomp ("\\(x\\)\\1\nq\n\\(y\\)\\1", RE_SYNTAX_GREP, false);
  CHECK_INT (dc->pcount, 3);
  idx_t size;
  CHECK_INT (gexec (dc, "xy\nyy\n", &size), 3);
  CHECK_INT (gexec (dc, "xy\nq\n", &size), 3);
  CHECK_INT (gexec (dc, "xy\nyx\n", &size), -1);
}

/* ---- -x ---- */

TEST (dfasearch_EGexecute_match_lines)
{
  setup ("C", false, false, true, '\n');
  struct dfa_comp *dc = gcomp ("a*b", RE_SYNTAX_GREP, false);
  idx_t size;
  CHECK_INT (gexec (dc, "aab\n", &size), 0);
  CHECK_INT (gexec (dc, "xaab\naabx\nb\n", &size), 10);
  CHECK_INT (size, 2);
  /* Through regex (a back-reference): only a whole-line match counts.  */
  dc = gcomp ("\\(a\\)\\1", RE_SYNTAX_GREP, false);
  CHECK_INT (gexec (dc, "aab\nbaa\naa\n", &size), 8);
  CHECK_INT (size, 3);
  CHECK_INT (gexec (dc, "aaa\n", &size), -1);
}

TEST (dfasearch_EGexecute_match_lines_start_ptr)
{
  setup ("C", false, false, true, '\n');
  struct dfa_comp *dc = gcomp ("ab|abc", RE_SYNTAX_EGREP, true);
  idx_t size;
  CHECK_INT (gexec_at (dc, "abc\n", 0, &size), 0);
  CHECK_INT (size, 3);
  /* With a start pointer and no -w, EGexecute takes the leftmost-longest
     regex match without checking -x: grep only asks this for lines that
     already matched as a whole, where that match is the whole line.  */
  CHECK_INT (gexec_at (dc, "abcd\n", 0, &size), 0);
  CHECK_INT (size, 3);
  CHECK_INT (gexec (dc, "abcd\n", &size), -1);
}

/* ---- -w ---- */

TEST (dfasearch_EGexecute_match_words)
{
  setup ("C", false, true, false, '\n');
  struct dfa_comp *dc = gcomp ("foo", RE_SYNTAX_GREP, false);
  idx_t size;
  CHECK_INT (gexec (dc, "foobar\nbarfoo\nx foo-\n", &size), 14);
  CHECK_INT (size, 7);
  CHECK_INT (gexec (dc, "_foo\nfoo9\n", &size), -1);
}

TEST (dfasearch_EGexecute_match_words_regex_loop)
{
  /* With a back-reference, -w goes through regex: first the leftmost
     match; if it is no word, shorter matches at the same place, then
     matches further on.  */
  setup ("C", false, true, false, '\n');
  idx_t size;
  /* Shorter at the same place: "aa" in "aaa"... "aab": longest "aa"+"b"? */
  struct dfa_comp *dc = gcomp ("\\(a\\)\\1b*", RE_SYNTAX_GREP, false);
  CHECK_INT (gexec (dc, "aabc\n", &size), -1);
  CHECK_INT (gexec (dc, "aabc aab\n", &size), 0);
  CHECK_INT (gexec (dc, "x-aab-\n", &size), 0);
  /* Shorter matches at the same place: "aa-b" and "aa-" are followed by a
     word character, "aa" is not.  */
  dc = gcomp ("\\(a\\)\\1-*b*", RE_SYNTAX_GREP, false);
  CHECK_INT (gexec (dc, "aa-bc\n", &size), 0);
  CHECK_INT (gexec (dc, "baa-\n", &size), -1);
  /* Further on: the first occurrence is inside a word, a later one not.  */
  dc = gcomp ("\\(o\\)\\1", RE_SYNTAX_GREP, false);
  CHECK_INT (gexec (dc, "foo oo\n", &size), 0);
  CHECK_INT (gexec (dc, "foo boo\n", &size), -1);
  /* The match reaches the end of the line ("match == end - 1").  */
  dc = gcomp ("\\(z\\)\\1*", RE_SYNTAX_GREP, false);
  CHECK_INT (gexec (dc, "az\n", &size), -1);
  /* An empty match can be a word at a non-word position.  */
  dc = gcomp ("\\(\\)\\1", RE_SYNTAX_GREP, false);
  CHECK_INT (gexec (dc, "ab\n", &size), -1);
  CHECK_INT (gexec (dc, "a b\n", &size), -1);
  CHECK_INT (gexec (dc, "-\n", &size), 0);
}

TEST (dfasearch_EGexecute_match_words_start_ptr)
{
  setup ("C", false, true, false, '\n');
  struct dfa_comp *dc = gcomp ("ab|abc", RE_SYNTAX_EGREP, true);
  idx_t size;
  CHECK_INT (gexec_at (dc, "abcd abc ab\n", 0, &size), 5);
  CHECK_INT (size, 3);
  CHECK_INT (gexec_at (dc, "abcd abc ab\n", 8, &size), 9);
  CHECK_INT (size, 2);
  CHECK_INT (gexec_at (dc, "abcd\n", 0, &size), -1);
  /* The character before START_PTR is looked at (unlike Fexecute).  */
  CHECK_INT (gexec_at (dc, "xab\n", 1, &size), -1);
}

/* EGexecute's -w loop, after the leftmost match at MATCH is not a word,
   tries shorter matches anchored there with
     re_match (pattern, beg, match + len - ptr, match - beg, regs)
   (dfasearch.c:538-540).  The string size should be MATCH + LEN - BEG; with
   a START_PTR past the line start (-o or --color after a first match) PTR >
   BEG, the string is cut short by PTR - BEG bytes, so the shorter match is
   not found.  GNU grep 3.12: printf 'ab ab-cd\n' | grep -oEw 'ab|ab-c'
   prints "ab" once, although the second "ab" (followed by '-') is a word,
   as printf 'ab-cd\n' | grep -oEw 'ab|ab-c' and grep -oPw show.  */
TEST_XFAIL (dfasearch_EGexecute_words_shorter_match_after_start_ptr,
            "src/dfasearch.c:538-540: re_match size is match + len - ptr, not "
            "match + len - beg, so -o/--color miss shorter -w matches after "
            "the first match on a line")
{
  setup ("C", false, true, false, '\n');
  struct dfa_comp *dc = gcomp ("ab|ab-c", RE_SYNTAX_EGREP, true);
  idx_t size;
  CHECK_INT (gexec_at (dc, "ab-cd\n", 0, &size), 0);     /* from the start: ok */
  CHECK_INT (size, 2);
  CHECK_INT (gexec_at (dc, "ab ab-cd\n", 0, &size), 0);
  CHECK_INT (size, 2);
  CHECK_INT (gexec_at (dc, "ab ab-cd\n", 2, &size), 3);
  CHECK_INT (size, 2);
}

/* With -w, when the longest match at a position is not a word, EGexecute's
   regex loop tries shorter matches there, but takes one only if
   re_match returned a positive length ("if (0 < shorter_len)",
   dfasearch.c:544): an empty match is treated as no match.  So an empty
   match that is a word (at the line start, before a non-word character) is
   missed whenever the regex loop decides -w: in every multibyte locale,
   where the DFA cannot run the -w wrapper, and with back-references.  The
   DFA alone gets it right.  GNU grep 3.12:
     printf -- '-a\n' | LC_ALL=C grep -Ew '^.?'        matches
     printf -- '-a\n' | LC_ALL=C.UTF-8 grep -Ew '^.?'  does not
     printf -- '-a\n' | grep -Pw '^.?'                 matches (both)  */
TEST_XFAIL (dfasearch_EGexecute_words_empty_shorter_match_utf8,
            "src/dfasearch.c:544: an empty shorter match (re_match == 0) is "
            "never accepted by the -w loop")
{
  setup ("C", false, true, false, '\n');
  idx_t size;
  CHECK_INT (gexec (gcomp ("^.?", RE_SYNTAX_EGREP, false), "-a\n", &size), 0);
  setup ("C.UTF-8", false, true, false, '\n');
  CHECK_INT (gexec (gcomp ("^.?", RE_SYNTAX_EGREP, false), "-a\n", &size), 0);
}

TEST_XFAIL (dfasearch_EGexecute_words_empty_shorter_match_backref,
            "src/dfasearch.c:544: an empty shorter match (re_match == 0) is "
            "never accepted by the -w loop")
{
  setup ("C", false, true, false, '\n');
  idx_t size;
  struct dfa_comp *dc = gcomp ("^\\(.\\)\\{0,1\\}\\(\\)\\2", RE_SYNTAX_GREP, false);
  CHECK_INT (gexec (dc, "-a\n", &size), 0);
}

/* ---- exact matches for -o / --color ---- */

TEST (dfasearch_EGexecute_start_ptr_leftmost_longest)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("b+\nab", RE_SYNTAX_EGREP, true);
  idx_t size;
  CHECK_INT (gexec_at (dc, "xabbby\n", 0, &size), 1);
  CHECK_INT (size, 2);                     /* "ab" starts first */
  CHECK_INT (gexec_at (dc, "xabbby\n", 2, &size), 2);
  CHECK_INT (size, 3);
  CHECK_INT (gexec_at (dc, "xabbby\n", 5, &size), -1);
}

TEST (dfasearch_EGexecute_start_ptr_best_over_patterns)
{
  /* Back-references make separate regexes: the best match over all of
     them is leftmost, then longest; a later-starting one is skipped.  */
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("\\(c\\)\\1\nb\n\\(b\\)\\1\\1", RE_SYNTAX_GREP, true);
  CHECK (dc->pcount >= 3);
  idx_t size;
  CHECK_INT (gexec_at (dc, "abbbcc\n", 0, &size), 1);
  CHECK_INT (size, 3);
  CHECK_INT (gexec_at (dc, "abbbcc\n", 4, &size), 4);
  CHECK_INT (size, 2);
  CHECK_INT (gexec_at (dc, "abcc\n", 0, &size), 1);
  CHECK_INT (size, 1);
  CHECK_INT (gexec_at (dc, "a\n", 0, &size), -1);
}

TEST (dfasearch_EGexecute_start_ptr_anchors)
{
  /* "^" matches only at the real line start, even from START_PTR.  */
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("^a", RE_SYNTAX_GREP, true);
  idx_t size;
  CHECK_INT (gexec_at (dc, "aa\n", 0, &size), 0);
  CHECK_INT (gexec_at (dc, "aa\n", 1, &size), -1);
  dc = gcomp ("a$", RE_SYNTAX_GREP, true);
  CHECK_INT (gexec_at (dc, "aa\n", 0, &size), 1);
}

/* -x -w with a start pointer (-o, --color) and a whole-line regex match:
   EGexecute returns MATCH = START_PTR and LEN = END - START_PTR.  */
TEST (dfasearch_EGexecute_lines_and_words_start_ptr_offset)
{
  setup ("C", false, true, true, '\n');
  struct dfa_comp *dc = gcomp ("b", RE_SYNTAX_GREP, true);
  idx_t size;
  /* From offset 1 the rest of the line "b" is a whole-"line" match: the
     offset is START_PTR's, not the line start's.  */
  CHECK_INT (gexec_at (dc, "ab\n", 1, &size), 1);
  CHECK_INT (gexec_at (dc, "ab\n", 0, &size), -1);
}

/* With -x and -w together, the exact match EGexecute returns for -o and
   --color runs through the end-of-line byte ("len = end - ptr",
   dfasearch.c:516, where END is just past the eol), so grep prints an extra
   empty line per match.  GNU grep 3.12, LC_ALL=C:
     echo ab | grep -xwo ab            prints "ab\n\n"
     echo ab | grep -xo ab             prints "ab\n"
     echo ab | LC_ALL=C.UTF-8 grep -xwoF ab   prints "ab\n" (Fexecute)
     echo ab | grep -xwoP ab           prints "ab\n"  */
TEST_XFAIL (dfasearch_EGexecute_lines_and_words_start_ptr_includes_eol,
            "src/dfasearch.c:512-517: with -x and -w and a start pointer the "
            "match length is END - PTR, which includes the end-of-line byte, "
            "so grep -xwo prints an extra empty line")
{
  setup ("C", false, true, true, '\n');
  struct dfa_comp *dc = gcomp ("ab", RE_SYNTAX_GREP, true);
  idx_t size;
  CHECK_INT (gexec_at (dc, "ab\n", 0, &size), 0);
  CHECK_INT (size, 2);
}

/* -z: records end in NUL, so the regex must not treat a newline inside a
   record as a line boundary (newline_anchor = eolbyte == '\n').  GNU grep
   3.12: printf 'a\nbc\0' | grep -ozE '^b|c' prints "c".  */
TEST (dfasearch_EGexecute_nul_eol_start_ptr_newline_not_anchor)
{
  setup ("C", false, false, false, '\0');
  struct dfa_comp *dc = gcomp ("^b|c", RE_SYNTAX_EGREP, true);
  char *buf = mkbuf_eol ("a\nbc\0", 5, '\0');
  idx_t size;
  CHECK_INT (EGexecute (dc, buf, 5, &size, NULL), 0);
  CHECK_INT (size, 5);
  CHECK_INT (EGexecute (dc, buf, 5, &size, buf), 3);
  CHECK_INT (size, 1);
  /* With '\n' as the eol the same regex anchors after a newline.  */
  setup ("C", false, false, false, '\n');
  dc = gcomp ("^b|c", RE_SYNTAX_EGREP, true);
  CHECK_INT (gexec_at (dc, "a\nbc\n", 0, &size), 2);
  CHECK_INT (size, 1);
}

/* The -w regex loop retries shorter matches with NOT_EOL set, so a "$" in
   the pattern cannot match at the truncated end.  For \(a\)\1\($\|-\) on
   "aa-b" the longest match "aa-" is followed by 'b'; the shorter "aa" would
   only match with "$" at the cut, so the line has no word match.  GNU grep
   3.12: printf 'aa-b\n' | grep -w '\(a\)\1\($\|-\)' prints nothing.  */
TEST (dfasearch_EGexecute_words_shorter_match_not_eol)
{
  setup ("C", false, true, false, '\n');
  struct dfa_comp *dc = gcomp ("\\(a\\)\\1\\($\\|-\\)", RE_SYNTAX_GREP, false);
  idx_t size;
  CHECK_INT (gexec (dc, "aa-b\n", &size), -1);
  CHECK_INT (gexec (dc, "aa-b\naa\n", &size), 5);
  CHECK_INT (size, 3);
}

/* A superset DFA (here for a negated bracket in a UTF-8 locale) whose only
   "match" is the empty line after the window's last newline (dfaexec
   returns END) is no match.  */
TEST (dfasearch_EGexecute_superset_match_at_window_end)
{
  setup ("C.UTF-8", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("^\\([^a]x\\)*$", RE_SYNTAX_GREP, false);
  CHECK (dfasuperset (dc->dfa) != NULL);
  CHECK (dc->kwset == NULL);
  idx_t size;
  CHECK_INT (gexec (dc, "ab\n", &size), -1);
  CHECK_INT (gexec (dc, "ab\ncd\n", &size), -1);
  CHECK_INT (gexec (dc, "ab\n\ncd\n", &size), 3);
  CHECK_INT (size, 1);
  CHECK_INT (gexec (dc, "ab\n\xc3\xa9x\n", &size), 3);
  CHECK_INT (size, 4);
}

/* A "line" longer than regoff_t can address makes the regex fallback die
   as if out of memory, before regex reads anything: a start pointer and a
   size past INT_MAX on a small buffer are enough (nothing is read).  */
TEST (dfasearch_EGexecute_line_too_long_for_regex_dies)
{
  setup ("C", false, false, false, '\n');
  exit_failure = EXIT_TROUBLE;
  struct dfa_comp *dc = gcomp ("a", RE_SYNTAX_GREP, true);
  char *buf = mkbuf ("a\n", 2);
  idx_t size;
  idx_t huge = (idx_t) INT_MAX + 2;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"),
                              EGexecute (dc, buf, huge, &size, buf)));
  CHECK_STR (read_file ("err"), "grep: memory exhausted\n");
  /* One byte less fits.  */
  CHECK_INT (EGexecute (dc, buf, 2, &size, buf), 0);
}

TEST (dfasearch_EGexecute_icase)
{
  setup ("C", true, false, false, '\n');
  struct dfa_comp *dc = gcomp ("hello", RE_SYNTAX_GREP, true);
  idx_t size;
  CHECK_INT (gexec (dc, "x\nsay HeLLo\n", &size), 2);
  CHECK_INT (gexec_at (dc, "say HeLLo\n", 0, &size), 4);
  CHECK_INT (size, 5);
  setup ("C.UTF-8", true, false, false, '\n');
  dc = gcomp ("\xc3\xa9t\xc3\xa9", RE_SYNTAX_GREP, false);
  CHECK_INT (gexec (dc, "\xc3\x89T\xc3\x89\n", &size), 0);
}

/* regex running out of memory (re_search returns -2) is fatal: grep's
   "memory exhausted".  For a pattern with a back-reference, glibc's matcher
   keeps a state log of 8 bytes per input byte it has scanned; ".*" makes it
   scan a 32 MiB line, which fails under a tight address-space limit.  */
static long
vm_size_bytes (void)
{
  char *status = read_file ("/proc/self/status");
  char *p = status ? strstr (status, "VmSize:") : NULL;
  return p ? strtol (p + 7, NULL, 10) * 1024 : -1;
}

TEST (dfasearch_EGexecute_regex_out_of_memory_dies)
{
  setup ("C", false, false, false, '\n');
  exit_failure = EXIT_TROUBLE;             /* as grep's main sets it */
  struct dfa_comp *dc = gcomp ("\\(a\\).*\\1x", RE_SYNTAX_GREP, false);
  idx_t n = 32 << 20;
  char *text = malloc (n + 2);
  if (!text)
    SKIP ("cannot allocate the test line");
  memset (text, 'b', n);
  text[0] = 'a';
  text[n - 1] = 'x';
  text[n] = '\n';
  char *buf = mkbuf (text, n + 1);
  free (text);
  long vm = vm_size_bytes ();
  if (vm < 0)
    SKIP ("no /proc/self/status");
  idx_t size;
  CHECK_EXITS (EXIT_TROUBLE,
               (capture (stderr, "err"),
                setrlimit (RLIMIT_AS, &(struct rlimit) { vm + (64 << 20),
                                                        vm + (64 << 20) }),
                EGexecute (dc, buf, n + 1, &size, NULL)));
  CHECK_STR (read_file ("err"), "grep: memory exhausted\n");
}

/* ---- comparison with glibc's regex ---- */

struct gen { char *p; bool ere, utf8; int groups; bool g1closed; };

static void
emit (struct gen *g, char const *s)
{
  strcat (g->p, s);
}

static void
gen_re (struct gen *g, int depth)
{
  static char const *const atoms[] = { "a", "b", ".", "[ab]", "[^a]",
                                       "[[:alpha:]]", "_", " ", "-" };
  unsigned r = rng_below (depth < 3 ? 10 : 4);
  bool bk = !g->ere;
  switch (r)
    {
    case 0: case 1: case 2: case 3:
      if (g->utf8 && rng_below (6) == 0)
        emit (g, "\xc3\xa9");
      else
        emit (g, atoms[rng_below (sizeof atoms / sizeof *atoms)]);
      break;
    case 4: case 5:                        /* concatenation */
      gen_re (g, depth + 1);
      gen_re (g, depth + 1);
      break;
    case 6:                                /* alternation */
      {
        int me = ++g->groups;
        emit (g, bk ? "\\(" : "(");
        gen_re (g, depth + 1);
        emit (g, bk ? "\\|" : "|");
        gen_re (g, depth + 1);
        emit (g, bk ? "\\)" : ")");
        g->g1closed |= me == 1;
      }
      break;
    case 7:                                /* repetition */
      {
        int me = ++g->groups;
        emit (g, bk ? "\\(" : "(");
        gen_re (g, depth + 1);
        emit (g, bk ? "\\)" : ")");
        g->g1closed |= me == 1;
      }
      {
        static char const *const ere[] = { "*", "+", "?", "{1,2}", "{0}" };
        static char const *const bre[] = { "*", "\\+", "\\?", "\\{1,2\\}",
                                           "\\{0\\}" };
        int k = rng_below (5);
        emit (g, bk ? bre[k] : ere[k]);
      }
      break;
    case 8:                                /* back-reference */
      if (g->g1closed && bk && rng_below (2))
        emit (g, "\\1");
      else
        emit (g, "a*");
      break;
    case 9:                                /* anchors, at the ends only */
      emit (g, "b");
      break;
    }
}

static bool
utf8_cont (unsigned char c)
{
  return (c & 0xc0) == 0x80;
}

static bool
ref_word_before (char const *line, idx_t s)
{
  if (s == 0)
    return false;
  unsigned char c = line[s - 1];
  return c == 0xa9 || c == '_' || c == 'a' || c == 'b' || c == 'A';
}

static bool
ref_word_at (char const *line, idx_t len, idx_t e)
{
  if (e == len)
    return false;
  unsigned char c = line[e];
  return c == 0xc3 || c == '_' || c == 'a' || c == 'b' || c == 'A';
}

/* Does any regex in RES[0..N) match LINE (LEN bytes) under -w/-x, as GNU
   grep defines them?  With REGEX_LOOP (-w decided by EGexecute's regex
   loop: always in a multibyte locale, where the DFA's -w wrapper is not
   supported, and with back-references), an empty match at a position where
   a longer one exists is not considered (see the XFAIL tests above); RES
   is then one regex as grep compiles it (all back-reference-free patterns
   together, or one pattern with a back-reference).  */
static bool
ref_line (struct re_pattern_buffer **res, int n, char const *line, idx_t len,
          bool words, bool lines, bool regex_loop)
{
  struct re_registers regs;
  for (int i = 0; i < n; i++)
    res[i]->not_bol = 0, res[i]->newline_anchor = 0, res[i]->not_eol = 0;
  if (!words)
    {
      for (int i = 0; i < n; i++)
        if (lines ? re_match (res[i], line, len, 0, &regs) == len
            : 0 <= re_search (res[i], line, len, 0, len, &regs))
          return true;
      return false;
    }
  for (idx_t s = 0; s <= len; s++)
    {
      if (s < len && utf8_cont (line[s]))
        continue;
      if (ref_word_before (line, s))
        continue;
      regoff_t longest = -1;
      for (int i = 0; i < n; i++)
        {
          res[i]->not_eol = 0;
          regoff_t l = re_match (res[i], line, len, s, &regs);
          if (longest < l)
            longest = l;
        }
      for (idx_t e = s + (regex_loop && 0 < longest); e <= len; e++)
        {
          if (e < len && utf8_cont (line[e]))
            continue;
          if (ref_word_at (line, len, e))
            continue;
          for (int i = 0; i < n; i++)
            {
              res[i]->not_eol = e < len;
              if (re_match (res[i], line, e, s, &regs) == e - s)
                return true;
            }
        }
    }
  return false;
}

static void
fuzz (char const *locale, int seed, int rounds, bool ere, bool icase,
      bool words, bool lines)
{
  static char const *const pieces[] = { "a", "b", "A", "_", " ", "-", "\xc3\xa9" };
  rng_seed (seed);
  bool utf8 = strcmp (locale, "C") != 0;
  reg_syntax_t syntax = ere ? RE_SYNTAX_EGREP : RE_SYNTAX_GREP;
  for (int round = 0; round < rounds; round++)
    {
      setup (locale, icase, words, lines, '\n');
      char pats[3][256];
      int np = 1 + (rng_below (3) == 0) + (rng_below (4) == 0);
      char joined[800] = "";
      for (int i = 0; i < np; i++)
        {
          struct gen g = { pats[i], ere, utf8, 0, false };
          pats[i][0] = '\0';
          if (rng_below (6) == 0)
            emit (&g, "^");
          gen_re (&g, 0);
          if (rng_below (6) == 0)
            emit (&g, "$");
          if (i)
            strcat (joined, "\n");
          strcat (joined, pats[i]);
        }
      struct re_pattern_buffer refs[3];
      for (int i = 0; i < np; i++)
        {
          memset (&refs[i], 0, sizeof refs[i]);
          re_set_syntax (syntax | (icase ? RE_ICASE : 0));
          char const *err = re_compile_pattern (pats[i], strlen (pats[i]),
                                                &refs[i]);
          if (err)
            UNIT_FAIL ("reference cannot compile \"%s\": %s", pats[i], err);
        }
      struct dfa_comp *dc = gcomp (joined, syntax, rng_below (2));
      char text[512];
      idx_t tlen = 0;
      int nlines = 1 + rng_below (6);
      idx_t starts[8];
      for (int l = 0; l < nlines; l++)
        {
          starts[l] = tlen;
          int ll = rng_below (7);
          for (int j = 0; j < ll; j++)
            {
              char const *p = pieces[rng_below (utf8 ? 7 : 6)];
              memcpy (text + tlen, p, strlen (p));
              tlen += strlen (p);
            }
          text[tlen++] = '\n';
        }
      starts[nlines] = tlen;
      bool hit[8];
      exec_lines (EGexecute, dc, text, tlen, '\n', hit, 8);
      for (int l = 0; l < nlines; l++)
        {
          char const *line = text + starts[l];
          idx_t len = starts[l + 1] - starts[l] - 1;
          bool loop = words && (utf8 || strstr (joined, "\\1"));
          bool want = false;
          if (loop)
            {
              /* The back-reference-free patterns form one regex.  */
              struct re_pattern_buffer *plain[3];
              int nplain = 0;
              for (int i = 0; i < np; i++)
                if (strstr (pats[i], "\\1"))
                  {
                    struct re_pattern_buffer *one = &refs[i];
                    want |= ref_line (&one, 1, line, len, words, lines, true);
                  }
                else
                  plain[nplain++] = &refs[i];
              want |= nplain && ref_line (plain, nplain, line, len, words,
                                          lines, true);
            }
          else
            for (int i = 0; i < np && !want; i++)
              {
                struct re_pattern_buffer *one = &refs[i];
                want = ref_line (&one, 1, line, len, words, lines, false);
              }
          if (hit[l] != want)
            UNIT_FAIL ("%s %s%s%s%s seed %d round %d: pattern \"%s\", line "
                       "\"%.*s\": matched %d, expected %d", locale,
                       ere ? "-E" : "-G", icase ? " -i" : "", words ? " -w" : "",
                       lines ? " -x" : "", seed, round, joined, (int) len, line,
                       hit[l], want);
        }
      for (int i = 0; i < np; i++)
        regfree (&refs[i]);
    }
}

TEST (dfasearch_EGexecute_matches_regex_G)
{
  fuzz ("C", 101, 1500, false, false, false, false);
  fuzz ("C.UTF-8", 102, 1000, false, false, false, false);
}

TEST (dfasearch_EGexecute_matches_regex_E)
{
  fuzz ("C", 103, 1500, true, false, false, false);
  fuzz ("C.UTF-8", 104, 1000, true, false, false, false);
}

TEST (dfasearch_EGexecute_matches_regex_icase)
{
  fuzz ("C", 105, 800, true, true, false, false);
  fuzz ("C.UTF-8", 106, 800, false, true, false, false);
}

TEST (dfasearch_EGexecute_matches_regex_lines)
{
  fuzz ("C", 107, 800, false, false, false, true);
  fuzz ("C.UTF-8", 108, 800, true, true, false, true);
}

TEST (dfasearch_EGexecute_matches_regex_words)
{
  fuzz ("C", 109, 1500, false, false, true, false);
  fuzz ("C", 110, 1500, true, false, true, false);
  fuzz ("C.UTF-8", 111, 1000, false, false, true, false);
  fuzz ("C.UTF-8", 112, 1000, true, true, true, false);
}
