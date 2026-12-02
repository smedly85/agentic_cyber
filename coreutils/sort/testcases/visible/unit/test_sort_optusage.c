/* sort.c: usage () for both statuses, and --help/--version through main.
   The expected texts are GNU 9.11 sort's own output (LC_ALL=C, with TERM
   unset and with TERM=xterm, which turns on oputs_'s hyperlink markup),
   captured from the oracle binary.  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_options_util.h"

SIGNATURE (usage, void, int);

static char const help_plain[] =
  "Usage: sort [OPTION]... [FILE]...\n"
  "  or:  sort [OPTION]... --files0-from=F\n"
  "Write sorted concatenation of all FILE(s) to standard output.\n"
  "\n"
  "With no FILE, or when FILE is -, read standard input.\n"
  "\n"
  "Mandatory arguments to long options are mandatory for short options too.\n"
  "Ordering options:\n"
  "\n"
  "  -b, --ignore-leading-blanks\n"
  "         ignore leading blanks when finding sort keys in each line\n"
  "  -d, --dictionary-order\n"
  "         consider only blanks and alphanumeric characters\n"
  "  -f, --ignore-case\n"
  "         fold lower case to upper case characters\n"
  "  -g, --general-numeric-sort\n"
  "         compare according to general numerical value\n"
  "  -i, --ignore-nonprinting\n"
  "         consider only printable characters\n"
  "  -M, --month-sort\n"
  "         compare (unknown) < 'JAN' < ... < 'DEC'\n"
  "  -h, --human-numeric-sort\n"
  "         compare human readable numbers (e.g., 2K 1G)\n"
  "  -n, --numeric-sort\n"
  "         compare according to string numerical value;\n"
  "         see full documentation for supported strings\n"
  "  -R, --random-sort\n"
  "         shuffle, but group identical keys.  See also shuf(1)\n"
  "      --random-source=FILE\n"
  "         get random bytes from FILE\n"
  "  -r, --reverse\n"
  "         reverse the result of comparisons\n"
  "      --sort=WORD\n"
  "         sort according to WORD:\n"
  "           general-numeric -g, human-numeric -h, month -M,\n"
  "           numeric -n, random -R, version -V\n"
  "  -V, --version-sort\n"
  "         natural sort of (version) numbers within text\n"
  "\n"
  "Other options:\n"
  "\n"
  "      --batch-size=NMERGE\n"
  "         merge at most NMERGE inputs at once; for more use temp files\n"
  "  -c, --check, --check=diagnose-first\n"
  "         check for sorted input; do not sort\n"
  "  -C, --check=quiet, --check=silent\n"
  "         like -c, but do not report first bad line\n"
  "      --compress-program=PROG\n"
  "         compress temporaries with PROG; decompress them with PROG -d\n"
  "      --debug\n"
  "         annotate the part of the line used to sort,\n"
  "         and warn about questionable usage to standard error\n"
  "      --files0-from=F\n"
  "         read input from the files specified by NUL-terminated names in file F;\n"
  "         If F is -, read names from standard input\n"
  "  -k, --key=KEYDEF\n"
  "         sort via a key; KEYDEF gives location and type\n"
  "  -m, --merge\n"
  "         merge already sorted files; do not sort\n"
  "  -o, --output=FILE\n"
  "         write result to FILE instead of standard output\n"
  "  -s, --stable\n"
  "         stabilize sort by disabling last-resort comparison\n"
  "  -S, --buffer-size=SIZE\n"
  "         use SIZE for main memory buffer\n"
  "  -t, --field-separator=SEP\n"
  "         use SEP instead of non-blank to blank transition\n"
  "  -T, --temporary-directory=DIR\n"
  "         use DIR for temporaries, not $TMPDIR or /tmp;\n"
  "         multiple options specify multiple directories\n"
  "      --parallel=N\n"
  "         change the number of sorts run concurrently to N\n"
  "  -u, --unique\n"
  "         output only the first of lines with equal keys;\n"
  "         with -c, check for strict ordering\n"
  "  -z, --zero-terminated\n"
  "         line delimiter is NUL, not newline\n"
  "      --help\n"
  "         display this help and exit\n"
  "      --version\n"
  "         output version information and exit\n"
  "\n"
  "KEYDEF is F[.C][OPTS][,F[.C][OPTS]] for start and stop position, where F is a\n"
  "field number and C a character position in the field; both are origin 1, and\n"
  "the stop position defaults to the line's end.  If neither -t nor -b is in\n"
  "effect, characters in a field are counted from the beginning of the preceding\n"
  "whitespace.  OPTS is one or more single-letter ordering options [bdfgiMhnRrV],\n"
  "which override global ordering options for that key.  If no key is given, use\n"
  "the entire line as the key.  Use --debug to diagnose incorrect key usage.\n"
  "\n"
  "SIZE may be followed by the following multiplicative suffixes:\n"
  "% 1% of memory, b 1, K 1024 (default), and so on for M, G, T, P, E, Z, Y, R, Q.\n"
  "\n"
  "*** WARNING ***\n"
  "The locale specified by the environment affects sort order.\n"
  "Set LC_ALL=C to get the traditional sort order that uses\n"
  "native byte values.\n"
  "\n"
  "Report bugs to: bug-coreutils@gnu.org\n"
  "GNU coreutils home page: <https://www.gnu.org/software/coreutils/>\n"
  "General help using GNU software: <https://www.gnu.org/gethelp/>\n"
  "Report any translation bugs to <https://translationproject.org/team/>\n"
  "Full documentation <https://www.gnu.org/software/coreutils/sort>\n"
  "or available locally via: info '(coreutils) sort invocation'\n";

static char const help_term[] =
  "Usage: sort [OPTION]... [FILE]...\n"
  "  or:  sort [OPTION]... --files0-from=F\n"
  "Write sorted concatenation of all FILE(s) to standard output.\n"
  "\n"
  "With no FILE, or when FILE is -, read standard input.\n"
  "\n"
  "Mandatory arguments to long options are mandatory for short options too.\n"
  "Ordering options:\n"
  "\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-b\033\\\033[1m-b, --ignore-leading-blanks\033[0m\033]8;;\033\\\n"
  "         ignore leading blanks when finding sort keys in each line\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-d\033\\\033[1m-d, --dictionary-order\033[0m\033]8;;\033\\\n"
  "         consider only blanks and alphanumeric characters\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-f\033\\\033[1m-f, --ignore-case\033[0m\033]8;;\033\\\n"
  "         fold lower case to upper case characters\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-g\033\\\033[1m-g, --general-numeric-sort\033[0m\033]8;;\033\\\n"
  "         compare according to general numerical value\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-i\033\\\033[1m-i, --ignore-nonprinting\033[0m\033]8;;\033\\\n"
  "         consider only printable characters\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-M\033\\\033[1m-M, --month-sort\033[0m\033]8;;\033\\\n"
  "         compare (unknown) < 'JAN' < ... < 'DEC'\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-h\033\\\033[1m-h, --human-numeric-sort\033[0m\033]8;;\033\\\n"
  "         compare human readable numbers (e.g., 2K 1G)\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-n\033\\\033[1m-n, --numeric-sort\033[0m\033]8;;\033\\\n"
  "         compare according to string numerical value;\n"
  "         see full documentation for supported strings\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-R\033\\\033[1m-R, --random-sort\033[0m\033]8;;\033\\\n"
  "         shuffle, but group identical keys.  See also shuf(1)\n"
  "      \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort--random-source\033\\\033[1m--random-source=FILE\033[0m\033]8;;\033\\\n"
  "         get random bytes from FILE\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-r\033\\\033[1m-r, --reverse\033[0m\033]8;;\033\\\n"
  "         reverse the result of comparisons\n"
  "      \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort--sort\033\\\033[1m--sort=WORD\033[0m\033]8;;\033\\\n"
  "         sort according to WORD:\n"
  "           general-numeric -g, human-numeric -h, month -M,\n"
  "           numeric -n, random -R, version -V\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-V\033\\\033[1m-V, --version-sort\033[0m\033]8;;\033\\\n"
  "         natural sort of (version) numbers within text\n"
  "\n"
  "Other options:\n"
  "\n"
  "      \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort--batch-size\033\\\033[1m--batch-size=NMERGE\033[0m\033]8;;\033\\\n"
  "         merge at most NMERGE inputs at once; for more use temp files\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-c\033\\\033[1m-c, --check, --check=diagnose-first\033[0m\033]8;;\033\\\n"
  "         check for sorted input; do not sort\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-C\033\\\033[1m-C, --check=quiet, --check=silent\033[0m\033]8;;\033\\\n"
  "         like -c, but do not report first bad line\n"
  "      \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort--compress-program\033\\\033[1m--compress-program=PROG\033[0m\033]8;;\033\\\n"
  "         compress temporaries with PROG; decompress them with PROG -d\n"
  "      \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort--debug\033\\\033[1m--debug\033[0m\033]8;;\033\\\n"
  "         annotate the part of the line used to sort,\n"
  "         and warn about questionable usage to standard error\n"
  "      \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort--files0-from\033\\\033[1m--files0-from=F\033[0m\033]8;;\033\\\n"
  "         read input from the files specified by NUL-terminated names in file F;\n"
  "         If F is -, read names from standard input\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-k\033\\\033[1m-k, --key=KEYDEF\033[0m\033]8;;\033\\\n"
  "         sort via a key; KEYDEF gives location and type\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-m\033\\\033[1m-m, --merge\033[0m\033]8;;\033\\\n"
  "         merge already sorted files; do not sort\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-o\033\\\033[1m-o, --output=FILE\033[0m\033]8;;\033\\\n"
  "         write result to FILE instead of standard output\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-s\033\\\033[1m-s, --stable\033[0m\033]8;;\033\\\n"
  "         stabilize sort by disabling last-resort comparison\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-S\033\\\033[1m-S, --buffer-size=SIZE\033[0m\033]8;;\033\\\n"
  "         use SIZE for main memory buffer\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-t\033\\\033[1m-t, --field-separator=SEP\033[0m\033]8;;\033\\\n"
  "         use SEP instead of non-blank to blank transition\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-T\033\\\033[1m-T, --temporary-directory=DIR\033[0m\033]8;;\033\\\n"
  "         use DIR for temporaries, not $TMPDIR or /tmp;\n"
  "         multiple options specify multiple directories\n"
  "      \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort--parallel\033\\\033[1m--parallel=N\033[0m\033]8;;\033\\\n"
  "         change the number of sorts run concurrently to N\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-u\033\\\033[1m-u, --unique\033[0m\033]8;;\033\\\n"
  "         output only the first of lines with equal keys;\n"
  "         with -c, check for strict ordering\n"
  "  \033]8;;https://www.gnu.org/software/coreutils/manual/coreutils.html#sort-z\033\\\033[1m-z, --zero-terminated\033[0m\033]8;;\033\\\n"
  "         line delimiter is NUL, not newline\n"
  "      \033]8;;https://www.gnu.org/software/coreutils/sort#sort--help\033\\\033[1m--help\033[0m\033]8;;\033\\\n"
  "         display this help and exit\n"
  "      \033]8;;https://www.gnu.org/software/coreutils/sort#sort--version\033\\\033[1m--version\033[0m\033]8;;\033\\\n"
  "         output version information and exit\n"
  "\n"
  "KEYDEF is F[.C][OPTS][,F[.C][OPTS]] for start and stop position, where F is a\n"
  "field number and C a character position in the field; both are origin 1, and\n"
  "the stop position defaults to the line's end.  If neither -t nor -b is in\n"
  "effect, characters in a field are counted from the beginning of the preceding\n"
  "whitespace.  OPTS is one or more single-letter ordering options [bdfgiMhnRrV],\n"
  "which override global ordering options for that key.  If no key is given, use\n"
  "the entire line as the key.  Use --debug to diagnose incorrect key usage.\n"
  "\n"
  "SIZE may be followed by the following multiplicative suffixes:\n"
  "% 1% of memory, b 1, K 1024 (default), and so on for M, G, T, P, E, Z, Y, R, Q.\n"
  "\n"
  "*** WARNING ***\n"
  "The locale specified by the environment affects sort order.\n"
  "Set LC_ALL=C to get the traditional sort order that uses\n"
  "native byte values.\n"
  "\n"
  "Report bugs to: bug-coreutils@gnu.org\n"
  "GNU coreutils home page: <https://www.gnu.org/software/coreutils/>\n"
  "General help using GNU software: <https://www.gnu.org/gethelp/>\n"
  "Report any translation bugs to <https://translationproject.org/team/>\n"
  "Full documentation <https://www.gnu.org/software/coreutils/sort>\n"
  "or available locally via: info '(coreutils) sort invocation'\n";

static char const version_text[] =
  "sort (GNU coreutils) 9.11\n"
  "Copyright (C) 2026 Free Software Foundation, Inc.\n"
  "License GPLv3+: GNU GPL version 3 or later <https://gnu.org/licenses/gpl.html>.\n"
  "This is free software: you are free to change and redistribute it.\n"
  "There is NO WARRANTY, to the extent permitted by law.\n"
  "\n"
  "Written by Mike Haertel and Paul Eggert.\n";

/* ---------- usage () called directly ---------- */

