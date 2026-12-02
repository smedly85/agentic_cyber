/* grep.c output primitives: the *_errno stdout wrappers, SGR helpers,
   print_filename, print_sep, print_offset, print_line_head,
   print_line_middle, print_line_tail, prline, prpending and prtext
   (context, group separators, -v runs, -o, colours, -T, -b, -n, -Z,
   --line-buffered, write errors), plus input_filename,
   suppressible_error and clean_up_stdout.  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_output_util.h"

SIGNATURE (putchar_errno, void, int);
SIGNATURE (fputs_errno, void, const char *);
SIGNATURE (printf_errno, void, const char *, ...);
SIGNATURE (fwrite_errno, void, const void *, idx_t, idx_t);
SIGNATURE (fflush_errno, void, void);
SIGNATURE (pr_sgr_start, void, const char *);
SIGNATURE (pr_sgr_end, void, const char *);
SIGNATURE (pr_sgr_start_if, void, const char *);
SIGNATURE (pr_sgr_end_if, void, const char *);
SIGNATURE (print_filename, void, void);
SIGNATURE (print_sep, void, char);
SIGNATURE (print_offset, void, intmax_t, const char *);
SIGNATURE (print_line_head, bool, char *, idx_t, const char *, char);
SIGNATURE (print_line_middle, char *, char *, char *, const char *, const char *);
SIGNATURE (print_line_tail, char *, char *, const char *, const char *);
SIGNATURE (prline, void, char *, char *, char);
SIGNATURE (prpending, void, const char *);
SIGNATURE (prtext, void, char *, char *);
SIGNATURE (input_filename, const char *, void);
SIGNATURE (suppressible_error, void, int);
SIGNATURE (clean_up_stdout, void, void);

#define SGR(c) "\33[" c "m\33[K"
#define END "\33[m\33[K"

/* Put LIT into grep's buffer as if just read: bufbeg..buflim, with the
   eol sentinel before it and a zero word after it, and the per-file
   counters as grep () sets them.  */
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
  after_last_match = 0;
}
#define LOAD(lit) load_len (lit, sizeof (lit) - 1)

/* Start of line N (origin 0) in the loaded buffer, and its end (just
   after its eol byte).  */
static char *
line_at (int n)
{
  char *p = bufbeg;
  while (n--)
    p = rawmemchr (p, eolbyte) + 1;
  return p;
}
static char *
line_end (int n)
{
  return rawmemchr (line_at (n), eolbyte) + 1;
}

/* ---- the stdout wrappers ---- */

TEST (errno_wrappers_write_and_leave_stdout_errno_clear)
{
  out_capture ("o");
  putchar_errno ('a');
  fputs_errno ("bc");
  printf_errno ("%d-%s", 42, "x");
  fwrite_errno ("\0yz", 1, 3);
  fwrite_errno ("ignored", 1, 0);
  fflush_errno ();
  CHECK_INT (stdout_errno, 0);
  CHECK_FILE ("o", "abc42-x\0yz");
}

/* Make stdout unbuffered onto /dev/full, so every write fails.  */
static void
stdout_to_dev_full (bool unbuffered)
{
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full is not available");
  fflush (stdout);
  dup2 (fd, STDOUT_FILENO);
  close (fd);
  if (unbuffered)
    setvbuf (stdout, NULL, _IONBF, 0);
}

TEST (putchar_errno_records_write_failure)
{
  stdout_to_dev_full (true);
  putchar_errno ('a');
  CHECK_INT (stdout_errno, ENOSPC);
}

TEST (fputs_errno_records_write_failure)
{
  stdout_to_dev_full (true);
  fputs_errno ("abc");
  CHECK_INT (stdout_errno, ENOSPC);
}

TEST (printf_errno_records_write_failure)
{
  stdout_to_dev_full (true);
  printf_errno ("%s", "abc");
  CHECK_INT (stdout_errno, ENOSPC);
}

TEST (fwrite_errno_records_write_failure)
{
  stdout_to_dev_full (true);
  fwrite_errno ("abc", 1, 3);
  CHECK_INT (stdout_errno, ENOSPC);
}

