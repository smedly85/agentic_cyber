/* grep.c search loop: grepbuf (selected lines, -v runs, -l/-L early
   return, -m, done_on_match, -q's exit, the empty match at the buffer
   end) and grep () over whole files (residue without a final newline,
   several buffers with -n/-b and context crossing buffer boundaries,
   -T's offset width, -m/-c/-l, read errors, and per-file state).  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_output_util.h"

SIGNATURE (grepbuf, intmax_t, char *, const char *);
SIGNATURE (grep, intmax_t, int, const struct stat *, bool *);

static void
load_len (char const *text, idx_t len)
{
  bufbeg = ALIGN_TO (buffer + 1, pagesize);
  bufbeg[-1] = eolbyte;
  memcpy (bufbeg, text, len);
  buflim = bufbeg + len;
  memset (buflim, 0, uword_size);
  bufoffset = len;
  lastnl = bufbeg;
  lastout = NULL;
  totalnl = totalcc = 0;
  pending = 0;
  outleft = max_count;
}
#define LOAD(lit) load_len (lit, sizeof (lit) - 1)

/* ---- grepbuf ---- */

TEST (grepbuf_prints_each_matching_line_and_counts_them)
{
  out_setup ("b");
  LOAD ("a\nb1\nc\nb2\n");
  out_capture ("o");
  CHECK_INT (grepbuf (bufbeg, buflim), 2);
  CHECK_INT (outleft, INTMAX_MAX - 2);
  CHECK_FILE ("o", "b1\nb2\n");
}

TEST (grepbuf_no_match)
{
  out_setup ("z");
  LOAD ("a\nb\n");
  out_capture ("o");
  CHECK_INT (grepbuf (bufbeg, buflim), 0);
  CHECK_FILE ("o", "");
}

TEST (grepbuf_empty_range)
{
  out_setup ("a");
  LOAD ("a\n");
  out_capture ("o");
  CHECK_INT (grepbuf (bufbeg, bufbeg), 0);
  CHECK_FILE ("o", "");
}

TEST (grepbuf_invert_prints_runs_between_matches)
{
  out_setup ("m");
  out_invert = true;
  LOAD ("a\nb\nm\nc\nm\nm\nd\n");
  out_capture ("o");
  CHECK_INT (grepbuf (bufbeg, buflim), 4);
  CHECK_FILE ("o", "a\nb\nc\nd\n");
}

TEST (grepbuf_invert_with_no_match_selects_everything)
{
  out_setup ("zz");
  out_invert = true;
  LOAD ("a\nb\n");
  out_capture ("o");
  CHECK_INT (grepbuf (bufbeg, buflim), 2);
  CHECK_FILE ("o", "a\nb\n");
}

TEST (grepbuf_invert_with_every_line_matching_selects_nothing)
{
  out_setup ("a");
  out_invert = true;
  LOAD ("a\na\n");
  out_capture ("o");
  CHECK_INT (grepbuf (bufbeg, buflim), 0);
  CHECK_FILE ("o", "");
}

TEST (grepbuf_list_files_returns_one_at_the_first_selected_line)
{
  out_setup ("b");
  LOAD ("b\nb\n");
  list_files = LISTFILES_MATCHING;
  out_capture ("o");
  CHECK_INT (grepbuf (bufbeg, buflim), 1);
  CHECK_INT (outleft, INTMAX_MAX);       /* nothing was "printed" */
  list_files = LISTFILES_NONMATCHING;
  CHECK_INT (grepbuf (bufbeg, buflim), 1);
  CHECK_FILE ("o", "");
}

TEST (grepbuf_list_files_with_invert)
{
  out_setup ("b");
  out_invert = true;
  list_files = LISTFILES_MATCHING;
  LOAD ("b\nb\n");
  CHECK_INT (grepbuf (bufbeg, buflim), 0);
  LOAD ("b\nx\n");
  CHECK_INT (grepbuf (bufbeg, buflim), 1);
}

