/* lib/dfa.c memory ownership: every allocation that dfasyntax, dfaparse,
   dfacomp, dfassbuild, dfaexec (with its state, transition and multibyte
   caches and their MAX_TRCOUNT flushes), dfamust and the position-set
   helpers make is released by dfafree / dfamustfree / the helper that
   replaces it.  Nothing else can observe a forgotten free (), so this test
   program counts live heap blocks: it defines malloc, calloc, realloc,
   reallocarray and free itself (glibc lets a program replace them) on top
   of glibc's __libc_* functions.

   Each scenario runs once to warm up anything glibc caches for good (the
   EUC-JP gconv module, locale data), then again between two counts, which
   must be equal.  */
#include "dfa.c"
#include "unit.h"
#include "test_dfa_util.h"

/* gnulib's <stdlib.h> may rename these (realloc is rpl_realloc, a
   wrapper around the real one); define the real symbols.  */
#undef malloc
#undef calloc
#undef realloc
#undef reallocarray
#undef free

extern void *__libc_malloc (size_t);
extern void *__libc_calloc (size_t, size_t);
extern void *__libc_realloc (void *, size_t);
extern void __libc_free (void *);

static long live;               /* blocks allocated and not yet freed */

void *
malloc (size_t n)
{
  void *p = __libc_malloc (n);
  live += p != NULL;
  return p;
}

void *
calloc (size_t n, size_t s)
{
  void *p = __libc_calloc (n, s);
  live += p != NULL;
  return p;
}

void *
realloc (void *old, size_t n)
{
  void *p = __libc_realloc (old, n);
  if (!old)
    live += p != NULL;
  else if (!n && !p)
    live--;                     /* realloc (P, 0) freed P */
  return p;
}

void *
reallocarray (void *old, size_t n, size_t s)
{
  size_t bytes;
  if (__builtin_mul_overflow (n, s, &bytes))
    {
      errno = ENOMEM;
      return NULL;
    }
  return realloc (old, bytes);
}

void
free (void *p)
{
  live -= p != NULL;
  __libc_free (p);
}

/* Run SCENARIO twice and check that the second run leaves no block
   behind.  */
static void
no_leak (char const *what, void (*scenario) (void))
{
  scenario ();
  long before = live;
  scenario ();
  if (live != before)
    UNIT_FAIL ("%s: %ld heap blocks left behind", what, live - before);
}

/* The allocator is really in use (calls from dfa.c reach it).  */
TEST (leaks_counter_sees_dfa_allocations)
{
  t_locale ("C");
  long before = live;
  struct dfa *d = dfaalloc ();
  CHECK_INT (live, before + 1);
  dfasyntax (d, &t_li, RE_SYNTAX_GREP, 0);
  dfacomp ("ab*c", 4, d, true);
  CHECK (live > before + 1);
  dfafree (d);
  CHECK_INT (live, before + 1);
  free (d);
  CHECK_INT (live, before);
}

static char const *const patterns[] = {
  "a", "abc", "a*b+c?", "(ab|cd)*e", "^x$", "\\<w\\>", "\\bq\\B", "[a-z]+",
  "[^ab]x", "a{2,4}", "(a)\\1", "[[:alpha:]]+[[:digit:]]", "a.b", "",
  "x|y|z", "((a|b)c)*d", "\\w\\W\\s\\S", "[[=a=]]", "[[.a.]]",
};

static void
compile_exec_free (reg_syntax_t bits, bool searchflag)
{
  static char const text[] = "xx abc cd e\nw q x\naab 1 a.b\nzz\n";
  for (size_t i = 0; i < sizeof patterns / sizeof *patterns; i++)
    {
      struct dfa *d = t_comp (patterns[i], bits, T_EGREP_OPTS, searchflag);
      bool backref = false;
      idx_t count = 0;
      t_exec_len (d, text, sizeof text - 1, false, &count, &backref);
      t_exec_len (d, text, sizeof text - 1, true, &count, &backref);
      if (d->superset)
        t_exec_len (d->superset, text, sizeof text - 1, false, &count,
                    &backref);
      t_free (d);
    }
}