TEST (fflush_errno_records_flush_failure)
{
  stdout_to_dev_full (false);
  fputs_errno ("abc");           /* buffered: no error yet */
  CHECK_INT (stdout_errno, 0);
  fflush_errno ();
  CHECK_INT (stdout_errno, ENOSPC);
}

TEST (errno_wrappers_on_a_closed_stdout_record_ebadf)
{
  fflush (stdout);
  close (STDOUT_FILENO);
  setvbuf (stdout, NULL, _IONBF, 0);
  fputs_errno ("abc");
  CHECK_INT (stdout_errno, EBADF);
}

/* ---- clean_up_stdout ---- */

TEST (clean_up_stdout_reports_a_pending_write_error)
{
  exit_failure = EXIT_TROUBLE;
  err_capture ("e");
  stdout_to_dev_full (false);
  CHECK_EXITS (EXIT_TROUBLE, (fputs ("pending", stdout), clean_up_stdout ()));
  CHECK_FILE ("e", "grep: write error: No space left on device\n");
}

TEST (clean_up_stdout_is_quiet_after_an_earlier_write_error)
{
  exit_failure = EXIT_TROUBLE;
  err_capture ("e");
  stdout_to_dev_full (false);
  fputs ("pending", stdout);
  stdout_errno = ENOSPC;
  CHECK_EXITS (0, clean_up_stdout ());
  CHECK_FILE ("e", "");
}

TEST (clean_up_stdout_closes_a_good_stdout)
{
  exit_failure = EXIT_TROUBLE;
  out_capture ("o");
  fputs ("data", stdout);
  CHECK_EXITS (0, clean_up_stdout ());
  clean_up_stdout ();
  CHECK_FILE ("o", "data");
  CHECK (fcntl (STDOUT_FILENO, F_GETFD) < 0);   /* closed */
}

/* ---- input_filename, suppressible_error ---- */

TEST (input_filename_defaults_to_standard_input)
{
  filename = NULL;
  CHECK_STR (input_filename (), "(standard input)");
  CHECK_STR (filename, "(standard input)");
  filename = "lbl";
  CHECK_STR (input_filename (), "lbl");
}

TEST (suppressible_error_reports_unless_s)
{
  err_capture ("e");
  filename = "some/file";
  suppressible_error (EACCES);
  CHECK (errseen);
  errseen = false;
  suppress_errors = true;
  suppressible_error (ENOENT);
  CHECK (errseen);
  CHECK_FILE ("e", "grep: some/file: Permission denied\n");
}

/* ---- SGR helpers ---- */

TEST (sgr_helpers_respect_empty_capabilities_and_color_option)
{
  out_capture ("o");
  pr_sgr_start ("");
  pr_sgr_end ("");
  pr_sgr_start ("1;2");
  pr_sgr_end ("1;2");
  color_option = 0;
  pr_sgr_start_if ("7");
  pr_sgr_end_if ("7");
  color_option = 1;
  pr_sgr_start_if ("7");
  pr_sgr_end_if ("7");
  pr_sgr_start_if ("");
  pr_sgr_end_if ("");
  color_cap_ne_fct ();           /* GREP_COLORS=ne: no EL */
  pr_sgr_start ("4");
  pr_sgr_end ("4");
  CHECK_FILE ("o", SGR ("1;2") END SGR ("7") END "\33[4m\33[m");
}

/* ---- print_filename, print_sep, print_offset ---- */

TEST (print_filename_plain_and_colored)
{
  out_capture ("o");
  filename = "dir/f";
  print_filename ();
  color_option = 1;
  print_filename ();
  filename_color = "";
  print_filename ();
  filename = NULL;
  print_filename ();
  CHECK_FILE ("o", "dir/f" SGR ("35") "dir/f" END "dir/f(standard input)");
}

TEST (print_sep_plain_and_colored)
{
  out_capture ("o");
  print_sep (':');
  print_sep ('-');
  print_sep ('\0');
  color_option = 1;
  print_sep (':');
  sep_color = "";
  print_sep ('-');
  CHECK_FILE ("o", ":-\0" SGR ("36") ":" END "-");
}

