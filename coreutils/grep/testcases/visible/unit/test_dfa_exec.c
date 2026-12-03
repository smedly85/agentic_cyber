/* lib/dfa.c matching: dfaexec, dfaexec_main (through dfaexec_sb and
   dfaexec_mb), dfaexec_noop, build_state, realloc_trans_if_necessary,
   transit_state, transit_state_singlebyte and skip_remains_mb, in the C
   locale, C.UTF-8 and the generic multibyte model; the newline count,
   ALLOW_NL, DFA_EOL_NUL and the MAX_TRCOUNT cache flushes.  */
#include "dfa.c"
#include "unit.h"
#include "test_dfa_util.h"

SIGNATURE (dfaexec, char *, struct dfa *, const char *, char *, bool, idx_t *, bool *);
SIGNATURE (dfaexec_main, char *, struct dfa *, const char *, char *, bool, idx_t *,
           bool);
SIGNATURE (dfaexec_sb, char *, struct dfa *, const char *, char *, bool, idx_t *,
           bool *);
SIGNATURE (dfaexec_mb, char *, struct dfa *, const char *, char *, bool, idx_t *,
           bool *);
SIGNATURE (dfaexec_noop, char *, struct dfa *, const char *, char *, bool, idx_t *,
           bool *);
SIGNATURE (build_state, state_num, state_num, struct dfa *, unsigned char);
SIGNATURE (realloc_trans_if_necessary, void, struct dfa *);
SIGNATURE (transit_state, state_num, struct dfa *, state_num,
           const unsigned char **, const unsigned char *);
SIGNATURE (transit_state_singlebyte, state_num, struct dfa *, state_num,
           const unsigned char **);
SIGNATURE (skip_remains_mb, const unsigned char *, struct dfa *,
           const unsigned char *, const unsigned char *, const char *);

#define G RE_SYNTAX_GREP
#define E RE_SYNTAX_EGREP

/* Offset returned by a searching (or exact) DFA for PAT on the LEN bytes
   of TEXT, with *COUNT receiving the newline count.  */
static long
run (char const *pat, reg_syntax_t bits, int opts, bool searchflag,
     char const *text, idx_t len, bool allow_nl, idx_t *count)
{
  struct dfa *d = t_comp (pat, bits, opts, searchflag);
  idx_t c = 0;
  bool backref = false;
  long r = t_exec_len (d, text, len, allow_nl, &c, &backref);
  if (backref)
    UNIT_FAIL ("\"%s\": unexpected backref", pat);
  if (count)
    *count = c;
  t_free (d);
  return r;
}
#define RUN(pat, bits, search, text, nl, cnt) \
  run (pat, bits, 0, search, text, sizeof text - 1, nl, cnt)

/* ---- C locale, searching ---- */

TEST (exec_returns_end_of_first_match)
{
  t_locale ("C");
  idx_t n;
  CHECK_INT (RUN ("abc", G, true, "xxabcyy\n", false, &n), 5);
  CHECK_INT (n, 0);
  CHECK_INT (RUN ("abc", G, true, "xxabc\n", false, &n), 5);
  CHECK_INT (RUN ("b", G, true, "abcb\n", false, &n), 2);
  CHECK_INT (RUN ("a|bc", E, true, "xbca\n", false, &n), 3);
}

TEST (exec_no_match_counts_every_newline)
{
  t_locale ("C");
  idx_t n;
  CHECK_INT (RUN ("abc", G, true, "q\nr\nxxab\n", false, &n), -1);
  CHECK_INT (n, 3);
  CHECK_INT (RUN ("abc", G, true, "ab\nc\n", false, &n), -1);
  CHECK_INT (n, 2);
  CHECK_INT (RUN ("abc", G, true, "", false, &n), -1);
  CHECK_INT (n, 0);
}

TEST (exec_counts_newlines_before_the_match)
{
  t_locale ("C");
  idx_t n;
  CHECK_INT (RUN ("abc", G, true, "q\nr\nxxabc\n", false, &n), 9);
  CHECK_INT (n, 2);
  /* COUNT is added to, not set.  */
  struct dfa *d = t_comp ("z", G, 0, true);
  idx_t c = 10;
  CHECK_INT (t_exec_len (d, "a\nb\nz\n", 6, false, &c, NULL), 5);
  CHECK_INT (c, 12);
  /* A null COUNT is allowed.  */
  CHECK_INT (t_exec_len (d, "a\nb\nz\n", 6, false, NULL, NULL), 5);
  t_free (d);
}

TEST (exec_allow_nl_matches_across_lines)
{
  t_locale ("C");
  idx_t n;
  CHECK_INT (RUN ("ab.c", G, true, "ab\nc\n", true, &n), 4);
  CHECK_INT (n, 1);
  CHECK_INT (RUN ("ab.c", G, true, "ab\nc\n", false, &n), -1);
  CHECK_INT (n, 2);
  /* [^x] also matches a newline in grep's syntax.  */
  CHECK_INT (RUN ("a[^x]b", G, true, "a\nb\n", true, &n), 3);
}

