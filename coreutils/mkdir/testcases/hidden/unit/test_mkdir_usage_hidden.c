/* Hidden dual of visible/unit/test_mkdir_usage.c: usage, the system.h help
   helpers (oputs_, emit_mandatory_arg_note, emit_ancillary_info), and
   --help / --version through mkdir_main, with different program names, exit
   statuses, TERM values, option texts and locales.  The help and version
   texts themselves are fixed by GNU mkdir 9.11.  */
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

/* The complete --help text of GNU mkdir 9.11 for program name P (C locale, TERM
   unset), the --version text, the try-help line and oputs_'s markup.  */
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

/* Markup oputs_ emits for PROGRAM's (already URL-mapped) option text OPT.  */
#define LINKED_P(prog, anchor, opt) \
  "\033]8;;" MAN "#" prog anchor "\033\\\033[1m" opt "\033[0m\033]8;;\033\\"
#define SINGLE_NODE(prog, anchor, opt)                                     \
  "\033]8;;https://www.gnu.org/software/coreutils/" prog "#" prog anchor   \
  "\033\\\033[1m" opt "\033[0m\033]8;;\033\\"

/* ---------- usage ---------- */

TEST (usage_success_prints_full_help_and_exits_0)
{
  unsetenv ("TERM");
  int rc;
  RUN_CAPTURED (rc, (set_program_name ("./mkdir"), usage (EXIT_SUCCESS), 42));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_err, "");
  CHECK_STR (mk_out, HELP ("./mkdir"));
}

TEST (usage_failure_prints_try_help_only)
{
  unsetenv ("TERM");
  int rc;
  RUN_CAPTURED (rc, (set_program_name ("bin/mkdir"), usage (EXIT_FAILURE), 42));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, TRY ("bin/mkdir"));
}

TEST (usage_any_nonzero_status_is_the_exit_status)
{
  int rc;
  RUN_CAPTURED (rc, (usage (4), 42));
  CHECK_INT (rc, 4);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, TRY ("mkdir"));
  RUN_CAPTURED (rc, (usage (255), 42));
  CHECK_INT (rc, 255);
  CHECK_STR (mk_err, TRY ("mkdir"));
  RUN_CAPTURED (rc, (usage (-3), 42));
  CHECK_INT (rc, 253);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, TRY ("mkdir"));
  /* 256 is not EXIT_SUCCESS: the try-help branch, then exit truncates to 0 */
  RUN_CAPTURED (rc, (usage (256), 42));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, TRY ("mkdir"));
}

TEST (usage_exits_never_returns)
{
  CHECK_EXITS (2, (capture (stderr, "e2"), usage (2)));
  CHECK_EXITS (0, (capture (stdout, "o0"), usage (EXIT_SUCCESS)));
  CHECK_EXITS (126, (capture (stderr, "e126"), usage (126)));
}

TEST (usage_uses_program_name_everywhere)
{
  unsetenv ("TERM");
  int rc;
  RUN_CAPTURED (rc, (set_program_name ("/usr/local/libexec/mk2"), usage (0), 42));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, HELP ("/usr/local/libexec/mk2"));
  RUN_CAPTURED (rc, (set_program_name ("zz"), usage (7), 42));
  CHECK_INT (rc, 7);
  CHECK_STR (mk_err, TRY ("zz"));
}