TEST (print_offset_width_and_color)
{
  out_capture ("o");
  offset_width = 0;
  print_offset (42, line_num_color);
  print_offset (0, line_num_color);
  offset_width = 5;
  print_offset (42, line_num_color);
  print_offset (123456, line_num_color);
  offset_width = 0;
  print_offset (INTMAX_MAX, byte_num_color);
  color_option = 1;
  print_offset (7, byte_num_color);
  print_offset (8, "");
  CHECK_FILE ("o", "420   42123456" "9223372036854775807" SGR ("32") "7" END "8");
}

/* ---- print_line_head ---- */

TEST (print_line_head_nothing_requested)
{
  out_setup ("x");
  LOAD ("abc\n");
  out_capture ("o");
  CHECK (print_line_head (bufbeg, 3, buflim, ':'));
  CHECK_FILE ("o", "");
}

TEST (print_line_head_filename_line_and_byte)
{
  out_setup ("x");
  LOAD ("l1\nl2\nline three\n");
  out_file = 1;
  out_line = out_byte = true;
  filename = "f";
  out_capture ("o");
  CHECK (print_line_head (line_at (2), 10, line_end (2), ':'));
  CHECK_INT (totalnl, 3);
  CHECK (lastnl == line_end (2));
  /* Same line again (e.g. the next -o match): the line number is reused.  */
  CHECK (print_line_head (line_at (2) + 5, 5, line_end (2), '-'));
  CHECK_INT (totalnl, 3);
  CHECK_FILE ("o", "f:3:6:f-3-11-");
}

TEST (print_line_head_byte_offset_adds_totalcc)
{
  out_setup ("x");
  LOAD ("ab\ncd\n");
  totalcc = 1000;
  out_byte = true;
  out_capture ("o");
  CHECK (print_line_head (line_at (1), 2, line_end (1), ':'));
  CHECK_FILE ("o", "1003:");
}

TEST (print_line_head_null_after_filename_with_Z)
{
  out_setup ("x");
  LOAD ("abc\n");
  out_file = 1;
  filename_mask = 0;
  out_line = true;
  filename = "f";
  out_capture ("o");
  CHECK (print_line_head (bufbeg, 3, buflim, ':'));
  CHECK_FILE ("o", "f\0" "1:");
}

TEST (print_line_head_initial_tab)
{
  out_setup ("x");
  LOAD ("abc\n\n");
  align_tabs = true;
  out_capture ("o");
  CHECK (print_line_head (bufbeg, 3, line_end (0), ':'));  /* no prefix */
  out_line = true;
  offset_width = 3;
  CHECK (print_line_head (bufbeg, 3, line_end (0), ':'));
  CHECK (print_line_head (line_at (1), 0, line_end (1), ':')); /* empty */
  CHECK_FILE ("o", "  1:\t  2:");
}

TEST (print_line_head_colored_parts)
{
  out_setup ("x");
  LOAD ("abc\n");
  color_option = 1;
  out_file = 1;
  out_line = out_byte = true;
  filename = "f";
  out_capture ("o");
  CHECK (print_line_head (bufbeg, 3, buflim, ':'));
  CHECK_FILE ("o", SGR ("35") "f" END SGR ("36") ":" END
              SGR ("32") "1" END SGR ("36") ":" END
              SGR ("32") "0" END SGR ("36") ":" END);
}

TEST (print_line_head_encoding_error_suppresses_the_line)
{
  out_locale ("C.UTF-8");
  out_defaults ();
  out_buffers ();
  LOAD ("ok \377\n");
  out_file = 1;
  filename = "f";
  encoding_error_output = false;
  out_capture ("o");
  CHECK (!print_line_head (bufbeg, 4, buflim, ':'));
  CHECK (encoding_error_output);
  CHECK_INT (bufbeg[4], '\n');           /* the byte it borrowed is back */
  binary_files = TEXT_BINARY_FILES;
  CHECK (print_line_head (bufbeg, 4, buflim, ':'));
  CHECK_FILE ("o", "f:");
}

/* ---- print_line_middle ---- */