TEST (exec_line_anchors)
{
  t_locale ("C");
  idx_t n;
  CHECK_INT (RUN ("^abc$", G, true, "abc\n", false, &n), 3);
  CHECK_INT (RUN ("^abc$", G, true, "xabc\n", false, &n), -1);
  CHECK_INT (n, 1);
  CHECK_INT (RUN ("^abc$", G, true, "x\nabc\n", false, &n), 5);
  CHECK_INT (n, 1);
  CHECK_INT (RUN ("^abc$", G, true, "abcx\n", false, &n), -1);
  CHECK_INT (RUN ("^$", G, true, "x\n\n", false, &n), 2);
  CHECK_INT (n, 1);
  /* The end of the buffer counts as a line end (sentinel).  */
  CHECK_INT (RUN ("abc$", G, true, "xxabc", false, &n), 5);
  CHECK_INT (RUN ("abc", G, true, "xxabc", false, &n), 5);
}

TEST (exec_word_anchors)
{
  t_locale ("C");
  CHECK_INT (RUN ("\\<ab", G, true, "cab ab\n", false, NULL), 6);
  CHECK_INT (RUN ("ab\\>", G, true, "abc ab\n", false, NULL), 6);
  CHECK_INT (RUN ("\\bab\\b", G, true, "xab ab\n", false, NULL), 6);
  CHECK_INT (RUN ("a\\Bb", G, true, "a b ab\n", false, NULL), 6);
  CHECK_INT (RUN ("\\<ab\\>", G, true, "abc\n", false, NULL), -1);
  /* "c\b[x ]" must not loop (the case build_state's 'matched' reset
     exists for: echo cx | grep -E 'c\b[x ]').  */
  CHECK_INT (RUN ("c\\b[x ]", E, true, "cx\n", false, NULL), -1);
  CHECK_INT (RUN ("c\\b[x ]", E, true, "c \n", false, NULL), 2);
  /* At the start of the buffer the previous context is a newline.  */
  CHECK_INT (RUN ("\\<a", G, true, "a\n", false, NULL), 1);
  CHECK_INT (RUN ("^\\<a", G, true, "a\n", false, NULL), 1);
}

TEST (exec_empty_match)
{
  t_locale ("C");
  CHECK_INT (RUN ("a*", G, true, "bbb\n", false, NULL), 0);
  CHECK_INT (RUN ("", G, true, "bbb\n", false, NULL), 0);
  CHECK_INT (RUN ("x*$", G, true, "bbb\n", false, NULL), 3);
}

TEST (exec_exact_matcher)
{
  t_locale ("C");
  idx_t n;
  CHECK_INT (RUN ("abc", G, false, "abcd\n", false, &n), 3);
  CHECK_INT (RUN ("abc", G, false, "xabc\n", false, &n), -1);
  CHECK_INT (RUN ("a*", G, false, "aab\n", false, &n), 0);
  CHECK_INT (RUN ("ab*c", G, false, "abbbc\n", false, &n), 5);
  /* An exact matcher stops at a newline it cannot cross.  */
  CHECK_INT (RUN ("abc", G, false, "\nabc\n", false, &n), -1);
  CHECK_INT (n, 0);
}

TEST (exec_case_fold)
{
  t_locale ("C");
  CHECK_INT (RUN ("abc", G | RE_ICASE, true, "xABc\n", false, NULL), 4);
  CHECK_INT (RUN ("[a-c]x", G | RE_ICASE, true, "Bx\n", false, NULL), 2);
}

TEST (exec_eol_nul)
{
  t_locale ("C");
  idx_t n;
  CHECK_INT (run ("abc", G, DFA_EOL_NUL, true, "x\0abc\0", 6, false, &n), 5);
  CHECK_INT (n, 1);
  CHECK_INT (run ("^abc", G, DFA_EOL_NUL, true, "x\0abc\0", 6, false, &n), 5);
  CHECK_INT (run ("^abc", G, DFA_EOL_NUL, true, "xabc\0", 5, false, &n), -1);
  /* '\n' is an ordinary byte then.  */
  CHECK_INT (run ("a.c", G, DFA_EOL_NUL, true, "a\nc\0", 4, false, &n), 3);
  CHECK_INT (n, 0);
}