TEST (grepbuf_stops_at_max_count)
{
  out_setup ("b");
  max_count = 2;
  LOAD ("b1\nb2\nb3\n");
  out_capture ("o");
  CHECK_INT (grepbuf (bufbeg, buflim), 2);
  CHECK_INT (outleft, 0);
  CHECK_FILE ("o", "b1\nb2\n");
}

TEST (grepbuf_invert_run_is_cut_at_max_count)
{
  out_setup ("m");
  out_invert = true;
  max_count = 3;
  LOAD ("a\nb\nm\nc\nd\n");
  out_capture ("o");
  CHECK_INT (grepbuf (bufbeg, buflim), 3);
  CHECK_FILE ("o", "a\nb\nc\n");
}

TEST (grepbuf_done_on_match_stops_after_one)
{
  out_setup ("b");
  done_on_match = true;
  out_quiet = true;
  LOAD ("b1\nb2\n");
  out_capture ("o");
  CHECK_INT (grepbuf (bufbeg, buflim), 1);
  CHECK_FILE ("o", "");
}

TEST (grepbuf_exit_on_match_exits_successfully)
{
  out_setup ("b");
  exit_on_match = done_on_match = out_quiet = true;
  LOAD ("a\nb\n");
  exit_failure = EXIT_TROUBLE;
  out_capture ("o");
  CHECK_EXITS (EXIT_SUCCESS, grepbuf (bufbeg, buflim));
  /* stdout_errno = -1 keeps clean_up_stdout from closing stdout.  */
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      atexit (clean_up_stdout);
      close (STDOUT_FILENO);          /* a close_stdout would complain */
      grepbuf (bufbeg, buflim);
      _exit (3);
    }
  int w;
  waitpid (p, &w, 0);
  CHECK (WIFEXITED (w) && WEXITSTATUS (w) == EXIT_SUCCESS);
  CHECK_FILE ("o", "");
}

TEST (grepbuf_exit_on_match_without_a_match_returns)
{
  out_setup ("z");
  exit_on_match = done_on_match = out_quiet = true;
  LOAD ("a\nb\n");
  CHECK_INT (grepbuf (bufbeg, buflim), 0);
}

/* An execute () that reports an empty match exactly at the limit.  */
static ptrdiff_t
match_at_limit (void *cp, char const *buf, idx_t size, idx_t *match_size,
                char const *start_ptr)
{
  *match_size = 0;
  return size;
}

TEST (grepbuf_ignores_an_empty_match_at_the_buffer_end)
{
  out_setup ("x");
  LOAD ("a\nb\n");
  execute = match_at_limit;
  out_capture ("o");
  CHECK_INT (grepbuf (bufbeg, buflim), 0);
  CHECK_INT (outleft, INTMAX_MAX);
  CHECK_FILE ("o", "");
}

TEST (grepbuf_invert_treats_a_match_at_the_end_as_a_boundary)
{
  out_setup ("x");
  out_invert = true;
  LOAD ("a\nb\n");
  execute = match_at_limit;
  out_capture ("o");
  CHECK_INT (grepbuf (bufbeg, buflim), 2);
  CHECK_FILE ("o", "a\nb\n");
}

/* ---- grep () on whole files ---- */

TEST (grep_simple_file)
{
  out_setup ("b");
  out_capture ("o");
  bool eof = false;
  CHECK_INT (GREP_STR ("f", "a\nb\nc\nbb\n", &eof), 2);
  CHECK (eof);
  CHECK_FILE ("o", "b\nbb\n");
}

TEST (grep_empty_file)
{
  out_setup ("b");
  out_capture ("o");
  bool eof = false;
  CHECK_INT (GREP_STR ("f", "", &eof), 0);
  CHECK (eof);
  CHECK_FILE ("o", "");
}

TEST (grep_last_line_without_newline_gets_one)
{
  out_setup ("b");
  out_line = true;
  out_capture ("o");
  CHECK_INT (GREP_STR ("f", "a\nb", NULL), 1);
  CHECK_FILE ("o", "2:b\n");
}

TEST (grep_residue_with_trailing_context)
{
  out_setup ("a");
  out_after = 5;
  out_capture ("o");
  CHECK_INT (GREP_STR ("f", "a\nb\nc", NULL), 1);
  CHECK_FILE ("o", "a\nb\nc\n");
}

