/* src/pcresearch.c: PCRE2 failures, injected.  pcresearch.c's calls of
   pcre2_match, pcre2_config and pcre2_jit_stack_create are redirected (by
   macros defined after <pcre2.h>, whose include guard keeps them when
   pcresearch.c includes it again) to wrappers that return a queued failure
   and otherwise call the real PCRE2 function; pcre2_set_depth_limit and free
   are recorded.  This reaches every
   diagnostic of Pexecute, jit_exec's depth-limit retry and its overflow
   check, the failure to create a bigger JIT stack, and Pcompile's "no
   Unicode support" error.  A real match limit is also exercised.  */
#include <config.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>

/* A queued value of FAKE_PASS calls the real pcre2_match.  */
enum { FAKE_PASS = 1 << 30 };
static int fake_match[8];
static int fake_match_n, fake_match_i;
static int match_calls;

static int
fault_pcre2_match (pcre2_code const *code, PCRE2_SPTR subject, PCRE2_SIZE length,
                   PCRE2_SIZE offset, uint32_t options, pcre2_match_data *data,
                   pcre2_match_context *mcontext)
{
  match_calls++;
  if (fake_match_i < fake_match_n)
    {
      int v = fake_match[fake_match_i++];
      if (v != FAKE_PASS)
        return v;
    }
  return pcre2_match_8 (code, subject, length, offset, options, data, mcontext);
}

static bool fake_no_unicode, fake_config_error;
static int64_t fake_depthlimit = -1;

static int
fault_pcre2_config (uint32_t what, void *where)
{
  if (what == PCRE2_CONFIG_UNICODE && fake_config_error)
    return PCRE2_ERROR_BADOPTION;
  if (what == PCRE2_CONFIG_UNICODE && fake_no_unicode)
    {
      *(uint32_t *) where = 0;
      return 0;
    }
  if (what == PCRE2_CONFIG_DEPTHLIMIT && 0 <= fake_depthlimit)
    {
      *(uint32_t *) where = fake_depthlimit;
      return 0;
    }
  return pcre2_config_8 (what, where);
}

static bool fake_no_jit_stack;

static pcre2_jit_stack *
fault_pcre2_jit_stack_create (PCRE2_SIZE start, PCRE2_SIZE max,
                              pcre2_general_context *gcontext)
{
  return (fake_no_jit_stack ? NULL
          : pcre2_jit_stack_create_8 (start, max, gcontext));
}

/* The depth limits jit_exec sets, in order.  */
static uint32_t depth_limits[8];
static int n_depth_limits;

static int
fault_pcre2_set_depth_limit (pcre2_match_context *mcontext, uint32_t value)
{
  if (n_depth_limits < 8)
    depth_limits[n_depth_limits++] = value;
  return pcre2_set_depth_limit_8 (mcontext, value);
}

/* The buffers pcresearch.c passed to free, with their first bytes.  */
static char freed_head[64][16];
static int nfreed;

static void
recording_free (void *p)
{
  if (p && nfreed < 64)
    {
      size_t n = malloc_usable_size (p);
      memset (freed_head[nfreed], 0, sizeof freed_head[nfreed]);
      memcpy (freed_head[nfreed], p, n < 15 ? n : 15);
      nfreed++;
    }
  free (p);
}

#undef pcre2_match
#define pcre2_match fault_pcre2_match
#undef pcre2_set_depth_limit
#define pcre2_set_depth_limit fault_pcre2_set_depth_limit
#define free recording_free
#undef pcre2_config
#define pcre2_config fault_pcre2_config
#undef pcre2_jit_stack_create
#define pcre2_jit_stack_create fault_pcre2_jit_stack_create

#include "pcresearch.c"
#undef free
#include "unit.h"
#include "test_matchers_util.h"
#include "exitfail.h"

SIGNATURE (jit_exec, int, struct pcre_comp *, const char *, idx_t, idx_t, int);
SIGNATURE (Pcompile, void *, char *, idx_t, reg_syntax_t, bool);
SIGNATURE (Pexecute, ptrdiff_t, void *, const char *, idx_t, idx_t *, const char *);

static void
setup (char const *locale)
{
  use_locale (locale);
  match_icase = match_words = match_lines = false;
  eolbyte = '\n';
  exit_failure = EXIT_TROUBLE;
}