static void
scenario_c_search (void)
{
  compile_exec_free (RE_SYNTAX_EGREP, true);
  compile_exec_free (RE_SYNTAX_EGREP | RE_ICASE, true);
}

static void
scenario_c_exact (void)
{
  compile_exec_free (RE_SYNTAX_EGREP, false);
}

TEST (leaks_compile_exec_free_c_locale)
{
  t_locale ("C");
  no_leak ("C, searching", scenario_c_search);
  no_leak ("C, exact", scenario_c_exact);
}

static void
scenario_utf8 (void)
{
  compile_exec_free (RE_SYNTAX_EGREP, true);
  compile_exec_free (RE_SYNTAX_EGREP | RE_ICASE, true);
  static char const *const mb[] = { "\xc3\xa9.", "[\xc3\xa9" "a]+", "[^a]x",
                                    ".*\xe2\x82\xac" };
  static char const text[] = "\xc3\xa9x a\xe2\x82\xac\n\xff\xc3\xa9" "ax\n";
  for (int i = 0; i < 4; i++)
    {
      struct dfa *d = t_comp (mb[i], RE_SYNTAX_EGREP, 0, true);
      bool backref = false;
      t_exec_len (d, text, sizeof text - 1, false, NULL, &backref);
      t_free (d);
    }
}

TEST (leaks_compile_exec_free_utf8)
{
  t_locale ("C.UTF-8");
  no_leak ("C.UTF-8", scenario_utf8);
}

static void
scenario_eucjp (void)
{
  compile_exec_free (RE_SYNTAX_EGREP, true);
  static char const *const mb[] = { "\xa4\xa2.", "[\xa4\xa2" "a]+", "[^a]x",
                                    ".*\xa4\xa4", "a.b" };
  static char const text[] = "\xa4\xa2x a\xa4\xa4\n\xff\xa4\xa2" "ab\n"
                             "a\xa4\xa2" "b\n";
  for (int i = 0; i < 5; i++)
    {
      struct dfa *d = t_comp (mb[i], RE_SYNTAX_EGREP, 0, true);
      bool backref = false;
      t_exec_len (d, text, sizeof text - 1, false, NULL, &backref);
      t_exec_len (d, text, sizeof text - 1, true, NULL, &backref);
      t_free (d);
    }
}

TEST (leaks_compile_exec_free_eucjp)
{
  t_locale_eucjp ();
  no_leak ("EUC-JP", scenario_eucjp);
}

/* A text that forces more than MAX_TRCOUNT states and transition tables,
   so build_state, dfaexec_main and transit_state flush their caches.  */
static char *
many_states_text (char const *const *alphabet, int nalpha, int n,
                  idx_t *size)
{
  char *t = xmalloc (n * 4 + 1);
  idx_t k = 0;
  unsigned x = 12345;
  for (int i = 0; i < n; i++)
    {
      x = x * 1103515245 + 12345;
      char const *s = alphabet[(x >> 16) % nalpha];
      size_t l = strlen (s);
      memcpy (t + k, s, l);
      k += l;
    }
  *size = k;
  return t;
}

static void
scenario_flush_c (void)
{
  static char const *const ab[] = { "a", "b" };
  idx_t size;
  char *text = many_states_text (ab, 2, 8000, &size);
  struct dfa *d = t_comp ("a[ab]{12}c", RE_SYNTAX_EGREP, 0, true);
  /* The first call builds more than MAX_TRCOUNT states and transition
     tables (build_state flushes the tables); the second starts by
     trimming the states (dfaexec_main).  */
  t_exec_len (d, text, size, false, NULL, NULL);
  CHECK (MAX_TRCOUNT <= d->sindex);
  t_exec_len (d, text, size, false, NULL, NULL);
  t_free (d);
  free (text);
}

