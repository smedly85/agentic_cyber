/* grep.c usage () and the parts of main () that end in it: --help, -V and
   every kind of invalid command line (unknown, ambiguous and malformed
   options, missing arguments, no pattern).  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_options_util.h"

SIGNATURE (usage, void, int);
SIGNATURE (grep_main, int, int, char **);

/* GNU grep 3.12's --help text (identical to /opt/gnu/bin/grep --help in the
   oracle image).  */
static char const help_text[] =
  "Usage: grep [OPTION]... PATTERNS [FILE]...\n"
  "Search for PATTERNS in each FILE.\n"
  "Example: grep -i 'hello world' menu.h main.c\n"
  "PATTERNS can contain multiple patterns separated by newlines.\n"
  "\n"
  "Pattern selection and interpretation:\n"
  "  -E, --extended-regexp     PATTERNS are extended regular expressions\n"
  "  -F, --fixed-strings       PATTERNS are strings\n"
  "  -G, --basic-regexp        PATTERNS are basic regular expressions\n"
  "  -P, --perl-regexp         PATTERNS are Perl regular expressions\n"
  "  -e, --regexp=PATTERNS     use PATTERNS for matching\n"
  "  -f, --file=FILE           take PATTERNS from FILE\n"
  "  -i, --ignore-case         ignore case distinctions in patterns and data\n"
  "      --no-ignore-case      do not ignore case distinctions (default)\n"
  "  -w, --word-regexp         match only whole words\n"
  "  -x, --line-regexp         match only whole lines\n"
  "  -z, --null-data           a data line ends in 0 byte, not newline\n"
  "\n"
  "Miscellaneous:\n"
  "  -s, --no-messages         suppress error messages\n"
  "  -v, --invert-match        select non-matching lines\n"
  "  -V, --version             display version information and exit\n"
  "      --help                display this help text and exit\n"
  "\n"
  "Output control:\n"
  "  -m, --max-count=NUM       stop after NUM selected lines\n"
  "  -b, --byte-offset         print the byte offset with output lines\n"
  "  -n, --line-number         print line number with output lines\n"
  "      --line-buffered       flush output on every line\n"
  "  -H, --with-filename       print file name with output lines\n"
  "  -h, --no-filename         suppress the file name prefix on output\n"
  "      --label=LABEL         use LABEL as the standard input file name prefix\n"
  "  -o, --only-matching       show only nonempty parts of lines that match\n"
  "  -q, --quiet, --silent     suppress all normal output\n"
  "      --binary-files=TYPE   assume that binary files are TYPE;\n"
  "                            TYPE is 'binary', 'text', or 'without-match'\n"
  "  -a, --text                equivalent to --binary-files=text\n"
  "  -I                        equivalent to --binary-files=without-match\n"
  "  -d, --directories=ACTION  how to handle directories;\n"
  "                            ACTION is 'read', 'recurse', or 'skip'\n"
  "  -D, --devices=ACTION      how to handle devices, FIFOs and sockets;\n"
  "                            ACTION is 'read' or 'skip'\n"
  "  -r, --recursive           like --directories=recurse\n"
  "  -R, --dereference-recursive  likewise, but follow all symlinks\n"
  "      --include=GLOB        search only files that match GLOB (a file pattern)\n"
  "      --exclude=GLOB        skip files that match GLOB\n"
  "      --exclude-from=FILE   skip files that match any file pattern from FILE\n"
  "      --exclude-dir=GLOB    skip directories that match GLOB\n"
  "  -L, --files-without-match  print only names of FILEs with no selected lines\n"
  "  -l, --files-with-matches  print only names of FILEs with selected lines\n"
  "  -c, --count               print only a count of selected lines per FILE\n"
  "  -T, --initial-tab         make tabs line up (if needed)\n"
  "  -Z, --null                print 0 byte after FILE name\n"
  "\n"
  "Context control:\n"
  "  -B, --before-context=NUM  print NUM lines of leading context\n"
  "  -A, --after-context=NUM   print NUM lines of trailing context\n"
  "  -C, --context=NUM         print NUM lines of output context\n"
  "  -NUM                      same as --context=NUM\n"
  "      --group-separator=SEP  print SEP on line between matches with context\n"
  "      --no-group-separator  do not print separator for matches with context\n"
  "      --color[=WHEN],\n"
  "      --colour[=WHEN]       use markers to highlight the matching strings;\n"
  "                            WHEN is 'always', 'never', or 'auto'\n"
  "  -U, --binary              do not strip CR characters at EOL (MSDOS/Windows)\n"
  "\n"
  "When FILE is '-', read standard input.  If no FILE is given, read standard\n"
  "input, but with -r, recursively search the working directory instead.  With\n"
  "fewer than two FILEs, assume -h.  Exit status is 0 if any line is selected,\n"
  "1 otherwise; if any error occurs and -q is not given, the exit status is 2.\n"
  "\n"
  "Report bugs to: bug-grep@gnu.org\n"
  "GNU grep home page: <https://www.gnu.org/software/grep/>\n"
  "General help using GNU software: <https://www.gnu.org/gethelp/>\n";

