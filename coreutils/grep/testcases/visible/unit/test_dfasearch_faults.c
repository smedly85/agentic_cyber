/* src/dfasearch.c: failures injected into the regex fallback, and what
   GEAcompile frees.  dfasearch.c's calls of re_search, re_match and free are
   redirected (by macros defined after <regex.h>, <stdlib.h> and "xalloc.h",
   whose include guards keep them when dfasearch.c includes those headers
   again) to wrappers that return a queued result or record the call, and
   otherwise call the real function; xirealloc poisons the bytes it adds.  This reaches the "memory exhausted" exits of
   EGexecute's -w loop (the shorter-match re_match and the look-further
   re_search), which a real allocation failure can reach only between two
   calls on the same line, and shows that GEAcompile frees its PATTERN
   argument when it builds a -w/-x wrapper for a pattern list without
   back-references.  */
#include <config.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <regex.h>

/* A queued value of FAKE_PASS calls the real function.  */
enum { FAKE_PASS = 1 << 30 };

static regoff_t fake_search[8], fake_match[8];
static int fake_search_n, fake_search_i, fake_match_n, fake_match_i;
static int search_calls, match_calls;

static regoff_t
fault_re_search (struct re_pattern_buffer *buffer, char const *string,
                 regoff_t length, regoff_t start, regoff_t range,
                 struct re_registers *regs)
{
  search_calls++;
  if (fake_search_i < fake_search_n)
    {
      regoff_t v = fake_search[fake_search_i++];
      if (v != FAKE_PASS)
        return v;
    }
  return re_search (buffer, string, length, start, range, regs);
}

static regoff_t
fault_re_match (struct re_pattern_buffer *buffer, char const *string,
                regoff_t length, regoff_t start, struct re_registers *regs)
{
  match_calls++;
  if (fake_match_i < fake_match_n)
    {
      regoff_t v = fake_match[fake_match_i++];
      if (v != FAKE_PASS)
        return v;
    }
  return re_match (buffer, string, length, start, regs);
}

/* The pointers dfasearch.c passed to free, most recent last, with their
   first bytes.  */
static void *freed[256];
static char freed_head[256][40];
static int nfreed;

static void
recording_free (void *p)
{
  if (p && nfreed < 256)
    {
      size_t n = malloc_usable_size (p);
      memset (freed_head[nfreed], 0, sizeof freed_head[nfreed]);
      memcpy (freed_head[nfreed], p, n < 39 ? n : 39);
      freed[nfreed++] = p;
    }
  free (p);
}

/* xirealloc that fills the bytes past the old block with '~', so a byte a
   caller forgets to copy into a grown buffer shows up.  */
#include "xalloc.h"
static void *
poisoning_xirealloc (void *p, idx_t s)
{
  size_t old = p ? malloc_usable_size (p) : 0;
  char *q = xirealloc (p, s);
  if ((size_t) s > old)
    memset (q + old, '~', s - old);
  return q;
}

#define xirealloc poisoning_xirealloc
#define re_search fault_re_search
#define re_match fault_re_match
#define free recording_free
#include "dfasearch.c"
#undef re_search
#undef re_match
#undef free
#undef xirealloc

#include "unit.h"
#include "test_matchers_util.h"
#include "exitfail.h"

SIGNATURE (GEAcompile, void *, char *, idx_t, reg_syntax_t, bool);
SIGNATURE (EGexecute, ptrdiff_t, void *, const char *, idx_t, idx_t *, const char *);

static void
setup (char const *locale, bool icase, bool words, bool lines, char eol)
{
  use_locale (locale);
  match_icase = icase;
  match_words = words;
  match_lines = lines;
  eolbyte = eol;
  exit_failure = EXIT_TROUBLE;
}

static void
queue_search (int n, regoff_t const *v)
{
  memcpy (fake_search, v, n * sizeof *v);
  fake_search_n = n;
  fake_search_i = 0;
  search_calls = 0;
}

static void
queue_match (int n, regoff_t const *v)
{
  memcpy (fake_match, v, n * sizeof *v);
  fake_match_n = n;
  fake_match_i = 0;
  match_calls = 0;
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

static bool
freed_starting_with (char const *prefix)
{
  for (int i = 0; i < nfreed; i++)
    if (strncmp (freed_head[i], prefix, strlen (prefix)) == 0)
      return true;
  return false;
}

static bool
was_freed (void const *p)
{
  for (int i = 0; i < nfreed; i++)
    if (freed[i] == p)
      return true;
  return false;
}

/* ---- the wrappers pass through ---- */

TEST (dfasearch_faults_wrappers_pass_through)
{
  setup ("C", false, true, false, '\n');
  struct dfa_comp *dc = gcomp ("\\(o\\)\\1", RE_SYNTAX_GREP, false);
  queue_search (0, NULL);
  queue_match (0, NULL);
  idx_t size;
  /* "oo" in "foo" is not a word: a shorter match is tried (re_match), then
     a later one (re_search), which is the word "oo".  */
  CHECK_INT (gexec (dc, "foo oo\n", &size), 0);
  CHECK_INT (size, 7);
  CHECK (search_calls >= 2);
  CHECK (match_calls >= 1);
}

/* ---- EGexecute: regex failures are fatal ---- */

TEST (dfasearch_EGexecute_first_re_search_failure_dies)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("\\(o\\)\\1", RE_SYNTAX_GREP, false);
  regoff_t v[] = { -2 };
  queue_search (1, v);
  queue_match (0, NULL);
  idx_t size;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), gexec (dc, "foo\n", &size)));
  CHECK_STR (read_file ("err"), "grep: memory exhausted\n");
}

