/* grep.c main (): every option's parsing and its effect on grep.c's globals and
   on the output, option interactions (-q/-l/-L/-c, /dev/null output, -r with and
   without operands), POSIXLY_CORRECT, and the exit status.  Each run goes
   through run_grep () (test_options_util.h): grep_main () in a child, output
   captured, globals inspected by an AFTER callback in that child.  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_options_util.h"

SIGNATURE (grep_main, int, int, char **);
SIGNATURE (grep_command_line_arg, bool, const char *);

#define AFTER(name) static void name (int rc)

/* ---- operands and the default state ---- */

TEST (main_no_operands_is_usage_error)
{
  CHECK_RUN (RUN (nullptr), 2, "", USAGE_TAIL);
}

AFTER (after_defaults)
{
  CHECK_INT (rc, 0);
  CHECK_INT (exit_failure, EXIT_TROUBLE);
  CHECK_INT (eolbyte, '\n');
  CHECK_INT (filename_mask, ~0);
  CHECK_INT (max_count, INTMAX_MAX);
  CHECK_INT (out_after, -1);
  CHECK_INT (out_before, -1);
  CHECK_INT (only_matching, false);
  CHECK_INT (match_icase, false);
  CHECK_INT (match_words, false);
  CHECK_INT (match_lines, false);
  CHECK_INT (out_invert, false);
  CHECK_INT (out_line, false);
  CHECK_INT (out_byte, false);
  CHECK_INT (count_matches, false);
  CHECK_INT (list_files, LISTFILES_NONE);
  CHECK_INT (out_quiet, false);
  CHECK_INT (done_on_match, false);
  CHECK_INT (exit_on_match, false);
  CHECK_INT (dev_null_output, false);
  CHECK_INT (suppress_errors, false);
  CHECK_INT (color_option, 0);
  CHECK_INT (align_tabs, false);
  CHECK_INT (line_buffered, false);
  CHECK_INT (binary, false);
  CHECK_INT (binary_files, BINARY_BINARY_FILES);
  CHECK_INT (directories, READ_DIRECTORIES);
  CHECK_INT (devices, READ_COMMAND_LINE_DEVICES);
  CHECK_INT (fts_options, basic_fts_options | FTS_COMFOLLOW | FTS_PHYSICAL);
  CHECK (label == nullptr);
  CHECK_STR (group_separator, "--");
  CHECK (excluded_patterns[0] == nullptr && excluded_patterns[1] == nullptr);
  CHECK (excluded_directory_patterns[0] == nullptr);
  CHECK_INT (out_file, 0);
  CHECK_INT (omit_dot_slash, false);
  CHECK_INT (n_patterns, 1);
  CHECK (execute == EGexecute);
  CHECK (compiled_pattern != nullptr);
  /* The empty line does not match "b", so empty lines can be skipped.  */
  CHECK_INT (skip_empty_lines, true);
  /* Buffer geometry.  */
  CHECK_INT (pagesize, sysconf (_SC_PAGESIZE));
  CHECK_INT (good_readsize, ALIGN_TO (GOOD_READSIZE_MIN, pagesize));
  CHECK_INT (bufalloc, good_readsize + pagesize + uword_size);
  CHECK (buffer != nullptr);
  /* stdout is a regular file: its identity is kept to skip it as input.  */
  struct stat st;
  CHECK (fstat (STDOUT_FILENO, &st) == 0);
  CHECK (SAME_INODE (st, out_stat));
}

TEST (main_defaults_single_file)
{
  write_file ("f", "abc\n\nxyz\n", 0644);
  CHECK_RUN (RUN_AFTER (after_defaults, "b", "f"), 0, "abc\n", "");
}

TEST (main_reads_stdin_without_operands)
{
  CHECK_RUN (RUN_IN ("one\ntwo\n", "o"), 0, "one\ntwo\n", "");
  CHECK_RUN (RUN_IN ("one\ntwo\n", "w", "-"), 0, "two\n", "");
  CHECK_RUN (RUN_IN ("one\n", "z"), 1, "", "");
}

TEST (main_status_two_when_any_error_even_with_matches)
{
  write_file ("f", "x\n", 0644);
  CHECK_RUN (RUN ("x", "f", "missing"), 2, "f:x\n",
             "grep: missing: No such file or directory\n");
  CHECK_RUN (RUN ("x", "missing", "f"), 2, "f:x\n",
             "grep: missing: No such file or directory\n");
}

/* ---- out_file: when file names are printed ---- */

static int expect_out_file;
AFTER (after_out_file) { (void) rc; CHECK_INT (out_file, expect_out_file); }

TEST (main_filename_prefix_rules)
{
  write_file ("f", "x\n", 0644);
  write_file ("g", "x\n", 0644);
  make_dir ("d", 0755);
  write_file ("d/h", "x\n", 0644);
  expect_out_file = 0;
  CHECK_RUN (RUN_AFTER (after_out_file, "x", "f"), 0, "x\n", "");
  expect_out_file = 1;
  CHECK_RUN (RUN_AFTER (after_out_file, "x", "f", "g"), 0, "f:x\ng:x\n", "");
  expect_out_file = 1;
  CHECK_RUN (RUN_AFTER (after_out_file, "-H", "x", "f"), 0, "f:x\n", "");
  expect_out_file = 0;
  CHECK_RUN (RUN_AFTER (after_out_file, "-h", "x", "f", "g"), 0, "x\nx\n", "");
  /* The last of -H and -h wins.  */
  expect_out_file = 0;
  CHECK_RUN (RUN_AFTER (after_out_file, "-H", "-h", "x", "f", "g"), 0, "x\nx\n", "");
  expect_out_file = 1;
  CHECK_RUN (RUN_AFTER (after_out_file, "-h", "-H", "x", "f"), 0, "f:x\n", "");
  /* -r with one operand: main sets -1, and grepdesc settles it by whether the
     operand is a directory.  */
  expect_out_file = 0;
  CHECK_RUN (RUN_AFTER (after_out_file, "-r", "x", "f"), 0, "x\n", "");
  expect_out_file = 1;
  CHECK_RUN (RUN_AFTER (after_out_file, "-r", "x", "d"), 0, "d/h:x\n", "");
  CHECK_INT (RUN_AFTER (after_out_file, "-r", "x").status, 0);   /* "." */
  expect_out_file = 1;
  CHECK_RUN (RUN_AFTER (after_out_file, "-r", "x", "f", "d"), 0, "f:x\nd/h:x\n", "");
  expect_out_file = 0;
  CHECK_RUN (RUN_AFTER (after_out_file, "-r", "-h", "x", "d"), 0, "x\n", "");
}

TEST (main_label_names_stdin)
{
  CHECK_RUN (RUN_IN ("a\n", "-H", "a"), 0, "(standard input):a\n", "");
  CHECK_RUN (RUN_IN ("a\n", "-H", "--label=in", "a"), 0, "in:a\n", "");
  CHECK_RUN (RUN_IN ("a\n", "--label", "in", "a"), 0, "a\n", "");
  CHECK_RUN (RUN_IN ("a\n", "-c", "--label=L", "a", "-", "-"), 0, "L:1\nL:0\n", "");
  CHECK_RUN (RUN_IN ("a\n", "-l", "--label=L", "a"), 0, "L\n", "");
  /* The label is not used for named files.  */
  write_file ("f", "a\n", 0644);
  CHECK_RUN (RUN_IN ("a\n", "-H", "--label=L", "a", "f"), 0, "f:a\n", "");
}

/* ---- matching options ---- */

AFTER (after_icase_on) { (void) rc; CHECK_INT (match_icase, true); }
AFTER (after_icase_off) { (void) rc; CHECK_INT (match_icase, false); }

