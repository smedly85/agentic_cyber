/* system.h inline helpers that sort.c uses, tested directly (sort's --help and
   --version texts in test_sort_optusage.c reach them only with sort's own
   strings): initialize_exit_failure, select_plural, to_uchar, usable_st_size,
   oputs_, oprintf_, emit_stdin_note, emit_mandatory_arg_note and
   emit_ancillary_info.  system.h is byte-identical to the copies in cp's and
   mkdir's depth/gnu, and the oputs_/emit_* cases follow cp's
   test_selinux_help.c and test_selinux_verify.c with sort as the program.  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"

#include <locale.h>

SIGNATURE (initialize_exit_failure, void, int);
SIGNATURE (select_plural, unsigned long int, uintmax_t);
SIGNATURE (to_uchar, unsigned char, char);
SIGNATURE (usable_st_size, bool, struct stat const *);
SIGNATURE (oputs_, void, char const *, char const *);
SIGNATURE (oprintf_, void, char const *, char const *, ...);
SIGNATURE (emit_stdin_note, void, void);
SIGNATURE (emit_mandatory_arg_note, void, void);
SIGNATURE (emit_ancillary_info, void, char const *);

#define MURL "https://www.gnu.org/software/coreutils/manual/coreutils.html"
#define PURL "https://www.gnu.org/software/coreutils/"
#define BOLD "\033[1m"
#define UNBOLD "\033[0m"
#define LEND "\033]8;;\033\\"
/* Hyperlink opener to the full manual for PROG with anchor A.  */
#define LINK(prog, a) "\033]8;;" MURL "#" prog a "\033\\"

static_assert (sizeof MANUAL_URL == sizeof MURL, "MANUAL_URL changed");
static_assert (sizeof PACKAGE_URL == sizeof PURL, "PACKAGE_URL changed");

static char *
stdout_text (void)
{
  fflush (stdout);
  return read_file ("out");
}

/* ================= initialize_exit_failure ================= */

TEST (initialize_exit_failure_sets_other_statuses)
{
  CHECK_INT (exit_failure, EXIT_FAILURE);
  initialize_exit_failure (SORT_FAILURE);
  CHECK_INT (exit_failure, SORT_FAILURE);
  initialize_exit_failure (7);
  CHECK_INT (exit_failure, 7);
}

TEST (initialize_exit_failure_ignores_exit_failure_value)
{
  /* EXIT_FAILURE is the default, so it is never stored: a later
     initialize_exit_failure (EXIT_FAILURE) does not undo an earlier status.  */
  initialize_exit_failure (EXIT_FAILURE);
  CHECK_INT (exit_failure, EXIT_FAILURE);
  initialize_exit_failure (SORT_FAILURE);
  initialize_exit_failure (EXIT_FAILURE);
  CHECK_INT (exit_failure, SORT_FAILURE);
}

TEST (initialize_exit_failure_status_is_used_by_xalloc_die)
{
  initialize_exit_failure (SORT_FAILURE);
  CHECK_EXITS (SORT_FAILURE, xalloc_die ());
}

/* ================= select_plural ================= */

TEST (select_plural_values)
{
  CHECK (select_plural (0) == 0);
  CHECK (select_plural (1) == 1);
  CHECK (select_plural (2) == 2);
  CHECK (select_plural (1000000) == 1000000);
  CHECK (select_plural (ULONG_MAX) == ULONG_MAX);
  /* On LP64 uintmax_t and unsigned long have the same range, so the
     reducing branch (n % 1000000 + 1000000) is never taken.  */
  CHECK (select_plural (UINTMAX_MAX) == (UINTMAX_MAX <= ULONG_MAX
                                         ? UINTMAX_MAX
                                         : UINTMAX_MAX % 1000000 + 1000000));
}

/* ================= to_uchar ================= */

TEST (to_uchar_values)
{
  CHECK_INT (to_uchar ('a'), 'a');
  CHECK_INT (to_uchar ('\0'), 0);
  CHECK_INT (to_uchar ((char) -1), 255);
  CHECK_INT (to_uchar ((char) 0x80), 0x80);
  CHECK_INT (to_uchar ((char) 0x7f), 0x7f);
}

/* ================= usable_st_size ================= */

