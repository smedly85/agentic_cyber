/* mv.c: usage, the system.h help helpers it uses (oputs_,
   emit_mandatory_arg_note, emit_update_parameters_note,
   emit_backup_suffix_note, emit_ancillary_info), and --help / --version
   through mv_main.  */
#define main mv_main
#include "mv.c"
#undef main
#include "unit.h"
#include "test_mv_util.h"

SIGNATURE (usage, void, int);
SIGNATURE (mv_main, int, int, char **);
SIGNATURE (oputs_, void, char const *, char const *);
SIGNATURE (emit_mandatory_arg_note, void, void);
SIGNATURE (emit_update_parameters_note, void, void);
SIGNATURE (emit_backup_suffix_note, void, void);
SIGNATURE (emit_ancillary_info, void, char const *);

#define UPDATE_NOTE                                                        \
  "\n"                                                                     \
  "UPDATE controls which existing files in the destination are replaced.\n" \
  "'all' is the default operation when an --update option is not specified,\n" \
  "and results in all existing files in the destination being replaced.\n" \
  "'none' is like the --no-clobber option, in that no files in the\n"      \
  "destination are replaced, and skipped files do not induce a failure.\n" \
  "'none-fail' also ensures no files are replaced in the destination,\n"   \
  "but any skipped files are diagnosed and induce a failure.\n"            \
  "'older' is the default operation when --update is specified, and results\n" \
  "in files being replaced if they're older than the corresponding source file.\n"

#define BACKUP_NOTE                                                        \
  "\n"                                                                     \
  "The backup suffix is '~', unless set with --suffix or SIMPLE_BACKUP_SUFFIX.\n" \
  "The version control method may be selected via the --backup option or through\n" \
  "the VERSION_CONTROL environment variable.  Here are the values:\n"     \
  "\n"                                                                     \
  "  none, off       never make backups (even if --backup is given)\n"    \
  "  numbered, t     make numbered backups\n"                              \
  "  existing, nil   numbered if numbered backups exist, simple otherwise\n" \
  "  simple, never   always make simple backups\n"

#define MANDATORY_NOTE \
  "\nMandatory arguments to long options are mandatory for short options too.\n"

#define ANC_HEAD                                                           \
  "\nReport bugs to: bug-coreutils@gnu.org\n"                              \
  "GNU coreutils home page: <https://www.gnu.org/software/coreutils/>\n"   \
  "General help using GNU software: <https://www.gnu.org/gethelp/>\n"
#define ANC_TP "Report any translation bugs to <https://translationproject.org/team/>\n"
#define ANC_MV                                                             \
  "Full documentation <https://www.gnu.org/software/coreutils/mv>\n"       \
  "or available locally via: info '(coreutils) mv invocation'\n"

/* The complete --help text of GNU mv 9.11 for program name P, in the C
   locale with TERM unset (no hyperlinks or bold); checked byte for byte
   against /opt/gnu/bin/mv --help.  */
#define HELP_OPTIONS                                                       \
  "Rename SOURCE to DEST, or move SOURCE(s) to DIRECTORY.\n"               \
  MANDATORY_NOTE                                                           \
  "      --backup[=CONTROL]\n"                                             \
  "         make a backup of each existing destination file\n"             \
  "  -b\n"                                                                 \
  "         like --backup but does not accept an argument\n"               \
  "      --debug\n"                                                        \
  "         explain how a file is copied.  Implies -v\n"                   \
  "      --exchange\n"                                                     \
  "         exchange source and destination\n"                             \
  "  -f, --force\n"                                                        \
  "         do not prompt before overwriting\n"                            \
  "  -i, --interactive\n"                                                  \
  "         prompt before overwrite\n"                                     \
  "  -n, --no-clobber\n"                                                   \
  "         do not overwrite an existing file\n"                           \
  "If you specify more than one of -i, -f, -n, only the final one takes effect.\n" \
  "      --no-copy\n"                                                      \
  "         do not copy if renaming fails\n"                               \
  "      --strip-trailing-slashes\n"                                       \
  "         remove any trailing slashes from each SOURCE argument\n"       \
  "  -S, --suffix=SUFFIX\n"                                                \
  "         override the usual backup suffix\n"                            \
  "  -t, --target-directory=DIRECTORY\n"                                   \
  "         move all SOURCE arguments into DIRECTORY\n"                    \
  "  -T, --no-target-directory\n"                                          \
  "         treat DEST as a normal file\n"                                 \
  "      --update[=UPDATE]\n"                                              \
  "         control which existing files are updated;\n"                   \
  "         UPDATE={all,none,none-fail,older(default)}\n"                  \
  "  -u\n"                                                                 \
  "         equivalent to --update[=older].  See below\n"                  \
  "  -v, --verbose\n"                                                      \
  "         explain what is being done\n"                                  \
  "  -Z, --context\n"                                                      \
  "         set SELinux security context of destination file to default type\n" \
  "      --help\n"                                                         \
  "         display this help and exit\n"                                  \
  "      --version\n"                                                      \
  "         output version information and exit\n"                         \
  UPDATE_NOTE BACKUP_NOTE ANC_HEAD ANC_TP ANC_MV