static struct pcre_comp *
pcomp (char const *pat)
{
  idx_t len = strlen (pat);
  return Pcompile (mkpat (pat, len), len, 0, false);
}

static void
queue (int n, ...)
{
  va_list ap;
  va_start (ap, n);
  for (int i = 0; i < n; i++)
    fake_match[i] = va_arg (ap, int);
  va_end (ap);
  fake_match_n = n;
  fake_match_i = 0;
  match_calls = 0;
}

static ptrdiff_t
pexec (void *pc, char const *text, idx_t *size)
{
  idx_t len = strlen (text);
  return Pexecute (pc, mkbuf (text, len), len, size, NULL);
}

/* Pexecute must die with MSG after PCRE2 returns ERR.  */
static void
check_dies (int err, char const *msg)
{
  setup ("C");
  struct pcre_comp *pc = pcomp ("a");
  queue (1, err);
  idx_t size;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pexec (pc, "a\n", &size)));
  CHECK_STR (read_file ("err"), msg);
}

/* ---- the wrappers pass through ---- */

TEST (pcresearch_faults_wrappers_pass_through)
{
  setup ("C");
  struct pcre_comp *pc = pcomp ("b");
  queue (0);
  idx_t size;
  CHECK_INT (pexec (pc, "a\nb\n", &size), 2);
  CHECK (match_calls > 0);
}

/* ---- Pexecute's diagnostics ---- */

TEST (pcresearch_Pexecute_nomemory_dies)
{
  check_dies (PCRE2_ERROR_NOMEMORY, "grep: (standard input): memory exhausted\n");
}

TEST (pcresearch_Pexecute_jit_stacklimit_dies)
{
  /* Only when the stack cannot grow any more: jit_exec returns the error.  */
  setup ("C");
  struct pcre_comp *pc = pcomp ("a");
  pc->jit_stack_size = IDX_MAX;
  queue (1, PCRE2_ERROR_JIT_STACKLIMIT);
  idx_t size;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pexec (pc, "a\n", &size)));
  CHECK_STR (read_file ("err"), "grep: (standard input): exhausted PCRE JIT stack\n");
}

TEST (pcresearch_Pexecute_matchlimit_dies)
{
  check_dies (PCRE2_ERROR_MATCHLIMIT,
              "grep: (standard input): exceeded PCRE's backtracking limit\n");
}

TEST (pcresearch_Pexecute_real_matchlimit_dies)
{
  /* A real match limit: catastrophic backtracking under a tiny limit.  */
  setup ("C");
  struct pcre_comp *pc = pcomp ("^(a+)+$");
  pc->mcontext = pcre2_match_context_create (pc->gcontext);
  pcre2_set_match_limit (pc->mcontext, 100);
  queue (0);
  idx_t size;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"),
                              pexec (pc, "aaaaaaaaaaaaaaaaaaaaaaaaaaaab\n", &size)));
  CHECK_STR (read_file ("err"),
             "grep: (standard input): exceeded PCRE's backtracking limit\n");
}

TEST (pcresearch_Pexecute_depthlimit_dies)
{
  /* DEPTHLIMIT whose limit cannot be doubled any more.  */
  setup ("C");
  struct pcre_comp *pc = pcomp ("a");
  fake_depthlimit = UINT32_MAX;
  queue (1, PCRE2_ERROR_DEPTHLIMIT);
  idx_t size;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pexec (pc, "a\n", &size)));
  CHECK_STR (read_file ("err"),
             "grep: (standard input): exceeded PCRE's nested backtracking limit\n");
}

TEST (pcresearch_Pexecute_recurseloop_dies)
{
  check_dies (PCRE2_ERROR_RECURSELOOP,
              "grep: (standard input): PCRE detected recurse loop\n");
}

TEST (pcresearch_Pexecute_heaplimit_dies)
{
  check_dies (PCRE2_ERROR_HEAPLIMIT,
              "grep: (standard input): exceeded PCRE's heap limit\n");
}

TEST (pcresearch_Pexecute_other_error_dies)
{
  check_dies (PCRE2_ERROR_INTERNAL,
              "grep: (standard input): internal PCRE error: -44\n");
  check_dies (PCRE2_ERROR_BADOFFSET,
              "grep: (standard input): internal PCRE error: -33\n");
}

