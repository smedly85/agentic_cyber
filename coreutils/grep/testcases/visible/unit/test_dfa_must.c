/* lib/dfa.c "must" strings: dfamust, dfamustfree, and their helpers
   icatalloc, freelist, enlistnew, enlist, comsubs, addlists, inboth,
   allocmust, resetmust, freemust.  grep calls dfamust right after dfaparse
   (src/dfasearch.c:327-328), so the tests do the same.  */
#include "dfa.c"
#include "unit.h"
#include "test_dfa_util.h"

SIGNATURE (dfamust, struct dfamust *, const struct dfa *);
SIGNATURE (dfamustfree, void, struct dfamust *);
SIGNATURE (icatalloc, char *, char *, const char *);
SIGNATURE (freelist, void, char **);
SIGNATURE (enlistnew, char **, char **, char *);
SIGNATURE (enlist, char **, char **, const char *, idx_t);
SIGNATURE (comsubs, char **, char *, const char *);
SIGNATURE (addlists, char **, char **, char **);
SIGNATURE (inboth, char **, char **, char **);
SIGNATURE (allocmust, must *, must *, idx_t);
SIGNATURE (resetmust, void, must *);
SIGNATURE (freemust, void, must *);

#define G RE_SYNTAX_GREP
#define E RE_SYNTAX_EGREP

/* A list as "a,b,c" (static buffer).  */
static char const *
L (char **cpp)
{
  static char out[4096];
  size_t n = 0;
  out[0] = '\0';
  for (idx_t i = 0; cpp[i]; i++)
    n += snprintf (out + n, sizeof out - n, "%s%s", i ? "," : "", cpp[i]);
  return out;
}

static char **
mklist (int n, ...)
{
  char **cpp = xzalloc (sizeof *cpp);
  va_list ap;
  va_start (ap, n);
  for (int i = 0; i < n; i++)
    cpp = enlistnew (cpp, xstrdup (va_arg (ap, char const *)));
  va_end (ap);
  return cpp;
}

static void
droplist (char **cpp)
{
  freelist (cpp);
  free (cpp);
}

/* dfamust of PAT as "must/exact/begline/endline" or "(none)".  */
static char const *
M (char const *pat, reg_syntax_t bits)
{
  static char out[1024];
  struct dfa *d = t_parse (pat, bits, 0);
  struct dfamust *dm = dfamust (d);
  if (!dm)
    snprintf (out, sizeof out, "(none)");
  else
    snprintf (out, sizeof out, "%s/%d%d%d", dm->must, dm->exact, dm->begline,
              dm->endline);
  dfamustfree (dm);
  t_free (d);
  return out;
}

static void
must_is (char const *pat, reg_syntax_t bits, char const *expected)
{
  char const *got = M (pat, bits);
  if (strcmp (got, expected) != 0)
    UNIT_FAIL ("dfamust \"%s\" = \"%s\", expected \"%s\"", pat, got, expected);
}

/* ---- dfamust on whole patterns ---- */

TEST (dfamust_literal_strings_are_exact)
{
  t_locale ("C");
  must_is ("a", G, "a/100");
  must_is ("abc", G, "abc/100");
  must_is ("hello world", G, "hello world/100");
}

TEST (dfamust_anchors)
{
  t_locale ("C");
  must_is ("^abc", G, "abc/110");
  must_is ("abc$", G, "abc/101");
  must_is ("^abc$", G, "abc/111");
  must_is ("^ab|^ab", E, "ab/110");
  /* An anchor that is not at the edge breaks exactness.  */
  must_is ("a$b", E, "a/000");
  must_is ("a^b", E, "a/000");
  /* ^ on one side of | only: some branch needs a line start, but the
     result does not record one, so the string is not exact.  */
  must_is ("^ab|ab", E, "ab/000");
}

TEST (dfamust_nothing_required)
{
  t_locale ("C");
  must_is ("", G, "(none)");
  must_is ("a*", G, "(none)");
  must_is ("a\\?", G, "(none)");
  must_is (".", G, "(none)");
  must_is ("[ab]", G, "(none)");
  must_is ("a|b", E, "(none)");
  must_is ("^$", G, "(none)");
  must_is ("\\<\\>", G, "(none)");
}

TEST (dfamust_longest_required_substring)
{
  t_locale ("C");
  must_is ("abc.*de", G, "abc/000");
  must_is ("ab.*cde", G, "cde/000");
  must_is ("abc.*def", G, "abc/000");     /* ties: the first */
  must_is ("ab\\+c", G, "ab/000");
  must_is ("ab*c", G, "a/000");
  must_is ("[ab]c", G, "c/000");
  must_is ("x\\(abc\\)\\1y", G, "xabc/000");
  must_is ("a\\Bbc", G, "bc/000");
  must_is ("a.bc", G, "bc/000");
}

