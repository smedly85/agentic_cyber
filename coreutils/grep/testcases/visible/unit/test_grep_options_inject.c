/* Fault injection into main ()'s pattern handling: fclose () failing after
   -f FILE was read, and the pattern hash table failing to be created or to
   take an entry (both end in xalloc_die ()).  The library calls are
   interposed by macros defined before grep.c is included (its headers are
   included first, so only grep.c's own calls are renamed); each wrapper calls
   the real function unless its fault is armed.  xstrdup () is interposed
   too, to check that parse_grep_colors () stops at the end of its copy.  */
#include <config.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "hash.h"
#include "xalloc.h"

static int fclose_errno;          /* nonzero: fclose closes, then fails so */
static int fclose_calls;
static int
opt_fclose (FILE *fp)
{
  fclose_calls++;
  int r = fclose (fp);
  if (fclose_errno)
    {
      errno = fclose_errno;
      return EOF;
    }
  return r;
}

static int insert_fail_after = -1;   /* >= 0: fail that many calls later */
static int
opt_hash_insert_if_absent (Hash_table *t, void const *e, void const **m)
{
  if (insert_fail_after == 0)
    return -1;
  if (0 < insert_fail_after)
    insert_fail_after--;
  return hash_insert_if_absent (t, e, m);
}

/* xstrdup () with bytes after the copy's terminating NUL: armed, the copy is
   followed by TAIL, so a parser that reads past the end of its string acts
   on TAIL (deterministically, instead of on whatever the heap holds).  */
static char const *xstrdup_tail;
static char *
opt_xstrdup (char const *s)
{
  size_t n = strlen (s) + 1;
  size_t t = xstrdup_tail ? strlen (xstrdup_tail) + 1 : 0;
  char *p = xmalloc (n + t);
  memcpy (p, s, n);
  if (t)
    memcpy (p + n, xstrdup_tail, t);
  return p;
}

static bool initialize_fails;
static Hash_table *
opt_hash_initialize (size_t c, Hash_tuning const *tu, Hash_hasher h,
                     Hash_comparator cmp, Hash_data_freer f)
{
  return initialize_fails ? nullptr : hash_initialize (c, tu, h, cmp, f);
}

#define fclose opt_fclose
#define hash_insert_if_absent opt_hash_insert_if_absent
#define hash_initialize opt_hash_initialize
#define xstrdup opt_xstrdup
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_options_util.h"

SIGNATURE (grep_main, int, int, char **);
SIGNATURE (update_patterns, idx_t, char *, idx_t, idx_t, const char *);

TEST (inject_pattern_file_fclose_error)
{
  write_file ("p", "a\n", 0644);
  write_file ("f", "a\n", 0644);
  fclose_errno = EIO;
  CHECK_RUN (RUN ("-f", "p", "f"), 2, "", "grep: p: Input/output error\n");
}

static void
after_fclose_count (int rc)
{
  (void) rc;
  CHECK_INT (fclose_calls, 2);
}

TEST (inject_pattern_file_fclose_once_per_file_not_for_stdin)
{
  write_file ("p", "a\n", 0644);
  write_file ("f", "a\nb\n", 0644);
  CHECK_RUN (RUN_AFTER (after_fclose_count, "-f", "p", "-f", "-", "-f", "p", "f"), 0,
             "a\n", "");
  /* With stdin, fclose is not called, so it cannot fail.  */
  fclose_errno = EIO;
  CHECK_RUN (RUN_IN ("b\n", "-f", "-", "f"), 0, "b\n", "");
}

TEST (inject_pattern_table_creation_fails)
{
  initialize_fails = true;
  CHECK_RUN (RUN ("a", "f"), 2, "", "grep: memory exhausted\n");
}

TEST (inject_pattern_insert_fails_operand)
{
  insert_fail_after = 0;
  CHECK_RUN (RUN ("a", "f"), 2, "", "grep: memory exhausted\n");
}

TEST (inject_pattern_insert_fails_later_pattern)
{
  write_file ("f", "a\n", 0644);
  insert_fail_after = 2;
  CHECK_RUN (RUN ("-e", "a", "-e", "b", "-e", "c", "f"), 2, "", "grep: memory exhausted\n");
  insert_fail_after = 3;
  CHECK_RUN (RUN ("-e", "a", "-e", "b", "-e", "c", "f"), 0, "a\n", "");
}

TEST (inject_update_patterns_direct)
{
  pattern_table = hash_initialize (0, 0, hash_pattern, compare_patterns, 0);
  char *keys = xstrdup ("a\nb\n");
  pattern_array = keys;
  insert_fail_after = 1;
  capture (stderr, "err");
  CHECK_EXITS (1, update_patterns (keys, 0, 4, ""));
  exit_failure = EXIT_TROUBLE;
  CHECK_EXITS (2, update_patterns (keys, 0, 4, ""));
  CHECK_STR (read_file ("err"), "grep: memory exhausted\ngrep: memory exhausted\n");
}

/* parse_grep_colors () works on an xstrdup () copy of GREP_COLORS and stops at
   its terminating NUL: what follows the copy in memory is never parsed.  */
TEST (inject_parse_grep_colors_stops_at_end_of_copy)
{
  xstrdup_tail = "ms=7:fn=8:ne";
  static char const *const values[] = { "fn=1", "ln=2:", "rv", "sl=", "mt=3", nullptr };
  for (char const *const *v = values; *v; v++)
    {
      selected_match_color = "01;31";
      filename_color = "35";
      sgr_start = "\33[%sm\33[K";
      setenv ("GREP_COLORS", *v, 1);
      parse_grep_colors ();
      if (STREQ (*v, "mt=3"))
        CHECK_STR (selected_match_color, "3");
      else
        CHECK_STR (selected_match_color, "01;31");
      if (STREQ (*v, "fn=1"))
        CHECK_STR (filename_color, "1");
      else
        CHECK_STR (filename_color, "35");
      CHECK_STR (sgr_start, "\33[%sm\33[K");
    }
  /* Through main as well (from the default colours again).  */
  selected_match_color = context_match_color = "01;31";
  filename_color = "35";
  write_file ("f", "abc\n", 0644);
  setenv ("GREP_COLORS", "fn=1", 1);
  CHECK_RUN (RUN ("--color=always", "b", "f"), 0, "a\33[01;31m\33[Kb\33[m\33[Kc\n", "");
}
