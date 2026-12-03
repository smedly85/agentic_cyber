/* mkdir.c: usage, the system.h help helpers it uses (oputs_,
   emit_mandatory_arg_note, emit_ancillary_info), and --help / --version
   through mkdir_main.  */
#define main mkdir_main
#include "mkdir.c"
#undef main
#include "unit.h"
#include "test_main_util.h"

SIGNATURE (usage, void, int);
SIGNATURE (mkdir_main, int, int, char **);
SIGNATURE (oputs_, void, char const *, char const *);
SIGNATURE (emit_mandatory_arg_note, void, void);
SIGNATURE (emit_ancillary_info, void, char const *);

/* The complete --help text of GNU mkdir 9.11 for program name P, in the C
   locale with TERM unset (no hyperlinks or bold).  */
#define HELP_BODY                                                          \
  "Create the DIRECTORY(ies), if they do not already exist.\n"             \
  "\n"                                                                     \
  "Mandatory arguments to long options are mandatory for short options too.\n" \
  "  -m, --mode=MODE\n"                                                    \
  "         set file mode (as in chmod), not a=rwx - umask\n"              \
  "  -p, --parents\n"                                                      \
  "         no error if existing, make parent directories as needed,\n"    \
  "         with their file modes unaffected by any -m option\n"           \
  "  -v, --verbose\n"                                                      \
  "         print a message for each created directory\n"                  \
  "  -Z\n"                                                                 \
  "         set SELinux security context of each created directory\n"     \
  "         to the default type\n"                                         \
  "      --context[=CTX]\n"                                                \
  "         like -Z, or if CTX is specified then set the\n"                \
  "         SELinux or SMACK security context to CTX\n"                    \
  "      --help\n"                                                         \
  "         display this help and exit\n"                                  \
  "      --version\n"                                                      \
  "         output version information and exit\n"                         \
  "\n"                                                                     \
  "Report bugs to: bug-coreutils@gnu.org\n"                                \
  "GNU coreutils home page: <https://www.gnu.org/software/coreutils/>\n"   \
  "General help using GNU software: <https://www.gnu.org/gethelp/>\n"      \
  "Report any translation bugs to <https://translationproject.org/team/>\n" \
  "Full documentation <https://www.gnu.org/software/coreutils/mkdir>\n"    \
  "or available locally via: info '(coreutils) mkdir invocation'\n"
#define HELP(p) "Usage: " p " [OPTION]... DIRECTORY...\n" HELP_BODY

#define VERSION_TEXT                                                       \
  "mkdir (GNU coreutils) 9.11\n"                                           \
  "Copyright (C) 2026 Free Software Foundation, Inc.\n"                    \
  "License GPLv3+: GNU GPL version 3 or later <https://gnu.org/licenses/gpl.html>.\n" \
  "This is free software: you are free to change and redistribute it.\n"   \
  "There is NO WARRANTY, to the extent permitted by law.\n"                \
  "\n"                                                                     \
  "Written by David MacKenzie.\n"

#define TRY(p) "Try '" p " --help' for more information.\n"

/* Hyperlink + bold markup oputs_ emits around option text OPT for mkdir
   (MANUAL_URL and BOLD_MAN_REFS are defined in this build).  */
#define MAN "https://www.gnu.org/software/coreutils/manual/coreutils.html"
#define LINKED(anchor, opt) \
  "\033]8;;" MAN "#mkdir" anchor "\033\\\033[1m" opt "\033[0m\033]8;;\033\\"

/* ---------- usage ---------- */

TEST (usage_success_prints_full_help_and_exits_0)
{
  unsetenv ("TERM");
  int rc;
  RUN_CAPTURED (rc, (usage (EXIT_SUCCESS), 99));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_err, "");
  CHECK_STR (mk_out, HELP ("mkdir"));
}

TEST (usage_failure_prints_try_help_only)
{
  int rc;
  RUN_CAPTURED (rc, (usage (EXIT_FAILURE), 99));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, TRY ("mkdir"));
}