TEST (main_ignore_case_options)
{
  write_file ("f", "Abc\nabc\nxyz\n", 0644);
  CHECK_RUN (RUN_AFTER (after_icase_on, "-i", "ABC", "f"), 0, "Abc\nabc\n", "");
  CHECK_RUN (RUN_AFTER (after_icase_on, "-y", "ABC", "f"), 0, "Abc\nabc\n", "");
  CHECK_RUN (RUN_AFTER (after_icase_on, "--ignore-case", "ABC", "f"), 0, "Abc\nabc\n", "");
  CHECK_RUN (RUN_AFTER (after_icase_off, "-i", "--no-ignore-case", "ABC", "f"), 1, "", "");
  CHECK_RUN (RUN_AFTER (after_icase_on, "--no-ignore-case", "-i", "abc", "f"), 0,
             "Abc\nabc\n", "");
  CHECK_RUN (RUN_AFTER (after_icase_off, "abc", "f"), 0, "abc\n", "");
}

AFTER (after_invert) { (void) rc; CHECK_INT (out_invert, true); CHECK_INT (skip_empty_lines, false); }
AFTER (after_words) { (void) rc; CHECK_INT (match_words, true); static char const u[] = "_"; CHECK_INT (wordchars_size (u, u + 1), 1); }
AFTER (after_lines) { (void) rc; CHECK_INT (match_lines, true); }

TEST (main_invert_word_line)
{
  write_file ("f", "foo\nfoobar\nbar foo\n", 0644);
  CHECK_RUN (RUN_AFTER (after_invert, "-v", "bar", "f"), 0, "foo\n", "");
  CHECK_RUN (RUN_AFTER (after_invert, "--invert-match", "o", "f"), 1, "", "");
  CHECK_RUN (RUN_AFTER (after_words, "-w", "foo", "f"), 0, "foo\nbar foo\n", "");
  CHECK_RUN (RUN_AFTER (after_words, "--word-regexp", "bar", "f"), 0, "bar foo\n", "");
  CHECK_RUN (RUN_AFTER (after_lines, "-x", "foo", "f"), 0, "foo\n", "");
  CHECK_RUN (RUN_AFTER (after_lines, "--line-regexp", "foo.*", "f"), 0, "foo\nfoobar\n", "");
  CHECK_RUN (RUN ("-x", "-w", "bar", "f"), 1, "", "");
}

TEST (main_empty_pattern_and_inverted_empty)
{
  write_file ("f", "a\n\nb\n", 0644);
  CHECK_RUN (RUN ("", "f"), 0, "a\n\nb\n", "");
  CHECK_RUN (RUN ("-e", "", "f"), 0, "a\n\nb\n", "");
  /* -v '' can never select a line: exit 1 without reading (even a missing
     file is not opened).  */
  CHECK_RUN (RUN ("-v", "", "missing"), 1, "", "");
  /* ... unless -x or -w makes the empty pattern selective.  */
  CHECK_RUN (RUN ("-v", "-x", "", "f"), 0, "a\nb\n", "");
  CHECK_RUN (RUN ("-x", "", "f"), 0, "\n", "");
  CHECK_RUN (RUN ("-v", "-w", "", "f"), 0, "a\nb\n", "");
  /* -L still reads and lists the file (status 1: no line selected).  */
  CHECK_RUN (RUN ("-L", "-v", "", "f"), 1, "f\n", "");
}

AFTER (after_null_data) { (void) rc; CHECK_INT (eolbyte, '\0'); }

TEST (main_null_data)
{
  static char const in[] = "ab\0cd\nab\0";
  write_data ("f", in, sizeof in - 1, 0644);
  struct run r = RUN_AFTER (after_null_data, "-z", "x", "f");
  CHECK_INT (r.status, 1);
  r = RUN ("-z", "ab", "f");
  CHECK_INT (r.status, 0);
  CHECK_MEM (r.out, r.outlen, "ab\0cd\nab\0");
  r = RUN ("-z", "^ab", "f");
  CHECK_MEM (r.out, r.outlen, "ab\0");
  r = RUN ("--null-data", "c", "f");
  CHECK_MEM (r.out, r.outlen, "cd\nab\0");
  /* -z also makes '\n' an ordinary character in patterns read from -e.  */
  r = RUN ("-z", "-c", "d.a", "f");
  CHECK_MEM (r.out, r.outlen, "1\n");
}

/* ---- output selection: -c -l -L -q -o -m -s ---- */

static int expect_list, expect_count, expect_done, expect_quiet;
AFTER (after_output_mode)
{
  (void) rc;
  CHECK_INT (list_files, expect_list);
  CHECK_INT (count_matches, expect_count);
  CHECK_INT (done_on_match, expect_done);
  CHECK_INT (out_quiet, expect_quiet);
}
#define MODE(l, c, d, q) \
  (expect_list = (l), expect_count = (c), expect_done = (d), expect_quiet = (q))

TEST (main_count_list_quiet_precedence)
{
  write_file ("f", "a\na\nb\n", 0644);
  write_file ("g", "b\n", 0644);
  MODE (LISTFILES_NONE, true, false, true);
  CHECK_RUN (RUN_AFTER (after_output_mode, "-c", "a", "f", "g"), 0, "f:2\ng:0\n", "");
  MODE (LISTFILES_MATCHING, false, true, true);
  CHECK_RUN (RUN_AFTER (after_output_mode, "-l", "a", "f", "g"), 0, "f\n", "");
  MODE (LISTFILES_NONMATCHING, false, true, true);
  CHECK_RUN (RUN_AFTER (after_output_mode, "-L", "a", "f", "g"), 0, "g\n", "");
  /* -l and -L override -c, the last of -l/-L wins.  */
  MODE (LISTFILES_MATCHING, false, true, true);
  CHECK_RUN (RUN_AFTER (after_output_mode, "-c", "-L", "-l", "a", "f", "g"), 0, "f\n", "");
  MODE (LISTFILES_NONMATCHING, false, true, true);
  CHECK_RUN (RUN_AFTER (after_output_mode, "-l", "-L", "-c", "a", "f", "g"), 0, "g\n", "");
  /* -q overrides both.  */
  /* -q overrides both (a match exits at once, so the globals are inspected
     after runs that select nothing).  */
  MODE (LISTFILES_NONE, false, true, true);
  CHECK_RUN (RUN_AFTER (after_output_mode, "-q", "-l", "-c", "z", "f", "g"), 1, "", "");
  CHECK_RUN (RUN ("-q", "-l", "-c", "a", "f", "g"), 0, "", "");
  CHECK_RUN (RUN_AFTER (after_output_mode, "--quiet", "z", "f"), 1, "", "");
  CHECK_RUN (RUN_AFTER (after_output_mode, "--silent", "z", "f"), 1, "", "");
  CHECK_RUN (RUN ("--silent", "a", "f"), 0, "", "");
  /* With -m, done_on_match (and so out_quiet) stays off: -m 1 -l still stops
     after one line.  */
  MODE (LISTFILES_MATCHING, false, false, false);
  CHECK_RUN (RUN_AFTER (after_output_mode, "-m", "1", "-l", "a", "f", "g"), 0, "f\n", "");
  /* An overflowing -m is INTMAX_MAX, which counts as no -m at all.  */
  MODE (LISTFILES_MATCHING, false, true, true);
  CHECK_RUN (RUN_AFTER (after_output_mode, "-m", "99999999999999999999999", "-l", "a",
                        "f", "g"), 0, "f\n", "");
  MODE (LISTFILES_NONE, false, false, false);
  CHECK_RUN (RUN_AFTER (after_output_mode, "a", "f"), 0, "a\na\n", "");
}