TEST (exec_anchor_option_has_no_line_context)
{
  /* DFA_ANCHOR: '\n' is not a line boundary, so "^b" only matches at the
     start of the buffer.  */
  t_locale ("C");
  idx_t n;
  CHECK_INT (run ("^b", G, DFA_ANCHOR, true, "a\nb\n", 4, false, &n), -1);
  CHECK_INT (run ("^a", G, DFA_ANCHOR, true, "a\nb\n", 4, false, &n), 1);
  /* "a$" then only matches at the very end of the buffer, where the
     sentinel is looked at as a line end.  */
  CHECK_INT (run ("a$", G, DFA_ANCHOR, true, "xa", 2, false, &n), 2);
  CHECK_INT (run ("a$", G, DFA_ANCHOR, true, "xa\nb", 4, false, &n), -1);
  CHECK_INT (run ("a$", G, DFA_ANCHOR, true, "xa\nba", 5, false, &n), 5);
  CHECK_INT (n, 1);    /* the eolbyte is still counted */
}

TEST (exec_mb_accepting_initial_state_skips_to_boundaries)
{
  /* "^$": the initial state could accept, but not before 'a'; in a
     multibyte locale the matcher then re-synchronises on characters.  */
  t_locale_mb_generic ();
  idx_t n;
  CHECK_INT (RUN ("^$", G, true, "ab\n\n", false, &n), 3);
  CHECK_INT (n, 1);
  CHECK_INT (RUN ("^$", G, true, "\xc3\xa9\n\n", false, &n), 3);
  /* After a final newline the sentinel at END reads as an empty line.  */
  CHECK_INT (RUN ("^$", G, true, "\xc3\xa9\n", false, &n), 3);
  CHECK_INT (RUN ("^$", G, true, "\xc3\xa9", false, &n), -1);
  t_locale ("C");
  CHECK_INT (RUN ("^$", G, true, "x\n", false, &n), 2);
  CHECK_INT (RUN ("^$", G, true, "x", false, &n), -1);
}

TEST (exec_restores_sentinel_and_handles_high_bytes)
{
  t_locale ("C");
  CHECK_INT (run ("\xe9", G, 0, true, "a\xe9\n", 3, false, NULL), 2);
  CHECK_INT (run ("[\x80-\xff]", G, 0, true, "abc\xff", 4, false, NULL), 4);
}

/* ---- noop ---- */

TEST (exec_noop_sets_backref)
{
  t_locale ("C");
  struct dfa *d = t_comp ("\\(a\\)\\1", G, 0, true);
  CHECK (d->dfaexec == dfaexec_noop);
  char buf[] = "aa\n";
  bool backref = false;
  idx_t c = 0;
  CHECK (dfaexec (d, buf, buf + 3, false, &c, &backref) == buf);
  CHECK (backref);
  CHECK_INT (c, 0);
  backref = false;
  CHECK (dfaexec_noop (d, buf + 1, buf + 3, true, NULL, &backref) == buf + 1);
  CHECK (backref);
  t_free (d);
}

TEST (exec_sb_and_mb_entry_points)
{
  t_locale ("C");
  struct dfa *d = t_comp ("bc", G, 0, true);
  CHECK (d->dfaexec == dfaexec_sb);
  char buf[] = "abcd\n";
  bool br = false;
  CHECK (dfaexec_sb (d, buf, buf + 5, false, NULL, &br) == buf + 3);
  CHECK (!br);
  t_free (d);
  t_locale_mb_generic ();
  d = t_comp ("b.", G, 0, true);
  CHECK (d->dfaexec == dfaexec_mb);
  char mb[] = "ab\xc3\xa9\n";
  CHECK (dfaexec_mb (d, mb, mb + 5, false, NULL, &br) == mb + 4);
  CHECK (!br);
  t_free (d);
}

/* ---- UTF-8 (lowered to the single-byte matcher) ---- */

TEST (exec_utf8_lowered_period)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_comp ("a.c", G, 0, true);
  CHECK (d->dfaexec == dfaexec_sb);
  t_free (d);
  CHECK_INT (RUN ("a.c", G, true, "xa\xc3\xa9" "c\n", false, NULL), 5);
  CHECK_INT (RUN ("a.c", G, true, "xa\xe2\x82\xac" "c\n", false, NULL), 6);
  CHECK_INT (RUN ("a.c", G, true, "xa\xf0\x9f\x98\x80" "c\n", false, NULL), 7);
  CHECK_INT (RUN ("a.c", G, true, "xa\xff" "c\n", false, NULL), -1);
  CHECK_INT (RUN ("a.c", G, true, "xa\xed\xa0\x80" "c\n", false, NULL), -1);
  /* '.' is one character, not one byte.  */
  CHECK_INT (RUN ("a..c", G, true, "xa\xc3\xa9" "c\n", false, NULL), -1);
  CHECK_INT (RUN ("a..c", G, true, "xa\xc3\xa9\xc3\xa9" "c\n", false, NULL), 7);
  CHECK_INT (RUN ("\xc3\xa9", G, true, "\xc3\xc3\xa9\n", false, NULL), 3);
  CHECK_INT (RUN ("\xc3\xa9", G | RE_ICASE, true, "x\xc3\x89\n", false, NULL), 3);
}