TEST (usage_any_nonzero_status_is_the_exit_status)
{
  int rc;
  RUN_CAPTURED (rc, (usage (2), 99));
  CHECK_INT (rc, 2);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, TRY ("mkdir"));
  RUN_CAPTURED (rc, (usage (125), 99));
  CHECK_INT (rc, 125);
  CHECK_STR (mk_err, TRY ("mkdir"));
  /* a negative status still selects the try-help branch; exit truncates */
  RUN_CAPTURED (rc, (usage (-1), 99));
  CHECK_INT (rc, 255);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, TRY ("mkdir"));
}

TEST (usage_exits_never_returns)
{
  CHECK_EXITS (0, (capture (stdout, "o"), usage (0)));
  CHECK_EXITS (1, (capture (stderr, "e"), usage (1)));
  CHECK_EXITS (3, (capture (stderr, "e"), usage (3)));
}

TEST (usage_uses_program_name_everywhere)
{
  unsetenv ("TERM");
  int rc;
  RUN_CAPTURED (rc, (set_program_name ("/opt/bin/gmkdir"), usage (0), 99));
  CHECK_INT (rc, 0);
  /* program_name in the Usage line; PROGRAM_NAME ("mkdir") in the URLs */
  CHECK_STR (mk_out, HELP ("/opt/bin/gmkdir"));
  RUN_CAPTURED (rc, (set_program_name ("xmk"), usage (1), 99));
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, TRY ("xmk"));
}

TEST (usage_help_with_term_has_hyperlinks_and_bold)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (usage (0), 99));
  CHECK_INT (rc, 0);
  CHECK_CONTAINS (mk_out, "Usage: mkdir [OPTION]... DIRECTORY...\n"
                  "Create the DIRECTORY(ies), if they do not already exist.\n\n"
                  "Mandatory arguments to long options are mandatory for short "
                  "options too.\n"
                  "  " LINKED ("-m", "-m, --mode=MODE") "\n"
                  "         set file mode (as in chmod), not a=rwx - umask\n"
                  "  " LINKED ("-p", "-p, --parents") "\n");
  CHECK_CONTAINS (mk_out, "  " LINKED ("-v", "-v, --verbose") "\n");
  CHECK_CONTAINS (mk_out, "  " LINKED ("-Z", "-Z") "\n");
  CHECK_CONTAINS (mk_out, "      " LINKED ("--context", "--context[=CTX]") "\n");
  /* --help and --version link to the single-node manual page */
  CHECK_CONTAINS (mk_out, "      \033]8;;https://www.gnu.org/software/coreutils/"
                  "mkdir#mkdir--help\033\\\033[1m--help\033[0m\033]8;;\033\\\n"
                  "         display this help and exit\n");
  CHECK_CONTAINS (mk_out, "      \033]8;;https://www.gnu.org/software/coreutils/"
                  "mkdir#mkdir--version\033\\\033[1m--version\033[0m"
                  "\033]8;;\033\\\n");
  CHECK_CONTAINS (mk_out, "\nReport bugs to: bug-coreutils@gnu.org\n");
}

TEST (usage_help_dumb_or_empty_term_is_plain)
{
  int rc;
  setenv ("TERM", "dumb", 1);
  RUN_CAPTURED (rc, (usage (0), 99));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
  setenv ("TERM", "", 1);
  RUN_CAPTURED (rc, (usage (0), 99));
  CHECK_STR (mk_out, HELP ("mkdir"));
}

/* ---------- --help / --version through main ---------- */