TEST (grep_residue_skipped_after_max_count)
{
  out_setup ("b");
  max_count = 1;
  out_capture ("o");
  bool eof = true;
  CHECK_INT (GREP_STR ("f", "b\nb", &eof), 1);
  CHECK (!eof);
  CHECK_FILE ("o", "b\n");
}

TEST (grep_residue_with_null_data)
{
  out_setup ("x");
  eolbyte = '\0';
  out_compile (0, "b");
  out_capture ("o");
  CHECK_INT (GREP_STR ("f", "a\0b", NULL), 1);
  CHECK_FILE ("o", "b\0");
}

TEST (grep_max_count_zero_reads_but_selects_nothing)
{
  out_setup ("b");
  max_count = 0;
  out_capture ("o");
  bool eof = true;
  CHECK_INT (GREP_STR ("f", "b\n", &eof), 0);
  CHECK (!eof);
  CHECK_FILE ("o", "");
}

TEST (grep_max_count_then_trailing_context_is_still_printed)
{
  out_setup ("b");
  max_count = 1;
  out_after = 1;
  out_capture ("o");
  CHECK_INT (GREP_STR ("f", "b\nb2\nc\n", NULL), 1);
  /* The context line after the last selected line is printed even though
     it matches.  */
  CHECK_FILE ("o", "b\nb2\n");
}

TEST (grep_count_matches_is_quiet)
{
  out_setup ("b");
  count_matches = out_quiet = true;
  out_capture ("o");
  CHECK_INT (GREP_STR ("f", "b\nb\nc\n", NULL), 2);
  CHECK_FILE ("o", "");
}

TEST (grep_list_files_stops_at_first_match)
{
  out_setup ("b");
  list_files = LISTFILES_MATCHING;
  done_on_match = out_quiet = true;
  out_capture ("o");
  bool eof = true;
  CHECK_INT (GREP_STR ("f", "b\nb\nc\n", &eof), 1);
  CHECK (!eof);
  CHECK (done_on_match && out_quiet);
  CHECK_FILE ("o", "");
}

TEST (grep_resets_per_file_state)
{
  out_setup ("b");
  out_line = out_byte = true;
  out_capture ("o");
  CHECK_INT (GREP_STR ("f", "a\nb\n", NULL), 1);
  CHECK_INT (GREP_STR ("g", "b\n", NULL), 1);
  CHECK_FILE ("o", "2:2:b\n1:0:b\n");
}