TEST (print_line_middle_colors_each_match)
{
  out_setup ("x");
  color_option = 1;
  out_compile (0, "ab");
  LOAD ("xabyab z\n");
  out_capture ("o");
  char *r = print_line_middle (bufbeg, buflim, "", "01;31");
  CHECK (r == bufbeg + 6);
  CHECK_FILE ("o", "x" SGR ("01;31") "ab" END "y" SGR ("01;31") "ab" END);
}

TEST (print_line_middle_line_color_before_each_match)
{
  out_setup ("x");
  color_option = 1;
  out_compile (0, "ab");
  LOAD ("xaby\n");
  out_capture ("o");
  char *r = print_line_middle (bufbeg, buflim, "1", "01;31");
  CHECK (r == bufbeg + 3);
  CHECK_FILE ("o", SGR ("1") "x" SGR ("01;31") "ab" END);
}

TEST (print_line_middle_empty_matches_make_progress)
{
  out_setup ("x");
  color_option = 1;
  out_compile (0, "b*");
  LOAD ("abbc\n");
  out_capture ("o");
  char *r = print_line_middle (bufbeg, buflim, "", "01;31");
  /* Text before the first non-empty match is written from where the empty
     matches began; the rest of the line is left to the caller.  */
  CHECK (r == bufbeg + 3);
  CHECK_FILE ("o", "a" SGR ("01;31") "bb" END);
}

TEST (print_line_middle_only_empty_matches_return_line_start)
{
  out_setup ("x");
  color_option = 1;
  out_compile (0, "q*");
  LOAD ("abc\n");
  out_capture ("o");
  CHECK (print_line_middle (bufbeg, buflim, "", "01;31") == bufbeg);
  CHECK_FILE ("o", "");
}

TEST (print_line_middle_no_match_returns_beg)
{
  out_setup ("x");
  color_option = 1;
  out_compile (0, "zz");
  LOAD ("abc\n");
  out_capture ("o");
  CHECK (print_line_middle (bufbeg, buflim, "", "01;31") == bufbeg);
  CHECK (print_line_middle (bufbeg, bufbeg, "", "01;31") == bufbeg);
  CHECK_FILE ("o", "");
}

TEST (print_line_middle_only_matching_prints_each_match_on_its_own_line)
{
  out_setup ("x");
  only_matching = true;
  out_compile (0, "a[0-9]");
  LOAD ("xa1ya2a3\n");
  out_line = true;
  out_byte = true;
  out_capture ("o");
  char *r = print_line_middle (bufbeg, buflim, "", "");
  CHECK (r == buflim);
  CHECK_FILE ("o", "1:1:a1\n1:4:a2\n1:6:a3\n");
}

TEST (print_line_middle_only_matching_inverted_uses_context_separator)
{
  out_setup ("x");
  only_matching = true;
  out_invert = true;
  out_compile (0, "b");
  LOAD ("abc\n");
  out_line = true;
  out_capture ("o");
  CHECK (print_line_middle (bufbeg, buflim, "", "") == buflim);
  CHECK_FILE ("o", "1-b\n");
}

TEST (print_line_middle_only_matching_null_data)
{
  out_setup ("x");
  eolbyte = '\0';
  only_matching = true;
  out_compile (0, "b");
  load_len ("abcb\0", 5);
  out_capture ("o");
  CHECK (print_line_middle (bufbeg, buflim, "", "") == buflim);
  CHECK_FILE ("o", "b\0b\0");
}

TEST (print_line_middle_ignores_a_match_at_the_limit)
{
  out_setup ("x");
  color_option = 1;
  out_compile (0, "$");
  LOAD ("ab\n");
  out_capture ("o");
  /* Searching an empty range at the end: the match at LIM is not used.  */
  CHECK (print_line_middle (bufbeg, buflim - 1, "", "01;31") == bufbeg);
  CHECK_FILE ("o", "");
}

/* An execute () that reports an empty match at the end of what it is
   given, as a pattern matching the empty line at the buffer end would.  */
static ptrdiff_t
empty_match_at_end (void *cp, char const *buf, idx_t size, idx_t *match_size,
                    char const *start_ptr)
{
  *match_size = 0;
  return size;
}

TEST (print_line_middle_stops_at_a_match_at_lim)
{
  out_setup ("x");
  color_option = 1;
  LOAD ("abc\n");
  execute = empty_match_at_end;
  out_capture ("o");
  CHECK (print_line_middle (bufbeg, buflim, "", "01;31") == bufbeg);
  CHECK_FILE ("o", "");
}