TEST (main_help_option)
{
  unsetenv ("TERM");
  CHECK_INT (MK ("--help"), 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
  CHECK_STR (mk_err, "");
  /* unambiguous abbreviations */
  CHECK_INT (MK ("--he"), 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
  CHECK_INT (MK ("--h"), 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
  mk_argv0 = "/usr/local/bin/mkdir";
  CHECK_INT (MK ("--help"), 0);
  CHECK_STR (mk_out, HELP ("/usr/local/bin/mkdir"));
}

TEST (main_help_stops_processing)
{
  unsetenv ("TERM");
  /* operands and later options are ignored, nothing is created */
  CHECK_INT (MK ("-v", "a", "--help", "b", "-x"), 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
  CHECK_STR (mk_err, "");
  CHECK (!exists ("a") && !exists ("b"));
  /* first of --help/--version wins */
  CHECK_INT (MK ("--help", "--version"), 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
  CHECK_INT (MK ("--version", "--help"), 0);
  CHECK_STR (mk_out, VERSION_TEXT);
  /* an earlier bad option wins over --help */
  CHECK_INT (MK ("-x", "--help"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: invalid option -- 'x'\n" TRY ("mkdir"));
  /* an invalid -m before --help is not evaluated yet */
  CHECK_INT (MK ("-m", "bogus", "--help"), 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
}

TEST (main_help_with_arguments_is_rejected)
{
  CHECK_INT (MK ("--help=x"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: option '--help' doesn't allow an argument\n"
             TRY ("mkdir"));
  CHECK_INT (MK ("--version=1"), 1);
  CHECK_STR (mk_err, "mkdir: option '--version' doesn't allow an argument\n"
             TRY ("mkdir"));
}

TEST (main_version_option)
{
  CHECK_INT (MK ("--version"), 0);
  CHECK_STR (mk_out, VERSION_TEXT);
  CHECK_STR (mk_err, "");
  CHECK_INT (MK ("--vers", "x"), 0);
  CHECK_STR (mk_out, VERSION_TEXT);
  CHECK (!exists ("x"));
  /* the version banner always says "mkdir", whatever argv[0] is */
  mk_argv0 = "/x/gmkdir";
  CHECK_INT (MK ("--version"), 0);
  CHECK_STR (mk_out, VERSION_TEXT);
}

TEST (main_help_and_version_write_errors)
{
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  close (fd);
  mk_stdout = "/dev/full";
  CHECK_INT (MK ("--help"), 1);
  CHECK_STR (mk_err, "mkdir: write error: No space left on device\n");
  CHECK_INT (MK ("--version"), 1);
  CHECK_STR (mk_err, "mkdir: write error: No space left on device\n");
  mk_stdout = "closed";
  CHECK_INT (MK ("--help"), 1);
  CHECK_STR (mk_err, "mkdir: write error: Bad file descriptor\n");
  CHECK_INT (MK ("--version"), 1);
  CHECK_STR (mk_err, "mkdir: write error: Bad file descriptor\n");
}

/* ---------- oputs_ ---------- */

TEST (oputs_without_term_writes_verbatim)
{
  unsetenv ("TERM");
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -p, --parents\n         desc\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  -p, --parents\n         desc\n");
  CHECK_STR (mk_err, "");
  /* the setting is looked up once per process: a later TERM is ignored */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -a\n"), setenv ("TERM", "xterm", 1),
                     oputs_ ("mkdir", "  -b\n"), 0));
  CHECK_STR (mk_out, "  -a\n  -b\n");
}

TEST (oputs_term_lookup_is_cached)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -a\n"), unsetenv ("TERM"),
                     oputs_ ("mkdir", "  -b\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-a", "-a") "\n  " LINKED ("-b", "-b") "\n");
}

TEST (oputs_short_and_long_option)
{
  setenv ("TERM", "vt100", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -m, --mode=MODE\n         set mode\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-m", "-m, --mode=MODE") "\n         set mode\n");
}

TEST (oputs_single_space_description_on_same_line)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* two spaces end the option text; one space after a short option followed
     by a non-option word also ends it (single-spaced translations) */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -v  verbose\n"),
                     oputs_ ("mkdir", "  -v, --verbose print\n"),
                     oputs_ ("mkdir", "  -x"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out,
             "  " LINKED ("-v", "-v") "  verbose\n"
             "  " LINKED ("-v", "-v, --verbose") " print\n"
             "  " LINKED ("-x", "-x"));
}

/* The loop that ends the highlighted text stops at a TAB, but the anchor
   (strcspn ",=[ \n") does not, so "-q<TAB>quiet" highlights and links the whole
   line.  Fixed upstream after 9.11 (commit "doc: --help: end the option
   anchor at a TAB").  */
TEST_XFAIL (oputs_tab_separated_description,
            "src/system.h:634: anchor_len = strcspn (option_text, \",=[ \\n\") "
            "does not stop at TAB, so the description is highlighted and linked")
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -q\tquiet\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-q", "-q") "\tquiet\n");
}

/* What 9.11 does output for that line (pins the current behaviour).  */
TEST_GNU_PIN (oputs_tab_separated_description_current_output, "oputs_tab_separated_description")
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -q\tquiet\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-q\tquiet", "-q\tquiet") "\n");
}

TEST (oputs_long_option_keeps_single_spaced_option_words)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* "-a --all" (single space then another option) stays one option text */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -a --all  desc\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-a", "-a --all") "  desc\n");
}

TEST (oputs_dd_syntax_without_dash)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* no '-' at all: the first word is the option (dd's "bs=BYTES") */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  bs=BYTES  read and write\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  \033]8;;" MAN "#mkdirbs\033\\\033[1mbs=BYTES\033[0m"
             "\033]8;;\033\\  read and write\n");
  /* single-spaced: the first word only */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  count=N copy only N blocks\n"), 0));
  CHECK_STR (mk_out, "  \033]8;;" MAN "#mkdircount\033\\\033[1mcount=N\033[0m"
             "\033]8;;\033\\ copy only N blocks\n");
}

TEST (oputs_test_syntax_dash_after_one_word)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* test(1): "STRING1 -eq STRING2": text starts at the first word */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  N1 -eq N2  equal\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  \033]8;;" MAN "#mkdir-eq\033\\\033[1mN1 -eq N2\033[0m"
             "\033]8;;\033\\  equal\n");
  /* a '-' only after two spaces inside the text: treated as dd format */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  a b -c\n"), 0));
  CHECK_STR (mk_out, "  \033]8;;" MAN "#mkdira\033\\\033[1ma\033[0m"
             "\033]8;;\033\\ b -c\n");
}