#define HELP(p)                                                            \
  "Usage: " p " [OPTION]... [-T] SOURCE DEST\n"                            \
  "  or:  " p " [OPTION]... SOURCE... DIRECTORY\n"                         \
  "  or:  " p " [OPTION]... -t DIRECTORY SOURCE...\n"                      \
  HELP_OPTIONS

#define VERSION_TEXT                                                       \
  "mv (GNU coreutils) 9.11\n"                                              \
  "Copyright (C) 2026 Free Software Foundation, Inc.\n"                    \
  "License GPLv3+: GNU GPL version 3 or later <https://gnu.org/licenses/gpl.html>.\n" \
  "This is free software: you are free to change and redistribute it.\n"   \
  "There is NO WARRANTY, to the extent permitted by law.\n"                \
  "\n"                                                                     \
  "Written by Mike Parker, David MacKenzie, and Jim Meyering.\n"

#define TRYP(p) "Try '" p " --help' for more information.\n"

/* Hyperlink + bold markup oputs_ emits around option text OPT for mv
   (MANUAL_URL and BOLD_MAN_REFS are defined in this build).  */
#define MAN "https://www.gnu.org/software/coreutils/manual/coreutils.html"
#define LINKED_P(prog, anchor, opt) \
  "\033]8;;" MAN "#" prog anchor "\033\\\033[1m" opt "\033[0m\033]8;;\033\\"
#define LINKED(anchor, opt) LINKED_P ("mv", anchor, opt)

/* ---------- usage ---------- */

TEST (usage_success_prints_full_help_and_exits_0)
{
  unsetenv ("TERM");
  int rc;
  RUN_CAPTURED (rc, (usage (EXIT_SUCCESS), 99));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_err, "");
  CHECK_STR (mv_out, HELP ("mv"));
}

TEST (usage_failure_prints_try_help_only)
{
  int rc;
  RUN_CAPTURED (rc, (usage (EXIT_FAILURE), 99));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, TRY);
}

TEST (usage_any_nonzero_status_is_the_exit_status)
{
  int rc;
  RUN_CAPTURED (rc, (usage (2), 99));
  CHECK_INT (rc, 2);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, TRY);
  RUN_CAPTURED (rc, (usage (125), 99));
  CHECK_INT (rc, 125);
  CHECK_STR (mv_err, TRY);
  /* a negative status still selects the try-help branch; exit truncates */
  RUN_CAPTURED (rc, (usage (-1), 99));
  CHECK_INT (rc, 255);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, TRY);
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
  RUN_CAPTURED (rc, (set_program_name ("/opt/bin/gmv"), usage (0), 99));
  CHECK_INT (rc, 0);
  /* program_name in the three Usage lines; PROGRAM_NAME ("mv") in the URLs */
  CHECK_STR (mv_out, HELP ("/opt/bin/gmv"));
  RUN_CAPTURED (rc, (set_program_name ("xmv"), usage (1), 99));
  CHECK_INT (rc, 1);
  CHECK_STR (mv_err, TRYP ("xmv"));
}