TEST (main_quiet_exits_on_first_match)
{
  write_file ("f", "a\n", 0644);
  /* Exits 0 at the first match, before the missing file is tried...  */
  CHECK_RUN (RUN ("-q", "a", "f", "missing"), 0, "", "");
  /* ...but a missing file before it is still diagnosed.  */
  CHECK_RUN (RUN ("-q", "a", "missing", "f"), 0, "",
             "grep: missing: No such file or directory\n");
  CHECK_RUN (RUN ("-q", "a", "missing"), 2, "",
             "grep: missing: No such file or directory\n");
}

AFTER (after_suppress) { (void) rc; CHECK_INT (suppress_errors, true); CHECK_INT (errseen, true); }

TEST (main_no_messages)
{
  write_file ("f", "a\n", 0644);
  CHECK_RUN (RUN_AFTER (after_suppress, "-s", "a", "missing", "f"), 2, "f:a\n", "");
  CHECK_RUN (RUN_AFTER (after_suppress, "--no-messages", "a", "missing"), 2, "", "");
  make_dir ("d", 0755);
  CHECK_RUN (RUN ("-s", "a", "d"), 2, "", "");
}

AFTER (after_only_matching) { (void) rc; CHECK_INT (only_matching, true); }

TEST (main_only_matching)
{
  write_file ("f", "abcabc\nxyz\n", 0644);
  CHECK_RUN (RUN_AFTER (after_only_matching, "-o", "b.", "f"), 0, "bc\nbc\n", "");
  CHECK_RUN (RUN_AFTER (after_only_matching, "--only-matching", "-n", "y", "f"), 0, "2:y\n", "");
}

static intmax_t expect_max;
AFTER (after_max) { (void) rc; CHECK_INT (max_count, expect_max); }

TEST (main_max_count_values)
{
  write_file ("f", "a1\na2\na3\n", 0644);
  expect_max = 2;
  CHECK_RUN (RUN_AFTER (after_max, "-m", "2", "a", "f"), 0, "a1\na2\n", "");
  expect_max = 1;
  CHECK_RUN (RUN_AFTER (after_max, "--max-count=1", "a", "f"), 0, "a1\n", "");
  expect_max = 2;
  CHECK_RUN (RUN_AFTER (after_max, "-m", " +2", "a", "f"), 0, "a1\na2\n", "");
  /* A negative count means no limit.  */
  expect_max = -1;
  CHECK_RUN (RUN_AFTER (after_max, "-m", "-1", "a", "f"), 0, "a1\na2\na3\n", "");
  expect_max = INTMAX_MAX;
  CHECK_RUN (RUN_AFTER (after_max, "-m", "99999999999999999999999", "a", "f"), 0,
             "a1\na2\na3\n", "");
  expect_max = INTMAX_MIN;
  CHECK_RUN (RUN_AFTER (after_max, "-m", "-99999999999999999999999", "a", "f"), 0,
             "a1\na2\na3\n", "");
  /* The last -m wins.  */
  expect_max = 3;
  CHECK_RUN (RUN_AFTER (after_max, "-m", "1", "-m", "3", "a", "f"), 0, "a1\na2\na3\n", "");
}

TEST (main_max_count_zero_reads_nothing)
{
  CHECK_RUN (RUN ("-m", "0", "a", "missing"), 1, "", "");
  CHECK_RUN (RUN ("-m0", "-c", "a", "missing"), 1, "", "");
  /* ... except with -L, which still reads and lists files.  */
  write_file ("f", "a\n", 0644);
  CHECK_RUN (RUN ("-m", "0", "-L", "a", "f"), 1, "f\n", "");
}

TEST (main_max_count_invalid)
{
  static char const *const bad[] = { "x", "", "1x", "1k", "0x10", "- 1", nullptr };
  for (char const *const *b = bad; *b; b++)
    CHECK_RUN (RUN ("-m", *b, "a", "f"), 2, "", "grep: invalid max count\n");
}

/* ---- output decoration: -b -n -T -Z --line-buffered ---- */

AFTER (after_decor)
{
  (void) rc;
  CHECK_INT (out_byte, true);
  CHECK_INT (out_line, true);
  CHECK_INT (align_tabs, true);
  CHECK_INT (filename_mask, 0);
  CHECK_INT (line_buffered, true);
}

TEST (main_decoration_flags)
{
  write_file ("f", "x\nay\n", 0644);
  CHECK_RUN (RUN ("-b", "y", "f"), 0, "2:ay\n", "");
  CHECK_RUN (RUN ("--byte-offset", "-o", "y", "f"), 0, "3:y\n", "");
  CHECK_RUN (RUN ("-n", "y", "f"), 0, "2:ay\n", "");
  CHECK_RUN (RUN ("--line-number", "-H", "y", "f"), 0, "f:2:ay\n", "");
  CHECK_RUN (RUN ("-T", "-H", "y", "f"), 0, "f:\tay\n", "");
  CHECK_RUN (RUN ("--initial-tab", "-n", "y", "f"), 0, "2:\tay\n", "");
  struct run r = RUN ("-Z", "-l", "y", "f");
  CHECK_MEM (r.out, r.outlen, "f\0");
  r = RUN ("--null", "-H", "y", "f");
  CHECK_MEM (r.out, r.outlen, "f\0ay\n");
  CHECK_RUN (RUN ("--line-buffered", "y", "f"), 0, "ay\n", "");
  r = RUN_AFTER (after_decor, "-bnTZ", "--line-buffered", "-H", "y", "f");
  CHECK_INT (r.status, 0);
  CHECK_MEM (r.out, r.outlen, "f\0" "2:2:\tay\n");
}

/* ---- context ---- */

static intmax_t expect_after, expect_before;
AFTER (after_context)
{
  (void) rc;
  CHECK_INT (out_after, expect_after);
  CHECK_INT (out_before, expect_before);
}
#define CTX(a, b) (expect_after = (a), expect_before = (b))

TEST (main_context_options)
{
  write_file ("f", "1\n2\nm\n4\n5\n", 0644);
  CTX (1, -1);
  CHECK_RUN (RUN_AFTER (after_context, "-A", "1", "m", "f"), 0, "m\n4\n", "");
  CTX (-1, 1);
  CHECK_RUN (RUN_AFTER (after_context, "-B1", "m", "f"), 0, "2\nm\n", "");
  CTX (1, 1);
  CHECK_RUN (RUN_AFTER (after_context, "-C", "1", "m", "f"), 0, "2\nm\n4\n", "");
  CTX (2, 2);
  CHECK_RUN (RUN_AFTER (after_context, "--context=2", "m", "f"), 0, "1\n2\nm\n4\n5\n", "");
  /* -A/-B stand against -C/-NUM whatever their order.  */
  CTX (0, 2);
  CHECK_RUN (RUN_AFTER (after_context, "-A", "0", "-C", "2", "m", "f"), 0, "1\n2\nm\n", "");
  CTX (0, 2);
  CHECK_RUN (RUN_AFTER (after_context, "-C", "2", "-A", "0", "m", "f"), 0, "1\n2\nm\n", "");
  CTX (1, 0);
  CHECK_RUN (RUN_AFTER (after_context, "-1", "--before-context=0", "m", "f"), 0, "m\n4\n", "");
  CTX (2, 1);
  CHECK_RUN (RUN_AFTER (after_context, "--after-context", "2", "-B", "1", "m", "f"),
             0, "2\nm\n4\n5\n", "");
  /* An overflowing count is INTMAX_MAX ("infinity").  -A works; a huge -B
     or -C does not finish, see main_context_huge_before_finishes.  */
  CTX (INTMAX_MAX, -1);
  CHECK_RUN (RUN_AFTER (after_context, "-A", "99999999999999999999999", "m", "f"), 0,
             "m\n4\n5\n", "");
  CTX (INTMAX_MAX, 1);
  CHECK_RUN (RUN_AFTER (after_context, "-A", "9223372036854775807", "-B1", "m", "f"), 0,
             "2\nm\n4\n5\n", "");
  CTX (0, 0);
  CHECK_RUN (RUN_AFTER (after_context, "-0", "m", "f"), 0, "m\n", "");
}