TEST (dfamust_alternation)
{
  t_locale ("C");
  must_is ("abc|abc", E, "abc/100");
  must_is ("ab|ac", E, "a/000");
  must_is ("xab|yab", E, "ab/000");
  must_is ("abc|xbcd", E, "bc/000");
  must_is ("abcd|bc", E, "bc/000");
  must_is ("(abc|abd)e", E, "ab/000");
  must_is ("q(abc|xbc)", E, "bc/000");
  must_is ("(ab|cd)", E, "(none)");
  /* Different "guaranteed" strings on the two sides: the whole is no
     longer known exactly, even when one side's string is the common
     substring.  */
  must_is ("ab|abc", E, "ab/000");
  must_is ("abc|ab", E, "ab/000");
  /* The common suffix of the two sides ("ab") joins what follows.  */
  must_is ("(xab|yab)c", E, "abc/000");
  must_is ("(xab|ab)c", E, "abc/000");
  must_is ("(ab|xab)c", E, "abc/000");
  must_is ("(xyab|zab)c", E, "abc/000");
  /* ... and the common prefix what precedes.  */
  must_is ("c(abx|aby)", E, "cab/000");
}

TEST (dfamust_runs_of_ordinary_characters)
{
  /* dfamust collects a run "x y CAT z CAT ..." at once; nested groups put
     characters next to each other in postfix order without a CAT between
     them, which must not be mistaken for a run.  */
  t_locale ("C");
  must_is ("xb(c(de))", E, "xbcde/100");
  must_is ("x(b(c(de)))f", E, "xbcdef/100");
  must_is ("(ab)(cd)", E, "abcd/100");
  must_is ("a(b(c))", E, "abc/100");
}

TEST (dfamust_sets)
{
  t_locale ("C");
  /* A singleton set is its member; an empty set requires nothing.  */
  must_is ("[a]bc", G, "abc/100");
  must_is ("[z-a]x", G, "x/000");
  /* Case folding in a unibyte locale: upper-cased, exact.  */
  must_is ("abc", G | RE_ICASE, "ABC/100");
  must_is ("a1", G | RE_ICASE, "A1/100");
  must_is ("[aA]b", G, "b/000");
  must_is ("[aA]b", G | RE_ICASE, "AB/100");
  /* A set of two letters that fold differently is not a member.  */
  must_is ("[ab]c", G | RE_ICASE, "C/000");
}

TEST (dfamust_stops_at_nul_token)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  dfaparse ("ab\0cd", 5, d);
  CHECK (dfamust (d) == NULL);
  t_free (d);
}

TEST (dfamust_utf8)
{
  t_locale ("C.UTF-8");
  must_is ("\xc3\xa9t\xc3\xa9", G, "\xc3\xa9t\xc3\xa9/100");
  must_is ("a.b", G, "a/000");
  /* Case-folded multibyte: alternatives, so no exact string.  */
  must_is ("ab", G | RE_ICASE, "(none)");
  /* 1(é|É): the alternatives share their lead byte, which joins "1".  */
  must_is ("1\xc3\xa9", G | RE_ICASE, "1\xc3/000");
  /* \w in UTF-8 is a BACKREF token.  */
  must_is ("ab\\wcd", G, "ab/000");
}

TEST (dfamust_generic_multibyte_anychar)
{
  t_locale_mb_generic ();
  must_is ("ab.cde", G, "cde/000");
}

TEST (dfamust_after_comp_is_not_used)
{
  /* dfamust reads the parse-order token array.  A DFA parsed only once
     gives the same answer twice.  */
  t_locale ("C");
  struct dfa *d = t_parse ("xyz", G, 0);
  struct dfamust *a = dfamust (d);
  struct dfamust *b = dfamust (d);
  CHECK_STR (a->must, b->must);
  dfamustfree (a);
  dfamustfree (b);
  dfamustfree (NULL);
  t_free (d);
}

/* ---- helpers ---- */

TEST (icatalloc_appends)
{
  char *s = xstrdup ("ab");
  char *r = icatalloc (s, "");
  CHECK (r == s);                       /* empty: unchanged */
  r = icatalloc (r, "cde");
  CHECK_STR (r, "abcde");
  r = icatalloc (r, "f");
  CHECK_STR (r, "abcdef");
  free (r);
  char *e = xstrdup ("");
  e = icatalloc (e, "x");
  CHECK_STR (e, "x");
  free (e);
}