TEST (usage_help_with_term_has_hyperlinks_and_bold)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (usage (0), 99));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_err, "");
  /* the plain fputs/printf lines are unchanged, every oputs line linked */
  CHECK_CONTAINS (mv_out,
                  "Usage: mv [OPTION]... [-T] SOURCE DEST\n"
                  "  or:  mv [OPTION]... SOURCE... DIRECTORY\n"
                  "  or:  mv [OPTION]... -t DIRECTORY SOURCE...\n"
                  "Rename SOURCE to DEST, or move SOURCE(s) to DIRECTORY.\n"
                  MANDATORY_NOTE
                  "      " LINKED ("--backup", "--backup[=CONTROL]") "\n"
                  "         make a backup of each existing destination file\n"
                  "  " LINKED ("-b", "-b") "\n"
                  "         like --backup but does not accept an argument\n"
                  "      " LINKED ("--debug", "--debug") "\n");
  static char const *const linked[] = {
    "      " LINKED ("--exchange", "--exchange") "\n",
    "  " LINKED ("-f", "-f, --force") "\n",
    "  " LINKED ("-i", "-i, --interactive") "\n",
    "  " LINKED ("-n", "-n, --no-clobber") "\n"
    "         do not overwrite an existing file\n"
    "If you specify more than one of -i, -f, -n, only the final one takes effect.\n"
    "      " LINKED ("--no-copy", "--no-copy") "\n",
    "      " LINKED ("--strip-trailing-slashes", "--strip-trailing-slashes") "\n",
    "  " LINKED ("-S", "-S, --suffix=SUFFIX") "\n",
    "  " LINKED ("-t", "-t, --target-directory=DIRECTORY") "\n",
    "  " LINKED ("-T", "-T, --no-target-directory") "\n",
    "      " LINKED ("--update", "--update[=UPDATE]") "\n",
    "  " LINKED ("-u", "-u") "\n",
    "  " LINKED ("-v", "-v, --verbose") "\n",
    "  " LINKED ("-Z", "-Z, --context") "\n",
    /* --help and --version link to the single-node manual page */
    "      \033]8;;https://www.gnu.org/software/coreutils/mv#mv--help\033\\"
    "\033[1m--help\033[0m\033]8;;\033\\\n         display this help and exit\n",
    "      \033]8;;https://www.gnu.org/software/coreutils/mv#mv--version\033\\"
    "\033[1m--version\033[0m\033]8;;\033\\\n",
  };
  for (size_t i = 0; i < sizeof linked / sizeof *linked; i++)
    CHECK_CONTAINS (mv_out, linked[i]);
  /* the notes are never decorated */
  CHECK_CONTAINS (mv_out, "output version information and exit\n"
                  UPDATE_NOTE BACKUP_NOTE ANC_HEAD ANC_TP ANC_MV);
  size_t lo = strlen (mv_out), lt = strlen (ANC_MV);
  CHECK (lo > lt && strcmp (mv_out + lo - lt, ANC_MV) == 0);
}

TEST (usage_help_dumb_or_empty_term_is_plain)
{
  int rc;
  setenv ("TERM", "dumb", 1);
  RUN_CAPTURED (rc, (usage (0), 99));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, HELP ("mv"));
  setenv ("TERM", "", 1);
  RUN_CAPTURED (rc, (usage (0), 99));
  CHECK_STR (mv_out, HELP ("mv"));
}

TEST (usage_failure_ignores_term)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (usage (1), 99));
  CHECK_INT (rc, 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, TRY);
}

/* ---------- --help / --version through main ---------- */

TEST (main_help_option)
{
  unsetenv ("TERM");
  CHECK_INT (MV ("--help"), 0);
  CHECK_STR (mv_out, HELP ("mv"));
  CHECK_STR (mv_err, "");
  /* unambiguous abbreviations ("--h" is unique among mv's long options) */
  CHECK_INT (MV ("--he"), 0);
  CHECK_STR (mv_out, HELP ("mv"));
  CHECK_INT (MV ("--h"), 0);
  CHECK_STR (mv_out, HELP ("mv"));
  mv_argv0 = "/usr/local/bin/mv";
  CHECK_INT (MV ("--help"), 0);
  CHECK_STR (mv_out, HELP ("/usr/local/bin/mv"));
}