/* ---- print_line_tail ---- */

TEST (print_line_tail_colors_up_to_the_line_end)
{
  out_setup ("x");
  out_capture ("o");
  char a[] = "abc\n";
  CHECK (print_line_tail (a, a + 4, "1") == a + 3);
  char b[] = "ab\r\n";
  CHECK (print_line_tail (b, b + 4, "1") == b + 2);
  char c[] = "\r\n";
  CHECK (print_line_tail (c, c + 2, "1") == c);
  char d[] = "\n";
  CHECK (print_line_tail (d, d + 1, "1") == d);
  char e[] = "xy";
  CHECK (print_line_tail (e, e, "1") == e);         /* empty range */
  CHECK (print_line_tail (e, e + 2, "1") == e + 2); /* no eol at all */
  char f[] = "\r";
  /* A final CR is trimmed even without an eol byte after it.  */
  CHECK (print_line_tail (f, f + 1, "1") == f);
  CHECK_FILE ("o", SGR ("1") "abc" END SGR ("1") "ab" END SGR ("1") "xy" END);
}

TEST (print_line_tail_null_data_eol)
{
  out_setup ("x");
  eolbyte = '\0';
  out_capture ("o");
  char a[] = { 'a', 'b', 0 };
  CHECK (print_line_tail (a, a + 3, "") == a + 2);
  CHECK_FILE ("o", "ab");
}

/* ---- prline ---- */

TEST (prline_plain_line_sets_lastout)
{
  out_setup ("x");
  LOAD ("one\ntwo\n");
  out_capture ("o");
  prline (line_at (1), line_end (1), ':');
  CHECK (lastout == line_end (1));
  CHECK_FILE ("o", "two\n");
}

TEST (prline_with_head)
{
  out_setup ("x");
  LOAD ("one\ntwo\n");
  out_file = 1;
  out_line = true;
  filename = "f";
  out_capture ("o");
  prline (line_at (0), line_end (0), '-');
  prline (line_at (1), line_end (1), ':');
  CHECK_FILE ("o", "f-1-one\nf:2:two\n");
}

TEST (prline_colored_match_and_rest)
{
  out_setup ("x");
  color_option = 1;
  out_compile (0, "w");
  LOAD ("two\n");
  out_capture ("o");
  prline (bufbeg, buflim, ':');
  CHECK_FILE ("o", "t" SGR ("01;31") "w" END "o\n");
}

TEST (prline_context_line_uses_context_match_color)
{
  out_setup ("x");
  color_option = 1;
  context_match_color = "4";
  out_compile (0, "w");
  LOAD ("two\n");
  out_capture ("o");
  /* A context line under -v is a matching line.  */
  out_invert = true;
  prline (bufbeg, buflim, '-');
  CHECK_FILE ("o", "t" SGR ("4") "w" END "o\n");
}

TEST (prline_selected_line_color_with_tail)
{
  out_setup ("x");
  color_option = 1;
  selected_line_color = "1";
  out_compile (0, "ab");
  LOAD ("xaby\n");
  out_capture ("o");
  prline (bufbeg, buflim, ':');
  CHECK_FILE ("o", SGR ("1") "x" SGR ("01;31") "ab" END SGR ("1") "y" END "\n");
}

TEST (prline_line_color_without_match_color)
{
  out_setup ("x");
  color_option = 1;
  selected_match_color = "";
  selected_line_color = "1";
  out_compile (0, "ab");
  LOAD ("xaby\r\n");
  out_capture ("o");
  prline (bufbeg, buflim, ':');
  CHECK_FILE ("o", SGR ("1") "xaby" END "\r\n");
}

TEST (prline_rv_swaps_line_colors_under_invert)
{
  out_setup ("x");
  color_option = -1;           /* GREP_COLORS=rv */
  out_invert = true;
  selected_line_color = "1";
  context_line_color = "2";
  out_compile (0, "q");
  LOAD ("abc\nq\n");
  out_capture ("o");
  prline (line_at (0), line_end (0), ':');  /* selected: non-matching */
  prline (line_at (1), line_end (1), '-');  /* context: matching */
  CHECK_FILE ("o", SGR ("2") "abc" END "\n"
              SGR ("1") SGR ("01;31") "q" END "\n");
}