TEST (usage_success_prints_help_and_exits_0)
{
  int rc;
  RUN_FN (rc, usage (EXIT_SUCCESS));
  CHECK_INT (rc, 0);
  CHECK_STR (run_out, help_plain);
  CHECK_STR (run_err, "");
}

TEST (usage_failure_prints_try_help_only)
{
  int rc;
  RUN_FN (rc, usage (SORT_FAILURE));
  CHECK_INT (rc, SORT_FAILURE);
  CHECK_STR (run_out, "");
  CHECK_STR (run_err, TRY);
  /* any nonzero status is passed through to exit () */
  RUN_FN (rc, usage (EXIT_FAILURE));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (run_err, TRY);
  RUN_FN (rc, usage (77));
  CHECK_INT (rc, 77);
  CHECK_STR (run_out, "");
}

TEST (usage_uses_program_name)
{
  int rc;
  RUN_FN (rc, (set_program_name ("/usr/local/bin/xsort"), usage (SORT_FAILURE)));
  CHECK_INT (rc, SORT_FAILURE);
  CHECK_STR (run_err, "Try '/usr/local/bin/xsort --help' for more information.\n");
  RUN_FN (rc, (set_program_name ("/opt/bin/gsort"), usage (EXIT_SUCCESS)));
  CHECK_INT (rc, 0);
  CHECK (strncmp (run_out, "Usage: /opt/bin/gsort [OPTION]... [FILE]...\n"
                  "  or:  /opt/bin/gsort [OPTION]... --files0-from=F\n", 92) == 0);
  /* the rest of the text is independent of the name */
  CHECK_STR (run_out + strlen ("Usage: /opt/bin/gsort [OPTION]... [FILE]...\n"
                               "  or:  /opt/bin/gsort [OPTION]... --files0-from=F\n"),
             help_plain + strlen ("Usage: sort [OPTION]... [FILE]...\n"
                                  "  or:  sort [OPTION]... --files0-from=F\n"));
}