TEST (pcresearch_Pexecute_error_names_input_file)
{
  /* The diagnostic names grep's current input; without one, stdin.  */
  setup ("C");
  struct pcre_comp *pc = pcomp ("a");
  queue (1, PCRE2_ERROR_NOMEMORY);
  idx_t size;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pexec (pc, "x\na\n", &size)));
  CHECK_STR (read_file ("err"), "grep: (standard input): memory exhausted\n");
}

TEST (pcresearch_Pexecute_zero_from_pcre_dies)
{
  /* pcre2_match returns 0 only when the ovector is too small, which cannot
     happen with match data created from the pattern: an internal error.  */
  check_dies (0, "grep: (standard input): internal PCRE error: 0\n");
}

TEST (pcresearch_Pexecute_jit_stack_growth_limit)
{
  /* jit_exec doubles the stack while its size is at most half the maximum
     (IDX_MAX here): at exactly half it still tries (and creating the stack
     fails: "memory exhausted"); one more and the error is returned, which
     Pexecute reports.  */
  setup ("C");
  struct pcre_comp *pc = pcomp ("a");
  pc->jit_stack_size = IDX_MAX / 2;
  fake_no_jit_stack = true;
  queue (1, PCRE2_ERROR_JIT_STACKLIMIT);
  idx_t size;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pexec (pc, "a\n", &size)));
  CHECK_STR (read_file ("err"), "grep: memory exhausted\n");
  pc->jit_stack_size = IDX_MAX / 2 + 1;
  queue (1, PCRE2_ERROR_JIT_STACKLIMIT);
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pexec (pc, "a\n", &size)));
  CHECK_STR (read_file ("err"), "grep: (standard input): exhausted PCRE JIT stack\n");
}

TEST (pcresearch_Pexecute_error_matching_valid_prefix_dies)
{
  /* "ab\xc3x": PCRE reports the encoding error at offset 2; matching the
     valid prefix "ab" again fails with a real error, which is fatal (only
     PCRE2_ERROR_NOMATCH moves on past the bad byte).  */
  setup ("C.UTF-8");
  struct pcre_comp *pc = pcomp ("x");
  queue (2, FAKE_PASS, PCRE2_ERROR_MATCHLIMIT);
  idx_t size;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"),
                              pexec (pc, "ab\xc3x\n", &size)));
  CHECK_STR (read_file ("err"),
             "grep: (standard input): exceeded PCRE's backtracking limit\n");
  /* Without the injected error the "x" after the bad byte matches.  */
  queue (0);
  CHECK_INT (pexec (pc, "ab\xc3x\n", &size), 0);
}

TEST (pcresearch_Pexecute_bad_utf8_from_pcre_is_not_fatal)
{
  /* A UTF-8 error code is never fatal: Pexecute treats the reported byte
     as unmatchable data and searches on after it.  */
  setup ("C.UTF-8");
  struct pcre_comp *pc = pcomp ("a");
  queue (1, PCRE2_ERROR_UTF8_ERR3);
  idx_t size;
  /* The injected error says the subject is bad from its start
     (startchar 0 from the earlier failed match): the empty prefix does not
     match "a", so the first byte is skipped and "a" is found after it.  */
  CHECK_INT (pexec (pc, "xa\n", &size), 0);
}

/* ---- jit_exec ---- */

TEST (pcresearch_jit_exec_depthlimit_retry)
{
  /* DEPTHLIMIT: the limit is doubled in a new match context, and the match
     is retried; a second time the context is reused.  */
  setup ("C");
  struct pcre_comp *pc = pcomp ("b");
  CHECK (pc->mcontext == NULL);
  fake_depthlimit = 1000;
  n_depth_limits = 0;
  queue (1, PCRE2_ERROR_DEPTHLIMIT);
  CHECK_INT (jit_exec (pc, "ab", 2, 0, 0), 1);
  CHECK_INT (match_calls, 2);
  CHECK (pc->mcontext != NULL);
  /* The new limit is twice PCRE2's configured default.  */
  CHECK_INT (n_depth_limits, 1);
  CHECK_INT (depth_limits[0], 2000);
  pcre2_match_context *mc = pc->mcontext;
  queue (2, PCRE2_ERROR_DEPTHLIMIT, PCRE2_ERROR_DEPTHLIMIT);
  CHECK_INT (jit_exec (pc, "ab", 2, 0, 0), 1);
  CHECK_INT (match_calls, 3);
  CHECK (pc->mcontext == mc);
  /* Each retry doubles the configured default again, not the limit last
     set: the limit stays at twice the default (so a match that keeps
     exceeding it would be retried forever).  */
  CHECK_INT (n_depth_limits, 3);
  CHECK_INT (depth_limits[1], 2000);
  CHECK_INT (depth_limits[2], 2000);
}