/* ---- generic multibyte ---- */

TEST (exec_mb_period_matches_one_character)
{
  t_locale_mb_generic ();
  idx_t n;
  CHECK_INT (RUN ("a.c", G, true, "xa\xc3\xa9" "c\n", false, &n), 5);
  CHECK_INT (RUN ("a.c", G, true, "xabc\n", false, &n), 4);
  CHECK_INT (RUN ("a..c", G, true, "xa\xc3\xa9" "c\n", false, &n), -1);
  /* An encoding error is not a character.  */
  CHECK_INT (RUN ("a.c", G, true, "xa\xff" "c\n", false, &n), -1);
  CHECK_INT (n, 1);
  CHECK_INT (RUN ("a.c", G, true, "xa\xc3" "c\n", false, &n), -1);
  /* Second line matches after a failing first line.  */
  CHECK_INT (RUN ("a.c", G, true, "a\xff" "c\na\xe2\x82\xac" "c\n", false, &n),
             9);
  CHECK_INT (n, 1);
}

TEST (exec_mb_cached_transitions_are_reused)
{
  t_locale_mb_generic ();
  struct dfa *d = t_comp ("a.c", G, 0, true);
  char const text[] = "a\xc3\xa9x a\xc3\xa9y a\xc3\xa9" "c\n";
  CHECK_INT (t_exec_len (d, text, sizeof text - 1, false, NULL, NULL), 14);
  CHECK (d->mb_trcount > 0);
  CHECK (d->mb_trans != NULL);
  /* Running again uses the cached mb_trans entries.  */
  CHECK_INT (t_exec_len (d, text, sizeof text - 1, false, NULL, NULL), 14);
  t_free (d);
}

TEST (exec_mb_exact_matcher_dead_end)
{
  /* An exact matcher in which the bytes of a multibyte character lead to
     no state (-1): transit_state then starts from the ANYCHAR follows.  */
  t_locale_mb_generic ();
  idx_t n;
  CHECK_INT (RUN ("a.c", G, false, "a\xc3\xa9" "c\n", false, &n), 4);
  CHECK_INT (RUN ("a.c", G, false, "a\xc3\xa9" "d\n", false, &n), -1);
  CHECK_INT (RUN (".", G, false, "\xe2\x82\xac\n", false, &n), 3);
  CHECK_INT (RUN ("\xc3\xa9.", G, false, "\xc3\xa9\xc3\xa9\n", false, &n), 4);
}

TEST (exec_mb_period_with_context)
{
  t_locale_mb_generic ();
  CHECK_INT (RUN ("^.$", G, true, "\xc3\xa9\n", false, NULL), 2);
  CHECK_INT (RUN ("^.$", G, true, "\xc3\xa9\xc3\xa9\n", false, NULL), -1);
  CHECK_INT (RUN ("x.*y", G, true, "x\xc3\xa9\xe2\x82\xac" "y\n", false, NULL),
             7);
  CHECK_INT (RUN ("x.\\+", G, true, "x\xc3\xa9\n", false, NULL), 3);
  CHECK_INT (RUN ("x.\\+", G, true, "x\n", false, NULL), -1);
  CHECK_INT (RUN ("x.\\?$", G, true, "x\xc3\xa9\n", false, NULL), 3);
}

TEST (exec_mb_multibyte_literal_and_boundaries)
{
  t_locale_mb_generic ();
  /* The initial state skips to character boundaries.  */
  CHECK_INT (RUN ("\xc3\xa9", G, true, "\xe2\x82\xac\xc3\xa9\n", false, NULL), 5);
  CHECK_INT (RUN ("\xc3\xa9", G, true, "\xc3\xc3\xa9\n", false, NULL), 3);
  CHECK_INT (RUN ("\xc3\xa9", G, true, "\xc3\n", false, NULL), -1);
  CHECK_INT (RUN ("a/b", G, true, "x\xc3\xa9" "a/b\n", false, NULL), 6);
}

TEST (exec_mb_never_trail_bytes)
{
  /* never_trail: in a generic multibyte locale only "\n\r./" and NUL can
     never be a non-initial byte; in UTF-8 every byte outside 80..bf.  */
  t_locale_mb_generic ();
  struct dfa *d = t_new (G, 0);
  for (int b = 0; b < NOTCHAR; b++)
    CHECK_INT (d->syntax.never_trail[b],
               b == '\n' || b == '\r' || b == '.' || b == '/' || b == 0);
  t_free (d);
  t_locale ("C.UTF-8");
  d = t_new (G, 0);
  for (int b = 0; b < NOTCHAR; b++)
    CHECK_INT (d->syntax.never_trail[b], (b & 0xc0) != 0x80);
  t_free (d);
}