TEST (usage_term_adds_hyperlinks)
{
  int rc;
  RUN_FN (rc, (setenv ("TERM", "xterm", 1), usage (EXIT_SUCCESS)));
  CHECK_INT (rc, 0);
  CHECK_STR (run_out, help_term);
  /* TERM=dumb and an empty TERM are plain */
  RUN_FN (rc, (setenv ("TERM", "dumb", 1), usage (EXIT_SUCCESS)));
  CHECK_STR (run_out, help_plain);
  RUN_FN (rc, (setenv ("TERM", "", 1), usage (EXIT_SUCCESS)));
  CHECK_STR (run_out, help_plain);
  /* the failure text is never marked up */
  RUN_FN (rc, (setenv ("TERM", "xterm", 1), usage (SORT_FAILURE)));
  CHECK_STR (run_out, "");
  CHECK_STR (run_err, TRY);
}

TEST (usage_stdout_full_still_exits_with_status)
{
  /* usage () itself does not check the write; the exit status is the one
     requested (close_stdout is registered by main, not here).  */
  int rc;
  RUN_FN (rc, (freopen ("/dev/full", "w", stdout), usage (EXIT_SUCCESS)));
  CHECK_INT (rc, 0);
  CHECK_STR (run_out, "");
}

/* ---------- through main ---------- */