static void
scenario_flush_accepting (void)
{
  /* With '$' the states after the twelfth [ab] accept only before a
     newline, so on a long line they get failure tables (d->fails) that
     the flush in build_state must free as well.  */
  static char const *const ab[] = { "a", "b" };
  idx_t size;
  char *text = many_states_text (ab, 2, 8000, &size);
  struct dfa *d = t_comp ("a[ab]{11}$", RE_SYNTAX_EGREP, 0, true);
  CHECK_INT (t_exec_len (d, text, size, false, NULL, NULL), -1);
  bool any_fails = false;
  for (idx_t i = 0; i < d->tralloc; i++)
    any_fails |= d->fails[i] != NULL;
  CHECK (any_fails);
  t_exec_len (d, text, size, false, NULL, NULL);
  t_free (d);
  free (text);
}

static void
scenario_flush_eucjp (void)
{
  static char const *const ab[] = { "a", "b", "\xa4\xa2" };
  idx_t size;
  char *text = many_states_text (ab, 3, 8000, &size);
  struct dfa *d = t_comp ("a.{11}c", RE_SYNTAX_EGREP, 0, true);
  bool backref = false;
  t_exec_len (d, text, size, false, NULL, &backref);
  CHECK (!backref);
  CHECK (MAX_TRCOUNT <= d->sindex);
  t_exec_len (d, text, size, false, NULL, &backref);
  t_free (d);
  free (text);
}

TEST (leaks_state_and_transition_cache_flushes)
{
  t_locale ("C");
  no_leak ("C, MAX_TRCOUNT flushes", scenario_flush_c);
  no_leak ("C, flushes with failure tables", scenario_flush_accepting);
  t_locale_eucjp ();
  no_leak ("EUC-JP, MAX_TRCOUNT flushes", scenario_flush_eucjp);
}

static void
scenario_parse_only (void)
{
  /* dfafree after dfaparse alone (grep frees a DFA it never compiled
     when another pattern fails), and after dfacomp of a parsed DFA.  */
  for (size_t i = 0; i < sizeof patterns / sizeof *patterns; i++)
    {
      struct dfa *d = t_parse (patterns[i], RE_SYNTAX_EGREP, T_EGREP_OPTS);
      t_free (d);
      d = t_parse (patterns[i], RE_SYNTAX_EGREP, T_EGREP_OPTS);
      dfacomp (NULL, 0, d, true);
      t_free (d);
    }
}

TEST (leaks_parse_only_and_parse_then_comp)
{
  t_locale ("C");
  no_leak ("C, parse", scenario_parse_only);
  t_locale ("C.UTF-8");
  no_leak ("C.UTF-8, parse", scenario_parse_only);
  t_locale_eucjp ();
  no_leak ("EUC-JP, parse", scenario_parse_only);
}

static void
scenario_must (void)
{
  static char const *const pats[] = {
    "abc", "ab|cd", "x(abc|abd)y", "(foo|foobar)baz", "a*bcd*", "^abc$",
    "[ab]cd", "xyz(abc)*", "(abcd|bcde|cdef)", "a(bc|bd)(ef|eg)h", "\\<ab\\>",
  };
  for (size_t i = 0; i < sizeof pats / sizeof *pats; i++)
    {
      struct dfa *d = t_parse (pats[i], RE_SYNTAX_EGREP, T_EGREP_OPTS);
      struct dfamust *dm = dfamust (d);
      if (dm)
        dfamustfree (dm);
      dfacomp (NULL, 0, d, true);
      t_free (d);
    }
}

TEST (leaks_dfamust)
{
  t_locale ("C");
  no_leak ("dfamust", scenario_must);
  t_locale ("C.UTF-8");
  no_leak ("dfamust, C.UTF-8", scenario_must);
}

static void
scenario_copysyntax (void)
{
  struct dfa *d = t_comp ("a(b|c)*d", RE_SYNTAX_EGREP, 0, true);
  struct dfa *c = dfaalloc ();
  dfacopysyntax (c, d);
  dfacomp ("x+y", 3, c, true);
  t_exec_len (c, "xxy\n", 4, false, NULL, NULL);
  t_free (c);
  t_free (d);
}

TEST (leaks_dfacopysyntax)
{
  t_locale ("C.UTF-8");
  no_leak ("dfacopysyntax", scenario_copysyntax);
}