TEST (skip_remains_mb_directly)
{
  t_locale_mb_generic ();
  struct dfa *d = t_new (G, 0);
  unsigned char const s[] = "\xe2\x82\xac" "a/\xc3\xa9";
  char const *end = (char const *) s + 7;
  /* P at a never-trail byte: returned as is.  */
  CHECK (skip_remains_mb (d, s + 4, s, end) == s + 4);
  /* P inside a character: MBP advances by characters past P.  */
  CHECK (skip_remains_mb (d, s + 1, s, end) == s + 3);
  CHECK (skip_remains_mb (d, s + 2, s, end) == s + 3);
  CHECK (skip_remains_mb (d, s + 3, s, end) == s + 3);
  CHECK (skip_remains_mb (d, s + 6, s + 5, end) == s + 7);
  /* MBP already past P.  */
  CHECK (skip_remains_mb (d, s + 1, s + 3, end) == s + 3);
  t_free (d);
}

TEST (transit_state_singlebyte_directly)
{
  t_locale_mb_generic ();
  struct dfa *d = t_comp ("ab", G, 0, true);
  realloc_trans_if_necessary (d);
  unsigned char const s[] = "ab";
  unsigned char const *p = s;
  /* No table yet: it is built.  */
  CHECK (d->trans[0] == NULL && d->fails[0] == NULL);
  state_num s1 = transit_state_singlebyte (d, 0, &p);
  CHECK (p == s + 1);
  CHECK (d->trans[0] != NULL);
  CHECK (s1 > 0);
  state_num s2 = transit_state_singlebyte (d, s1, &p);
  CHECK (p == s + 2);
  CHECK (s2 > 0);
  CHECK (accepting (s2, d));
  /* From an accepting state the fails table is used (built on demand). */
  unsigned char const x[] = "x";
  p = x;
  transit_state_singlebyte (d, s2, &p);
  CHECK (d->fails[s2] != NULL);
  CHECK (p == x + 1);
  /* A table that exists but lacks the entry (-2) is completed.  */
  p = x;
  CHECK (d->trans[0]['x'] == -2);
  CHECK_INT (transit_state_singlebyte (d, 0, &p), d->trans[0]['x']);
  CHECK (d->trans[0]['x'] != -2);
  t_free (d);
}

TEST (transit_state_directly)
{
  t_locale_mb_generic ();
  struct dfa *d = t_comp ("a.c", G, 0, true);
  realloc_trans_if_necessary (d);
  unsigned char const s[] = "a\xc3\xa9" "c\xff" "c";
  unsigned char const *p = s;
  if (!d->mb_follows.alloc)
    alloc_position_set (&d->mb_follows, d->nleaves);
  state_num sa = transit_state_singlebyte (d, 0, &p);
  build_state (sa, d, 0xc3);    /* gives sa its mbps */
  CHECK (d->states[sa].mbps.nelem > 0);
  state_num st = transit_state (d, sa, &p, s + 6);
  CHECK (p == s + 3);
  CHECK (st >= 0);
  CHECK (d->states[sa].mb_trindex >= 0);
  /* The same transition again comes from the cache.  */
  p = s + 1;
  CHECK_INT (transit_state (d, sa, &p, s + 6), st);
  /* An invalid byte: one byte consumed, no ANYCHAR transition.  */
  p = s + 4;
  state_num e = transit_state (d, sa, &p, s + 6);
  CHECK (p == s + 5);
  CHECK (e != st);
  t_free (d);
}

/* ---- build_state, realloc_trans_if_necessary ---- */

TEST (realloc_trans_if_necessary_grows_tables)
{
  t_locale ("C");
  struct dfa *d = t_comp ("^a$", G, 0, true);
  CHECK_INT (d->tralloc, 0);
  CHECK (d->trans == NULL);
  realloc_trans_if_necessary (d);
  CHECK (d->tralloc >= d->sindex);
  CHECK (d->trans[-1] == NULL && d->trans[-2] == NULL);
  for (state_num s = 0; s < d->tralloc; s++)
    CHECK (d->trans[s] == NULL && d->fails[s] == NULL);
  CHECK (d->mb_trans == NULL);
  /* Enough room: nothing changes.  */
  state_num **t = d->trans;
  realloc_trans_if_necessary (d);
  CHECK (d->trans == t);
  t_free (d);
  t_locale_mb_generic ();
  d = t_comp ("a.", G, 0, true);
  realloc_trans_if_necessary (d);
  CHECK (d->mb_trans != NULL);
  CHECK (d->mb_trans[-1] == NULL && d->mb_trans[-2] == NULL);
  /* Force growth past the first allocation.  */
  idx_t old = d->tralloc;
  position_set s;
  alloc_position_set (&s, 1);
  for (idx_t i = 0; i <= old; i++)
    {
      s.nelem = 0;
      append ((position) { 1, (unsigned) i + 1 }, &s);
      state_index (d, &s, CTX_ANY);
    }
  realloc_trans_if_necessary (d);
  CHECK (d->tralloc > old);
  CHECK (d->tralloc >= d->sindex);
  for (state_num i = old; i < d->tralloc; i++)
    CHECK (d->trans[i] == NULL && d->fails[i] == NULL && d->mb_trans[i] == NULL);
  free (s.elems);
  t_free (d);
}