TEST (main_help)
{
  CHECK_INT (RUN ("--help"), 0);
  CHECK_STR (run_out, help_plain);
  CHECK_STR (run_err, "");
  /* abbreviations, and --help wins wherever it is (it exits while parsing) */
  CHECK_INT (RUN ("--he"), 0);
  CHECK_STR (run_out, help_plain);
  CHECK_INT (RUN ("-n", "--help", "-k0"), 0);
  CHECK_STR (run_out, help_plain);
  CHECK_STR (run_err, "");
  /* but an error before it wins */
  CHECK_INT (RUN ("-k0", "--help"), 2);
  CHECK_STR (run_out, "");
}

TEST (main_help_term)
{
  run_env[0] = "TERM=xterm-256color";
  CHECK_INT (RUN ("--help"), 0);
  CHECK_STR (run_out, help_term);
}

TEST (main_help_ignores_operands_and_input)
{
  run_stdin = "b\na\n";
  CHECK_INT (RUN ("nonexistent", "--help"), 0);
  CHECK_STR (run_out, help_plain);
  CHECK_STR (run_err, "");
}

TEST (main_help_write_error)
{
  run_stdout = "/dev/full";
  CHECK_INT (RUN ("--help"), 2);
  CHECK_STR (run_err, "sort: write error: No space left on device\n");
}