TEST (dfasearch_EGexecute_words_shorter_re_match_failure_dies)
{
  setup ("C", false, true, false, '\n');
  struct dfa_comp *dc = gcomp ("\\(o\\)\\1", RE_SYNTAX_GREP, false);
  regoff_t v[] = { -2 };
  queue_search (0, NULL);
  queue_match (1, v);
  idx_t size;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"),
                              gexec (dc, "foo oo\n", &size)));
  CHECK_STR (read_file ("err"), "grep: memory exhausted\n");
}

TEST (dfasearch_EGexecute_words_look_further_re_search_failure_dies)
{
  setup ("C", false, true, false, '\n');
  struct dfa_comp *dc = gcomp ("\\(o\\)\\1", RE_SYNTAX_GREP, false);
  /* The first search finds "oo" inside "foo"; the shorter match fails
     normally; the search further on fails with -2.  */
  regoff_t v[] = { FAKE_PASS, -2 };
  queue_search (2, v);
  queue_match (0, NULL);
  idx_t size;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"),
                              gexec (dc, "foo oo\n", &size)));
  CHECK_STR (read_file ("err"), "grep: memory exhausted\n");
}

TEST (dfasearch_EGexecute_words_look_further_no_match_stops)
{
  /* A plain -1 from the look-further search ends the -w loop: no match.  */
  setup ("C", false, true, false, '\n');
  struct dfa_comp *dc = gcomp ("\\(o\\)\\1", RE_SYNTAX_GREP, false);
  regoff_t v[] = { FAKE_PASS, -1 };
  queue_search (2, v);
  queue_match (0, NULL);
  idx_t size;
  CHECK_INT (gexec (dc, "foo oo\n", &size), -1);
}

/* ---- GEAcompile: what it frees ---- */

/* GEAcompile takes ownership of PATTERN when -w or -x makes it build a
   wrapped copy for the DFA and no pattern has a back-reference: the
   back-reference-free list it would compile as a regex is PATTERN itself,
   and "if (buf != pattern) free (buf)" (dfasearch.c:342) runs after PATTERN
   has been redirected to the wrapper.  grep's main never uses its pattern
   buffer again after compiling, so this is harmless there.  */
TEST (dfasearch_GEAcompile_frees_pattern_with_wrapper)
{
  setup ("C", false, true, false, '\n');
  char *p = mkpat ("ab", 2);
  nfreed = 0;
  struct dfa_comp *dc = GEAcompile (p, 2, RE_SYNTAX_GREP, false);
  CHECK (was_freed (p));
  idx_t size;
  CHECK_INT (gexec (dc, "xab\n-ab-\n", &size), 4);

  setup ("C", false, false, true, '\n');
  p = mkpat ("ab", 2);
  nfreed = 0;
  GEAcompile (p, 2, RE_SYNTAX_GREP, true);
  CHECK (was_freed (p));
}

TEST (dfasearch_GEAcompile_keeps_pattern_without_wrapper)
{
  setup ("C", false, false, false, '\n');
  char *p = mkpat ("ab", 2);
  nfreed = 0;
  GEAcompile (p, 2, RE_SYNTAX_GREP, true);
  CHECK (!was_freed (p));
  /* With a back-reference the regex list is a separate buffer, freed;
     PATTERN is kept even with -w.  */
  setup ("C", false, true, false, '\n');
  p = mkpat ("x\n\\(a\\)\\1\ny", 10);
  nfreed = 0;
  GEAcompile (p, 10, RE_SYNTAX_GREP, false);
  CHECK (!was_freed (p));
  CHECK (nfreed > 0);
}

/* The -w/-x wrapper given to the DFA is freed once the DFA is built.  */
TEST (dfasearch_GEAcompile_frees_wrapper)
{
  setup ("C", false, true, false, '\n');
  nfreed = 0;
  gcomp ("ab", RE_SYNTAX_GREP, false);
  CHECK (freed_starting_with ("\\(^\\|[^[:alnum:]_]\\)\\(ab"));
  setup ("C", false, false, true, '\n');
  nfreed = 0;
  gcomp ("ab", RE_SYNTAX_EGREP, false);
  CHECK (freed_starting_with ("^(ab)$"));
}

/* The plain patterns after the last back-reference pattern are appended to
   the combined regex list through xirealloc, up to their very last byte
   (here 'Q'; a byte not copied would be the wrapper's '~').  */
TEST (dfasearch_GEAcompile_backref_free_tail_copied_whole)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("\\(a\\)\\1\nfoo\nbarQ", RE_SYNTAX_GREP, false);
  CHECK_INT (dc->pcount, 2);
  struct re_registers regs;
  CHECK_INT (re_search (&dc->patterns[0], "--barQ", 6, 0, 6, &regs), 2);
  CHECK_INT (re_search (&dc->patterns[0], "--bar~", 6, 0, 6, &regs), -1);
  /* Plain patterns between back-reference ones go through xpalloc.  */
  dc = gcomp ("x\\(a\\)\\1\nfoo\n\\(b\\)\\1\nbarQ", RE_SYNTAX_GREP, false);
  CHECK_INT (re_search (&dc->patterns[0], "--barQ", 6, 0, 6, &regs), 2);
  CHECK_INT (re_search (&dc->patterns[0], "-foo", 4, 0, 4, &regs), 1);
  CHECK_INT (re_search (&dc->patterns[0], "--bar~", 6, 0, 6, &regs), -1);
}