TEST (usable_st_size_by_file_type)
{
  struct stat st;
  write_file ("reg", "abc", 0644);
  CHECK (lstat ("reg", &st) == 0);
  CHECK (usable_st_size (&st));
  CHECK (symlink ("reg", "lnk") == 0);
  CHECK (lstat ("lnk", &st) == 0);
  CHECK (usable_st_size (&st));         /* S_ISLNK counts */
  make_dir ("dir", 0755);
  CHECK (lstat ("dir", &st) == 0);
  CHECK (!usable_st_size (&st));
  CHECK (mkfifo ("fifo", 0600) == 0);
  CHECK (lstat ("fifo", &st) == 0);
  CHECK (!usable_st_size (&st));
  CHECK (stat ("/dev/null", &st) == 0);
  CHECK (!usable_st_size (&st));        /* character device */
  int fds[2];
  CHECK (pipe (fds) == 0);
  CHECK (fstat (fds[0], &st) == 0);
  CHECK (!usable_st_size (&st));
}

TEST (usable_st_size_reads_only_the_mode)
{
  struct stat st;
  memset (&st, 0, sizeof st);
  st.st_mode = S_IFREG;
  CHECK (usable_st_size (&st));
  st.st_mode = S_IFLNK | 0777;
  CHECK (usable_st_size (&st));
  st.st_mode = S_IFSOCK;
  CHECK (!usable_st_size (&st));
  st.st_mode = S_IFBLK;
  CHECK (!usable_st_size (&st));
  st.st_mode = 0;
  CHECK (!usable_st_size (&st));
}

/* ================= oputs_ ================= */

TEST (oputs_no_term_plain)
{
  unsetenv ("TERM");
  capture (stdout, "out");
  oputs_ ("sort", "  -b, --ignore-leading-blanks\n         ignore\n");
  CHECK_STR (stdout_text (), "  -b, --ignore-leading-blanks\n         ignore\n");
}

TEST (oputs_empty_or_dumb_term_plain)
{
  setenv ("TERM", "", 1);
  capture (stdout, "out");
  oputs_ ("sort", "  -f, --ignore-case  x\n");
  CHECK_STR (stdout_text (), "  -f, --ignore-case  x\n");
}

TEST (oputs_dumb_term_plain)
{
  setenv ("TERM", "dumb", 1);
  capture (stdout, "out");
  oputs_ ("sort", "  -f, --ignore-case  x\n");
  oputs_ ("sort", "plain text without options\n");
  CHECK_STR (stdout_text (), "  -f, --ignore-case  x\nplain text without options\n");
}

TEST (oputs_term_lookup_is_cached)
{
  /* The TERM decision is made once per process (a static).  */
  setenv ("TERM", "dumb", 1);
  capture (stdout, "out");
  oputs_ ("sort", "  -x  d\n");
  setenv ("TERM", "xterm", 1);
  oputs_ ("sort", "  -y  e\n");
  CHECK_STR (stdout_text (), "  -x  d\n  -y  e\n");
}

TEST (oputs_term_lookup_cached_other_way)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("sort", "  -x  d\n");
  unsetenv ("TERM");
  oputs_ ("sort", "  -y  e\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("sort", "-x") BOLD "-x" UNBOLD LEND "  d\n"
             "  " LINK ("sort", "-y") BOLD "-y" UNBOLD LEND "  e\n");
}

TEST (oputs_markup_short_and_long_then_newline)
{
  /* sort's own layout: options on one line, description on the next.  */
  setenv ("TERM", "xterm-256color", 1);
  capture (stdout, "out");
  oputs_ ("sort", "  -k, --key=KEYDEF\n         sort via a key\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("sort", "-k") BOLD "-k, --key=KEYDEF" UNBOLD LEND
             "\n         sort via a key\n");
}

TEST (oputs_markup_long_with_argument)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("sort", "      --sort=WORD             sort according to WORD\n");
  oputs_ ("sort", "      --random-source[=FILE]  r\n");
  CHECK_STR (stdout_text (),
             "      " LINK ("sort", "--sort") BOLD "--sort=WORD" UNBOLD LEND
             "             sort according to WORD\n"
             "      " LINK ("sort", "--random-source") BOLD "--random-source[=FILE]"
             UNBOLD LEND "  r\n");
}

TEST (oputs_markup_help_and_version_link_to_program_page)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("sort", "      --help        display this help and exit\n");
  oputs_ ("sort", "      --version     output version information and exit\n");
  CHECK_STR (stdout_text (),
             "      \033]8;;" PURL "sort#sort--help\033\\" BOLD "--help" UNBOLD LEND
             "        display this help and exit\n"
             "      \033]8;;" PURL "sort#sort--version\033\\" BOLD "--version" UNBOLD LEND
             "     output version information and exit\n");
}