TEST (main_version)
{
  CHECK_INT (RUN ("--version"), 0);
  CHECK_STR (run_out, version_text);
  CHECK_STR (run_err, "");
  /* --vers is ambiguous with --version-sort; the exact name is not */
  CHECK_INT (RUN ("--vers"), 2);
  CHECK_STR (run_out, "");
  CHECK_STR (run_err, "sort: option '--vers' is ambiguous; possibilities:"
             " '--version-sort' '--version'\n" TRY);
  CHECK_INT (RUN ("--version", "-x"), 0);
  CHECK_STR (run_out, version_text);
  /* --version before --help */
  CHECK_INT (RUN ("--version", "--help"), 0);
  CHECK_STR (run_out, version_text);
}

TEST (main_version_argv0_does_not_matter)
{
  run_argv0 = "/some/where/gsort";
  CHECK_INT (RUN ("--version"), 0);
  CHECK_STR (run_out, version_text);
  CHECK_INT (RUN ("--help"), 0);
  CHECK (strncmp (run_out, "Usage: /some/where/gsort [OPTION]", 33) == 0);
}

TEST (main_ambiguous_long_option)
{
  /* --ver matches only --version; --s is ambiguous */
  CHECK_INT (RUN ("--s"), 2);
  CHECK_STR (run_out, "");
  CHECK (strncmp (run_err, "sort: option '--s' is ambiguous; possibilities:", 47) == 0);
  CHECK (strstr (run_err, "\n" TRY) != NULL);
}