TEST (prline_without_rv_keeps_line_colors_under_invert)
{
  out_setup ("x");
  color_option = 1;
  out_invert = true;
  selected_line_color = "1";
  context_line_color = "2";
  out_compile (0, "q");
  LOAD ("abc\n");
  out_capture ("o");
  prline (bufbeg, buflim, ':');
  CHECK_FILE ("o", SGR ("1") "abc" END "\n");
}

TEST (prline_color_with_no_capabilities_prints_plain)
{
  out_setup ("x");
  color_option = 1;
  selected_match_color = "";
  out_compile (0, "b");
  LOAD ("abc\n");
  out_capture ("o");
  prline (bufbeg, buflim, ':');
  CHECK_FILE ("o", "abc\n");
}

TEST (prline_only_matching_prints_matches_of_matching_lines_only)
{
  out_setup ("x");
  only_matching = true;
  out_compile (0, "bb*");
  LOAD ("abbcb\nxyz\n");
  out_capture ("o");
  prline (line_at (0), line_end (0), ':');
  prline (line_at (1), line_end (1), '-');   /* context, non-matching */
  CHECK (lastout == line_end (1));
  CHECK_FILE ("o", "bb\nb\n");
}

TEST (prline_only_matching_colored)
{
  out_setup ("x");
  only_matching = true;
  color_option = 1;
  out_compile (0, "b");
  LOAD ("abc\n");
  out_capture ("o");
  prline (bufbeg, buflim, ':');
  CHECK_FILE ("o", SGR ("01;31") "b" END "\n");
}

TEST (prline_encoding_error_line_is_not_printed)
{
  out_locale ("C.UTF-8");
  out_defaults ();
  out_buffers ();
  out_compile (0, "o");
  LOAD ("o\377\n");
  out_capture ("o");
  prline (bufbeg, buflim, ':');
  CHECK (lastout == NULL);
  CHECK (encoding_error_output);
  CHECK_FILE ("o", "");
}

TEST (prline_only_matching_encoding_error_match_is_dropped)
{
  out_locale ("C.UTF-8");
  out_defaults ();
  out_buffers ();
  only_matching = true;
  out_compile (0, "o\377");
  LOAD ("o\377\n");
  out_capture ("o");
  prline (bufbeg, buflim, ':');
  CHECK (lastout == NULL);
  CHECK (encoding_error_output);
  CHECK_FILE ("o", "");
}

TEST (prline_line_buffered_flushes_each_line)
{
  out_setup ("x");
  LOAD ("one\n");
  line_buffered = true;
  out_capture ("o");
  setvbuf (stdout, NULL, _IOFBF, 1 << 16);
  prline (bufbeg, buflim, ':');
  /* Read back without flushing stdout first.  */
  size_t len;
  char *d = slurp ("o", &len);
  CHECK_MEM (d, len, "one\n");
}

TEST (prline_without_line_buffering_keeps_output_buffered)
{
  out_setup ("x");
  LOAD ("one\n");
  out_capture ("o");
  setvbuf (stdout, NULL, _IOFBF, 1 << 16);
  prline (bufbeg, buflim, ':');
  size_t len;
  char *d = slurp ("o", &len);
  CHECK_INT (len, 0);
  CHECK (d);
}

TEST (prline_dies_on_a_recorded_write_error)
{
  out_setup ("x");
  LOAD ("one\n");
  out_capture ("o");
  err_capture ("e");
  stdout_errno = ENOSPC;
  CHECK_EXITS (EXIT_TROUBLE, prline (bufbeg, buflim, ':'));
  CHECK_FILE ("e", "grep: write error: No space left on device\n");
}

TEST (prline_line_buffered_to_dev_full_dies)
{
  out_setup ("x");
  LOAD ("one\n");
  line_buffered = true;
  err_capture ("e");
  stdout_to_dev_full (false);
  CHECK_EXITS (EXIT_TROUBLE, prline (bufbeg, buflim, ':'));
  CHECK_FILE ("e", "grep: write error: No space left on device\n");
}