TEST (oputs_markup_url_program_mapping)
{
  setenv ("TERM", "xterm", 1);
  char const *progs[][2] = {
    { "[", "test" }, { "dir", "ls" }, { "vdir", "ls" }, { "b2sum", "cksum" },
    { "md5sum", "cksum" }, { "sha1sum", "cksum" }, { "sha224sum", "cksum" },
    { "sha256sum", "cksum" }, { "sha384sum", "cksum" }, { "sha512sum", "cksum" },
    { "sort", "sort" }, { "ls", "ls" }, { "test", "test" }, { "", "" },
  };
  for (size_t i = 0; i < sizeof progs / sizeof *progs; i++)
    {
      capture (stdout, "out");
      oputs_ (progs[i][0], "  -z  zz\n");
      oputs_ (progs[i][0], "  --help  h\n");
      char exp[1024];
      snprintf (exp, sizeof exp,
                "  \033]8;;" MURL "#%s-z\033\\" BOLD "-z" UNBOLD LEND "  zz\n"
                "  \033]8;;" PURL "%s#%s--help\033\\" BOLD "--help" UNBOLD LEND "  h\n",
                progs[i][1], progs[i][1], progs[i][1]);
      CHECK_STR (stdout_text (), exp);
    }
}

TEST (oputs_markup_help_prefix_matching)
{
  /* STREQ_LEN compares a prefix: "--helpful" and "--versions" also count.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("sort", "  --helpful  x\n");
  oputs_ ("sort", "  --versions  y\n");
  oputs_ ("sort", "  --hel  z\n");
  CHECK_STR (stdout_text (),
             "  \033]8;;" PURL "sort#sort--helpful\033\\" BOLD "--helpful" UNBOLD LEND "  x\n"
             "  \033]8;;" PURL "sort#sort--versions\033\\" BOLD "--versions" UNBOLD LEND "  y\n"
             "  " LINK ("sort", "--hel") BOLD "--hel" UNBOLD LEND "  z\n");
}

TEST (oputs_markup_tab_terminates)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("sort", "\t-x, --ex\tdesc here\n");
  CHECK_STR (stdout_text (),
             "\t" LINK ("sort", "-x") BOLD "-x, --ex" UNBOLD LEND "\tdesc here\n");
}

TEST (oputs_markup_tab_after_short_option_argument_terminates)
{
  /* Only a short option (double_space still set): a single space is part of
     the highlighted text, but a TAB ends it.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("sort", "  -t DIR\tdesc\n");
  oputs_ ("sort", "  -k N M\tdesc two\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("sort", "-t") BOLD "-t DIR" UNBOLD LEND "\tdesc\n"
             "  " LINK ("sort", "-k") BOLD "-k N M" UNBOLD LEND "\tdesc two\n");
}

TEST_XFAIL (oputs_markup_tab_directly_after_option_terminates,
            "system.h oputs_ computes anchor_len with strcspn (option_text, \",=[ \\n\"), "
            "which omits TAB, so for \"  -x\\tdesc here\\n\" the hyperlink anchor becomes "
            "\"-x<TAB>desc\" and all of \"-x<TAB>desc here\" is bolded, contrary to its comment "
            "'double space or TAB or newline terminates the option text' (also an XFAIL "
            "in cp's and mkdir's unit tests; sort's own --help has no such line; upstream "
            "master adds TAB to the strcspn set)")
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("sort", "  -x\tdesc here\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("sort", "-x") BOLD "-x" UNBOLD LEND "\tdesc here\n");
}

TEST_GNU_PIN (oputs_markup_tab_directly_after_option_current_output, "oputs_markup_tab_directly_after_option_terminates")
{
  /* What GNU 9.11 prints today for the XFAIL above.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("sort", "  -x\tdesc here\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("sort", "-x\tdesc") BOLD "-x\tdesc here" UNBOLD LEND "\n");
}

TEST (oputs_markup_single_space_after_long_option_ends)
{
  /* After a long option (double_space cleared), a single space followed by a
     non-'-' ends the highlighted text.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("sort", "  -s, --stable --x stabilize sort\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("sort", "-s") BOLD "-s, --stable --x" UNBOLD LEND
             " stabilize sort\n");
}

TEST (oputs_markup_short_option_single_space_continues)
{
  /* With only a short option, a single space does not end the text.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("sort", "  -t SEP  separator\n");
  oputs_ ("sort", "  -b\n");
  oputs_ ("sort", "  -k ARG");
  CHECK_STR (stdout_text (),
             "  " LINK ("sort", "-t") BOLD "-t SEP" UNBOLD LEND "  separator\n"
             "  " LINK ("sort", "-b") BOLD "-b" UNBOLD LEND "\n"
             "  " LINK ("sort", "-k") BOLD "-k ARG" UNBOLD LEND);
}

TEST (oputs_markup_dd_syntax)
{
  /* No '-' at all: highlight the first word, a single space ends it.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("dd", "  bs=BYTES        read and write up to BYTES\n");
  oputs_ ("dd", "  if=FILE read from FILE\n");
  oputs_ ("dd", "\tcount=N copy only N input blocks\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("dd", "bs") BOLD "bs=BYTES" UNBOLD LEND
             "        read and write up to BYTES\n"
             "  " LINK ("dd", "if") BOLD "if=FILE" UNBOLD LEND
             " read from FILE\n"
             "\t" LINK ("dd", "count") BOLD "count=N" UNBOLD LEND
             " copy only N input blocks\n");
}

TEST (oputs_markup_dd_fallback_from_late_dash)
{
  /* A '-' after two or more spaces is not an option: dd-style first-word
     matching, where a single space ends the word.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("dd", "  of=FILE  write to FILE, e.g. -x\n");
  oputs_ ("dd", "  of=FILE write to FILE, e.g. -x\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("dd", "of") BOLD "of=FILE" UNBOLD LEND
             "  write to FILE, e.g. -x\n"
             "  " LINK ("dd", "of") BOLD "of=FILE" UNBOLD LEND
             " write to FILE, e.g. -x\n");
}

TEST (oputs_markup_test_syntax)
{
  /* test(1) style: "FILE1 -ef FILE2": a single space before the '-'; the
     anchor is the option, the highlight starts at the first word.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("test", "  FILE1 -ef FILE2   FILE1 and FILE2 have the same device\n");
  oputs_ ("test", " \t FILE1 -nt FILE2  newer\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("test", "-ef") BOLD "FILE1 -ef FILE2" UNBOLD LEND
             "   FILE1 and FILE2 have the same device\n"
             " \t " LINK ("test", "-nt") BOLD "FILE1 -nt FILE2" UNBOLD LEND
             "  newer\n");
}

TEST (oputs_markup_no_leading_space_and_empty)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("sort", "-x");
  oputs_ ("sort", "  \n");
  oputs_ ("sort", "");
  CHECK_STR (stdout_text (),
             LINK ("sort", "-x") BOLD "-x" UNBOLD LEND
             "  \n" LINK ("sort", "") BOLD UNBOLD LEND
             LINK ("sort", "") BOLD UNBOLD LEND);
}

TEST (oputs_markup_does_not_touch_stderr)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  capture (stderr, "err");
  oputs_ ("sort", "  -a  x\n");
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}

/* ================= oprintf_ ================= */

TEST (oprintf_formats_then_marks_up)
{
  /* sort's one oprintf: the --batch-size line with NMERGE_DEFAULT.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oprintf_ ("sort", "      --batch-size=NMERGE   merge at most %d inputs at once;\n", 16);
  CHECK_STR (stdout_text (),
             "      " LINK ("sort", "--batch-size") BOLD "--batch-size=NMERGE" UNBOLD LEND
             "   merge at most 16 inputs at once;\n");
}

TEST (oprintf_plain_without_term)
{
  unsetenv ("TERM");
  capture (stdout, "out");
  oprintf_ ("sort", "  -%c, --x=%s  %u%%\n", 'S', "SIZE", 80u);
  CHECK_STR (stdout_text (), "  -S, --x=SIZE  80%\n");
}

TEST (oprintf_long_message)
{
  /* vasprintf allocates whatever the text needs.  */
  unsetenv ("TERM");
  char big[5000];
  memset (big, 'q', sizeof big - 1);
  big[sizeof big - 1] = '\0';
  capture (stdout, "out");
  oprintf_ ("sort", "<%s>%d\n", big, -3);
  char *o = stdout_text ();
  CHECK_INT (strlen (o), sizeof big - 1 + 5);
  CHECK (o[0] == '<' && strcmp (o + sizeof big, ">-3\n") == 0);
}

/* ================= emit_* notes ================= */

TEST (emit_stdin_note_text)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  emit_stdin_note ();
  CHECK_STR (stdout_text (),
             "\nWith no FILE, or when FILE is -, read standard input.\n");
}

