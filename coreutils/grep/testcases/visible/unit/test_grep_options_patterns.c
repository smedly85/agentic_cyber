/* grep.c pattern list handling: hash_pattern (), compare_patterns (),
   update_patterns () (duplicate removal and the PATLOC map),
   pattern_file_name (), and the -e / -f / operand pattern sources in main ()
   (empty patterns, -f /dev/null, -f -, read errors, missing final newline,
   and file:line locations in diagnostics).  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_options_util.h"

SIGNATURE (hash_pattern, size_t, const void *, size_t);
SIGNATURE (compare_patterns, bool, const void *, const void *);
SIGNATURE (update_patterns, idx_t, char *, idx_t, idx_t, const char *);
SIGNATURE (pattern_file_name, const char *, idx_t, idx_t *);

/* Pattern offsets are origin-1 and cast to void *.  */
#define OFF(n) ((void const *) (intptr_t) ((n) + 1))

static size_t
djb (char const *s, size_t n_buckets)
{
  size_t h = 4123221751654370051u;
  for (; *s != '\n'; s++)
    h = h * 33 ^ (unsigned char) *s;
  return h % n_buckets;
}

/* ---- hash_pattern ---- */

TEST (hash_pattern_matches_reference)
{
  static char keys[] = "abc\n\nxyz\n\377\001\n";
  pattern_array = keys;
  CHECK_INT (hash_pattern (OFF (0), 1000003), djb ("abc\n", 1000003));
  CHECK_INT (hash_pattern (OFF (4), 1000003), djb ("\n", 1000003));
  CHECK_INT (hash_pattern (OFF (5), 1000003), djb ("xyz\n", 1000003));
  /* Bytes are hashed unsigned.  */
  CHECK_INT (hash_pattern (OFF (9), 1000003), djb ("\377\001\n", 1000003));
  CHECK_INT (hash_pattern (OFF (9), SIZE_MAX), djb ("\377\001\n", SIZE_MAX));
  /* The empty pattern hashes to the seed itself.  */
  CHECK_INT (hash_pattern (OFF (4), SIZE_MAX), 4123221751654370051u);
  CHECK_INT (hash_pattern (OFF (0), 1), 0);
}

TEST (hash_pattern_depends_on_content_not_offset)
{
  static char keys[] = "ab\nab\nabc\n";
  pattern_array = keys;
  for (size_t n = 1; n < 200; n++)
    {
      CHECK_INT (hash_pattern (OFF (0), n), hash_pattern (OFF (3), n));
      CHECK (hash_pattern (OFF (6), n) < n);
    }
  CHECK (hash_pattern (OFF (0), SIZE_MAX) != hash_pattern (OFF (6), SIZE_MAX));
}

/* ---- compare_patterns ---- */

TEST (compare_patterns_textual_equality)
{
  static char keys[] = "ab\nab\nabc\na\n\n\nAB\n";
  /*                    0   3   6    10 12 13 */
  pattern_array = keys;
  CHECK (compare_patterns (OFF (0), OFF (3)));
  CHECK (compare_patterns (OFF (0), OFF (0)));
  CHECK (!compare_patterns (OFF (0), OFF (6)));    /* prefix */
  CHECK (!compare_patterns (OFF (6), OFF (0)));
  CHECK (!compare_patterns (OFF (0), OFF (10)));
  CHECK (compare_patterns (OFF (12), OFF (13)));   /* two empty patterns */
  CHECK (!compare_patterns (OFF (12), OFF (10)));
  CHECK (!compare_patterns (OFF (0), OFF (14)));   /* case matters */
}

/* ---- update_patterns and pattern_file_name ---- */

static void
fresh_table (void)
{
  pattern_table = hash_initialize (0, 0, hash_pattern, compare_patterns, 0);
  CHECK (pattern_table);
}

TEST (update_patterns_removes_duplicates)
{
  fresh_table ();
  char *keys = xstrdup ("a\nb\na\nc\nb\n");
  pattern_array = keys;
  idx_t n = update_patterns (keys, 0, 10, "");
  CHECK_INT (n, 6);
  CHECK (memcmp (keys, "a\nb\nc\n", 6) == 0);
  CHECK_INT (n_patterns, 3);
  /* a and b are consecutive lines; c is not the line after b.  */
  CHECK_INT (patlocs_used, 2);
  CHECK_INT (patloc[0].lineno, 0);
  CHECK_INT (patloc[0].fileline, 1);
  CHECK_STR (patloc[0].filename, "");
  CHECK_INT (patloc[1].lineno, 2);
  CHECK_INT (patloc[1].fileline, 4);
  CHECK (hash_get_n_entries (pattern_table) == 3);
}