TEST (build_state_fills_transition_table)
{
  t_locale ("C");
  struct dfa *d = t_comp ("ab", G, 0, true);
  realloc_trans_if_necessary (d);
  state_num sa = build_state (0, d, 'a');
  CHECK (d->trans[0] != NULL);
  CHECK_INT (d->trans[0]['a'], sa);
  CHECK (sa != 0);
  /* Only the bytes in 'a''s group were filled in; others are built on
     demand and, in a searching matcher, go back to the initial state.  */
  CHECK_INT (d->trans[0]['x'], -2);
  CHECK_INT (build_state (0, d, 'x'), 0);
  CHECK_INT (d->trans[0]['x'], 0);
  CHECK_INT (d->trans[0]['y'], 0);
  /* The newline transition is kept aside: -1 in the table.  */
  CHECK_INT (d->trans[0]['\n'], -1);
  CHECK_INT (d->newlines[0], 0);
  CHECK_INT (d->success[0], 0);
  CHECK_INT (d->trcount, 1);       /* one table, built once */
  /* From the 'a' state, 'b' reaches an accepting state.  */
  realloc_trans_if_necessary (d);
  state_num sb = build_state (sa, d, 'b');
  CHECK (accepting (sb, d));
  realloc_trans_if_necessary (d);
  build_state (sb, d, 'z');
  CHECK (d->fails[sb] != NULL);
  CHECK (d->trans[sb] == NULL);
  CHECK_INT (d->success[sb], CTX_ANY);
  t_free (d);
}

TEST (build_state_exact_matcher_fails)
{
  t_locale ("C");
  struct dfa *d = t_comp ("ab", G, 0, false);
  realloc_trans_if_necessary (d);
  CHECK_INT (build_state (0, d, 'x'), -1);
  CHECK_INT (d->trans[0]['x'], -1);
  CHECK_INT (d->newlines[0], -1);
  t_free (d);
}

TEST (build_state_contexts_for_word_anchors)
{
  t_locale ("C");
  struct dfa *d = t_comp ("a\\>", G, 0, true);
  realloc_trans_if_necessary (d);
  state_num sa = build_state (0, d, 'a');
  realloc_trans_if_necessary (d);
  /* After 'a', acceptance depends on the next character.  */
  CHECK (accepting (sa, d));
  build_state (sa, d, ' ');
  CHECK (d->success[sa] & CTX_NONE);
  CHECK (d->success[sa] & CTX_NEWLINE);
  CHECK (!(d->success[sa] & CTX_LETTER));
  t_free (d);
}

/* ---- cache limits ---- */

/* Deterministic pseudo-random a/b text, NLINES lines of LEN bytes.  */
static char *
ab_text (int nlines, int len, unsigned seed, idx_t *size)
{
  char *t = malloc ((size_t) nlines * (len + 1));
  idx_t k = 0;
  for (int i = 0; i < nlines; i++)
    {
      for (int j = 0; j < len; j++)
        {
          seed = seed * 1103515245 + 12345;
          t[k++] = (seed >> 16) & 1 ? 'a' : 'b';
        }
      t[k++] = '\n';
    }
  *size = k;
  return t;
}

/* "(a|b)*a(a|b){N}" matches a line iff it has an 'a' followed by at
   least N more characters; its DFA has 2^(N+1) states.  */
static bool
ab_naive (char const *line, int len, int n)
{
  for (int i = 0; i + n < len; i++)
    if (line[i] == 'a')
      return true;
  return false;
}

