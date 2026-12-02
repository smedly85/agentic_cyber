/* lib/colorize.c (which #includes lib/colorize-posix.c): grep's terminal colouring
   helpers.  should_colorize decides --color=auto from TERM (main only asks it after
   possibly_tty), init_colorize is empty on POSIX, and print_start_colorize /
   print_end_colorize write the SGR sequences through stdio's stdout, so their bytes
   are ordered with grep's other output and their write errors reach
   clean_up_stdout.  */
#include "colorize.c"
#include "unit.h"

SIGNATURE (should_colorize, int, void);
SIGNATURE (init_colorize, void, void);
SIGNATURE (print_start_colorize, void, const char *, const char *);
SIGNATURE (print_end_colorize, void, const char *);

/* grep's own sgr_start and sgr_end (src/grep.c).  */
static char const grep_sgr_start[] = "\33[%sm\33[K";
static char const grep_sgr_end[] = "\33[m\33[K";

/* ---- should_colorize ---- */

TEST (should_colorize_returns_exactly_one_or_zero)
{
  setenv ("TERM", "xterm-256color", 1);
  CHECK_INT (should_colorize (), 1);
  setenv ("TERM", "dumb", 1);
  CHECK_INT (should_colorize (), 0);
}

TEST (should_colorize_unset_term_is_false)
{
  unsetenv ("TERM");
  CHECK_INT (should_colorize (), 0);
}

TEST (should_colorize_empty_term_is_true)
{
  /* Only a missing TERM or exactly "dumb" disables colour; an empty TERM does not.  */
  setenv ("TERM", "", 1);
  CHECK_INT (should_colorize (), 1);
}

TEST (should_colorize_dumb_is_exact_and_case_sensitive)
{
  static char const *const yes[] = { "DUMB", "Dumb", "dumb2", "dum", "dumb ", " dumb",
                                     "xdumb", "vt100", "linux" };
  for (size_t i = 0; i < sizeof yes / sizeof *yes; i++)
    {
      setenv ("TERM", yes[i], 1);
      if (should_colorize () != 1)
        UNIT_FAIL ("TERM='%s' should colourise", yes[i]);
    }
}

TEST (should_colorize_reads_term_on_every_call)
{
  setenv ("TERM", "dumb", 1);
  CHECK_INT (should_colorize (), 0);
  setenv ("TERM", "screen", 1);
  CHECK_INT (should_colorize (), 1);
  unsetenv ("TERM");
  CHECK_INT (should_colorize (), 0);
  setenv ("TERM", "dumb", 1);
  CHECK_INT (should_colorize (), 0);
}

TEST (should_colorize_leaves_environment_and_output_alone)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  capture (stderr, "err");
  CHECK_INT (should_colorize (), 1);
  fflush (stdout);
  fflush (stderr);
  CHECK_STR (getenv ("TERM"), "xterm");
  CHECK_STR (read_file ("out"), "");
  CHECK_STR (read_file ("err"), "");
}

/* ---- init_colorize ---- */

TEST (init_colorize_has_no_observable_effect)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  capture (stderr, "err");
  errno = 12345;
  init_colorize ();
  init_colorize ();
  CHECK_INT (errno, 12345);
  CHECK_STR (getenv ("TERM"), "xterm");
  CHECK_INT (should_colorize (), 1);
  setenv ("TERM", "dumb", 1);
  init_colorize ();
  CHECK_STR (getenv ("TERM"), "dumb");
  CHECK_INT (should_colorize (), 0);
  fflush (stdout);
  fflush (stderr);
  CHECK_STR (read_file ("out"), "");
  CHECK_STR (read_file ("err"), "");
}

/* ---- print_start_colorize / print_end_colorize ---- */

TEST (print_start_colorize_substitutes_sequence_into_format)
{
  capture (stdout, "out");
  print_start_colorize (grep_sgr_start, "01;31");
  print_start_colorize (grep_sgr_start, "");
  print_start_colorize ("<%s>", "35");
  fflush (stdout);
  CHECK_STR (read_file ("out"), "\33[01;31m\33[K\33[m\33[K<35>");
}

TEST (print_start_colorize_sequence_is_data_not_format)
{
  /* The SGR sequence is printf's argument, so a '%' in it is printed as is.  */
  capture (stdout, "out");
  print_start_colorize (grep_sgr_start, "%d%s%%");
  fflush (stdout);
  CHECK_STR (read_file ("out"), "\33[%d%s%%m\33[K");
}

TEST (print_end_colorize_writes_string_verbatim)
{
  capture (stdout, "out");
  print_end_colorize (grep_sgr_end);
  print_end_colorize ("");
  print_end_colorize ("%s%d");   /* fputs, not printf: no format processing */
  fflush (stdout);
  CHECK_STR (read_file ("out"), "\33[m\33[K%s%d");
}

TEST (print_colorize_uses_stdio_stdout_in_order_and_not_stderr)
{
  capture (stdout, "out");
  capture (stderr, "err");
  fputs ("a", stdout);
  print_start_colorize (grep_sgr_start, "32");
  fputs ("match", stdout);
  print_end_colorize (grep_sgr_end);
  fputs ("z\n", stdout);
  fflush (stdout);
  fflush (stderr);
  CHECK_STR (read_file ("out"), "a\33[32m\33[Kmatch\33[m\33[Kz\n");
  CHECK_STR (read_file ("err"), "");
}

TEST (print_colorize_write_error_reaches_stdout_error_flag)
{
  /* grep's clean_up_stdout reports write errors from stdout's error indicator.  */
  if (access ("/dev/full", W_OK) != 0)
    SKIP ("no writable /dev/full");
  if (!freopen ("/dev/full", "w", stdout))
    SKIP ("cannot reopen stdout on /dev/full");
  setvbuf (stdout, NULL, _IONBF, 0);
  clearerr (stdout);
  print_start_colorize (grep_sgr_start, "01;31");
  CHECK (ferror (stdout));
  clearerr (stdout);
  print_end_colorize (grep_sgr_end);
  CHECK (ferror (stdout));
}