TEST (pcresearch_jit_exec_depthlimit_overflow)
{
  setup ("C");
  struct pcre_comp *pc = pcomp ("b");
  fake_depthlimit = (int64_t) UINT32_MAX / 2 + 1;
  queue (1, PCRE2_ERROR_DEPTHLIMIT);
  CHECK_INT (jit_exec (pc, "ab", 2, 0, 0), PCRE2_ERROR_DEPTHLIMIT);
  CHECK_INT (match_calls, 1);
  CHECK (pc->mcontext == NULL);
  /* Just below the overflow: doubled and retried.  */
  fake_depthlimit = (int64_t) UINT32_MAX / 2;
  queue (1, PCRE2_ERROR_DEPTHLIMIT);
  CHECK_INT (jit_exec (pc, "ab", 2, 0, 0), 1);
}

TEST (pcresearch_jit_exec_stacklimit_grows)
{
  setup ("C");
  struct pcre_comp *pc = pcomp ("b");
  queue (2, PCRE2_ERROR_JIT_STACKLIMIT, PCRE2_ERROR_JIT_STACKLIMIT);
  CHECK_INT (jit_exec (pc, "ab", 2, 0, 0), 1);
  CHECK_INT (match_calls, 3);
  CHECK_INT (pc->jit_stack_size, 128 << 10);
  CHECK (pc->jit_stack != NULL);
  CHECK (pc->mcontext != NULL);
}

TEST (pcresearch_jit_exec_stack_create_failure_dies)
{
  setup ("C");
  struct pcre_comp *pc = pcomp ("b");
  fake_no_jit_stack = true;
  queue (1, PCRE2_ERROR_JIT_STACKLIMIT);
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), jit_exec (pc, "ab", 2, 0, 0)));
  CHECK_STR (read_file ("err"), "grep: memory exhausted\n");
}

TEST (pcresearch_jit_exec_other_errors_returned)
{
  setup ("C");
  struct pcre_comp *pc = pcomp ("b");
  queue (1, PCRE2_ERROR_MATCHLIMIT);
  CHECK_INT (jit_exec (pc, "ab", 2, 0, 0), PCRE2_ERROR_MATCHLIMIT);
  CHECK_INT (match_calls, 1);
}

/* ---- Pcompile without Unicode support ---- */

TEST (pcresearch_Pcompile_without_unicode_dies)
{
  setup ("C.UTF-8");
  fake_no_unicode = true;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pcomp ("a")));
  CHECK_STR (read_file ("err"),
             "grep: -P supports only unibyte locales on this platform\n");
  fake_no_unicode = false;
  fake_config_error = true;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pcomp ("a")));
  CHECK_STR (read_file ("err"),
             "grep: -P supports only unibyte locales on this platform\n");
  /* A unibyte locale does not ask.  */
  setup ("C");
  CHECK (pcomp ("a") != NULL);
}

/* ---- what Pcompile frees ---- */

static bool
freed_starting_with (char const *prefix)
{
  for (int i = 0; i < nfreed; i++)
    if (strncmp (freed_head[i], prefix, strlen (prefix)) == 0)
      return true;
  return false;
}

TEST (pcresearch_Pcompile_frees_word_wrapper)
{
  /* -w: the wrapped copy of the pattern is freed once compiled.  */
  setup ("C");
  match_words = true;
  nfreed = 0;
  struct pcre_comp *pc = pcomp ("ab");
  CHECK (freed_starting_with ("(?<!\\w)(?:ab"));
  idx_t size;
  CHECK_INT (pexec (pc, "xab\n-ab-\n", &size), 4);
  /* -x uses PCRE2_EXTRA_MATCH_LINE: no wrapper to free.  */
  match_words = false;
  match_lines = true;
  nfreed = 0;
  pcomp ("ab");
  CHECK (!freed_starting_with ("(?<!"));
  CHECK (!freed_starting_with ("^(?:"));
}