TEST (emit_mandatory_arg_note_text)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  capture (stderr, "err");
  emit_mandatory_arg_note ();
  CHECK_STR (stdout_text (),
             "\nMandatory arguments to long options are mandatory for short options too.\n");
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}

/* ================= emit_ancillary_info ================= */

#define BUGS \
  "\nReport bugs to: bug-coreutils@gnu.org\n" \
  "GNU coreutils home page: <" PURL ">\n" \
  "General help using GNU software: <https://www.gnu.org/gethelp/>\n"
#define TRANSL "Report any translation bugs to <https://translationproject.org/team/>\n"

TEST (emit_ancillary_info_sort_c_locale)
{
  /* The C locale is not "en_", so the translation-bugs line is printed.  */
  setlocale (LC_ALL, "C");
  capture (stdout, "out");
  emit_ancillary_info ("sort");
  CHECK_STR (stdout_text (),
             BUGS TRANSL
             "Full documentation <" PURL "sort>\n"
             "or available locally via: info '(coreutils) sort invocation'\n");
}

TEST (emit_ancillary_info_bracket_maps_to_test)
{
  capture (stdout, "out");
  emit_ancillary_info ("[");
  CHECK_STR (stdout_text (),
             BUGS TRANSL
             "Full documentation <" PURL "test>\n"
             "or available locally via: info '(coreutils) test invocation'\n");
}