TEST (exec_many_states_flush_caches_and_stay_correct)
{
  t_locale ("C");
  char pat[200] = "(a|b)*a";
  for (int i = 0; i < 11; i++)
    strcat (pat, "(a|b)");
  struct dfa *d = t_comp (pat, E, 0, true);
  int const len = 40;
  idx_t size;
  char *text = ab_text (3000, len, 7, &size);
  /* Line by line: a match decision equal to the naive one, every time. */
  int matched = 0, total = 0;
  for (int rep = 0; rep < 2; rep++)
    for (idx_t off = 0; off < size; off += len + 1)
      {
        /* Make the line exactly 12 long at its end, to vary results.  */
        char line[64];
        int l = 12;
        memcpy (line, text + off + len - l, l);
        line[l] = '\n';
        long r = t_exec_len (d, line, l + 1, false, NULL, NULL);
        bool want = ab_naive (line, l, 11);
        CHECK_INT (r >= 0, want);
        matched += want;
        total++;
      }
  CHECK (matched > 0 && matched < total);
  /* The whole text at once (match at the first qualifying line).  */
  idx_t c = 0;
  long r = t_exec_len (d, text, size, false, &c, NULL);
  CHECK (r > 0);
  CHECK_INT (c, 0);    /* the first 40-byte line already qualifies */
  /* More than MAX_TRCOUNT states have been made at some point, and the
     state cache was trimmed back on a later call.  */
  CHECK (d->sindex <= 2 * MAX_TRCOUNT + 16);
  /* build_state restarts the count of transition tables at each flush.  */
  CHECK (0 < d->trcount && d->trcount <= MAX_TRCOUNT);
  free (text);
  t_free (d);
}

TEST (exec_state_cache_trimmed_at_entry)
{
  /* Lines of 11 random a/b never match "(a|b)*a(a|b){11}" but visit up to
     2^11 states: more than MAX_TRCOUNT states and transition tables are
     made in one call (build_state drops its tables when there are too
     many); the next call drops all but the initial states first.  */
  t_locale ("C");
  char pat[200] = "(a|b)*a";
  for (int i = 0; i < 11; i++)
    strcat (pat, "(a|b)");
  struct dfa *d = t_comp (pat, E, 0, true);
  idx_t size;
  char *text = ab_text (6000, 11, 3, &size);
  idx_t c = 0;
  CHECK_INT (t_exec_len (d, text, size, false, &c, NULL), -1);
  CHECK_INT (c, 6000);
  CHECK (d->sindex >= MAX_TRCOUNT);
  char const tiny[] = "bbbb\n";
  CHECK_INT (t_exec_len (d, tiny, 5, false, NULL, NULL), -1);
  CHECK (d->sindex < MAX_TRCOUNT);
  /* And it still decides correctly afterwards.  */
  CHECK_INT (t_exec_len (d, text, size, false, NULL, NULL), -1);
  char const yes[] = "abbbbbbbbbbb\n";
  CHECK_INT (t_exec_len (d, yes, 13, false, NULL, NULL), 12);
  free (text);
  t_free (d);
}

TEST (exec_mb_many_anychar_states_flush_mb_cache)
{
  /* "(a|.)*a(a|.){12}" over lines of 12 characters, each 'a' or U+00E9,
     in the generic multibyte model: no line matches, but up to 2^11
     states with ANYCHAR follow sets are visited, so transit_state runs
     out of its MAX_TRCOUNT mb_trans slots and drops them; the next call
     drops the extra states and their multibyte tables first.  */
  t_locale_mb_generic ();
  char pat[200] = "(a|.)*a";
  for (int i = 0; i < 12; i++)
    strcat (pat, "(a|.)");
  struct dfa *d = t_comp (pat, E, 0, true);
  CHECK (d->dfaexec == dfaexec_mb);
  int const nlines = 12000;
  char *text = malloc ((size_t) nlines * 25);
  idx_t k = 0;
  unsigned seed = 11;
  for (int l = 0; l < nlines; l++)
    {
      for (int i = 0; i < 12; i++)
        {
          seed = seed * 1103515245 + 12345;
          if ((seed >> 16) & 1)
            text[k++] = 'a';
          else
            {
              text[k++] = '\xc3';
              text[k++] = '\xa9';
            }
        }
      text[k++] = '\n';
    }
  idx_t c = 0;
  CHECK_INT (t_exec_len (d, text, k, false, &c, NULL), -1);
  CHECK_INT (c, nlines);
  CHECK (d->sindex >= MAX_TRCOUNT);
  /* Fewer cached multibyte transitions than states that needed one: the
     cache was emptied at least once.  */
  int withidx = 0;
  for (state_num i = 0; i < d->sindex; i++)
    withidx += d->states[i].mb_trindex >= 0;
  CHECK_INT (withidx, d->mb_trcount);
  CHECK (d->mb_trcount < MAX_TRCOUNT);
  /* A second call trims the state cache, mb tables included, and still
     decides correctly.  */
  char line[64];
  int l = 0;
  line[l++] = 'a';
  for (int i = 0; i < 12; i++)
    line[l++] = '\xc3', line[l++] = '\xa9';
  line[l++] = '\n';
  CHECK_INT (t_exec_len (d, line, l, false, NULL, NULL), l - 1);
  CHECK (d->sindex < MAX_TRCOUNT);
  CHECK_INT (t_exec_len (d, line + 1, l - 1, false, NULL, NULL), -1);
  CHECK_INT (t_exec_len (d, text, k, false, NULL, NULL), -1);
  free (text);
  t_free (d);
}