static char const version_text[] =
  "grep (GNU grep) 3.12\n"
  "Copyright (C) 2025 Free Software Foundation, Inc.\n"
  "License GPLv3+: GNU GPL version 3 or later <https://gnu.org/licenses/gpl.html>.\n"
  "This is free software: you are free to change and redistribute it.\n"
  "There is NO WARRANTY, to the extent permitted by law.\n"
  "\n"
  "Written by Mike Haertel and others; see\n"
  "<https://git.savannah.gnu.org/cgit/grep.git/tree/AUTHORS>.\n"
  "\n"
  "grep -P uses PCRE2 10.42 2022-12-11\n";

/* ---- usage () called directly ---- */

TEST (usage_success_prints_full_help_to_stdout)
{
  capture (stdout, "out");
  capture (stderr, "err");
  CHECK_EXITS (0, usage (EXIT_SUCCESS));
  CHECK_STR (read_file ("out"), help_text);
  CHECK_STR (read_file ("err"), "");
}

TEST (usage_failure_prints_two_lines_to_stderr)
{
  capture (stdout, "out");
  capture (stderr, "err");
  CHECK_EXITS (2, usage (EXIT_TROUBLE));
  CHECK_STR (read_file ("out"), "");
  CHECK_STR (read_file ("err"), USAGE_TAIL);
}

TEST (usage_exits_with_any_nonzero_status)
{
  capture (stdout, "out");
  capture (stderr, "err");
  CHECK_EXITS (1, usage (1));
  CHECK_EXITS (77, usage (77));
  CHECK_STR (read_file ("out"), "");
  CHECK_STR (read_file ("err"), USAGE_TAIL USAGE_TAIL);
}

TEST (usage_uses_program_name)
{
  program_invocation_short_name = (char *) "zgrep";
  capture (stdout, "out");
  capture (stderr, "err");
  CHECK_EXITS (2, usage (2));
  CHECK_STR (read_file ("err"),
             "Usage: zgrep [OPTION]... PATTERNS [FILE]...\n"
             "Try 'zgrep --help' for more information.\n");
  CHECK_EXITS (0, usage (0));
  char *out = read_file ("out");
  CHECK (strncmp (out, "Usage: zgrep [OPTION]... PATTERNS [FILE]...\n"
                  "Search for PATTERNS in each FILE.\n"
                  "Example: zgrep -i 'hello world' menu.h main.c\n", 120) == 0);
}

/* A write error on the help text is reported by the atexit handler and
   turns the exit status into 2.  */
TEST (usage_help_write_error)
{
  if (access ("/dev/full", W_OK) != 0)
    SKIP ("no /dev/full");
  int fd = open ("/dev/full", O_WRONLY);
  dup2 (fd, STDOUT_FILENO);
  close (fd);
  capture (stderr, "err");
  exit_failure = EXIT_TROUBLE;   /* as main sets it */
  CHECK_EXITS (2, atexit (clean_up_stdout); usage (EXIT_SUCCESS));
  CHECK_STR (read_file ("err"), "grep: write error: No space left on device\n");
}

/* ---- --help / --version through main ---- */

TEST (main_help)
{
  CHECK_RUN (RUN ("--help"), 0, help_text, "");
  CHECK_RUN (RUN ("--he"), 0, help_text, "");
  /* Other options and operands do not matter.  */
  CHECK_RUN (RUN ("-c", "--help", "x", "missing"), 0, help_text, "");
  CHECK_RUN (RUN ("--help", "-E", "-F"), 2, "", "grep: conflicting matchers specified\n");
}

TEST (main_version)
{
  CHECK_RUN (RUN ("-V"), 0, version_text, "");
  CHECK_RUN (RUN ("--version"), 0, version_text, "");
  CHECK_RUN (RUN ("--vers"), 0, version_text, "");
  /* -V wins over --help, in either order, and needs no pattern.  */
  CHECK_RUN (RUN ("-V", "--help"), 0, version_text, "");
  CHECK_RUN (RUN ("--help", "-V", "x", "missing"), 0, version_text, "");
  /* Option errors are reported first.  */
  CHECK_RUN (RUN ("-V", "-Y"), 2, "", "grep: invalid option -- 'Y'\n" USAGE_TAIL);
}

TEST (main_version_write_error)
{
  if (access ("/dev/full", W_OK) != 0)
    SKIP ("no /dev/full");
  struct run r = run_grep_opts (&(struct run_opts) { .before = stdout_to_dev_full },
                                OPT_ARGS ("-V"));
  CHECK_INT (r.status, 2);
  CHECK_STR (r.err, "grep: write error: No space left on device\n");
}

/* ---- invalid command lines ---- */

