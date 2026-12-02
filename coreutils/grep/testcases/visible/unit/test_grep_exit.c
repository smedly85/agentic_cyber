/* grep's exit status and early exits, through grep_main: 0 when a line is
   selected, 1 when none is, 2 after any error (even with matches), -q's
   immediate success, -s, -m 0, -l/-L/-c precedence, output to /dev/null,
   input==output, write errors, stdin left positioned after -m, and the
   file-name prefix rules (-H/-h/-r, --label, -Z).  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_output_util.h"

SIGNATURE (grep_main, int, int, char **);
SIGNATURE (grepdesc, bool, int, bool);
SIGNATURE (grep_command_line_arg, bool, const char *);

static void
files (void)
{
  write_file ("f", "x\ny\nx2\n", 0644);
  write_file ("g", "y\n", 0644);
}

/* ---- 0 / 1 / 2 ---- */

TEST (exit_zero_when_a_line_is_selected)
{
  files ();
  CHECK_INT (RUN ("x", "f"), 0);
  CHECK_FILE ("o", "x\nx2\n");
  CHECK_FILE ("e", "");
}

TEST (exit_one_when_nothing_is_selected)
{
  files ();
  CHECK_INT (RUN ("zzz", "f", "g"), 1);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "");
}

TEST (exit_zero_if_any_file_matches)
{
  files ();
  CHECK_INT (RUN ("x", "g", "f"), 0);
  CHECK_FILE ("o", "f:x\nf:x2\n");
}

TEST (exit_two_on_error_even_with_a_match)
{
  files ();
  CHECK_INT (RUN ("x", "f", "missing"), 2);
  CHECK_FILE ("o", "f:x\nf:x2\n");
  CHECK_FILE ("e", "grep: missing: No such file or directory\n");
}

TEST (exit_two_on_error_with_s_but_silent)
{
  files ();
  CHECK_INT (RUN ("-s", "x", "missing", "f"), 2);
  CHECK_FILE ("o", "f:x\nf:x2\n");
  CHECK_FILE ("e", "");
}

TEST (exit_q_succeeds_at_the_first_match_despite_earlier_errors)
{
  files ();
  CHECK_INT (RUN ("-q", "x", "missing", "f", "missing2"), 0);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "grep: missing: No such file or directory\n");
}

TEST (exit_q_without_match_reports_errors_with_two)
{
  files ();
  CHECK_INT (RUN ("-q", "zzz", "f", "missing"), 2);
  CHECK_INT (RUN ("-q", "zzz", "f"), 1);
}

TEST (exit_m0_fails_without_reading)
{
  CHECK_INT (RUN ("-m", "0", "x", "missing"), 1);
  CHECK_FILE ("e", "");
}

TEST (exit_m0_with_L_still_lists)
{
  files ();
  CHECK_INT (RUN ("-L", "-m", "0", "x", "f"), 1);
  CHECK_FILE ("o", "f\n");
}

TEST (exit_empty_pattern_file_matches_nothing)
{
  files ();
  write_file ("empty", "", 0644);
  CHECK_INT (RUN ("-f", "empty", "f"), 1);
  CHECK_FILE ("o", "");
  CHECK_INT (RUN ("-v", "-f", "empty", "g"), 0);
  CHECK_FILE ("o", "y\n");
}

/* ---- -c, -l, -L ---- */

TEST (count_prints_per_file)
{
  files ();
  CHECK_INT (RUN ("-c", "x", "f", "g"), 0);
  CHECK_FILE ("o", "f:2\ng:0\n");
  CHECK_INT (RUN ("-c", "zzz", "f"), 1);
  CHECK_FILE ("o", "0\n");
}

TEST (count_with_max_count)
{
  files ();
  CHECK_INT (RUN ("-c", "-m", "1", "x", "f"), 0);
  CHECK_FILE ("o", "1\n");
}

TEST (files_with_matches_overrides_count)
{
  files ();
  CHECK_INT (RUN ("-c", "-l", "x", "f", "g"), 0);
  CHECK_FILE ("o", "f\n");
}

TEST (files_without_match_status)
{
  files ();
  CHECK_INT (RUN ("-L", "x", "g"), 1);
  CHECK_FILE ("o", "g\n");
  CHECK_INT (RUN ("-L", "x", "f"), 0);
  CHECK_FILE ("o", "");
  CHECK_INT (RUN ("-L", "x", "f", "g"), 0);
  CHECK_FILE ("o", "g\n");
}