TEST (update_patterns_appends_after_dupfree_prefix)
{
  fresh_table ();
  char *keys = xmalloc (64);
  pattern_array = keys;
  memcpy (keys, "x\ny\n", 4);
  idx_t n = update_patterns (keys, 0, 4, "");
  CHECK_INT (n, 4);
  /* A second source: "y" is a duplicate, "z" and "w" are new.  */
  memcpy (keys + n, "y\nz\nw\nz\n", 8);
  n = update_patterns (keys, n, n + 8, "pats");
  CHECK_INT (n, 8);
  CHECK (memcmp (keys, "x\ny\nz\nw\n", 8) == 0);
  CHECK_INT (n_patterns, 4);
  CHECK_INT (patlocs_used, 2);
  CHECK_STR (patloc[1].filename, "pats");
  CHECK_INT (patloc[1].lineno, 2);
  CHECK_INT (patloc[1].fileline, 2);

  idx_t line;
  CHECK_STR (pattern_file_name (0, &line), "");
  CHECK_INT (line, 1);
  CHECK_STR (pattern_file_name (1, &line), "");
  CHECK_INT (line, 2);
  CHECK_STR (pattern_file_name (2, &line), "pats");
  CHECK_INT (line, 2);
  CHECK_STR (pattern_file_name (3, &line), "pats");
  CHECK_INT (line, 3);
}

TEST (update_patterns_all_duplicates_and_empty)
{
  fresh_table ();
  char *keys = xmalloc (64);
  pattern_array = keys;
  memcpy (keys, "\n\n\n", 3);
  idx_t n = update_patterns (keys, 0, 3, "-");
  CHECK_INT (n, 1);
  CHECK_INT (n_patterns, 1);
  CHECK_INT (patlocs_used, 1);
  CHECK_STR (patloc[0].filename, "-");
  /* Nothing new: no PATLOC entry, nothing kept.  */
  memcpy (keys + 1, "\n", 1);
  CHECK_INT (update_patterns (keys, 1, 2, "f"), 1);
  CHECK_INT (patlocs_used, 1);
  /* An empty range is a no-op.  */
  CHECK_INT (update_patterns (keys, 1, 1, "g"), 1);
  CHECK_INT (n_patterns, 1);
}

TEST (update_patterns_grows_patloc)
{
  fresh_table ();
  /* Alternate new and duplicate patterns so that every new one needs its
     own PATLOC entry.  */
  enum { N = 300 };
  char *keys = xmalloc (N * 16);
  char *p = keys;
  pattern_array = keys;
  p += sprintf (p, "dup\n");
  idx_t n = update_patterns (keys, 0, p - keys, "");
  for (int i = 0; i < N; i++)
    p += sprintf (p, "p%d\ndup\n", i);
  n = update_patterns (keys, n, p - keys, "big");
  CHECK_INT (n_patterns, N + 1);
  CHECK_INT (patlocs_used, N + 1);
  CHECK (N + 1 <= patlocs_allocated);
  idx_t line;
  CHECK_STR (pattern_file_name (N, &line), "big");
  CHECK_INT (line, 2 * N - 1);
  CHECK_STR (pattern_file_name (1, &line), "big");
  CHECK_INT (line, 1);
  CHECK_STR (pattern_file_name (0, &line), "");
}

TEST (pattern_file_name_single_entry)
{
  static struct patloc one[] = { { .lineno = 0, .filename = "only", .fileline = 7 } };
  patloc = one;
  patlocs_used = 1;
  idx_t line = -1;
  CHECK_STR (pattern_file_name (0, &line), "only");
  CHECK_INT (line, 7);
  CHECK_STR (pattern_file_name (5, &line), "only");
  CHECK_INT (line, 12);
}