TEST (oputs_help_and_version_link_single_node_manual)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "      --help\n"),
                     oputs_ ("sha256sum", "      --version\n"),
                     oputs_ ("[", "  -n\n"),
                     oputs_ ("dir", "  -a\n"),
                     oputs_ ("vdir", "  -a\n"),
                     oputs_ ("b2sum", "  -b\n"),
                     oputs_ ("md5sum", "  -b\n"),
                     oputs_ ("sha1sum", "  -b\n"),
                     oputs_ ("sha224sum", "  -b\n"),
                     oputs_ ("sha384sum", "  -b\n"),
                     oputs_ ("sha512sum", "  -b\n"),
                     oputs_ ("sha256sum", "  -b\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out,
    "      \033]8;;https://www.gnu.org/software/coreutils/mkdir#mkdir--help"
    "\033\\\033[1m--help\033[0m\033]8;;\033\\\n"
    "      \033]8;;https://www.gnu.org/software/coreutils/cksum#cksum--version"
    "\033\\\033[1m--version\033[0m\033]8;;\033\\\n"
    "  \033]8;;" MAN "#test-n\033\\\033[1m-n\033[0m\033]8;;\033\\\n"
    "  \033]8;;" MAN "#ls-a\033\\\033[1m-a\033[0m\033]8;;\033\\\n"
    "  \033]8;;" MAN "#ls-a\033\\\033[1m-a\033[0m\033]8;;\033\\\n"
    "  \033]8;;" MAN "#cksum-b\033\\\033[1m-b\033[0m\033]8;;\033\\\n"
    "  \033]8;;" MAN "#cksum-b\033\\\033[1m-b\033[0m\033]8;;\033\\\n"
    "  \033]8;;" MAN "#cksum-b\033\\\033[1m-b\033[0m\033]8;;\033\\\n"
    "  \033]8;;" MAN "#cksum-b\033\\\033[1m-b\033[0m\033]8;;\033\\\n"
    "  \033]8;;" MAN "#cksum-b\033\\\033[1m-b\033[0m\033]8;;\033\\\n"
    "  \033]8;;" MAN "#cksum-b\033\\\033[1m-b\033[0m\033]8;;\033\\\n"
    "  \033]8;;" MAN "#cksum-b\033\\\033[1m-b\033[0m\033]8;;\033\\\n");
}