static void
run_huge_before (void)
{
  write_file ("f", "1\n2\nm\n4\n5\n", 0644);
  pid_t pid = fork ();
  if (pid == 0)
    {
      alarm (3);
      capture (stdout, "out");
      char *argv[] = { (char *) "grep", (char *) "-B", (char *) "99999999999999999999",
                       (char *) "m", (char *) "f", nullptr };
      exit (grep_main (5, argv));
    }
  int w;
  waitpid (pid, &w, 0);
  if (WIFSIGNALED (w))
    UNIT_FAIL ("grep -B INTMAX_MAX did not finish in 3 s (signal %d)", WTERMSIG (w));
  CHECK_INT (WEXITSTATUS (w), 0);
  CHECK_STR (read_file ("out"), "1\n2\nm\n");
}

/* context_length_arg () silently ceils an overflowing count at INTMAX_MAX,
   "practically equivalent to infinity", but prtext () walks the leading
   context one counted step at a time: "for (i = 0; i < out_before; ++i) if
   (p > bp) ..." keeps iterating after reaching the start of the buffer, so
   -B or -C with a huge count spins for ~2^63 iterations on a 5-line file
   (GNU grep 3.12 /opt/gnu/bin/grep -B 99999999999999999999 m f does not
   finish either).  */
TEST_XFAIL (main_context_huge_before_finishes,
            "grep.c:1386-1390 prtext loops out_before times even after reaching the "
            "buffer start: -B/-C INTMAX_MAX never finishes")
{
  run_huge_before ();
}

TEST (main_context_invalid)
{
  CHECK_RUN (RUN ("-A", "x", "m"), 2, "", "grep: x: invalid context length argument\n");
  CHECK_RUN (RUN ("-B", "-1", "m"), 2, "", "grep: -1: invalid context length argument\n");
  CHECK_RUN (RUN ("--context=", "m"), 2, "", "grep: : invalid context length argument\n");
  CHECK_RUN (RUN ("-C", "1k", "m"), 2, "", "grep: 1k: invalid context length argument\n");
  CHECK_RUN (RUN ("-A", "-99999999999999999999999", "m"), 2, "",
             "grep: -99999999999999999999999: invalid context length argument\n");
  /* Parsing stops at the first bad option, whatever follows.  */
  CHECK_RUN (RUN ("-A", "x", "-Y", "m"), 2, "", "grep: x: invalid context length argument\n");
}

TEST (main_group_separator)
{
  write_file ("f", "m\nx\ny\nm\n", 0644);
  CHECK_RUN (RUN ("-A0", "m", "f"), 0, "m\n--\nm\n", "");
  CHECK_RUN (RUN ("-A0", "--group-separator=::", "m", "f"), 0, "m\n::\nm\n", "");
  CHECK_RUN (RUN ("-A0", "--group-separator", "", "m", "f"), 0, "m\n\nm\n", "");
  CHECK_RUN (RUN ("-A0", "--no-group-separator", "m", "f"), 0, "m\nm\n", "");
  /* The last one wins.  */
  CHECK_RUN (RUN ("-A0", "--no-group-separator", "--group-separator=X", "m", "f"), 0,
             "m\nX\nm\n", "");
  CHECK_RUN (RUN ("-A0", "--group-separator=X", "--no-group-separator", "m", "f"), 0,
             "m\nm\n", "");
  /* Without context there are no groups.  */
  CHECK_RUN (RUN ("--group-separator=X", "m", "f"), 0, "m\nm\n", "");
}

/* ---- binary files ---- */

static int expect_binary_files;
AFTER (after_binary_files)
{
  (void) rc;
  CHECK_INT (binary_files, expect_binary_files);
  CHECK_INT (binary, false);   /* -U does nothing where O_BINARY is 0.  */
}

TEST (main_binary_files_options)
{
  static char const in[] = "text\nbin\0ary\n";
  write_data ("f", in, sizeof in - 1, 0644);
  expect_binary_files = BINARY_BINARY_FILES;
  CHECK_RUN (RUN_AFTER (after_binary_files, "ary", "f"), 0, "",
             "grep: f: binary file matches\n");
  struct run r;
  /* The NUL is seen when the buffer is filled, so even the text line is
     reported as a binary match.  */
  CHECK_RUN (RUN_AFTER (after_binary_files, "--binary-files=binary", "text", "f"), 0,
             "", "grep: f: binary file matches\n");
  expect_binary_files = TEXT_BINARY_FILES;
  r = RUN_AFTER (after_binary_files, "-a", "ary", "f");
  CHECK_MEM (r.out, r.outlen, "bin\0ary\n");
  r = RUN_AFTER (after_binary_files, "--text", "ary", "f");
  CHECK_MEM (r.out, r.outlen, "bin\0ary\n");
  r = RUN_AFTER (after_binary_files, "--binary-files", "text", "ary", "f");
  CHECK_MEM (r.out, r.outlen, "bin\0ary\n");
  expect_binary_files = WITHOUT_MATCH_BINARY_FILES;
  CHECK_RUN (RUN_AFTER (after_binary_files, "-I", "ary", "f"), 1, "", "");
  CHECK_RUN (RUN_AFTER (after_binary_files, "--binary-files=without-match", "text", "f"),
             1, "", "");
  /* The last one wins.  */
  expect_binary_files = BINARY_BINARY_FILES;
  CHECK_RUN (RUN_AFTER (after_binary_files, "-a", "-I", "--binary-files=binary", "-U",
                        "--binary", "text", "f"), 0, "",
             "grep: f: binary file matches\n");
}

TEST (main_binary_files_invalid)
{
  CHECK_RUN (RUN ("--binary-files=Text", "x"), 2, "", "grep: unknown binary-files type\n");
  CHECK_RUN (RUN ("--binary-files=", "x"), 2, "", "grep: unknown binary-files type\n");
  CHECK_RUN (RUN ("--binary-files", "x"), 2, "", "grep: unknown binary-files type\n");
}

/* ---- devices and directories ---- */

static int expect_devices, expect_directories, expect_fts;
AFTER (after_dev_dir)
{
  (void) rc;
  CHECK_INT (devices, expect_devices);
  CHECK_INT (directories, expect_directories);
  CHECK_INT (fts_options, expect_fts);
}
#define DEVDIR(dv, dr, ft) \
  (expect_devices = (dv), expect_directories = (dr), expect_fts = (ft))
enum { PHYS = basic_fts_options | FTS_COMFOLLOW | FTS_PHYSICAL,
       LOGI = basic_fts_options | FTS_LOGICAL };

TEST (main_devices_option)
{
  write_file ("f", "x\n", 0644);
  DEVDIR (READ_DEVICES, READ_DIRECTORIES, PHYS);
  CHECK_RUN (RUN_AFTER (after_dev_dir, "-D", "read", "x", "f"), 0, "x\n", "");
  DEVDIR (SKIP_DEVICES, READ_DIRECTORIES, PHYS);
  CHECK_RUN (RUN_AFTER (after_dev_dir, "--devices=skip", "x", "f"), 0, "x\n", "");
  CHECK_RUN (RUN ("-D", "Read", "x"), 2, "", "grep: unknown devices method\n");
  CHECK_RUN (RUN ("-D", "", "x"), 2, "", "grep: unknown devices method\n");
}