TEST (files_with_matches_null_terminated)
{
  files ();
  CHECK_INT (RUN ("-lZ", "x", "f", "f"), 0);
  CHECK_FILE ("o", "f\0f\0");
}

TEST (quiet_overrides_list_files)
{
  files ();
  CHECK_INT (RUN ("-q", "-l", "x", "f"), 0);
  CHECK_FILE ("o", "");
}

/* ---- file-name prefixes ---- */

TEST (prefix_rules)
{
  files ();
  CHECK_INT (RUN ("-H", "x2", "f"), 0);
  CHECK_FILE ("o", "f:x2\n");
  CHECK_INT (RUN ("-h", "x2", "f", "f"), 0);
  CHECK_FILE ("o", "x2\nx2\n");
  CHECK_INT (RUN ("-r", "x2", "f"), 0);
  CHECK_FILE ("o", "x2\n");
  CHECK_INT (RUN ("-r", "x2", "f", "f"), 0);
  CHECK_FILE ("o", "f:x2\nf:x2\n");
  CHECK_INT (RUN ("-HZn", "x2", "f"), 0);
  CHECK_FILE ("o", "f\0" "3:x2\n");
}

TEST (stdin_label_and_dash)
{
  files ();
  CHECK_INT (RUN_IN ("f", "-H", "--label=IN", "x2"), 0);
  CHECK_FILE ("o", "IN:x2\n");
  CHECK_INT (RUN_IN ("f", "x2", "-", "g"), 0);
  CHECK_FILE ("o", "(standard input):x2\n");
}

/* ---- output destinations ---- */

TEST (dev_null_output_stops_at_the_first_match)
{
  files ();
  CHECK_INT (run_main_io (ARGV ("-c", "x", "f"), NULL, "/dev/null"), 0);
  CHECK_INT (run_main_io (ARGV ("-L", "x", "g"), NULL, "/dev/null"), 1);
  CHECK_INT (run_main_io (ARGV ("x", "g"), NULL, "/dev/null"), 1);
  CHECK_FILE ("e", "");
}

TEST (dev_null_output_drains_a_pipe_on_stdin)
{
  /* The writer must be able to finish: grep stops at the first match but
     still drains its input (by splice) before exiting.  */
  int p[2];
  CHECK (pipe (p) == 0);
  fflush (NULL);
  pid_t w = fork ();
  if (w == 0)
    {
      close (p[0]);
      FILE *f = fdopen (p[1], "w");
      fputs ("x\n", f);
      for (int i = 0; i < 100000; i++)
        fputs ("filler line\n", f);
      _exit (fclose (f) == 0 ? 0 : 1);
    }
  close (p[1]);
  int saved = dup (STDIN_FILENO);
  dup2 (p[0], STDIN_FILENO);
  close (p[0]);
  int rc = run_main_io (ARGV ("x"), NULL, "/dev/null");
  dup2 (saved, STDIN_FILENO);
  int ws;
  waitpid (w, &ws, 0);
  CHECK_INT (rc, 0);
  CHECK (WIFEXITED (ws) && WEXITSTATUS (ws) == 0);
}

TEST (input_is_also_the_output)
{
  files ();
  CHECK_INT (run_main_io (ARGV ("x", "f"), NULL, "f"), 2);
  CHECK_FILE ("e", "grep: f: input file is also the output\n");
  CHECK_FILE ("f", "x\ny\nx2\n");
  CHECK_INT (run_main_io (ARGV ("-s", "x", "g", "f"), NULL, "g"), 2);
  CHECK_FILE ("e", "");
  /* -q, -l, -m1 cannot loop: allowed.  */
  CHECK_INT (run_main_io (ARGV ("-m1", "x", "f"), NULL, "f"), 0);
  CHECK_FILE ("f", "x\ny\nx2\nx\n");
}

TEST (write_error_is_reported_with_status_two)
{
  files ();
  if (access ("/dev/full", W_OK) != 0)
    SKIP ("no /dev/full");
  CHECK_INT (run_main_io (ARGV ("x", "f"), NULL, "/dev/full"), 2);
  CHECK_FILE ("e", "grep: write error: No space left on device\n");
}

TEST (write_error_with_line_buffering_stops_at_once)
{
  files ();
  if (access ("/dev/full", W_OK) != 0)
    SKIP ("no /dev/full");
  CHECK_INT (run_main_io (ARGV ("--line-buffered", "x", "f", "missing"),
                          NULL, "/dev/full"), 2);
  /* It dies on the first line: the missing file is never reached.  */
  CHECK_FILE ("e", "grep: write error: No space left on device\n");
}