TEST (oputs_double_dash_in_description_ends_double_space_rule)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* "--" inside the option text switches to the long-option rule: a single
     space followed by a non-'-' word ends the option text */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -Z, --context desc\n"),
                     oputs_ ("mkdir", "  -Z, --context --x\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-Z", "-Z, --context") " desc\n"
             "  " LINKED ("-Z", "-Z, --context --x") "\n");
}

/* ---------- emit_mandatory_arg_note ---------- */

TEST (emit_mandatory_arg_note_text)
{
  int rc;
  RUN_CAPTURED (rc, (emit_mandatory_arg_note (), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "\nMandatory arguments to long options are mandatory "
             "for short options too.\n");
  CHECK_STR (mk_err, "");
}

/* ---------- emit_ancillary_info ---------- */

#define ANC_HEAD                                                           \
  "\nReport bugs to: bug-coreutils@gnu.org\n"                              \
  "GNU coreutils home page: <https://www.gnu.org/software/coreutils/>\n"   \
  "General help using GNU software: <https://www.gnu.org/gethelp/>\n"
#define ANC_TP "Report any translation bugs to <https://translationproject.org/team/>\n"

TEST (emit_ancillary_info_mkdir)
{
  int rc;
  RUN_CAPTURED (rc, (setlocale (LC_ALL, "C"), emit_ancillary_info ("mkdir"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/mkdir>\n"
             "or available locally via: info '(coreutils) mkdir invocation'\n");
  CHECK_STR (mk_err, "");
}

TEST (emit_ancillary_info_mapped_programs)
{
  int rc;
  RUN_CAPTURED (rc, (emit_ancillary_info ("["), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/test>\n"
             "or available locally via: info '(coreutils) test invocation'\n");
  RUN_CAPTURED (rc, (emit_ancillary_info ("coreutils"), 0));
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/coreutils>\n"
             "or available locally via: info '(coreutils) Multi-call invocation'\n");
  static char const *const sha[] = { "sha224sum", "sha256sum", "sha384sum",
                                     "sha512sum" };
  for (int i = 0; i < 4; i++)
    {
      char want[512];
      snprintf (want, sizeof want, ANC_HEAD ANC_TP
                "Full documentation <https://www.gnu.org/software/coreutils/%s>\n"
                "or available locally via: info '(coreutils) sha2 utilities'\n",
                sha[i]);
      RUN_CAPTURED (rc, (emit_ancillary_info (sha[i]), 0));
      CHECK_STR (mk_out, want);
    }
  /* not in the map: "<name> invocation"; matching is exact */
  RUN_CAPTURED (rc, (emit_ancillary_info ("sha1sum"), 0));
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/sha1sum>\n"
             "or available locally via: info '(coreutils) sha1sum invocation'\n");
  RUN_CAPTURED (rc, (emit_ancillary_info ("[["), 0));
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/[[>\n"
             "or available locally via: info '(coreutils) [[ invocation'\n");
  RUN_CAPTURED (rc, (emit_ancillary_info (""), 0));
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/>\n"
             "or available locally via: info '(coreutils)  invocation'\n");
}

/* An English LC_MESSAGES locale: a copy of C.utf8 named en_US.UTF-8 under a
   private LOCPATH (the image has no English locale installed).  */
static bool
make_english_locale (void)
{
  char cwd[4096], dir[4200], cmd[8600];
  if (!getcwd (cwd, sizeof cwd))
    return false;
  snprintf (dir, sizeof dir, "%s/loc", cwd);
  snprintf (cmd, sizeof cmd,
            "mkdir -p %s && cp -r /usr/lib/locale/C.utf8 %s/en_US.UTF-8 2>/dev/null",
            dir, dir);
  if (system (cmd) != 0)
    return false;
  setenv ("LOCPATH", dir, 1);
  return true;
}

TEST (emit_ancillary_info_english_locale_omits_translation_line)
{
  if (!make_english_locale ())
    SKIP ("cannot copy /usr/lib/locale/C.utf8");
  if (!setlocale (LC_MESSAGES, "en_US.UTF-8"))
    SKIP ("setlocale en_US.UTF-8 via LOCPATH failed");
  int rc;
  RUN_CAPTURED (rc, (emit_ancillary_info ("mkdir"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, ANC_HEAD
             "Full documentation <https://www.gnu.org/software/coreutils/mkdir>\n"
             "or available locally via: info '(coreutils) mkdir invocation'\n");
  /* a non-English locale still gets it */
  CHECK (setlocale (LC_MESSAGES, "C.UTF-8"));
  RUN_CAPTURED (rc, (emit_ancillary_info ("mkdir"), 0));
  CHECK_CONTAINS (mk_out, ANC_TP);
  /* and --help through main honours LC_MESSAGES from the environment */
  unsetenv ("TERM");
  mk_locale = NULL;
  unsetenv ("LC_ALL");
  setenv ("LC_MESSAGES", "en_US.UTF-8", 1);
  CHECK_INT (MK ("--help"), 0);
  CHECK (strstr (mk_out, "Report any translation bugs") == NULL);
  CHECK_CONTAINS (mk_out, "General help using GNU software: "
                  "<https://www.gnu.org/gethelp/>\nFull documentation");
}

/* ---------- oputs_ boundaries (added by the mutation-testing pass) ---------- */

TEST (oputs_leading_tab_or_newline_is_indentation)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* strspn (option, " \t\n"): a leading TAB or newline is written before the
     link, not inside it */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "\t-a  desc\n"),
                     oputs_ ("mkdir", "\n  -b  desc\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "\t" LINKED ("-a", "-a") "  desc\n"
             "\n  " LINKED ("-b", "-b") "  desc\n");
}

TEST (oputs_three_words_before_dash_is_dd_format)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* the space count stops at 2: "a b c -d" is dd format like "a b -c" */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  a b c -d\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  \033]8;;" MAN "#mkdira\033\\\033[1ma\033[0m"
             "\033]8;;\033\\ b c -d\n");
}