TEST (main_help_stops_processing)
{
  unsetenv ("TERM");
  write_file ("a", "A", 0644);
  /* operands and later options are ignored, nothing is moved */
  CHECK_INT (MV ("-v", "a", "--help", "b", "-x"), 0);
  CHECK_STR (mv_out, HELP ("mv"));
  CHECK_STR (mv_err, "");
  CHECK (exists ("a") && !exists ("b"));
  /* first of --help/--version wins */
  CHECK_INT (MV ("--help", "--version"), 0);
  CHECK_STR (mv_out, HELP ("mv"));
  CHECK_INT (MV ("--version", "--help"), 0);
  CHECK_STR (mv_out, VERSION_TEXT);
  /* an earlier bad option wins over --help */
  CHECK_INT (MV ("-x", "--help"), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: invalid option -- 'x'\n" TRY);
  /* option values before --help are not validated yet (XARGMATCH for
     --update runs when parsed: it fails first) */
  CHECK_INT (MV ("--backup=bogus", "-t", "nosuch", "--help"), 0);
  CHECK_STR (mv_out, HELP ("mv"));
  CHECK_INT (MV ("--update=bogus", "--help"), 1);
  CHECK_STR (mv_out, "");
  CHECK_CONTAINS (mv_err, "mv: invalid argument 'bogus' for '--update'\n");
  /* a second -t is diagnosed when parsed, before a later --help */
  CHECK_INT (MV ("-t", "x", "-t", "y", "--help"), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: multiple target directories specified\n");
}

TEST (main_help_with_arguments_is_rejected)
{
  CHECK_INT (MV ("--help=x"), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: option '--help' doesn't allow an argument\n" TRY);
  CHECK_INT (MV ("--version=1"), 1);
  CHECK_STR (mv_err, "mv: option '--version' doesn't allow an argument\n" TRY);
}

TEST (main_version_option)
{
  write_file ("x", "X", 0644);
  CHECK_INT (MV ("--version"), 0);
  CHECK_STR (mv_out, VERSION_TEXT);
  CHECK_STR (mv_err, "");
  CHECK_INT (MV ("--vers", "x", "y"), 0);
  CHECK_STR (mv_out, VERSION_TEXT);
  CHECK (exists ("x") && !exists ("y"));
  CHECK_INT (MV ("--v"), 1);            /* --verbose, --version */
  CHECK_STR (mv_out, "");
  CHECK_CONTAINS (mv_err, "mv: option '--v' is ambiguous; possibilities: "
                  "'--verbose' '--version'\n");
  /* the version banner always says "mv", whatever argv[0] is */
  mv_argv0 = "/x/gmv";
  CHECK_INT (MV ("--version"), 0);
  CHECK_STR (mv_out, VERSION_TEXT);
}

TEST (main_help_and_version_write_errors)
{
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  close (fd);
  mv_stdout = "/dev/full";
  CHECK_INT (MV ("--help"), 1);
  CHECK_STR (mv_err, "mv: write error: No space left on device\n");
  CHECK_INT (MV ("--version"), 1);
  CHECK_STR (mv_err, "mv: write error: No space left on device\n");
  mv_stdout = "closed";
  CHECK_INT (MV ("--help"), 1);
  CHECK_STR (mv_err, "mv: write error: Bad file descriptor\n");
  CHECK_INT (MV ("--version"), 1);
  CHECK_STR (mv_err, "mv: write error: Bad file descriptor\n");
  /* usage (EXIT_FAILURE) writes only to stderr: unaffected */
  mv_stdout = "/dev/full";
  CHECK_INT (MV ("--bogus"), 1);
  CHECK_STR (mv_err, "mv: unrecognized option '--bogus'\n" TRY);
}

TEST (main_help_with_closed_stderr_still_succeeds)
{
  unsetenv ("TERM");
  mv_stderr = "closed";
  CHECK_INT (MV ("--help"), 0);
  CHECK_STR (mv_out, HELP ("mv"));
  /* a usage error with nowhere to report it still exits 1 */
  CHECK_INT (MV ("--bogus"), 1);
  CHECK_STR (mv_out, "");
}

/* ---------- emit_mandatory_arg_note / emit_update_parameters_note /
   emit_backup_suffix_note ---------- */

TEST (emit_mandatory_arg_note_text)
{
  int rc;
  RUN_CAPTURED (rc, (emit_mandatory_arg_note (), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, MANDATORY_NOTE);
  CHECK_STR (mv_err, "");
}

TEST (emit_update_parameters_note_text)
{
  int rc;
  RUN_CAPTURED (rc, (emit_update_parameters_note (), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, UPDATE_NOTE);
  CHECK_STR (mv_err, "");
}

TEST (emit_backup_suffix_note_text)
{
  int rc;
  RUN_CAPTURED (rc, (emit_backup_suffix_note (), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, BACKUP_NOTE);
  CHECK_STR (mv_err, "");
}

TEST (emit_notes_ignore_term_suffix_env_and_program_name)
{
  /* the notes are fixed text: no markup with TERM set, the '~' is not
     SIMPLE_BACKUP_SUFFIX's value, and program_name does not appear */
  setenv ("TERM", "xterm", 1);
  setenv ("SIMPLE_BACKUP_SUFFIX", ".bak", 1);
  setenv ("VERSION_CONTROL", "numbered", 1);
  int rc;
  RUN_CAPTURED (rc, (set_program_name ("other"), emit_mandatory_arg_note (),
                     emit_backup_suffix_note (), emit_update_parameters_note (),
                     0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, MANDATORY_NOTE BACKUP_NOTE UPDATE_NOTE);
  CHECK_STR (mv_err, "");
}

TEST (emit_notes_write_errors_are_deferred)
{
  /* the helpers ignore write errors; the stream error flag records them
     (close_stdout reports it at exit, as main_help_and_version_write_errors
     shows) */
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  close (fd);
  int rc;
  RUN_CAPTURED (rc, (freopen ("/dev/full", "w", stdout),
                     emit_mandatory_arg_note (), emit_update_parameters_note (),
                     emit_backup_suffix_note (), emit_ancillary_info ("mv"),
                     fflush (stdout), ferror (stdout) ? 7 : 0));
  CHECK_INT (rc, 7);
  CHECK_STR (mv_err, "");
}

/* ---------- emit_ancillary_info ---------- */

TEST (emit_ancillary_info_mv)
{
  int rc;
  RUN_CAPTURED (rc, (setlocale (LC_ALL, "C"), emit_ancillary_info ("mv"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, ANC_HEAD ANC_TP ANC_MV);
  CHECK_STR (mv_err, "");
}

TEST (emit_ancillary_info_mapped_programs)
{
  int rc;
  RUN_CAPTURED (rc, (emit_ancillary_info ("["), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/test>\n"
             "or available locally via: info '(coreutils) test invocation'\n");
  RUN_CAPTURED (rc, (emit_ancillary_info ("coreutils"), 0));
  CHECK_STR (mv_out, ANC_HEAD ANC_TP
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
      CHECK_STR (mv_out, want);
    }
  /* not in the map: "<name> invocation"; matching is exact */
  RUN_CAPTURED (rc, (emit_ancillary_info ("sha1sum"), 0));
  CHECK_STR (mv_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/sha1sum>\n"
             "or available locally via: info '(coreutils) sha1sum invocation'\n");
  RUN_CAPTURED (rc, (emit_ancillary_info ("mvx"), 0));
  CHECK_STR (mv_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/mvx>\n"
             "or available locally via: info '(coreutils) mvx invocation'\n");
  RUN_CAPTURED (rc, (emit_ancillary_info (""), 0));
  CHECK_STR (mv_out, ANC_HEAD ANC_TP
             "Full documentation <https://www.gnu.org/software/coreutils/>\n"
             "or available locally via: info '(coreutils)  invocation'\n");
}

/* An LC_MESSAGES locale named NAME: a copy of C.utf8 under a private LOCPATH
   (the image has no English locale installed).  */
static bool
make_locale (char const *name)
{
  char cwd[4096], dir[4200], cmd[8800];
  if (!getcwd (cwd, sizeof cwd))
    return false;
  snprintf (dir, sizeof dir, "%s/loc", cwd);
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
  if (!make_locale ("en_US.UTF-8"))
    SKIP ("cannot copy /usr/lib/locale/C.utf8");
  if (!setlocale (LC_MESSAGES, "en_US.UTF-8"))
    SKIP ("setlocale en_US.UTF-8 via LOCPATH failed");
  int rc;
  RUN_CAPTURED (rc, (emit_ancillary_info ("mv"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, ANC_HEAD ANC_MV);
  /* a non-English locale still gets it */
  CHECK (setlocale (LC_MESSAGES, "C.UTF-8"));
  RUN_CAPTURED (rc, (emit_ancillary_info ("mv"), 0));
  CHECK_STR (mv_out, ANC_HEAD ANC_TP ANC_MV);
  /* and --help through main honours LC_MESSAGES from the environment */
  unsetenv ("TERM");
  mv_locale = NULL;
  unsetenv ("LC_ALL");
  setenv ("LC_MESSAGES", "en_US.UTF-8", 1);
  CHECK_INT (MV ("--help"), 0);
  CHECK (strstr (mv_out, "Report any translation bugs") == NULL);
  CHECK_CONTAINS (mv_out, "General help using GNU software: "
                  "<https://www.gnu.org/gethelp/>\n" ANC_MV);
}

TEST (emit_ancillary_info_locale_named_en_is_not_english)
{
  /* only an "en_" prefix suppresses the translation line */
  if (!make_locale ("en"))
    SKIP ("cannot copy /usr/lib/locale/C.utf8");
  if (!setlocale (LC_MESSAGES, "en"))
    SKIP ("setlocale en via LOCPATH failed");
  CHECK_STR (setlocale (LC_MESSAGES, NULL), "en");
  int rc;
  RUN_CAPTURED (rc, (emit_ancillary_info ("mv"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, ANC_HEAD ANC_TP ANC_MV);
}

/* ---------- oputs_ ---------- */

TEST (oputs_without_term_writes_verbatim)
{
  unsetenv ("TERM");
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mv", "  -v, --verbose\n         desc\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  -v, --verbose\n         desc\n");
  CHECK_STR (mv_err, "");
  /* the setting is looked up once per process: a later TERM is ignored */
  RUN_CAPTURED (rc, (oputs_ ("mv", "  -a\n"), setenv ("TERM", "xterm", 1),
                     oputs_ ("mv", "  -b\n"), 0));
  CHECK_STR (mv_out, "  -a\n  -b\n");
}

TEST (oputs_term_lookup_is_cached)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mv", "  -a\n"), unsetenv ("TERM"),
                     oputs_ ("mv", "  -b\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  " LINKED ("-a", "-a") "\n  " LINKED ("-b", "-b") "\n");
}

TEST (oputs_short_and_long_option)
{
  setenv ("TERM", "vt100", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mv", "  -S, --suffix=SUFFIX\n         over\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  " LINKED ("-S", "-S, --suffix=SUFFIX") "\n         over\n");
}

TEST (oputs_anchor_stops_at_bracket_and_equals)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mv", "      --backup[=CONTROL]\n"),
                     oputs_ ("mv", "  -t, --target-directory=DIR\n"),
                     oputs_ ("mv", "      --update[=UPDATE]\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out,
             "      " LINKED ("--backup", "--backup[=CONTROL]") "\n"
             "  " LINKED ("-t", "-t, --target-directory=DIR") "\n"
             "      " LINKED ("--update", "--update[=UPDATE]") "\n");
}

TEST (oputs_program_selects_anchor_prefix)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("cp", "  -v\n"), oputs_ ("rm", "  -v\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  " LINKED_P ("cp", "-v", "-v") "\n"
             "  " LINKED_P ("rm", "-v", "-v") "\n");
}

TEST (oputs_single_space_description_on_same_line)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* two spaces end the option text; one space after a long option followed
     by a non-option word also ends it (single-spaced translations) */
  RUN_CAPTURED (rc, (oputs_ ("mv", "  -v  verbose\n"),
                     oputs_ ("mv", "  -v, --verbose print\n"),
                     oputs_ ("mv", "  -x"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out,
             "  " LINKED ("-v", "-v") "  verbose\n"
             "  " LINKED ("-v", "-v, --verbose") " print\n"
             "  " LINKED ("-x", "-x"));
}

/* The loop that ends the highlighted text stops at a TAB, but the anchor
   (strcspn ",=[ \n") does not, so "-q<TAB>quiet" highlights and links the
   whole line.  The same system.h bug is documented in mkdir's and cp's unit
   tests; mv's own help text has no TAB, so mv --help is unaffected.  */
TEST_XFAIL (oputs_tab_separated_description,
            "src/system.h:634: anchor_len = strcspn (option_text, \",=[ \\n\") "
            "does not stop at TAB, so the description is highlighted and linked")
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mv", "  -q\tquiet\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  " LINKED ("-q", "-q") "\tquiet\n");
}

/* What 9.11 does output for that line (pins the current behaviour).  */
TEST_GNU_PIN (oputs_tab_separated_description_current_output, "oputs_tab_separated_description")
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mv", "  -q\tquiet\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  " LINKED ("-q\tquiet", "-q\tquiet") "\n");
}

TEST (oputs_long_option_keeps_single_spaced_option_words)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* "-a --all" (single space then another option) stays one option text */
  RUN_CAPTURED (rc, (oputs_ ("mv", "  -a --all  desc\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  " LINKED ("-a", "-a --all") "  desc\n");
}

TEST (oputs_dd_syntax_without_dash)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* no '-' at all: the first word is the option (dd's "bs=BYTES") */
  RUN_CAPTURED (rc, (oputs_ ("mv", "  bs=BYTES  read and write\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  \033]8;;" MAN "#mvbs\033\\\033[1mbs=BYTES\033[0m"
             "\033]8;;\033\\  read and write\n");
  /* single-spaced: the first word only */
  RUN_CAPTURED (rc, (oputs_ ("mv", "  count=N copy only N blocks\n"), 0));
  CHECK_STR (mv_out, "  \033]8;;" MAN "#mvcount\033\\\033[1mcount=N\033[0m"
             "\033]8;;\033\\ copy only N blocks\n");
}

TEST (oputs_test_syntax_dash_after_one_word)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* test(1): "N1 -eq N2": the text starts at the first word */
  RUN_CAPTURED (rc, (oputs_ ("mv", "  N1 -eq N2  equal\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  \033]8;;" MAN "#mv-eq\033\\\033[1mN1 -eq N2\033[0m"
             "\033]8;;\033\\  equal\n");
  /* a '-' only after two spaces inside the text: treated as dd format */
  RUN_CAPTURED (rc, (oputs_ ("mv", "  a b -c\n"), 0));
  CHECK_STR (mv_out, "  \033]8;;" MAN "#mva\033\\\033[1ma\033[0m"
             "\033]8;;\033\\ b -c\n");
}

TEST (oputs_three_words_before_dash_is_dd_format)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  /* the space count stops at 2: "a b c -d" is dd format like "a b -c" */
  RUN_CAPTURED (rc, (oputs_ ("mv", "  a b c -d\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  \033]8;;" MAN "#mva\033\\\033[1ma\033[0m"
             "\033]8;;\033\\ b c -d\n");
}

TEST (oputs_help_and_version_link_single_node_manual)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mv", "      --help\n"),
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
  CHECK_STR (mv_out,
    "      \033]8;;https://www.gnu.org/software/coreutils/mv#mv--help"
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

TEST (oputs_help_version_link_needs_full_prefix)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mv", "      --hello\n"),
                     oputs_ ("mv", "      --versiox\n"),
                     oputs_ ("mv", "      --helpful\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out,
    "      " LINKED ("--hello", "--hello") "\n"
    "      " LINKED ("--versiox", "--versiox") "\n"
    "      \033]8;;https://www.gnu.org/software/coreutils/mv#mv--helpful"
    "\033\\\033[1m--helpful\033[0m\033]8;;\033\\\n");
}

TEST (oputs_double_dash_in_description_ends_double_space_rule)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mv", "  -Z, --context desc\n"),
                     oputs_ ("mv", "  -Z, --context --x\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  " LINKED ("-Z", "-Z, --context") " desc\n"
             "  " LINKED ("-Z", "-Z, --context --x") "\n");
}

TEST (oputs_single_dash_keeps_double_space_rule)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mv", "  -a, -b desc\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  " LINKED ("-a", "-a, -b desc") "\n");
}

TEST (oputs_tab_after_anchor_ends_option_text)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mv", "  -m, -x\tdesc\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "  " LINKED ("-m", "-m, -x") "\tdesc\n");
}

TEST (oputs_leading_tab_or_newline_is_indentation)
{
  setenv ("TERM", "xterm", 1);
  int rc;
  RUN_CAPTURED (rc, (oputs_ ("mv", "\t-a  desc\n"),
                     oputs_ ("mv", "\n  -b  desc\n"), 0));
  CHECK_INT (rc, 0);
  CHECK_STR (mv_out, "\t" LINKED ("-a", "-a") "  desc\n"
             "\n  " LINKED ("-b", "-b") "  desc\n");
}