TEST (pattern_file_name_boundaries)
{
  static struct patloc locs[] = {
    { .lineno = 0, .filename = "", .fileline = 1 },
    { .lineno = 2, .filename = "a", .fileline = 5 },
    { .lineno = 3, .filename = "b", .fileline = 1 },
  };
  patloc = locs;
  patlocs_used = 3;
  idx_t line;
  CHECK_STR (pattern_file_name (1, &line), "");
  CHECK_INT (line, 2);
  CHECK_STR (pattern_file_name (2, &line), "a");
  CHECK_INT (line, 5);
  CHECK_STR (pattern_file_name (3, &line), "b");
  CHECK_INT (line, 1);
  CHECK_STR (pattern_file_name (9, &line), "b");
  CHECK_INT (line, 7);
}

/* ---- pattern sources through main ---- */

static idx_t expect_n_patterns;
static void
after_n_patterns (int rc)
{
  (void) rc;
  CHECK_INT (n_patterns, expect_n_patterns);
}

TEST (main_multiple_e_and_duplicates)
{
  write_file ("f", "a\nb\nc\n", 0644);
  expect_n_patterns = 2;
  CHECK_RUN (RUN_AFTER (after_n_patterns, "-e", "a", "-e", "c", "f"), 0, "a\nc\n", "");
  CHECK_RUN (RUN_AFTER (after_n_patterns, "-e", "a", "-e", "a", "--regexp=c", "-e", "c", "f"),
             0, "a\nc\n", "");
  /* A pattern with a newline is several patterns.  */
  expect_n_patterns = 3;
  CHECK_RUN (RUN_AFTER (after_n_patterns, "-e", "a\nb", "-e", "b\nc", "f"), 0,
             "a\nb\nc\n", "");
  expect_n_patterns = 1;
  CHECK_RUN (RUN_AFTER (after_n_patterns, "-e", "", "-e", "", "f"), 0, "a\nb\nc\n", "");
  /* With -e, the first operand is a file, not the pattern.  */
  CHECK_RUN (RUN ("-e", "a", "b", "f"), 2, "f:a\n", "grep: b: No such file or directory\n");
}

TEST (main_pattern_file)
{
  write_file ("f", "a\nb\nc\nd\n", 0644);
  write_file ("p", "a\nc", 0644);          /* no final newline */
  expect_n_patterns = 2;
  CHECK_RUN (RUN_AFTER (after_n_patterns, "-f", "p", "f"), 0, "a\nc\n", "");
  CHECK_RUN (RUN ("--file=p", "f"), 0, "a\nc\n", "");
  CHECK_RUN (RUN ("-fp", "-e", "d", "f"), 0, "a\nc\nd\n", "");
  /* An empty line in a pattern file is the empty pattern.  */
  write_file ("q", "zz\n\n", 0644);
  CHECK_RUN (RUN ("-f", "q", "f"), 0, "a\nb\nc\nd\n", "");
  /* Files and -e combine and deduplicate.  */
  expect_n_patterns = 3;
  CHECK_RUN (RUN_AFTER (after_n_patterns, "-f", "p", "-e", "a", "-f", "p", "-e", "b", "f"),
             0, "a\nb\nc\n", "");
}

TEST (main_pattern_file_larger_than_initial_buffer)
{
  /* Thousands of patterns force several xpalloc rounds in the -f loop.  */
  FILE *fp = fopen ("p", "w");
  for (int i = 0; i < 20000; i++)
    fprintf (fp, "pattern%05d\n", i);
  fclose (fp);
  write_file ("f", "pattern19999\npattern20000\nxpattern00000y\n", 0644);
  expect_n_patterns = 20000;
  CHECK_RUN (RUN_AFTER (after_n_patterns, "-f", "p", "f"), 0,
             "pattern19999\nxpattern00000y\n", "");
}

TEST (main_pattern_file_dev_null)
{
  write_file ("f", "a\n\nb\n", 0644);
  /* No patterns at all: nothing can match, the input is not even read.  */
  CHECK_RUN (RUN ("-f", "/dev/null", "f"), 1, "", "");
  CHECK_RUN (RUN ("-f", "/dev/null", "missing"), 1, "", "");
  CHECK_RUN (RUN ("-c", "-f", "/dev/null", "missing"), 1, "", "");
  /* -v selects every line; -x and -w are ignored then.  */
  CHECK_RUN (RUN ("-v", "-f", "/dev/null", "f"), 0, "a\n\nb\n", "");
  CHECK_RUN (RUN ("-v", "-x", "-f", "/dev/null", "f"), 0, "a\n\nb\n", "");
  CHECK_RUN (RUN ("-v", "-w", "-f", "/dev/null", "f"), 0, "a\n\nb\n", "");
  /* -L reads and lists.  */
  CHECK_RUN (RUN ("-L", "-f", "/dev/null", "f"), 1, "f\n", "");
  /* Any other pattern source makes the list non-empty.  */
  CHECK_RUN (RUN ("-f", "/dev/null", "-e", "b", "f"), 0, "b\n", "");
  /* An empty pattern file is the same.  */
  write_file ("empty", "", 0644);
  CHECK_RUN (RUN ("-f", "empty", "f"), 1, "", "");
}