TEST (usage_help_with_term_has_hyperlinks_and_bold)
{
  setenv ("TERM", "xterm-256color", 1);
  int rc;
  RUN_CAPTURED (rc, (usage (0), 42));
  CHECK_INT (rc, 0);
  CHECK_CONTAINS (mk_out, "  " LINKED ("-p", "-p, --parents") "\n"
                  "         no error if existing, make parent directories as needed,\n"
                  "         with their file modes unaffected by any -m option\n"
                  "  " LINKED ("-v", "-v, --verbose") "\n"
                  "         print a message for each created directory\n"
                  "  " LINKED ("-Z", "-Z") "\n");
  CHECK_CONTAINS (mk_out, "Usage: mkdir [OPTION]... DIRECTORY...\n"
                  "Create the DIRECTORY(ies), if they do not already exist.\n\n"
                  "Mandatory arguments to long options are mandatory for short "
                  "options too.\n");
  CHECK_CONTAINS (mk_out, "  " LINKED ("-m", "-m, --mode=MODE") "\n"
                  "         set file mode (as in chmod), not a=rwx - umask\n");
  CHECK_CONTAINS (mk_out, "      " LINKED ("--context", "--context[=CTX]") "\n"
                  "         like -Z, or if CTX is specified then set the\n");
  CHECK_CONTAINS (mk_out, "      " SINGLE_NODE ("mkdir", "--version", "--version")
                  "\n         output version information and exit\n");
  CHECK_CONTAINS (mk_out, "      " SINGLE_NODE ("mkdir", "--help", "--help") "\n");
  CHECK_CONTAINS (mk_out, "or available locally via: info '(coreutils) mkdir invocation'\n");
  CHECK_CONTAINS (mk_out, "\nReport bugs to: bug-coreutils@gnu.org\n");
}

TEST (usage_help_dumb_or_empty_term_is_plain)
{
  int rc;
  setenv ("TERM", "", 1);
  RUN_CAPTURED (rc, (set_program_name ("mk"), usage (0), 42));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, HELP ("mk"));
  setenv ("TERM", "dumb", 1);
  RUN_CAPTURED (rc, (set_program_name ("mk3"), usage (0), 42));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, HELP ("mk3"));
}

/* ---------- --help / --version through main ---------- */

