/* system.h oputs_ (via selinux.c): branches found unasserted by mutation
   testing - a TAB after a short option, and the single-space rule in the
   dd(1) fallback reached from the test(1) branch.  */
#include "selinux.c"
#include "unit.h"

SIGNATURE (oputs_, void, char const *, char const *);

#define MURL "https://www.gnu.org/software/coreutils/manual/coreutils.html"
#define BOLD "\033[1m"
#define UNBOLD "\033[0m"
#define LEND "\033]8;;\033\\"
#define LINK(prog, a) "\033]8;;" MURL "#" prog a "\033\\"

static char *
stdout_text (void)
{
  fflush (stdout);
  return read_file ("out");
}

TEST (oputs_markup_tab_after_short_option_argument_terminates)
{
  /* Only a short option (double_space still set): a single space is part of
     the highlighted text, but a TAB ends it.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("cp", "  -t DIR\tdesc\n");
  oputs_ ("cp", "  -k N M\tdesc two\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("cp", "-t") BOLD "-t DIR" UNBOLD LEND "\tdesc\n"
             "  " LINK ("cp", "-k") BOLD "-k N M" UNBOLD LEND "\tdesc two\n");
}

TEST_XFAIL (oputs_markup_tab_directly_after_option_terminates,
            "oputs_ computes anchor_len with strcspn (option_text, \",=[ \\n\"), which "
            "omits TAB, so for \"  -x\\tdesc here\\n\" the hyperlink anchor becomes "
            "\"-x<TAB>desc here\" and the whole line is bolded, contrary to its comment "
            "'double space or TAB or newline terminates the option text'")
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("cp", "  -x\tdesc here\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("cp", "-x") BOLD "-x" UNBOLD LEND "\tdesc here\n");
}

TEST (oputs_markup_dd_fallback_from_late_dash_single_space_ends)
{
  /* A '-' preceded by two or more spaces falls back to dd syntax, which
     clears double_space: a single space then ends the first word, even
     though "-x" appears later after single spaces.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("dd", "  of=FILE write to FILE, e.g. -x\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("dd", "of") BOLD "of=FILE" UNBOLD LEND
             " write to FILE, e.g. -x\n");
}

TEST (oputs_markup_dd_no_dash_single_space_ends)
{
  /* No '-' anywhere: dd syntax, a single space ends the word.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("dd", "\tcount=N copy only N input blocks\n");
  CHECK_STR (stdout_text (),
             "\t" LINK ("dd", "count") BOLD "count=N" UNBOLD LEND
             " copy only N input blocks\n");
}

TEST (oputs_markup_test_syntax_highlight_starts_at_first_word)
{
  /* test(1): the anchor is the option ("-nt") but the highlighted text starts
     at the first word, and the leading whitespace is written verbatim.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("test", " \t FILE1 -nt FILE2  newer\n");
  CHECK_STR (stdout_text (),
             " \t " LINK ("test", "-nt") BOLD "FILE1 -nt FILE2" UNBOLD LEND
             "  newer\n");
}