static void
after_no_patterns (int rc)
{
  CHECK_INT (rc, 0);
  CHECK_INT (out_invert, false);
  CHECK_INT (match_lines, false);
  CHECK_INT (match_words, false);
  CHECK_INT (n_patterns, 0);
}

TEST (main_pattern_file_dev_null_globals)
{
  write_file ("f", "a\n", 0644);
  CHECK_RUN (RUN_AFTER (after_no_patterns, "-v", "-x", "-w", "-f", "/dev/null", "f"), 0,
             "a\n", "");
}

TEST (main_pattern_file_errors)
{
  CHECK_RUN (RUN ("-f", "missing"), 2, "", "grep: missing: No such file or directory\n");
  make_dir ("d", 0755);
  CHECK_RUN (RUN ("-f", "d", "x"), 2, "", "grep: d: Is a directory\n");
  write_file ("unreadable", "x\n", 0000);
  if (geteuid () != 0)
    CHECK_RUN (RUN ("-f", "unreadable", "x"), 2, "", "grep: unreadable: Permission denied\n");
  /* The first failing -f wins; later options are not looked at.  */
  CHECK_RUN (RUN ("-f", "missing", "-Y"), 2, "", "grep: missing: No such file or directory\n");
}

TEST (main_pattern_file_stdin)
{
  write_file ("f", "a\nb\nc\n", 0644);
  CHECK_RUN (RUN_IN ("b\nc\n", "-f", "-", "f"), 0, "b\nc\n", "");
  /* Read twice: the second -f - sees end of file, which is not an error.  */
  CHECK_RUN (RUN_IN ("b\n", "-f", "-", "-f", "-", "f"), 0, "b\n", "");
  /* Then searching stdin finds it at end of file too.  */
  CHECK_RUN (RUN_IN ("b\n", "-f", "-", "-c"), 1, "0\n", "");
  CHECK_RUN (RUN_IN ("", "-f", "-", "f"), 1, "", "");
}

static void
close_stdin (void)
{
  close (STDIN_FILENO);
}

TEST (main_pattern_file_stdin_read_error)
{
  struct run r = run_grep_opts (&(struct run_opts) { .before = close_stdin },
                                OPT_ARGS ("-f", "-", "x"));
  CHECK_INT (r.status, 2);
  CHECK_STR (r.err, "grep: -: Bad file descriptor\n");
}

TEST (main_pattern_locations_in_diagnostics)
{
  write_file ("f", "a\n", 0644);
  write_file ("p1", "a\na\n[\n", 0644);
  CHECK_RUN (RUN ("-f", "p1", "f"), 2, "", "grep: p1:3: Invalid regular expression\n");
  write_file ("p2", "a\na\n\\(\n", 0644);
  CHECK_RUN (RUN ("-f", "p2", "f"), 2, "", "grep: p2:3: Unmatched ( or \\(\n");
  write_file ("p3", "x\nb\\1\\(\n", 0644);
  CHECK_RUN (RUN ("-e", "a", "-e", "z", "-f", "p3", "f"), 2, "",
             "grep: p3:2: Invalid back reference\n");
  CHECK_RUN (RUN ("-f", "p3", "-f", "p2", "f"), 2, "",
             "grep: p3:2: Invalid back reference\ngrep: p2:3: Unmatched ( or \\(\n");
  /* Command-line patterns have no location.  */
  CHECK_RUN (RUN ("-e", "\\(", "-e", "b\\1", "f"), 2, "",
             "grep: Unmatched ( or \\(\ngrep: Invalid back reference\n");
  /* Standard input is "-".  */
  CHECK_RUN (RUN_IN ("\\1\\(\n", "-f", "-", "f"), 2, "",
             "grep: -:1: Invalid back reference\n");
}