TEST (grep_unreadable_descriptor_reports_and_returns_zero)
{
  out_setup ("b");
  make_dir ("d", 0755);
  int fd = open ("d", O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  filename = "d";
  out_capture ("o");
  err_capture ("e");
  bool eof = false;
  CHECK_INT (grep (fd, &st, &eof), 0);
  CHECK (!eof);
  CHECK (errseen);
  CHECK_FILE ("e", "grep: d: Is a directory\n");
  CHECK_FILE ("o", "");
}

TEST (grep_reset_failure_returns_zero_silently_after_reporting)
{
  out_setup ("b");
  struct stat st = { .st_mode = S_IFREG };
  close (STDIN_FILENO);
  filename = NULL;
  err_capture ("e");
  bool eof = false;
  CHECK_INT (grep (STDIN_FILENO, &st, &eof), 0);
  CHECK (!eof);
  CHECK_FILE ("e", "grep: (standard input): Bad file descriptor\n");
}

/* ---- -T: offset width ---- */

TEST (grep_initial_tab_width_from_file_size)
{
  out_setup ("b");
  align_tabs = true;
  out_line = true;
  out_capture ("o");
  /* 99 bytes, +1 for origin-1 line numbers: 3 digits.  */
  char data[100];
  memset (data, 'a', 99);
  for (int i = 1; i < 99; i += 2)
    data[i] = '\n';
  data[0] = 'b';
  CHECK_INT (grep_data ("f", data, 99, NULL), 1);
  CHECK_INT (offset_width, 3);
  CHECK_FILE ("o", "  1:\tb\n");
}

TEST (grep_initial_tab_width_bytes_only)
{
  out_setup ("b");
  align_tabs = true;
  out_byte = true;
  out_capture ("o");
  /* 10 bytes, no +1 without -n: 2 digits.  */
  CHECK_INT (GREP_STR ("f", "aaaaaaa\nb\n", NULL), 1);
  CHECK_INT (offset_width, 2);
  CHECK_FILE ("o", " 8:\tb\n");
}

TEST (grep_initial_tab_width_for_unsized_input)
{
  out_setup ("b");
  align_tabs = true;
  out_line = true;
  int p[2];
  CHECK (pipe (p) == 0);
  CHECK (write (p[1], "b\n", 2) == 2);
  close (p[1]);
  struct stat st;
  fstat (p[0], &st);
  out_capture ("o");
  bool eof;
  CHECK_INT (grep (p[0], &st, &eof), 1);
  CHECK_INT (offset_width, 19);
  CHECK_FILE ("o", "                  1:\tb\n");
}

TEST (grep_offset_width_is_zero_without_T)
{
  out_setup ("b");
  offset_width = 9;
  out_capture ("o");
  CHECK_INT (GREP_STR ("f", "b\n", NULL), 1);
  CHECK_INT (offset_width, 0);
}

/* ---- several buffers ---- */

/* "line%06d\n" for I in [0, N): 11 bytes per line.  */
static void
write_numbered (char const *name, int n, bool final_newline)
{
  FILE *f = fopen (name, "w");
  for (int i = 0; i < n; i++)
    fprintf (f, "line%06d%s", i, (i + 1 < n || final_newline) ? "\n" : "");
  fclose (f);
}

/* Expected -n -b output line for line I with separator SEP.  */
static int
numbered (char *out, int i, char sep)
{
  return sprintf (out, "%d%c%d%cline%06d\n", i + 1, sep, 11 * i, sep, i);
}

static intmax_t
grep_file (char const *name, bool *eof)
{
  int fd = open (name, O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  filename = name;
  bool e = false;
  intmax_t n = grep (fd, &st, &e);
  fflush (stdout);
  close (fd);
  if (eof)
    *eof = e;
  return n;
}

TEST (grep_line_numbers_and_offsets_across_buffers)
{
  out_setup ("x");
  out_compile (1, "line000000|line008937|line020000|line029999");
  out_line = out_byte = true;
  write_numbered ("f", 30000, false);
  out_capture ("o");
  bool eof = false;
  CHECK_INT (grep_file ("f", &eof), 4);
  CHECK (eof);
  char want[256], *w = want;
  w += numbered (w, 0, ':');
  w += numbered (w, 8937, ':');
  w += numbered (w, 20000, ':');
  w += numbered (w, 29999, ':');
  CHECK_FILE_MEM ("o", want, w - want);
}

TEST (grep_before_context_crosses_a_buffer_boundary)
{
  out_setup ("x");
  /* The first read ends inside line 8936 (8936 * 11 < 98304).  */
  CHECK_INT (good_readsize, 98304);
  out_compile (1, "line000000|line008937");
  out_line = out_byte = true;
  out_before = 3;
  write_numbered ("f", 10000, true);
  out_capture ("o");
  CHECK_INT (grep_file ("f", NULL), 2);
  char want[512], *w = want;
  w += numbered (w, 0, ':');
  w += sprintf (w, "--\n");
  w += numbered (w, 8934, '-');
  w += numbered (w, 8935, '-');
  w += numbered (w, 8936, '-');
  w += numbered (w, 8937, ':');
  CHECK_FILE_MEM ("o", want, w - want);
}

TEST (grep_after_context_crosses_a_buffer_boundary)
{
  out_setup ("x");
  out_compile (1, "line008934");
  out_line = true;
  out_after = 4;
  write_numbered ("f", 10000, true);
  out_capture ("o");
  CHECK_INT (grep_file ("f", NULL), 1);
  CHECK_FILE ("o", "8935:line008934\n8936-line008935\n8937-line008936\n"
              "8938-line008937\n8939-line008938\n");
}

TEST (grep_adjacent_context_across_buffers_has_no_separator)
{
  out_setup ("x");
  out_compile (1, "line00893[3-9]");
  out_before = out_after = 1;
  write_numbered ("f", 10000, true);
  out_capture ("o");
  CHECK_INT (grep_file ("f", NULL), 7);
  CHECK_FILE ("o", "line008932\nline008933\nline008934\nline008935\n"
              "line008936\nline008937\nline008938\nline008939\nline008940\n");
}

TEST (grep_long_line_spanning_buffers)
{
  out_setup ("x");
  out_compile (2, "needle");
  out_byte = true;
  FILE *f = fopen ("f", "w");
  fputs ("short\n", f);
  fill_stream (f, 'a', 3 * good_readsize);
  fputs ("needle", f);
  fill_stream (f, 'b', 1000);
  fputs ("\nend\n", f);
  fclose (f);
  out_capture ("o");
  CHECK_INT (grep_file ("f", NULL), 1);
  size_t len;
  char *d = slurp ("o", &len);
  CHECK_INT (len, 2 + 3 * good_readsize + 6 + 1000 + 1);
  CHECK_MEM (d, 2, "6:");
  CHECK (memmem (d, len, "aaaneedlebbb", 12));
  CHECK_INT (d[len - 1], '\n');
}

TEST (grep_count_across_buffers)
{
  out_setup ("x");
  out_compile (0, "5$");
  count_matches = out_quiet = true;
  write_numbered ("f", 30000, true);
  out_capture ("o");
  CHECK_INT (grep_file ("f", NULL), 3000);
}

TEST (grep_invert_across_buffers)
{
  out_setup ("x");
  out_compile (0, "line");
  out_invert = true;
  out_line = true;
  FILE *f = fopen ("f", "w");
  for (int i = 0; i < 20000; i++)
    fprintf (f, i == 9000 ? "odd\n" : "line%06d\n", i);
  fclose (f);
  out_capture ("o");
  CHECK_INT (grep_file ("f", NULL), 1);
  CHECK_FILE ("o", "9001:odd\n");
}

/* ---- added by the independent review of this area ----
   Leading context saved across an exact buffer boundary: the first read
   is good_readsize bytes, so a file whose line ends exactly there puts
   the next line at the start of the second buffer.  */

/* Append to W a block of exactly SIZE bytes: HEAD, a filler line of 'f's,
   then TAIL; '\n' in HEAD and TAIL becomes EOL.  Return the end.  */
static char *
block (char *w, size_t size, char const *head, char const *tail, char eol)
{
  size_t h = strlen (head), t = strlen (tail);
  CHECK (h + t + 2 <= size);
  char *start = w;
  memcpy (w, head, h);
  w += h;
  memset (w, 'f', size - h - t - 1);
  w += size - h - t - 1;
  *w++ = '\n';
  memcpy (w, tail, t);
  w += t;
  for (char *p = start; p < w; p++)
    if (*p == '\n')
      *p = eol;
  return w;
}

TEST (grep_before_context_adjacent_to_output_across_an_exact_boundary)
{
  out_setup ("x");
  out_compile (0, "^m");
  out_before = 3;
  idx_t g = good_readsize;
  char *data = xmalloc (g + 16), *w = block (data, g, "", "f1\nf2\nf3\nm1\nc\n", '\n');
  w = stpcpy (w, "m2\n");
  out_capture ("o");
  CHECK_INT (grep_data ("f", data, w - data, NULL), 2);
  /* "c" is saved as leading context for m2 and printed once, with no
     separator: it is adjacent to the output of m1.  */
  CHECK_FILE ("o", "f1\nf2\nf3\nm1\nc\nm2\n");
}

static void
gap_across_two_boundaries (char eol)
{
  out_locale ("C");
  out_defaults ();
  eolbyte = eol;
  out_buffers ();
  out_compile (0, "^M$");
  out_before = 2;
  idx_t g = good_readsize;
  char *data = xmalloc (2 * g + 16), *w = data;
  w = block (w, g, "M\n", "g1\ng2\ng3\ng4\n", eol);
  w = block (w, g, "M\n", "g1\ng2\ng3\ng4\n", eol);
  *w++ = 'M';
  *w++ = eol;
  out_capture ("o");
  CHECK_INT (grep_data ("f", data, w - data, NULL), 3);
  /* The separator line always ends in '\n', even with -z.  */
  char exp[64];
  size_t n = 0;
  char const *parts[] = { "M", "--", "g3", "g4", "M", "--", "g3", "g4", "M" };
  for (int i = 0; i < 9; i++)
    {
      n += sprintf (exp + n, "%s", parts[i]);
      exp[n++] = (parts[i][0] == '-' ? '\n' : eol);
    }
  CHECK_FILE_MEM ("o", exp, n);
}

TEST (grep_before_context_after_a_gap_across_exact_boundaries)
{
  gap_across_two_boundaries ('\n');
}

TEST (grep_before_context_after_a_gap_across_exact_boundaries_null_data)
{
  gap_across_two_boundaries ('\0');
}

TEST (grep_before_context_wanting_more_lines_than_the_buffer_holds)
{
  out_setup ("x");
  out_compile (0, "^M$");
  out_before = 5;
  idx_t g = good_readsize;
  char *data = xmalloc (g + 16), *w = block (data, g, "", "g\n", '\n');
  w = stpcpy (w, "M\n");
  out_capture ("o");
  CHECK_INT (grep_data ("f", data, w - data, NULL), 1);
  /* Only the two lines that exist precede M: the saved context stops at
     the start of the buffer.  */
  CHECK_FILE_MEM ("o", data, w - data);
}

/* ---- per-file state that grep () must reset ---- */

TEST (grep_main_group_separator_between_files_with_output_at_line_one)
{
  write_file ("f1", "x\na\n", 0644);
  write_file ("f2", "x\nb\n", 0644);
  CHECK_INT (RUN ("-A1", "x", "f1", "f2"), 0);
  CHECK_FILE ("o", "f1:x\nf1-a\n--\nf2:x\nf2-b\n");
}

TEST (grep_main_trailing_context_does_not_leak_into_the_next_file)
{
  write_file ("f1", "a\nx\n", 0644);
  write_file ("f2", "1\n2\nx\n", 0644);
  CHECK_INT (RUN ("-A5", "x", "f1", "f2"), 0);
  CHECK_FILE ("o", "f1:x\n--\nf2:x\n");
}

TEST (grep_main_encoding_error_flag_is_per_file)
{
  run_locale = "C.UTF-8";
  if (!setlocale (LC_ALL, "C.UTF-8"))
    SKIP ("no C.UTF-8 locale");
  write_data ("u1", "x\377\n", 3, 0644);
  write_file ("u2", "x\n", 0644);
  CHECK_INT (RUN ("x", "u1", "u2"), 0);
  CHECK_FILE ("o", "u2:x\n");
  CHECK_FILE ("e", "grep: u1: binary file matches\n");
}

/* ---- the residue (last line without a newline) ---- */

TEST (grep_residue_is_searched_from_its_own_start)
{
  out_setup ("c");
  out_capture ("o");
  CHECK_INT (GREP_STR ("f", "abc\nxyz", NULL), 1);
  CHECK_FILE ("o", "abc\n");
}

TEST (grep_max_count_reached_then_residue_is_trailing_context)
{
  out_setup ("x");
  max_count = 1;
  out_after = 1;
  out_line = true;
  out_capture ("o");
  CHECK_INT (GREP_STR ("f", "x\nx", NULL), 1);
  CHECK_FILE ("o", "1:x\n2-x\n");
}

/* ---- -T width ---- */

TEST (grep_initial_tab_width_for_nine_bytes_without_line_numbers)
{
  out_setup ("1");
  align_tabs = true;
  out_byte = true;
  out_capture ("o");
  CHECK_INT (GREP_STR ("f", "12345678\n", NULL), 1);
  CHECK_INT (offset_width, 1);
  CHECK_FILE ("o", "0:\t12345678\n");
}

/* ---- -q's exit keeps clean_up_stdout from closing stdout ---- */

TEST (grepbuf_exit_on_match_skips_close_stdout_even_after_a_stream_error)
{
  out_setup ("b");
  exit_on_match = done_on_match = out_quiet = true;
  LOAD ("a\nb\n");
  exit_failure = EXIT_TROUBLE;
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      capture (stderr, "e");
      int fd = open ("/dev/full", O_WRONLY);
      if (fd < 0)
        _exit (77);
      dup2 (fd, STDOUT_FILENO);
      atexit (clean_up_stdout);
      fputs ("z", stdout);
      fflush (stdout);          /* fails: stdout's error flag is now set */
      grepbuf (bufbeg, buflim);
      _exit (3);
    }
  int w;
  waitpid (p, &w, 0);
  if (WIFEXITED (w) && WEXITSTATUS (w) == 77)
    SKIP ("/dev/full is not available");
  CHECK (WIFEXITED (w) && WEXITSTATUS (w) == EXIT_SUCCESS);
  CHECK_FILE ("e", "");
}

/* ---- -z records that contain '\n' bytes ---- */

static void
null_data_setup (char const *pattern)
{
  out_locale ("C");
  out_defaults ();
  eolbyte = '\0';
  out_buffers ();
  out_compile (0, pattern);
}

TEST (grep_null_data_trailing_context_record_contains_newlines)
{
  null_data_setup ("^M$");
  out_after = 1;
  out_capture ("o");
  CHECK_INT (GREP_STR ("f", "M\0x\ny\0z\0", NULL), 1);
  CHECK_FILE ("o", "M\0x\ny\0");
}

TEST (grep_null_data_invert_counts_records_not_lines)
{
  null_data_setup ("^M$");
  out_invert = true;
  out_capture ("o");
  CHECK_INT (GREP_STR ("f", "a\nb\0M\0c\nd\ne\0", NULL), 2);
  CHECK_FILE ("o", "a\nb\0c\nd\ne\0");
}

TEST (grep_null_data_saved_leading_context_starts_at_a_record)
{
  null_data_setup ("^M$");
  out_before = 1;
  idx_t g = good_readsize;
  char *data = xmalloc (g + 16), *w = data;
  /* block: "M\0", filler, "\0", "a1\na2\0", "b1\nb2\0" (g bytes)  */
  char const tail[] = "a1\na2\0b1\nb2";
  memcpy (w, "M\0", 2);
  w += 2;
  size_t fill = g - 2 - 1 - sizeof tail;
  memset (w, 'f', fill);
  w += fill;
  *w++ = '\0';
  memcpy (w, tail, sizeof tail);       /* includes the final NUL */
  w += sizeof tail;
  CHECK_INT (w - data, g);
  memcpy (w, "M\0", 2);
  w += 2;
  out_capture ("o");
  CHECK_INT (grep_data ("f", data, w - data, NULL), 2);
  CHECK_FILE ("o", "M\0--\nb1\nb2\0M\0");
}

/* Leading context saved between buffers is bounded by -B, not by the
   file: without a match, a 1.3 MB input leaves the buffer at a few reads
   (GNU: 294967 bytes on 4 KiB pages), far below the input size.  */
TEST (grep_saved_context_without_output_does_not_grow_the_buffer)
{
  out_setup ("x");
  out_compile (0, "nomatch");
  out_before = 2;
  FILE *f = fopen ("big", "w");
  for (int i = 0; i < 100000; i++)
    fputs ("line of text\n", f);
  fclose (f);
  int fd = open ("big", O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  /* A pipe: no file-size cap on growth, so only the saved amount matters.  */
  int p[2];
  CHECK (pipe (p) == 0);
  fflush (NULL);
  pid_t w = fork ();
  if (w == 0)
    {
      close (p[0]);
      char buf[8192];
      ssize_t n;
      while ((n = read (fd, buf, sizeof buf)) > 0)
        if (write (p[1], buf, n) != n)
          _exit (1);
      _exit (0);
    }
  close (p[1]);
  fstat (p[0], &st);
  out_capture ("o");
  bool eof;
  CHECK_INT (grep (p[0], &st, &eof), 0);
  CHECK (eof);
  waitpid (w, NULL, 0);
  CHECK (bufalloc <= 4 * good_readsize);
  CHECK_FILE ("o", "");
}