TEST (main_help_option)
{
  unsetenv ("TERM");
  CHECK_INT (MK ("--hel"), 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
  CHECK_STR (mk_err, "");
  CHECK_INT (MK ("--help", "--help"), 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
  CHECK_INT (MK ("-p", "--h"), 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
  mk_argv0 = "/bin/mkdir";
  CHECK_INT (MK ("--he"), 0);
  CHECK_STR (mk_out, HELP ("/bin/mkdir"));
}

TEST (main_help_stops_processing)
{
  unsetenv ("TERM");
  CHECK_INT (MK ("-p", "x/y", "--help", "z", "--bogus"), 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
  CHECK_STR (mk_err, "");
  CHECK (!exists ("x") && !exists ("z"));
  CHECK_INT (MK ("--help", "-q"), 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
  CHECK_STR (mk_err, "");
  CHECK_INT (MK ("--version", "--bogus"), 0);
  CHECK_STR (mk_out, VERSION_TEXT);
  CHECK_INT (MK ("--bogus", "--version"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: unrecognized option '--bogus'\n" TRY ("mkdir"));
  CHECK_INT (MK ("--mode=nope", "--help", "w"), 0);
  CHECK_STR (mk_out, HELP ("mkdir"));
  CHECK (!exists ("w"));
}

TEST (main_help_with_arguments_is_rejected)
{
  CHECK_INT (MK ("--he=1"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: option '--help' doesn't allow an argument\n"
             TRY ("mkdir"));
  CHECK_INT (MK ("--vers=", "d"), 1);
  CHECK_STR (mk_err, "mkdir: option '--version' doesn't allow an argument\n"
             TRY ("mkdir"));
  CHECK (!exists ("d"));
}

TEST (main_version_option)
{
  CHECK_INT (MK ("--versi", "q"), 0);
  CHECK_STR (mk_out, VERSION_TEXT);
  CHECK_STR (mk_err, "");
  CHECK (!exists ("q"));
  CHECK_INT (MK ("-v", "--version"), 0);
  CHECK_STR (mk_out, VERSION_TEXT);
  mk_argv0 = "/opt/mk";
  CHECK_INT (MK ("--version"), 0);
  CHECK_STR (mk_out, VERSION_TEXT);
}

TEST (main_help_and_version_write_errors)
{
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  close (fd);
  mk_stdout = "closed";
  CHECK_INT (MK ("--vers"), 1);
  CHECK_STR (mk_err, "mkdir: write error: Bad file descriptor\n");
  CHECK_INT (MK ("--he"), 1);
  CHECK_STR (mk_err, "mkdir: write error: Bad file descriptor\n");
  mk_stdout = "/dev/full";
  CHECK_INT (MK ("--version"), 1);
  CHECK_STR (mk_err, "mkdir: write error: No space left on device\n");
  CHECK_INT (MK ("--help", "x"), 1);
  CHECK_STR (mk_err, "mkdir: write error: No space left on device\n");
  CHECK (!exists ("x"));
}

/* ---------- oputs_ ---------- */

TEST (oputs_without_term_writes_verbatim)
{
  unsetenv ("TERM");
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -v, --verbose\n         print it\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  -v, --verbose\n         print it\n");
  CHECK_STR (mk_err, "");
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -x\n"), setenv ("TERM", "vt220", 1),
                     oputs_ ("mkdir", "  -y\n"), 0));
  CHECK_STR (mk_out, "  -x\n  -y\n");
}

TEST (oputs_term_lookup_is_cached)
{
  setenv ("TERM", "vt220", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -c\n"), setenv ("TERM", "dumb", 1),
                     oputs_ ("mkdir", "  -d\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-c", "-c") "\n  " LINKED ("-d", "-d") "\n");
}

TEST (oputs_short_and_long_option)
{
  setenv ("TERM", "screen", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -p, --parents\n         make parents\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-p", "-p, --parents") "\n         make parents\n");
}

TEST (oputs_single_space_description_on_same_line)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -z  zed\n"),
                     oputs_ ("mkdir", "  -p, --parents make\n"),
                     oputs_ ("mkdir", "  -y"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out,
             "  " LINKED ("-z", "-z") "  zed\n"
             "  " LINKED ("-p", "-p, --parents") " make\n"
             "  " LINKED ("-y", "-y"));
}

/* Same upstream bug as the visible test: the anchor does not stop at TAB.  */
TEST_XFAIL (oputs_tab_separated_description,
            "src/system.h:634: anchor_len = strcspn (option_text, \",=[ \\n\") "
            "does not stop at TAB, so the description is highlighted and linked")
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -w\twide\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-w", "-w") "\twide\n");
}

TEST_GNU_PIN (oputs_tab_separated_description_current_output, "oputs_tab_separated_description")
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -w\twide\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-w\twide", "-w\twide") "\n");
}

TEST (oputs_long_option_keeps_single_spaced_option_words)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -b --bee  buzz\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-b", "-b --bee") "  buzz\n");
}

TEST (oputs_dd_syntax_without_dash)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  if=FILE  read from FILE\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("if", "if=FILE") "  read from FILE\n");
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  of=FILE write to FILE\n"), 0));
  CHECK_STR (mk_out, "  " LINKED ("of", "of=FILE") " write to FILE\n");
}

TEST (oputs_test_syntax_dash_after_one_word)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  S1 -ne S2  not equal\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-ne", "S1 -ne S2") "  not equal\n");
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  x y -z\n"), 0));
  CHECK_STR (mk_out, "  " LINKED ("x", "x") " y -z\n");
}