TEST (emit_ancillary_info_infomap_nodes)
{
  char const *m[][2] = {
    { "coreutils", "Multi-call invocation" },
    { "sha224sum", "sha2 utilities" },
    { "sha256sum", "sha2 utilities" },
    { "sha384sum", "sha2 utilities" },
    { "sha512sum", "sha2 utilities" },
  };
  for (size_t i = 0; i < sizeof m / sizeof *m; i++)
    {
      capture (stdout, "out");
      emit_ancillary_info (m[i][0]);
      char exp[2048];
      snprintf (exp, sizeof exp,
                BUGS TRANSL "Full documentation <" PURL "%s>\n"
                "or available locally via: info '(coreutils) %s'\n",
                m[i][0], m[i][1]);
      CHECK_STR (stdout_text (), exp);
    }
}

TEST (emit_ancillary_info_unmapped_programs)
{
  char const *p[] = { "sha1sum", "md5sum", "test", "ls", "", "sha256sumx" };
  for (size_t i = 0; i < sizeof p / sizeof *p; i++)
    {
      capture (stdout, "out");
      emit_ancillary_info (p[i]);
      char exp[2048];
      snprintf (exp, sizeof exp,
                BUGS TRANSL "Full documentation <" PURL "%s>\n"
                "or available locally via: info '(coreutils) %s invocation'\n",
                p[i], p[i]);
      CHECK_STR (stdout_text (), exp);
    }
}

TEST (emit_ancillary_info_english_locale_omits_translation_line)
{
  /* No en_* locale is installed here; build one from C.utf8's LC_MESSAGES
     under LOCPATH so setlocale (LC_MESSAGES) reports "en_ZZ".  */
  if (system ("mkdir -p loc/en_ZZ && cp -r /usr/lib/locale/C.utf8/LC_MESSAGES loc/en_ZZ/ "
              "2>/dev/null") != 0)
    SKIP ("cannot build a local en_ locale (no /usr/lib/locale/C.utf8)");
  char cwd[4096];
  CHECK (getcwd (cwd, sizeof cwd) != NULL);
  char locpath[4200];
  snprintf (locpath, sizeof locpath, "%s/loc", cwd);
  setenv ("LOCPATH", locpath, 1);
  if (!setlocale (LC_MESSAGES, "en_ZZ"))
    SKIP ("setlocale (LC_MESSAGES, \"en_ZZ\") failed: no en_ locale available");
  CHECK_STR (setlocale (LC_MESSAGES, NULL), "en_ZZ");
  capture (stdout, "out");
  emit_ancillary_info ("sort");
  CHECK_STR (stdout_text (),
             BUGS
             "Full documentation <" PURL "sort>\n"
             "or available locally via: info '(coreutils) sort invocation'\n");
}

TEST (emit_ancillary_info_c_utf8_locale_keeps_translation_line)
{
  if (!setlocale (LC_MESSAGES, "C.UTF-8"))
    SKIP ("C.UTF-8 locale unavailable");
  capture (stdout, "out");
  emit_ancillary_info ("sort");
  CHECK (strstr (stdout_text (), TRANSL) != NULL);
}

TEST (emit_ancillary_info_no_markup_and_no_stderr)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  capture (stderr, "err");
  emit_ancillary_info ("sort");
  CHECK (strchr (stdout_text (), '\033') == NULL);
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}