/* ---- prpending ---- */

TEST (prpending_prints_trailing_context_up_to_lim)
{
  out_setup ("x");
  LOAD ("m\nc1\nc2\nc3\n");
  out_line = true;
  out_capture ("o");
  lastout = line_end (0);
  pending = 2;
  prpending (buflim);
  CHECK_INT (pending, 0);
  CHECK (lastout == line_end (2));
  CHECK_FILE ("o", "2-c1\n3-c2\n");
}

TEST (prpending_stops_at_lim_and_keeps_the_rest_pending)
{
  out_setup ("x");
  LOAD ("m\nc1\nc2\nc3\n");
  out_capture ("o");
  lastout = line_end (0);
  pending = 5;
  prpending (line_end (1));
  CHECK_INT (pending, 4);
  prpending (line_end (1));      /* nothing left before lim */
  CHECK_INT (pending, 4);
  CHECK_FILE ("o", "c1\n");
}

TEST (prpending_starts_at_bufbeg_without_previous_output)
{
  out_setup ("x");
  LOAD ("c1\nc2\n");
  out_capture ("o");
  lastout = NULL;
  pending = 1;
  prpending (buflim);
  CHECK_INT (pending, 0);
  CHECK_FILE ("o", "c1\n");
}

TEST (prpending_with_nothing_pending)
{
  out_setup ("x");
  LOAD ("c1\n");
  out_capture ("o");
  pending = 0;
  prpending (buflim);
  CHECK (lastout == bufbeg);
  CHECK_FILE ("o", "");
}

/* ---- prtext ---- */

TEST (prtext_single_selected_line)
{
  out_setup ("x");
  LOAD ("a\nb\nc\n");
  out_capture ("o");
  prtext (line_at (1), line_end (1));
  CHECK_INT (outleft, INTMAX_MAX - 1);
  CHECK_INT (pending, 0);
  CHECK_INT (after_last_match, 4);
  CHECK (lastout == line_end (1));
  CHECK_FILE ("o", "b\n");
}

TEST (prtext_before_context_and_separator)
{
  out_setup ("x");
  LOAD ("l1\nl2\nl3\nl4\nl5\nl6\nl7\n");
  out_before = 1;
  out_line = true;
  out_capture ("o");
  prtext (line_at (1), line_end (1));   /* l1 is context */
  prtext (line_at (2), line_end (2));   /* adjacent: no separator */
  prtext (line_at (5), line_end (5));   /* gap: separator, l5 context */
  CHECK_FILE ("o", "1-l1\n2:l2\n3:l3\n--\n5-l5\n6:l6\n");
}

TEST (prtext_before_context_is_limited_by_buffer_start)
{
  out_setup ("x");
  LOAD ("l1\nl2\nl3\n");
  out_before = 10;
  out_capture ("o");
  prtext (line_at (2), line_end (2));
  CHECK_FILE ("o", "l1\nl2\nl3\n");
}

TEST (prtext_after_context_sets_pending)
{
  out_setup ("x");
  LOAD ("m\na1\na2\na3\nm\n");
  out_after = 2;
  out_capture ("o");
  prtext (line_at (0), line_end (0));
  CHECK_INT (pending, 2);
  prtext (line_at (4), line_end (4));   /* prints pending a1 a2 first */
  CHECK_INT (pending, 2);
  CHECK_FILE ("o", "m\na1\na2\n--\nm\n");
}

TEST (prtext_custom_and_no_group_separator)
{
  out_setup ("x");
  LOAD ("m\nx\nm\nx\nm\n");
  out_after = 0;
  group_separator = "::sep::";
  out_capture ("o");
  prtext (line_at (0), line_end (0));
  prtext (line_at (2), line_end (2));
  group_separator = NULL;
  prtext (line_at (4), line_end (4));
  CHECK_FILE ("o", "m\n::sep::\nm\nm\n");
}

TEST (prtext_no_separator_without_context)
{
  out_setup ("x");
  LOAD ("m\nx\nm\n");
  out_capture ("o");
  prtext (line_at (0), line_end (0));
  prtext (line_at (2), line_end (2));
  CHECK_FILE ("o", "m\nm\n");
}