TEST (main_invalid_short_option)
{
  CHECK_RUN (RUN ("-Y", "x"), 2, "", "grep: invalid option -- 'Y'\n" USAGE_TAIL);
  CHECK_RUN (RUN ("-cY", "x"), 2, "", "grep: invalid option -- 'Y'\n" USAGE_TAIL);
  CHECK_RUN (RUN ("-:", "x"), 2, "", "grep: invalid option -- ':'\n" USAGE_TAIL);
  CHECK_RUN (RUN ("-W", "x"), 2, "", "grep: invalid option -- 'W'\n" USAGE_TAIL);
}

TEST (main_unknown_long_option)
{
  CHECK_RUN (RUN ("--foo", "x"), 2, "", "grep: unrecognized option '--foo'\n" USAGE_TAIL);
  CHECK_RUN (RUN ("--foo=bar", "x"), 2, "",
             "grep: unrecognized option '--foo=bar'\n" USAGE_TAIL);
  /* GREP_OPTIONS is gone; no long option starts with "--Context".  */
  CHECK_RUN (RUN ("--Context=1", "x"), 2, "",
             "grep: unrecognized option '--Context=1'\n" USAGE_TAIL);
}

TEST (main_ambiguous_long_option)
{
  CHECK_RUN (RUN ("--co", "x"), 2, "",
             "grep: option '--co' is ambiguous; possibilities: '--context' '--color' "
             "'--colour' '--count'\n" USAGE_TAIL);
  CHECK_RUN (RUN ("--ex", "x"), 2, "",
             "grep: option '--ex' is ambiguous; possibilities: '--extended-regexp' "
             "'--exclude' '--exclude-from' '--exclude-dir'\n" USAGE_TAIL);
  /* A prefix that names one option is fine.  */
  CHECK_RUN (RUN ("--exclude-d=x", "x"), 1, "", "");
}

TEST (main_unambiguous_abbreviations)
{
  write_file ("f", "ab\nAB\n", 0644);
  /* --fixed-regexp and --fixed-strings are the same option.  */
  CHECK_RUN (RUN ("--fixed", "a.", "f"), 1, "", "");
  CHECK_RUN (RUN ("--ign", "ab", "f"), 0, "ab\nAB\n", "");
  CHECK_RUN (RUN ("--inv", "a", "f"), 0, "AB\n", "");
  CHECK_RUN (RUN ("--cou", "a", "f"), 0, "1\n", "");
  CHECK_RUN (RUN ("--colo=always", "q", "f"), 1, "", "");
  CHECK_RUN (RUN ("--no-i", "-i", "AB", "f"), 0, "ab\nAB\n", "");
  CHECK_RUN (RUN ("--no-m", "a", "missing"), 2, "", "");
}

TEST (main_missing_arguments)
{
  static char const *const shorts[] = { "A", "B", "C", "D", "X", "d", "e", "f", "m",
                                        nullptr };
  for (char const *const *o = shorts; *o; o++)
    {
      char opt[3] = { '-', **o, 0 };
      char msg[128];
      snprintf (msg, sizeof msg, "grep: option requires an argument -- '%s'\n" USAGE_TAIL,
                *o);
      CHECK_RUN (RUN (opt), 2, "", msg);
    }
  static char const *const longs[] = {
    "after-context", "before-context", "binary-files", "context", "devices",
    "directories", "exclude", "exclude-from", "exclude-dir", "file", "group-separator",
    "include", "label", "max-count", "regexp", nullptr };
  for (char const *const *o = longs; *o; o++)
    {
      char opt[64], msg[160];
      snprintf (opt, sizeof opt, "--%s", *o);
      snprintf (msg, sizeof msg, "grep: option '--%s' requires an argument\n" USAGE_TAIL,
                *o);
      CHECK_RUN (RUN (opt), 2, "", msg);
    }
}

TEST (main_argument_not_allowed)
{
  static char const *const longs[] = {
    "basic-regexp", "extended-regexp", "fixed-regexp", "fixed-strings", "perl-regexp",
    "byte-offset", "count", "files-with-matches", "files-without-match", "help",
    "ignore-case", "no-ignore-case", "initial-tab", "line-buffered", "line-number",
    "line-regexp", "no-filename", "no-group-separator", "no-messages", "null",
    "null-data", "only-matching", "quiet", "recursive", "dereference-recursive",
    "invert-match", "silent", "text", "binary", "version", "with-filename",
    "word-regexp", nullptr };
  for (char const *const *o = longs; *o; o++)
    {
      char opt[64], msg[160];
      snprintf (opt, sizeof opt, "--%s=1", *o);
      snprintf (msg, sizeof msg, "grep: option '--%s' doesn't allow an argument\n"
                USAGE_TAIL, *o);
      CHECK_RUN (RUN (opt, "x"), 2, "", msg);
    }
}

TEST (main_no_pattern)
{
  CHECK_RUN (RUN (nullptr), 2, "", USAGE_TAIL);
  CHECK_RUN (RUN ("-c"), 2, "", USAGE_TAIL);
  CHECK_RUN (RUN ("-i", "--"), 2, "", USAGE_TAIL);
  /* -e or -f supply the pattern; then every operand is a file.  */
  write_file ("x", "x\n", 0644);
  CHECK_RUN (RUN ("-e", "x", "x"), 0, "x\n", "");
}