TEST (oputs_help_and_version_link_single_node_manual)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("dir", "      --help\n"),
                     oputs_ ("sha384sum", "      --version\n"),
                     oputs_ ("cp", "      --version\n"),
                     oputs_ ("[", "  -e\n"),
                     oputs_ ("vdir", "  -R\n"),
                     oputs_ ("dir", "  -l\n"),
                     oputs_ ("md5sum", "  -c\n"),
                     oputs_ ("b2sum", "  -l\n"),
                     oputs_ ("sha1sum", "  -t\n"),
                     oputs_ ("sha512sum", "  -z\n"),
                     oputs_ ("sha224sum", "  -w\n"),
                     oputs_ ("sha256sum", "  --tag\n"),
                     oputs_ ("rmdir", "  -p\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out,
    "      " SINGLE_NODE ("ls", "--help", "--help") "\n"
    "      " SINGLE_NODE ("cksum", "--version", "--version") "\n"
    "      " SINGLE_NODE ("cp", "--version", "--version") "\n"
    "  " LINKED_P ("test", "-e", "-e") "\n"
    "  " LINKED_P ("ls", "-R", "-R") "\n"
    "  " LINKED_P ("ls", "-l", "-l") "\n"
    "  " LINKED_P ("cksum", "-c", "-c") "\n"
    "  " LINKED_P ("cksum", "-l", "-l") "\n"
    "  " LINKED_P ("cksum", "-t", "-t") "\n"
    "  " LINKED_P ("cksum", "-z", "-z") "\n"
    "  " LINKED_P ("cksum", "-w", "-w") "\n"
    "  " LINKED_P ("cksum", "--tag", "--tag") "\n"
    "  " LINKED_P ("rmdir", "-p", "-p") "\n");
}

TEST (oputs_double_dash_in_description_ends_double_space_rule)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -m, --mode desc\n"),
                     oputs_ ("mkdir", "  -m, --mode --y\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-m", "-m, --mode") " desc\n"
             "  " LINKED ("-m", "-m, --mode --y") "\n");
}

/* ---------- emit_mandatory_arg_note ---------- */

TEST (emit_mandatory_arg_note_text)
{
  int rc;
  RUN_CAPTURED (rc, (emit_mandatory_arg_note (), emit_mandatory_arg_note (), 3));
  CHECK_INT (rc, 3);
  CHECK_STR (mk_out, "\nMandatory arguments to long options are mandatory "
             "for short options too.\n"
             "\nMandatory arguments to long options are mandatory "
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
  RUN_CAPTURED (rc, (setlocale (LC_ALL, "C"), emit_ancillary_info ("rmdir"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/rmdir>\n"
             "or available locally via: info '(coreutils) rmdir invocation'\n");
  CHECK_STR (mk_err, "");
}

TEST (emit_ancillary_info_mapped_programs)
{
  int rc;
  static char const *const sha[] = { "sha512sum", "sha384sum", "sha256sum",
                                     "sha224sum" };
  for (int i = 0; i < 4; i++)
    {
      char want[512];
      snprintf (want, sizeof want, ANC_HEAD ANC_TP
                "Full documentation <https://www.gnu.org/software/coreutils/%s>\n"
                "or available locally via: info '(coreutils) sha2 utilities'\n",
                sha[i]);
      RUN_CAPTURED (rc, (emit_ancillary_info (sha[i]), 0));
      CHECK_INT (rc, 0);
      CHECK_STR (mk_out, want);
    }
  RUN_CAPTURED (rc, (emit_ancillary_info ("coreutils"), 0));
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/coreutils>\n"
             "or available locally via: info '(coreutils) Multi-call invocation'\n");
  RUN_CAPTURED (rc, (emit_ancillary_info ("["), 0));
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/test>\n"
             "or available locally via: info '(coreutils) test invocation'\n");
  /* not in the map (exact matching): "<name> invocation" */
  RUN_CAPTURED (rc, (emit_ancillary_info ("md5sum"), 0));
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/md5sum>\n"
             "or available locally via: info '(coreutils) md5sum invocation'\n");
  RUN_CAPTURED (rc, (emit_ancillary_info ("sha256"), 0));
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/sha256>\n"
             "or available locally via: info '(coreutils) sha256 invocation'\n");
  RUN_CAPTURED (rc, (emit_ancillary_info ("]"), 0));
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/]>\n"
             "or available locally via: info '(coreutils) ] invocation'\n");
  RUN_CAPTURED (rc, (emit_ancillary_info ("Coreutils"), 0));
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/Coreutils>\n"
             "or available locally via: info '(coreutils) Coreutils invocation'\n");
}