TEST (prtext_colored_separator)
{
  out_setup ("x");
  color_option = 1;
  LOAD ("m\nx\nm\n");
  out_before = 0;
  out_compile (0, "m");
  out_capture ("o");
  prtext (line_at (0), line_end (0));
  prtext (line_at (2), line_end (2));
  CHECK_FILE ("o", SGR ("01;31") "m" END "\n" SGR ("36") "--" END "\n"
              SGR ("01;31") "m" END "\n");
}

TEST (prtext_invert_prints_a_run_up_to_outleft)
{
  out_setup ("x");
  LOAD ("a\nb\nc\nd\n");
  out_invert = true;
  outleft = 2;
  out_capture ("o");
  prtext (line_at (0), buflim);
  CHECK_INT (outleft, 0);
  CHECK_INT (after_last_match, 4);
  CHECK_FILE ("o", "a\nb\n");
}

TEST (prtext_invert_whole_run)
{
  out_setup ("x");
  LOAD ("a\nb\nc\n");
  out_invert = true;
  out_line = true;
  out_capture ("o");
  prtext (line_at (0), line_end (1));
  CHECK_INT (outleft, INTMAX_MAX - 2);
  CHECK_FILE ("o", "1:a\n2:b\n");
}

TEST (prtext_quiet_counts_without_output)
{
  out_setup ("x");
  LOAD ("a\nb\nc\n");
  out_quiet = true;
  out_before = out_after = 3;
  pending = 7;
  out_capture ("o");
  prtext (line_at (1), line_end (1));
  CHECK_INT (pending, 0);
  CHECK_INT (outleft, INTMAX_MAX - 1);
  out_invert = true;
  prtext (line_at (0), buflim);
  CHECK_INT (outleft, INTMAX_MAX - 4);
  CHECK_FILE ("o", "");
}

TEST (prtext_after_last_match_accounts_for_unread_buffer)
{
  out_setup ("x");
  LOAD ("a\nb\nc\n");
  bufoffset = 1000;      /* the buffer ends at file offset 1000 */
  out_capture ("o");
  prtext (line_at (1), line_end (1));
  CHECK_INT (after_last_match, 1000 - 2);
}

/* ---- added by the independent review of this area ---- */

/* Line numbers and byte offsets have separate colours (GREP_COLORS ln=
   and bn=); with distinct values neither may borrow the other's.  */
TEST (print_line_head_line_and_byte_colors_are_distinct)
{
  out_setup ("x");
  LOAD ("abc\n");
  color_option = 1;
  line_num_color = "1";
  byte_num_color = "2";
  sep_color = "";
  out_line = out_byte = true;
  out_capture ("o");
  CHECK (print_line_head (bufbeg, 3, buflim, ':'));
  CHECK_FILE ("o", SGR ("1") "1" END ":" SGR ("2") "0" END ":");
}

/* prline () hands print_line_head () the line's length without its eol
   byte, so -T puts no tab after the prefix of an empty line (GNU: "2:\n"
   for grep -T -n '^$' on "a\n\nb\n").  */
TEST (prline_initial_tab_is_omitted_for_an_empty_line)
{
  out_setup ("x");
  LOAD ("a\n\nb\n");
  align_tabs = true;
  out_line = true;
  offset_width = 0;
  totalnl = 1;
  lastnl = line_at (1);
  out_capture ("o");
  prline (line_at (1), line_end (1), ':');
  prline (line_at (2), line_end (2), ':');
  CHECK_FILE ("o", "2:\n3:\tb\n");
}

/* The group separator is closed with sep_color's end, which is printed
   only when sep_color is nonempty (here filename_color is empty).  */
TEST (prtext_separator_color_end_follows_sep_color)
{
  out_setup ("x");
  LOAD ("a\nb\nc\n");
  color_option = 1;
  filename_color = "";
  selected_match_color = context_match_color = "";
  out_before = 0;
  out_capture ("o");
  prtext (line_at (0), line_end (0));
  prtext (line_at (2), line_end (2));
  CHECK_FILE ("o", "a\n" SGR ("36") "--" END "\nc\n");
}