TEST (oputs_single_dash_keeps_double_space_rule)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* only "--" switches to the long-option rule; after "-a, -b" a single
     space does not end the option text */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -a, -b desc\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-a", "-a, -b desc") "\n");
}

TEST (oputs_tab_after_anchor_ends_option_text)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* a TAB in the highlight loop always ends the option text, even when the
     next character is not a space and the double-space rule applies */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -m, -x\tdesc\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-m", "-m, -x") "\tdesc\n");
}

TEST (oputs_help_version_link_needs_full_prefix)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* the single-node link needs all of "--help" / "--version" as a prefix */
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "      --hello\n"),
                     oputs_ ("mkdir", "      --versiox\n"),
                     oputs_ ("mkdir", "      --helpful\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out,
    "      " LINKED ("--hello", "--hello") "\n"
    "      " LINKED ("--versiox", "--versiox") "\n"
    "      \033]8;;https://www.gnu.org/software/coreutils/mkdir#mkdir--helpful"
    "\033\\\033[1m--helpful\033[0m\033]8;;\033\\\n");
}

TEST (emit_ancillary_info_locale_named_en_is_not_english)
{
  /* only an "en_" prefix suppresses the translation line: a locale named
     plain "en" still gets it */
  char cwd[4096], dir[4200], cmd[8600];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (dir, sizeof dir, "%s/loc", cwd);
  snprintf (cmd, sizeof cmd,
            "mkdir -p %s && cp -r /usr/lib/locale/C.utf8 %s/en 2>/dev/null",
            dir, dir);
  if (system (cmd) != 0)
    SKIP ("cannot copy /usr/lib/locale/C.utf8");
  setenv ("LOCPATH", dir, 1);
  if (!setlocale (LC_MESSAGES, "en"))
    SKIP ("setlocale en via LOCPATH failed");
  CHECK_STR (setlocale (LC_MESSAGES, NULL), "en");
  int rc;
  RUN_CAPTURED (rc, (emit_ancillary_info ("mkdir"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/mkdir>\n"
             "or available locally via: info '(coreutils) mkdir invocation'\n");
}