/* An English LC_MESSAGES locale: a copy of C.utf8 under a private LOCPATH.  */
static bool
make_locale_copy (char const *name)
{
  char cwd[4096], dir[4200], cmd[8800];
  if (!getcwd (cwd, sizeof cwd))
    return false;
  snprintf (dir, sizeof dir, "%s/locales", cwd);
  snprintf (cmd, sizeof cmd,
            "mkdir -p %s && cp -r /usr/lib/locale/C.utf8 %s/%s 2>/dev/null",
            dir, dir, name);
  if (system (cmd) != 0)
    return false;
  setenv ("LOCPATH", dir, 1);
  return true;
}

TEST (emit_ancillary_info_english_locale_omits_translation_line)
{
  if (!make_locale_copy ("en_GB.UTF-8"))
    SKIP ("cannot copy /usr/lib/locale/C.utf8");
  if (!setlocale (LC_MESSAGES, "en_GB.UTF-8"))
    SKIP ("setlocale en_GB.UTF-8 via LOCPATH failed");
  int rc;
  RUN_CAPTURED (rc, (emit_ancillary_info ("rmdir"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, ANC_HEAD
             "Full documentation <https://www.gnu.org/software/coreutils/rmdir>\n"
             "or available locally via: info '(coreutils) rmdir invocation'\n");
  CHECK (setlocale (LC_MESSAGES, "C"));
  RUN_CAPTURED (rc, (emit_ancillary_info ("rmdir"), 0));
  CHECK_CONTAINS (mk_out, ANC_TP);
  unsetenv ("TERM");
  mk_locale = NULL;
  unsetenv ("LC_ALL");
  unsetenv ("LC_MESSAGES");
  setenv ("LANG", "en_GB.UTF-8", 1);
  CHECK_INT (MK ("--help"), 0);
  CHECK (strstr (mk_out, "Report any translation bugs") == NULL);
  CHECK_CONTAINS (mk_out, "General help using GNU software: "
                  "<https://www.gnu.org/gethelp/>\nFull documentation");
}

/* ---------- oputs_ boundaries ---------- */

TEST (oputs_leading_tab_or_newline_is_indentation)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "\t\t-c  desc\n"),
                     oputs_ ("mkdir", "\n\t-d  x\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "\t\t" LINKED ("-c", "-c") "  desc\n"
             "\n\t" LINKED ("-d", "-d") "  x\n");
}

TEST (oputs_three_words_before_dash_is_dd_format)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  p q r s -t\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("p", "p") " q r s -t\n");
}

TEST (oputs_single_dash_keeps_double_space_rule)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -c, -d text here\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-c", "-c, -d text here") "\n");
}

TEST (oputs_tab_after_anchor_ends_option_text)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "  -n, -o\tdesc two\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "  " LINKED ("-n", "-n, -o") "\tdesc two\n");
}

TEST (oputs_help_version_link_needs_full_prefix)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mkdir", "      --hel\n"),
                     oputs_ ("mkdir", "      --versio\n"),
                     oputs_ ("mkdir", "      --versions\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out,
    "      " LINKED ("--hel", "--hel") "\n"
    "      " LINKED ("--versio", "--versio") "\n"
    "      " SINGLE_NODE ("mkdir", "--versions", "--versions") "\n");
}

TEST (emit_ancillary_info_locale_named_en_is_not_english)
{
  /* only an "en_" prefix suppresses the translation line */
  if (!make_locale_copy ("english"))
    SKIP ("cannot copy /usr/lib/locale/C.utf8");
  if (!setlocale (LC_MESSAGES, "english"))
    SKIP ("setlocale english via LOCPATH failed");
  CHECK_STR (setlocale (LC_MESSAGES, NULL), "english");
  int rc;
  RUN_CAPTURED (rc, (emit_ancillary_info ("rmdir"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/rmdir>\n"
             "or available locally via: info '(coreutils) rmdir invocation'\n");
}