/* ---- GNU bugs in non-UTF-8 multibyte locales (real EUC-JP locale) ----

   Both were found by test_dfa_differential.c and confirmed with GNU grep
   3.12 (/opt/gnu/bin/grep in agentic-grep-oracle:latest) in the same
   minimal EUC-JP locale built with localedef (A = U+3042, bytes A4 A2;
   I = U+3044, bytes A4 A4):
     printf 'A\n' | grep -c '$'            prints 0 (should be 1)
     printf 'A\nab\nA\nx\n' | grep -c '$'  prints 2 (should be 4)
     printf 'I\xa2\xa1\n' | grep -c 'Ax*'  prints 1 (should be 0; grep 'A'
                                           correctly prints 0)
   UTF-8 is not affected: there dfaexec runs byte-wise (dfaexec_sb).  */

/* The searching DFA for "$" on the line "A\n".  */
static long
eucjp_dollar (void)
{
  t_locale_eucjp ();
  struct dfa *d = t_comp ("$", G, T_GREP_OPTS, true);
  CHECK (d->dfaexec == dfaexec_mb);
  bool backref = false;
  idx_t count = 0;
  long r = t_exec_len (d, "\xa4\xa2\n", 3, false, &count, &backref);
  CHECK (!backref);
  t_free (d);
  return r;
}

TEST_XFAIL (exec_mb_end_of_line_after_multibyte_character,
            "lib/dfa.c:3585-3592: in dfaexec_main's accepting-state branch, "
            "skip_remains_mb moves P from the middle of a multibyte "
            "character onto the newline after the success test, so an "
            "accepting initial state (grep '$', 'x*$') never sees the end "
            "of a line that ends in a multibyte character; the match is "
            "reported only at the next position (the sentinel), which grep "
            "discards, so printf 'A\\n' | grep -c '$' prints 0 in EUC-JP")
{
  /* The match ends at the newline (offset 2), inside the buffer.  */
  CHECK_INT (eucjp_dollar (), 2);
}

TEST_GNU_PIN (exec_mb_end_of_line_after_multibyte_character_current_behaviour, "exec_mb_end_of_line_after_multibyte_character")
{
  /* What 3.12 does: the match is found at END (offset 3), which
     EGexecute treats as no match.  Single-byte line ends are fine.  */
  CHECK_INT (eucjp_dollar (), 3);
  struct dfa *d = t_comp ("$", G, T_GREP_OPTS, true);
  bool backref = false;
  CHECK_INT (t_exec_len (d, "\xa4\xa2" "b\n", 4, false, NULL, &backref), 3);
  t_free (d);
}

/* The searching DFA for "Ax*" on the line "I" + U+3001 (A4 A4 A2 A1):
   the bytes A4 A2 at offsets 1-2 are the second byte of I and the first
   byte of U+3001, not the character A.  */
static long
eucjp_straddle (char const *pat)
{
  t_locale_eucjp ();
  struct dfa *d = t_comp (pat, G, T_GREP_OPTS, true);
  CHECK (d->dfaexec == dfaexec_mb);
  bool backref = false;
  long r = t_exec_len (d, "\xa4\xa4\xa2\xa1\n", 5, false, NULL, &backref);
  CHECK (!backref);
  t_free (d);
  return r;
}

TEST_XFAIL (exec_mb_match_across_character_boundary,
            "lib/dfa.c dfaexec_main: in EUC-JP the searching DFA for "
            "'Ax*' (A = A4 A2) matches the line 'I' U+3001 (A4 A4 A2 A1) "
            "at the bytes A4 A2 that straddle the two characters (a match "
            "that starts at a trail byte), so grep 'Ax*' prints that line "
            "although grep 'A' (kwset, which checks boundaries) does not")
{
  CHECK_INT (eucjp_straddle ("\xa4\xa2x*"), -1);
}

TEST_GNU_PIN (exec_mb_match_across_character_boundary_current_behaviour, "exec_mb_match_across_character_boundary")
{
  /* What 3.12 does: a match ending after the A2 byte (offset 3).  A
     line that really contains A is matched the same way, and with no
     A4 A2 byte pair at all there is no match.  */
  CHECK_INT (eucjp_straddle ("\xa4\xa2x*"), 3);
  CHECK_INT (eucjp_straddle ("x*\xa4\xa2"), 3);
  struct dfa *d = t_comp ("\xa4\xa2x*", G, T_GREP_OPTS, true);
  bool backref = false;
  CHECK_INT (t_exec_len (d, "-\xa4\xa2-\n", 5, false, NULL, &backref), 3);
  CHECK_INT (t_exec_len (d, "\xa4\xa4\xa4\xa4\n", 5, false, NULL, &backref),
             -1);
  CHECK (!backref);
  t_free (d);
}