TEST (main_devices_skip_fifo_operand)
{
  if (mkfifo ("p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  write_file ("f", "x\n", 0644);
  /* Skipped without being opened (opening it would block).  */
  CHECK_RUN (RUN ("-D", "skip", "x", "p", "f"), 0, "f:x\n", "");
  CHECK_RUN (RUN ("-D", "skip", "x", "p"), 1, "", "");
}

TEST (main_directories_option)
{
  make_dir ("d", 0755);
  write_file ("d/f", "x\n", 0644);
  DEVDIR (READ_COMMAND_LINE_DEVICES, READ_DIRECTORIES, PHYS);
  CHECK_RUN (RUN_AFTER (after_dev_dir, "-d", "read", "x", "d"), 2, "",
             "grep: d: Is a directory\n");
  DEVDIR (READ_COMMAND_LINE_DEVICES, SKIP_DIRECTORIES, PHYS);
  CHECK_RUN (RUN_AFTER (after_dev_dir, "--directories=skip", "x", "d"), 1, "", "");
  DEVDIR (READ_COMMAND_LINE_DEVICES, RECURSE_DIRECTORIES, PHYS);
  CHECK_RUN (RUN_AFTER (after_dev_dir, "-d", "recurse", "x", "d"), 0, "d/f:x\n", "");
  DEVDIR (READ_COMMAND_LINE_DEVICES, RECURSE_DIRECTORIES, PHYS);
  CHECK_RUN (RUN_AFTER (after_dev_dir, "-r", "x", "d"), 0, "d/f:x\n", "");
  CHECK_RUN (RUN_AFTER (after_dev_dir, "--recursive", "x", "d"), 0, "d/f:x\n", "");
  /* -R follows symlinks, which also makes it read devices.  */
  DEVDIR (READ_DEVICES, RECURSE_DIRECTORIES, LOGI);
  CHECK_RUN (RUN_AFTER (after_dev_dir, "-R", "x", "d"), 0, "d/f:x\n", "");
  CHECK_RUN (RUN_AFTER (after_dev_dir, "--dereference-recursive", "x", "d"), 0,
             "d/f:x\n", "");
  /* ...unless -D says otherwise.  */
  DEVDIR (SKIP_DEVICES, RECURSE_DIRECTORIES, LOGI);
  CHECK_RUN (RUN_AFTER (after_dev_dir, "-R", "-D", "skip", "x", "d"), 0, "d/f:x\n", "");
  /* -R then -r keeps -R's fts options; -d read after -r stops recursion.  */
  DEVDIR (READ_DEVICES, RECURSE_DIRECTORIES, LOGI);
  CHECK_RUN (RUN_AFTER (after_dev_dir, "-R", "-r", "x", "d"), 0, "d/f:x\n", "");
  DEVDIR (READ_COMMAND_LINE_DEVICES, SKIP_DIRECTORIES, PHYS);
  CHECK_RUN (RUN_AFTER (after_dev_dir, "-r", "-d", "skip", "x", "d"), 1, "", "");
  /* Abbreviated arguments are accepted by argmatch.  */
  DEVDIR (READ_COMMAND_LINE_DEVICES, RECURSE_DIRECTORIES, PHYS);
  CHECK_RUN (RUN_AFTER (after_dev_dir, "-d", "rec", "x", "d"), 0, "d/f:x\n", "");
}

#define DIRECTORIES_INVALID                                                  \
  "grep: invalid argument 'bogus' for '--directories'\n"                     \
  "Valid arguments are:\n  - 'read'\n  - 'recurse'\n  - 'skip'\n" USAGE_TAIL

TEST (main_directories_invalid_messages)
{
  struct run r = RUN ("-d", "bogus", "x");
  CHECK_STR (r.err, DIRECTORIES_INVALID);
  CHECK_STR (r.out, "");
  CHECK_RUN (RUN ("--directories=re", "x"), 1, "",
             "grep: ambiguous argument 're' for '--directories'\n"
             "Valid arguments are:\n  - 'read'\n  - 'recurse'\n  - 'skip'\n" USAGE_TAIL);
}

/* grep documents exit status 2 for any error, but an invalid --directories
   argument exits 1 ("no lines selected"): xargmatch's failure handler is
   config.h's ARGMATCH_DIE, defined by grep's configure as usage (EXIT_FAILURE)
   (lib/config.h:126), and usage (1) exits 1.  Every other invalid argument
   (-D, --binary-files, -m, -A, unknown options) exits 2.  */
TEST_XFAIL (main_directories_invalid_exits_two,
            "lib/config.h:126 ARGMATCH_DIE is usage (EXIT_FAILURE): grep.c:2598 "
            "xargmatch on a bad --directories exits 1, not 2")
{
  struct run r = RUN ("-d", "bogus", "x");
  CHECK_INT (r.status, 2);
}

TEST (main_recursive_without_operand_searches_dot)
{
  make_dir ("d", 0755);
  write_file ("d/f", "x\n", 0644);
  write_file ("top", "x\n", 0644);
  /* "./" is omitted from the names.  */
  struct run r = RUN_IN ("x\n", "-r", "x");
  CHECK_INT (r.status, 0);
  CHECK (strcmp (r.out, "d/f:x\ntop:x\n") == 0 || strcmp (r.out, "top:x\nd/f:x\n") == 0);
  r = RUN_IN ("x\n", "-d", "recurse", "-c", "x");
  CHECK_INT (r.status, 0);
  /* -d recurse alone searches "." as -r does, not stdin.  */
  CHECK (strcmp (r.out, "d/f:1\ntop:1\n") == 0 || strcmp (r.out, "top:1\nd/f:1\n") == 0);
  r = RUN_IN ("x\n", "--directories=recurse", "-l", "x");
  CHECK (strcmp (r.out, "d/f\ntop\n") == 0 || strcmp (r.out, "top\nd/f\n") == 0);
  /* Without a recursion option (or with -d read last), stdin is read.  */
  CHECK_RUN (RUN_IN ("x\n", "-r", "-d", "read", "x"), 0, "x\n", "");
  CHECK_RUN (RUN_IN ("x\n", "-R", "-d", "skip", "x"), 0, "x\n", "");
  /* -r given only as a later -d recurse after a -d read still recurses.  */
  r = RUN_IN ("x\n", "-d", "read", "--directories=recurse", "-l", "x");
  CHECK (strcmp (r.out, "d/f\ntop\n") == 0 || strcmp (r.out, "top\nd/f\n") == 0);
}

/* The implicit operand is "." itself: an unreadable working directory is
   reported as ".", where an explicit "./" is reported as given
   (/opt/gnu/bin/grep prints the same).  */
TEST (main_recursive_implicit_dot_name_in_diagnostics)
{
  if (geteuid () == 0)
    SKIP ("root can read a mode-0300 directory");
  write_file ("f", "x\n", 0644);
  chmod (".", 0300);
  struct run r1 = RUN ("-r", "x");
  struct run r2 = RUN ("-r", "x", "./");
  chmod (".", 0700);
  CHECK_RUN (r1, 2, "", "grep: .: Permission denied\n");
  CHECK_RUN (r2, 2, "", "grep: ./: Permission denied\n");
}

AFTER (after_dot) { (void) rc; CHECK_INT (omit_dot_slash, true); }

TEST (main_recursive_dot_excluded_dir_not_applied)
{
  make_dir ("d", 0755);
  write_file ("d/f", "x\n", 0644);
  /* The implicit "." is never excluded by --exclude-dir.  */
  CHECK_RUN (RUN_AFTER (after_dot, "-r", "--exclude-dir=.", "x"), 0, "d/f:x\n", "");
  /* An explicit "." is.  */
  CHECK_RUN (RUN ("-r", "--exclude-dir=.", "x", "."), 1, "", "");
}

/* ---- include / exclude ---- */

AFTER (after_exclude_sets)
{
  (void) rc;
  CHECK (excluded_patterns[0] && excluded_patterns[1]);
  CHECK (excluded_directory_patterns[0] && excluded_directory_patterns[1]);
  /* Command-line names are matched unanchored, others anchored.  */
  CHECK (excluded_file_name (excluded_patterns[1], "dir/a.c"));
  CHECK (excluded_file_name (excluded_patterns[0], "a.c"));
  CHECK (!excluded_file_name (excluded_patterns[0], "b.h"));
  CHECK (excluded_file_name (excluded_directory_patterns[0], "sub"));
  CHECK (excluded_file_name (excluded_directory_patterns[1], "x/sub"));
}

TEST (main_include_exclude_options)
{
  make_dir ("d", 0755);
  make_dir ("d/sub", 0755);
  write_file ("d/a.c", "x\n", 0644);
  write_file ("d/b.h", "x\n", 0644);
  write_file ("d/sub/c.c", "x\n", 0644);
  write_file ("a.c", "x\n", 0644);
  write_file ("b.h", "x\n", 0644);
  CHECK_RUN (RUN_AFTER (after_exclude_sets, "--exclude=*.c", "--exclude-dir=sub//",
                        "x", "a.c", "b.h"), 0, "b.h:x\n", "");
  CHECK_RUN (RUN ("--include=*.c", "x", "a.c", "b.h"), 0, "a.c:x\n", "");
  CHECK_RUN (RUN ("-r", "--exclude=*.c", "x", "d"), 0, "d/b.h:x\n", "");
  struct run r = RUN ("-r", "--include=*.c", "x", "d");
  CHECK (strcmp (r.out, "d/a.c:x\nd/sub/c.c:x\n") == 0
         || strcmp (r.out, "d/sub/c.c:x\nd/a.c:x\n") == 0);
  CHECK_RUN (RUN ("-r", "--include=*.c", "--exclude-dir=sub", "x", "d"), 0, "d/a.c:x\n", "");
  /* An excluded command-line directory is skipped altogether.  */
  CHECK_RUN (RUN ("-r", "--exclude-dir=d", "x", "d"), 1, "", "");
  /* --exclude-from reads one glob per line.  */
  write_file ("list", "*.h\n\nnothing\n", 0644);
  CHECK_RUN (RUN ("--exclude-from=list", "x", "a.c", "b.h"), 0, "a.c:x\n", "");
  /* Given twice it just adds the same globs again; every remaining file of d
     matches, so -L lists none (and lines were selected: status 0).  */
  CHECK_RUN (RUN ("--exclude-from", "list", "--exclude-from=list", "-r", "-L", "x", "d"),
             0, "", "");
  /* A skipped command-line file is not even counted.  */
  CHECK_RUN (RUN ("--exclude-from=list", "-c", "x", "d/b.h"), 1, "", "");
}

/* Command-line names are matched unanchored (each '/'-separated suffix), so
   --exclude/--include/--exclude-from globs and names apply to the last
   component of an operand with a directory part; inside -r the names are
   the entries' own names.  (/opt/gnu/bin/grep gives the same outputs.)  */
TEST (main_exclude_command_line_names_unanchored)
{
  make_dir ("d", 0755);
  write_file ("d/a.c", "x\n", 0644);
  write_file ("d/b.h", "x\n", 0644);
  write_file ("list", "a*\n", 0644);
  CHECK_RUN (RUN ("--exclude=a*", "x", "d/a.c", "d/b.h"), 0, "d/b.h:x\n", "");
  CHECK_RUN (RUN ("--exclude=a.c", "x", "d/a.c", "d/b.h"), 0, "d/b.h:x\n", "");
  CHECK_RUN (RUN ("--exclude=d", "x", "d/a.c"), 0, "x\n", "");
  CHECK_RUN (RUN ("--include=a*", "x", "d/a.c", "d/b.h"), 0, "d/a.c:x\n", "");
  CHECK_RUN (RUN ("--include=a.c", "x", "./d/a.c", "d/b.h"), 0, "./d/a.c:x\n", "");
  CHECK_RUN (RUN ("--exclude-from=list", "x", "d/a.c", "d/b.h"), 0, "d/b.h:x\n", "");
  CHECK_RUN (RUN ("-r", "--exclude=a*", "x", "d"), 0, "d/b.h:x\n", "");
  CHECK_RUN (RUN ("-r", "--exclude-from=list", "x", "d"), 0, "d/b.h:x\n", "");
  CHECK_RUN (RUN ("-r", "--include=a.c", "x", "d"), 0, "d/a.c:x\n", "");
}

TEST (main_exclude_from_errors)
{
  CHECK_RUN (RUN ("--exclude-from=missing", "x"), 2, "",
             "grep: missing: No such file or directory\n");
  make_dir ("d", 0755);
  CHECK_RUN (RUN ("--exclude-from=d", "x"), 2, "", "grep: d: Is a directory\n");
  /* "-" reads the list from stdin.  */
  write_file ("a.c", "x\n", 0644);
  write_file ("b.h", "x\n", 0644);
  make_dir ("e", 0755);
  write_file ("e/a.c", "x\n", 0644);
  CHECK_RUN (RUN_IN ("*.c\n", "-r", "--exclude-from=-", "x", "e", "b.h"), 0, "b.h:x\n", "");
}

/* --exclude-from is read once per name set (command-line names and names met
   while recursing): grep.c:2784-2792 calls add_exclude_file () twice with the
   same file name.  With "-" the second call reads stdin at end of file, so the
   globs apply to files found by -r but not to command-line files: here a.c is
   searched although "*.c" is excluded, while --exclude-from=FILE and
   --exclude=GLOB both skip it.  */
TEST_XFAIL (main_exclude_from_stdin_skips_command_line_files,
            "grep.c:2784-2792 reads --exclude-from twice; for '-' the command-line "
            "set gets nothing, so command-line files are not excluded")
{
  write_file ("a.c", "x\n", 0644);
  write_file ("b.h", "x\n", 0644);
  CHECK_RUN (RUN_IN ("*.c\n", "--exclude-from=-", "x", "a.c", "b.h"), 0, "b.h:x\n", "");
}

/* ---- --color ---- */

static int expect_color;
AFTER (after_color) { (void) rc; CHECK_INT (color_option, expect_color); }

TEST (main_color_words)
{
  write_file ("f", "abc\n", 0644);
  static char const *const always[] = { "--color=always", "--colour=yes", "--color=FORCE",
                                        "--color=Always", nullptr };
  static char const *const never[] = { "--color=never", "--colour=NO", "--color=none",
                                       nullptr };
  static char const *const autos[] = { "--color=auto", "--color=TTY", "--color=if-tty",
                                       "--color", "--colour", nullptr };
  expect_color = 1;
  for (char const *const *w = always; *w; w++)
    CHECK_RUN (RUN_AFTER (after_color, *w, "b", "f"), 0,
               "a\33[01;31m\33[Kb\33[m\33[Kc\n", "");
  expect_color = 0;
  for (char const *const *w = never; *w; w++)
    CHECK_RUN (RUN_AFTER (after_color, *w, "b", "f"), 0, "abc\n", "");
  /* auto: stdout is a regular file here, so no colour.  */
  for (char const *const *w = autos; *w; w++)
    CHECK_RUN (RUN_AFTER (after_color, *w, "b", "f"), 0, "abc\n", "");
  /* The last one wins.  */
  expect_color = 0;
  CHECK_RUN (RUN_AFTER (after_color, "--color=always", "--color=never", "b", "f"), 0,
             "abc\n", "");
}

/* An unknown --color word is not an error: it shows the help and exits 0.  */
TEST (main_color_invalid_word_shows_help)
{
  struct run r = RUN ("--color=sometimes", "b", "f");
  CHECK_INT (r.status, 0);
  CHECK_STR (r.err, "");
  CHECK (strncmp (r.out, "Usage: grep [OPTION]... PATTERNS [FILE]...\nSearch for", 53) == 0);
  /* A later option error still wins, since the help is shown after parsing.  */
  CHECK_RUN (RUN ("--color=sometimes", "-Y", "b"), 2, "",
             "grep: invalid option -- 'Y'\n" USAGE_TAIL);
}

TEST (main_color_auto_on_tty)
{
  if (!opt_pty_open ())
    SKIP ("no pseudo-terminal available");
  write_file ("f", "abc\n", 0644);
  setenv ("TERM", "xterm", 1);
  struct run r = run_grep_opts (&(struct run_opts) { .before = stdout_to_pty },
                                OPT_ARGS ("--color=auto", "b", "f"));
  CHECK_INT (r.status, 0);
  CHECK_STR (opt_pty_read (), "a\33[01;31m\33[Kb\33[m\33[Kc\n");
  /* Plain --color means auto.  */
  r = run_grep_opts (&(struct run_opts) { .before = stdout_to_pty },
                     OPT_ARGS ("--color", "b", "f"));
  CHECK_STR (opt_pty_read (), "a\33[01;31m\33[Kb\33[m\33[Kc\n");
  /* No --color: no colour, even on a tty.  */
  r = run_grep_opts (&(struct run_opts) { .before = stdout_to_pty },
                     OPT_ARGS ("b", "f"));
  CHECK_STR (opt_pty_read (), "abc\n");
  /* An explicit "never" stays off on a tty.  */
  static char const *const nevers[] = { "--color=never", "--color=no", "--colour=none",
                                        nullptr };
  for (char const *const *w = nevers; *w; w++)
    {
      r = run_grep_opts (&(struct run_opts) { .before = stdout_to_pty },
                         OPT_ARGS (*w, "b", "f"));
      CHECK_STR (opt_pty_read (), "abc\n");
    }
  /* TERM=dumb or no TERM: no colour.  */
  setenv ("TERM", "dumb", 1);
  r = run_grep_opts (&(struct run_opts) { .before = stdout_to_pty },
                     OPT_ARGS ("--color=auto", "b", "f"));
  CHECK_STR (opt_pty_read (), "abc\n");
  unsetenv ("TERM");
  r = run_grep_opts (&(struct run_opts) { .before = stdout_to_pty },
                     OPT_ARGS ("--color=auto", "b", "f"));
  CHECK_STR (opt_pty_read (), "abc\n");
  /* -q skips the fstat of stdout, so auto never colours.  */
  setenv ("TERM", "xterm", 1);
  r = run_grep_opts (&(struct run_opts) { .before = stdout_to_pty },
                     OPT_ARGS ("--color=auto", "-q", "b", "f"));
  CHECK_INT (r.status, 0);
  CHECK_STR (opt_pty_read (), "");
  /* ...and color_option is settled to 0 (a run that does not exit early, so
     that the globals can be inspected).  */
  expect_color = 0;
  r = run_grep_opts (&(struct run_opts) { .before = stdout_to_pty, .after = after_color },
                     OPT_ARGS ("--color=auto", "-q", "z", "f"));
  CHECK_INT (r.status, 1);
  expect_color = 1;
  r = run_grep_opts (&(struct run_opts) { .before = stdout_to_pty, .after = after_color },
                     OPT_ARGS ("--color=auto", "-c", "z", "f"));
  CHECK_INT (r.status, 1);
  CHECK_STR (opt_pty_read (), "0\n");
}

static void
stdout_to_dev_zero (void)
{
  int fd = open ("/dev/zero", O_WRONLY);
  dup2 (fd, STDOUT_FILENO);
  close (fd);
}

/* A character device that is neither /dev/null nor a terminal: --color=auto
   checks isatty () as well, so color_option ends up 0.  */
TEST (main_color_auto_on_other_char_device)
{
  write_file ("f", "abc\n", 0644);
  setenv ("TERM", "xterm", 1);
  expect_color = 0;
  struct run r = run_grep_opts (&(struct run_opts) { .before = stdout_to_dev_zero,
                                                     .after = after_color },
                                OPT_ARGS ("--color=auto", "b", "f"));
  CHECK_INT (r.status, 0);
  CHECK_STR (r.err, "");
  expect_color = 1;
  r = run_grep_opts (&(struct run_opts) { .before = stdout_to_dev_zero,
                                          .after = after_color },
                     OPT_ARGS ("--color=always", "b", "f"));
  CHECK_INT (r.status, 0);
}

/* main () calls initialize_unibyte_mask (): in a UTF-8 locale an encoding
   error makes the file binary, in the C locale it does not.  */
AFTER (after_utf8_mask)
{
  (void) rc;
  CHECK (unibyte_mask == uword_max / UCHAR_MAX * 0x80);
}

TEST (main_initializes_unibyte_mask)
{
  write_file ("f", "a\377b\nc\n", 0644);
  setenv ("LC_ALL", "C.UTF-8", 1);
  if (!setlocale (LC_ALL, ""))
    SKIP ("C.UTF-8 is not available");
  CHECK_RUN (RUN_AFTER (after_utf8_mask, "a", "f"), 0, "", "grep: f: binary file matches\n");
  setenv ("LC_ALL", "C", 1);
  CHECK_RUN (RUN ("c", "f"), 0, "c\n", "");
  struct run r = RUN ("a", "f");
  CHECK_INT (r.status, 0);
  CHECK (strcmp (r.out, "a\377b\n") == 0);
}

/* ---- stdout onto /dev/null ---- */

AFTER (after_dev_null)
{
  (void) rc;
  CHECK_INT (dev_null_output, true);
  CHECK_INT (list_files, LISTFILES_NONE);
  CHECK_INT (count_matches, false);
  CHECK_INT (done_on_match, true);
  CHECK_INT (out_quiet, true);
}

TEST (main_dev_null_output_behaves_like_quiet)
{
  write_file ("f", "a\n", 0644);
  write_file ("g", "b\n", 0644);
  struct run r = run_grep_opts (&(struct run_opts) { .before = stdout_to_dev_null,
                                                     .after = after_dev_null },
                                OPT_ARGS ("-c", "a", "f"));
  CHECK_INT (r.status, 0);
  /* -L's status is that of the search, not of the listing, once -L is
     dropped: no line of g matches.  */
  r = run_grep_opts (&(struct run_opts) { .before = stdout_to_dev_null,
                                          .after = after_dev_null },
                     OPT_ARGS ("-L", "a", "g"));
  CHECK_INT (r.status, 1);
  r = run_grep_opts (&(struct run_opts) { .before = stdout_to_dev_null },
                     OPT_ARGS ("a", "missing", "f"));
  CHECK_INT (r.status, 2);
  CHECK_STR (r.err, "grep: missing: No such file or directory\n");
}

AFTER (after_quiet_no_fstat)
{
  (void) rc;
  CHECK_INT (dev_null_output, false);
  CHECK_INT (out_stat.st_ino, 0);
  CHECK_INT (out_stat.st_dev, 0);
}

TEST (main_quiet_does_not_inspect_stdout)
{
  write_file ("f", "a\n", 0644);
  struct run r = run_grep_opts (&(struct run_opts) { .before = stdout_to_dev_null,
                                                     .after = after_quiet_no_fstat },
                                OPT_ARGS ("-q", "z", "f"));
  CHECK_INT (r.status, 1);
}

static void
close_stdout_fd (void)
{
  close (STDOUT_FILENO);
}

AFTER (after_no_out_stat) { (void) rc; CHECK_INT (out_stat.st_ino, 0); CHECK_INT (dev_null_output, false); }

TEST (main_closed_stdout_skips_out_stat)
{
  write_file ("f", "a\n", 0644);
  struct run r = run_grep_opts (&(struct run_opts) { .before = close_stdout_fd,
                                                     .after = after_no_out_stat },
                                OPT_ARGS ("-c", "z", "f"));
  /* The "0" cannot be written: a write error at exit.  */
  CHECK_INT (r.status, 2);
  CHECK_STR (r.err, "grep: write error: Bad file descriptor\n");
}

/* -f - twice on a terminal: the first read stops at the first end of file
   (^D); main () clears stdin's end-of-file indicator, so the second -f -
   reads on, up to the next ^D (/opt/gnu/bin/grep reads "a" then "b" too).  */
static int canon_pty_master = -1;
static char canon_pty_name[256];

static void
stdin_from_canon_pty (void)
{
  int s = open (canon_pty_name, O_RDWR | O_NOCTTY);
  if (s < 0)
    _exit (99);
  dup2 (s, STDIN_FILENO);
  close (s);
}

TEST (main_pattern_file_stdin_twice_on_terminal)
{
  canon_pty_master = posix_openpt (O_RDWR | O_NOCTTY);
  if (canon_pty_master < 0 || grantpt (canon_pty_master) != 0
      || unlockpt (canon_pty_master) != 0
      || ptsname_r (canon_pty_master, canon_pty_name, sizeof canon_pty_name) != 0)
    SKIP ("no pseudo-terminal available");
  /* Keep a slave open, so that the line discipline holds the input.  */
  int keep = open (canon_pty_name, O_RDWR | O_NOCTTY);
  if (keep < 0)
    SKIP ("cannot open %s", canon_pty_name);
  static char const typed[] = "a\n\4b\n\4";
  if (write (canon_pty_master, typed, sizeof typed - 1) != sizeof typed - 1)
    UNIT_FAIL ("write: %s", strerror (errno));
  write_file ("f", "a\nb\nc\n", 0644);
  CHECK_RUN (run_grep_opts (&(struct run_opts) { .before = stdin_from_canon_pty },
                            OPT_ARGS ("-f", "-", "-f", "-", "f")), 0, "a\nb\n", "");
  close (keep);
}

/* ---- POSIXLY_CORRECT and option permutation ---- */

TEST (main_options_after_operands)
{
  write_file ("f", "x\nxx\n", 0644);
  CHECK_RUN (RUN ("x", "f", "-c"), 0, "2\n", "");
  CHECK_RUN (RUN ("x", "--", "-c"), 2, "", "grep: -c: No such file or directory\n");
  setenv ("POSIXLY_CORRECT", "1", 1);
  CHECK_RUN (RUN ("x", "f", "-c"), 2, "f:x\nf:xx\n",
             "grep: -c: No such file or directory\n");
  CHECK_RUN (RUN ("-c", "x", "f"), 0, "2\n", "");
}

/* ---- the pattern operand ---- */

TEST (main_leading_backslash_dash)
{
  write_file ("f", "-x\n\\-x\n", 0644);
  /* "\-x" is taken as "-x", without a stray-backslash warning.  */
  CHECK_RUN (RUN ("\\-x", "f"), 0, "-x\n\\-x\n", "");
  CHECK_RUN (RUN ("-E", "\\-x", "f"), 0, "-x\n\\-x\n", "");
  CHECK_RUN (RUN ("-x", "\\-x", "f"), 0, "-x\n", "");
  /* -F keeps the backslash.  */
  CHECK_RUN (RUN ("-F", "\\-x", "f"), 0, "\\-x\n", "");
  /* Only for the operand, not for -e.  */
  CHECK_RUN (RUN ("-x", "-e", "\\-x", "f"), 0, "-x\n",
             "grep: warning: stray \\ before -\n");
}

TEST (main_pattern_operand_with_newlines)
{
  write_file ("f", "a\nb\nc\n", 0644);
  CHECK_RUN (RUN ("a\nc", "f"), 0, "a\nc\n", "");
  CHECK_RUN (RUN ("-c", "a\na\nb", "f"), 0, "2\n", "");
}

/* ---- grep_command_line_arg ---- */

TEST (command_line_arg_stdin_and_file)
{
  /* Set up just enough of main's state to search.  */
  pid_t pid = fork ();
  if (pid == 0)
    {
      write_file ("f", "abc\n", 0644);
      set_stdin ("xbz\n");
      capture (stdout, "out");
      capture (stderr, "err");
      char *argv[] = { (char *) "grep", (char *) "-H", (char *) "--label=L",
                       (char *) "b", (char *) "/dev/null", nullptr };
      grep_main (5, argv);
      fflush (stdout);
      CHECK_INT (filename == nullptr || STREQ (filename, "/dev/null"), true);
      CHECK_INT (grep_command_line_arg ("f"), false);   /* false: a match */
      CHECK_STR (filename, "f");
      CHECK_INT (grep_command_line_arg ("-"), false);
      CHECK_STR (filename, "L");
      CHECK_INT (grep_command_line_arg ("missing"), true);
      fflush (stdout);
      CHECK_STR (read_file ("out"), "f:abc\nL:xbz\n");
      fflush (stderr);
      CHECK_STR (read_file ("err"), "grep: missing: No such file or directory\n");
      UNIT_EXIT (0);
    }
  int w;
  waitpid (pid, &w, 0);
  CHECK (WIFEXITED (w) && WEXITSTATUS (w) == 0);
}

/* A command-line operand is opened following symlinks (grepfile's FOLLOW is
   true), whether or not -r is given; only symlinks met while recursing are
   skipped by -r.  A dangling or looping operand symlink is diagnosed.  */
TEST (command_line_arg_follows_symlink_operands)
{
  write_file ("f", "abc\n", 0644);
  make_dir ("d", 0755);
  write_file ("d/g", "abc\n", 0644);
  if (symlink ("f", "lf") != 0 || symlink ("d", "ld") != 0
      || symlink ("nowhere", "dangling") != 0 || symlink ("loop", "loop") != 0)
    UNIT_FAIL ("symlink: %s", strerror (errno));
  CHECK_RUN (RUN ("b", "lf"), 0, "abc\n", "");
  CHECK_RUN (RUN ("-r", "b", "lf"), 0, "abc\n", "");
  CHECK_RUN (RUN ("-r", "b", "ld"), 0, "ld/g:abc\n", "");
  CHECK_RUN (RUN ("-c", "b", "lf", "f"), 0, "lf:1\nf:1\n", "");
  CHECK_RUN (RUN ("b", "dangling"), 2, "", "grep: dangling: No such file or directory\n");
  CHECK_RUN (RUN ("b", "loop"), 2, "",
             "grep: loop: Too many levels of symbolic links\n");
  /* Through grep_command_line_arg () directly (main's state from a first run).  */
  pid_t pid = fork ();
  if (pid == 0)
    {
      capture (stdout, "out");
      char *argv[] = { (char *) "grep", (char *) "-c", (char *) "b", (char *) "f",
                       nullptr };
      grep_main (4, argv);
      CHECK_INT (grep_command_line_arg ("lf"), false);
      CHECK_STR (filename, "lf");
      fflush (stdout);
      CHECK_STR (read_file ("out"), "1\n1\n");
      UNIT_EXIT (0);
    }
  int w;
  waitpid (pid, &w, 0);
  CHECK (WIFEXITED (w) && WEXITSTATUS (w) == 0);
}

/* main installs c_stack_action (): a pattern nested deeply enough to overflow
   the stack in the recursive-descent parser ends with grep's diagnostic and
   status 2, not with SIGSEGV (/opt/gnu/bin/grep prints the same).  */
TEST (main_stack_overflow_is_diagnosed)
{
  enum { DEPTH = 200000 };
  FILE *fp = fopen ("p", "w");
  for (int i = 0; i < DEPTH; i++)
    putc ('(', fp);
  putc ('a', fp);
  for (int i = 0; i < DEPTH; i++)
    putc (')', fp);
  putc ('\n', fp);
  fclose (fp);
  write_file ("f", "a\n", 0644);
  CHECK_RUN (RUN ("-E", "-f", "p", "f"), 2, "", "grep: stack overflow\n");
}