TEST (write_error_on_closed_stdout)
{
  files ();
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      capture (stderr, "e");
      close (STDOUT_FILENO);
      setenv ("LC_ALL", "C", 1);
      exit (grep_main (3, ARGV ("x", "f")));
    }
  int w;
  waitpid (p, &w, 0);
  CHECK (WIFEXITED (w));
  CHECK_INT (WEXITSTATUS (w), 2);
  CHECK_FILE ("e", "grep: write error: Bad file descriptor\n");
}

/* ---- stdin positioning (the "(grep -m1 x; cat) < file" idiom) ---- */

TEST (stdin_after_max_count_is_left_after_the_last_selected_line)
{
  write_file ("in", "a\nx1\nb\nx2\nc\n", 0644);
  int fd = open ("in", O_RDONLY);
  int saved = dup (STDIN_FILENO);
  dup2 (fd, STDIN_FILENO);
  int rc = run_main_io (ARGV ("-m1", "x"), NULL, NULL);
  off_t off = lseek (STDIN_FILENO, 0, SEEK_CUR);
  dup2 (saved, STDIN_FILENO);
  CHECK_INT (rc, 0);
  CHECK_INT (off, 5);
  CHECK_FILE ("o", "x1\n");
}

TEST (stdin_after_full_read_is_at_eof)
{
  write_file ("in", "a\nx1\nb\n", 0644);
  int fd = open ("in", O_RDONLY);
  int saved = dup (STDIN_FILENO);
  dup2 (fd, STDIN_FILENO);
  int rc = run_main_io (ARGV ("x"), NULL, NULL);
  off_t off = lseek (STDIN_FILENO, 0, SEEK_CUR);
  dup2 (saved, STDIN_FILENO);
  CHECK_INT (rc, 0);
  CHECK_INT (off, 7);
}

/* ---- binary files ---- */

TEST (binary_file_status_and_message)
{
  write_data ("b", "x\0y\n", 4, 0644);
  CHECK_INT (RUN ("x", "b"), 0);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "grep: b: binary file matches\n");
  CHECK_INT (RUN ("-I", "x", "b"), 1);
  CHECK_FILE ("e", "");
  CHECK_INT (RUN ("--binary-files=without-match", "x", "b"), 1);
  CHECK_INT (RUN ("-a", "x", "b"), 0);
  CHECK_FILE ("o", "x\0y\n");
  CHECK_INT (RUN ("-c", "x", "b"), 0);
  CHECK_FILE ("o", "1\n");
  CHECK_FILE ("e", "");
}

TEST (encoding_errors_in_utf8_through_main)
{
  run_locale = "C.UTF-8";
  write_file ("u", "ok\n\377ok\n", 0644);
  CHECK_INT (RUN ("ok", "u"), 0);
  CHECK_FILE ("o", "ok\n");
  CHECK_FILE ("e", "grep: u: binary file matches\n");
  run_locale = "C";
  CHECK_INT (RUN ("ok", "u"), 0);
  CHECK_FILE ("o", "ok\n\377ok\n");
  CHECK_FILE ("e", "");
}

/* ---- context through main ---- */

TEST (context_options_through_main)
{
  write_file ("c", "1\n2\nm\n3\n4\n5\n6\nm\n7\n", 0644);
  CHECK_INT (RUN ("-n", "-C1", "m", "c"), 0);
  CHECK_FILE ("o", "2-2\n3:m\n4-3\n--\n7-6\n8:m\n9-7\n");
  CHECK_INT (RUN ("-A1", "--group-separator=##", "m", "c"), 0);
  CHECK_FILE ("o", "m\n3\n##\nm\n7\n");
  CHECK_INT (RUN ("-B1", "--no-group-separator", "m", "c"), 0);
  CHECK_FILE ("o", "2\nm\n6\nm\n");
  CHECK_INT (RUN ("-c", "-C5", "m", "c"), 0);
  CHECK_FILE ("o", "2\n");
  CHECK_INT (RUN ("-o", "-b", "-T", "m", "c"), 0);
  CHECK_FILE ("o", " 4:\tm\n14:\tm\n");
}

TEST (null_data_through_main)
{
  write_data ("z", "a\0m1\0b\0m2", 10, 0644);
  CHECK_INT (RUN ("-z", "m", "z"), 0);
  CHECK_FILE ("o", "m1\0m2\0");
  CHECK_INT (RUN ("-z", "-c", "m", "z"), 0);
  CHECK_FILE ("o", "2\n");
}