TEST (freelist_frees_entries_only)
{
  char **cpp = xnmalloc (3, sizeof *cpp);
  cpp[0] = xstrdup ("a");
  cpp[1] = xstrdup ("b");
  cpp[2] = NULL;
  freelist (cpp);
  free (cpp);
  char *empty[] = { NULL };
  freelist (empty);
}

TEST (enlistnew_skips_substrings_of_existing)
{
  char **cpp = mklist (1, "abcd");
  cpp = enlistnew (cpp, xstrdup ("bc"));
  CHECK_STR (L (cpp), "abcd");
  cpp = enlistnew (cpp, xstrdup ("abcd"));
  CHECK_STR (L (cpp), "abcd");
  cpp = enlistnew (cpp, xstrdup ("xy"));
  CHECK_STR (L (cpp), "abcd,xy");
  droplist (cpp);
}

TEST (enlistnew_removes_obsoleted_strings)
{
  char **cpp = mklist (3, "ab", "cd", "ef");
  CHECK_STR (L (cpp), "ab,cd,ef");
  cpp = enlistnew (cpp, xstrdup ("abcdef"));
  CHECK_STR (L (cpp), "abcdef");
  droplist (cpp);
  cpp = mklist (3, "ab", "zz", "cd");
  cpp = enlistnew (cpp, xstrdup ("abcd"));
  CHECK_STR (L (cpp), "zz,abcd");
  droplist (cpp);
  cpp = mklist (2, "zz", "ab");
  cpp = enlistnew (cpp, xstrdup ("xaby"));
  CHECK_STR (L (cpp), "zz,xaby");
  droplist (cpp);
}

TEST (enlist_copies_a_prefix)
{
  char **cpp = xzalloc (sizeof *cpp);
  cpp = enlist (cpp, "hello", 3);
  CHECK_STR (L (cpp), "hel");
  cpp = enlist (cpp, "he", 2);
  CHECK_STR (L (cpp), "hel");
  droplist (cpp);
}

TEST (comsubs_common_substrings)
{
  char l[] = "abcde";
  char **c = comsubs (l, "xbcdy");
  CHECK_STR (L (c), "bcd");
  droplist (c);
  char l2[] = "abab";
  c = comsubs (l2, "ab");
  CHECK_STR (L (c), "ab");
  droplist (c);
  char l3[] = "xyz";
  c = comsubs (l3, "abc");
  CHECK_STR (L (c), "");
  droplist (c);
  char l4[] = "abXcd";
  c = comsubs (l4, "cdYab");
  CHECK_STR (L (c), "ab,cd");
  droplist (c);
  char l5[] = "";
  c = comsubs (l5, "abc");
  CHECK_STR (L (c), "");
  droplist (c);
  /* The longest run among several occurrences in RIGHT.  */
  char l6[] = "abc";
  c = comsubs (l6, "ab abc a");
  CHECK_STR (L (c), "abc");
  droplist (c);
}

TEST (addlists_merges_with_obsoletion)
{
  char **a = mklist (2, "ab", "q");
  char **b = mklist (2, "abc", "r");
  a = addlists (a, b);
  CHECK_STR (L (a), "q,abc,r");
  CHECK_STR (L (b), "abc,r");       /* source unchanged */
  droplist (a);
  droplist (b);
}

TEST (inboth_common_substrings_of_two_lists)
{
  char **a = mklist (2, "abcd", "xyz");
  char **b = mklist (2, "bcq", "zz");
  char **c = inboth (a, b);
  CHECK_STR (L (c), "bc,z");
  droplist (c);
  char **e = xzalloc (sizeof *e);
  c = inboth (a, e);
  CHECK_STR (L (c), "");
  droplist (c);
  c = inboth (e, a);
  CHECK_STR (L (c), "");
  droplist (c);
  droplist (a);
  droplist (b);
  droplist (e);
}

TEST (allocmust_resetmust_freemust)
{
  must *a = allocmust (NULL, 4);
  CHECK (a->prev == NULL);
  CHECK (a->in[0] == NULL);
  CHECK_STR (a->left, "");
  CHECK_STR (a->right, "");
  CHECK_STR (a->is, "");
  CHECK (!a->begline && !a->endline);
  must *b = allocmust (a, 2);
  CHECK (b->prev == a);
  strcpy (b->is, "x");
  strcpy (b->left, "x");
  strcpy (b->right, "x");
  b->in = enlist (b->in, "x", 1);
  b->begline = b->endline = true;
  resetmust (b);
  CHECK (b->in[0] == NULL);
  CHECK_STR (b->is, "");
  CHECK_STR (b->left, "");
  CHECK_STR (b->right, "");
  CHECK (!b->begline && !b->endline);
  CHECK (b->prev == a);
  freemust (b);
  freemust (a);
}
