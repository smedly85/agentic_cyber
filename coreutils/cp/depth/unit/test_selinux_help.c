/* system.h help-text helpers (via selinux.c): oputs_, emit_mandatory_arg_note,
   emit_update_parameters_note, emit_backup_suffix_note, emit_ancillary_info.  */
#include "selinux.c"
#include "unit.h"

#include <locale.h>

SIGNATURE (oputs_, void, char const *, char const *);
SIGNATURE (emit_mandatory_arg_note, void, void);
SIGNATURE (emit_update_parameters_note, void, void);
SIGNATURE (emit_backup_suffix_note, void, void);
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

/* ================= oputs_ ================= */

TEST (oputs_no_term_plain)
{
  unsetenv ("TERM");
  capture (stdout, "out");
  oputs_ ("cp", "  -a, --archive                same as -dR\n");
  CHECK_STR (stdout_text (), "  -a, --archive                same as -dR\n");
}

TEST (oputs_empty_term_plain)
{
  setenv ("TERM", "", 1);
  capture (stdout, "out");
  oputs_ ("cp", "  -f, --force    x\n");
  CHECK_STR (stdout_text (), "  -f, --force    x\n");
}

TEST (oputs_dumb_term_plain)
{
  setenv ("TERM", "dumb", 1);
  capture (stdout, "out");
  oputs_ ("cp", "  -f, --force    x\n");
  oputs_ ("cp", "plain text without options\n");
  CHECK_STR (stdout_text (), "  -f, --force    x\nplain text without options\n");
}

TEST (oputs_term_lookup_is_cached)
{
  /* The TERM decision is made once per process (static).  */
  setenv ("TERM", "dumb", 1);
  capture (stdout, "out");
  oputs_ ("cp", "  -x  d\n");
  setenv ("TERM", "xterm", 1);
  oputs_ ("cp", "  -y  e\n");
  CHECK_STR (stdout_text (), "  -x  d\n  -y  e\n");
}

TEST (oputs_term_lookup_cached_other_way)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("cp", "  -x  d\n");
  unsetenv ("TERM");
  oputs_ ("cp", "  -y  e\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("cp", "-x") BOLD "-x" UNBOLD LEND "  d\n"
             "  " LINK ("cp", "-y") BOLD "-y" UNBOLD LEND "  e\n");
}

TEST (oputs_markup_short_and_long)
{
  setenv ("TERM", "xterm-256color", 1);
  capture (stdout, "out");
  oputs_ ("cp", "  -a, --archive                same as -dR --preserve=all\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("cp", "-a") BOLD "-a, --archive" UNBOLD LEND
             "                same as -dR --preserve=all\n");
}

TEST (oputs_markup_long_with_argument)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("cp", "      --backup[=CONTROL]       make a backup\n");
  oputs_ ("cp", "  -S, --suffix=SUFFIX          override\n");
  CHECK_STR (stdout_text (),
             "      " LINK ("cp", "--backup") BOLD "--backup[=CONTROL]" UNBOLD LEND
             "       make a backup\n"
             "  " LINK ("cp", "-S") BOLD "-S, --suffix=SUFFIX" UNBOLD LEND
             "          override\n");
}

TEST (oputs_markup_help_and_version_link_to_program_page)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("cp", "      --help        display this help and exit\n");
  oputs_ ("cp", "      --version     output version information and exit\n");
  CHECK_STR (stdout_text (),
             "      \033]8;;" PURL "cp#cp--help\033\\" BOLD "--help" UNBOLD LEND
             "        display this help and exit\n"
             "      \033]8;;" PURL "cp#cp--version\033\\" BOLD "--version" UNBOLD LEND
             "     output version information and exit\n");
}

TEST (oputs_markup_url_program_mapping)
{
  setenv ("TERM", "xterm", 1);
  char const *progs[][2] = {
    { "[", "test" }, { "dir", "ls" }, { "vdir", "ls" }, { "b2sum", "cksum" },
    { "md5sum", "cksum" }, { "sha1sum", "cksum" }, { "sha224sum", "cksum" },
    { "sha256sum", "cksum" }, { "sha384sum", "cksum" }, { "sha512sum", "cksum" },
    { "cp", "cp" }, { "ls", "ls" }, { "test", "test" }, { "", "" },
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
  oputs_ ("cp", "  --helpful  x\n");
  oputs_ ("cp", "  --versions  y\n");
  oputs_ ("cp", "  --hel  z\n");
  CHECK_STR (stdout_text (),
             "  \033]8;;" PURL "cp#cp--helpful\033\\" BOLD "--helpful" UNBOLD LEND "  x\n"
             "  \033]8;;" PURL "cp#cp--versions\033\\" BOLD "--versions" UNBOLD LEND "  y\n"
             "  " LINK ("cp", "--hel") BOLD "--hel" UNBOLD LEND "  z\n");
}

TEST (oputs_markup_option_then_newline_description)
{
  /* -H\n description: highlight stops at the newline.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("cp", "  -H\n         if a command line argument is a symlink\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("cp", "-H") BOLD "-H" UNBOLD LEND
             "\n         if a command line argument is a symlink\n");
}

TEST (oputs_markup_tab_terminates)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("cp", "\t-x, --ex\tdesc here\n");
  CHECK_STR (stdout_text (),
             "\t" LINK ("cp", "-x") BOLD "-x, --ex" UNBOLD LEND "\tdesc here\n");
}

TEST (oputs_markup_single_space_after_long_option_ends)
{
  /* After a long option (double_space cleared), a single space followed by a
     non-'-' ends the highlighted text.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("cp", "  -a, --all --almost-all do not ignore\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("cp", "-a") BOLD "-a, --all --almost-all" UNBOLD LEND
             " do not ignore\n");
}

TEST (oputs_markup_short_option_single_space_continues)
{
  /* With only a short option, a single space does not end the text.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("cp", "  -t DIR  target\n");
  oputs_ ("cp", "  -b\n");
  oputs_ ("cp", "  -k ARG");
  CHECK_STR (stdout_text (),
             "  " LINK ("cp", "-t") BOLD "-t DIR" UNBOLD LEND "  target\n"
             "  " LINK ("cp", "-b") BOLD "-b" UNBOLD LEND "\n"
             "  " LINK ("cp", "-k") BOLD "-k ARG" UNBOLD LEND);
}

TEST (oputs_markup_dd_syntax)
{
  /* No '-' at all: highlight the first word, single space ends it.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("dd", "  bs=BYTES        read and write up to BYTES\n");
  oputs_ ("dd", "  if=FILE read from FILE\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("dd", "bs") BOLD "bs=BYTES" UNBOLD LEND
             "        read and write up to BYTES\n"
             "  " LINK ("dd", "if") BOLD "if=FILE" UNBOLD LEND
             " read from FILE\n");
}

TEST (oputs_markup_dd_syntax_with_later_dash)
{
  /* A '-' far into the description (two or more spaces before it) is not an
     option: fall back to dd-style first-word matching.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("dd", "  of=FILE  write to FILE, e.g. -x\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("dd", "of") BOLD "of=FILE" UNBOLD LEND
             "  write to FILE, e.g. -x\n");
}

TEST (oputs_markup_test_syntax)
{
  /* test(1) style: "FILE1 -ef FILE2": a single space before the '-'.  */
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("test", "  FILE1 -ef FILE2   FILE1 and FILE2 have the same device\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("test", "-ef") BOLD "FILE1 -ef FILE2" UNBOLD LEND
             "   FILE1 and FILE2 have the same device\n");
}

TEST (oputs_markup_no_leading_space)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("cp", "-x");
  CHECK_STR (stdout_text (), LINK ("cp", "-x") BOLD "-x" UNBOLD LEND);
}

TEST (oputs_markup_whitespace_only_and_empty)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("cp", "  \n");
  oputs_ ("cp", "");
  CHECK_STR (stdout_text (),
             "  \n" LINK ("cp", "") BOLD UNBOLD LEND
             LINK ("cp", "") BOLD UNBOLD LEND);
}

TEST (oputs_markup_anchor_stops_at_delimiters)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  oputs_ ("cp", "  --preserve[=ATTR_LIST]  p\n");
  oputs_ ("cp", "  --reflink=WHEN  r\n");
  CHECK_STR (stdout_text (),
             "  " LINK ("cp", "--preserve") BOLD "--preserve[=ATTR_LIST]" UNBOLD LEND "  p\n"
             "  " LINK ("cp", "--reflink") BOLD "--reflink=WHEN" UNBOLD LEND "  r\n");
}

TEST (oputs_markup_does_not_touch_stderr)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  capture (stderr, "err");
  oputs_ ("cp", "  -a  x\n");
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}

/* ================= emit_* notes ================= */

TEST (emit_mandatory_arg_note_text)
{
  capture (stdout, "out");
  emit_mandatory_arg_note ();
  CHECK_STR (stdout_text (),
             "\nMandatory arguments to long options are mandatory for short options too.\n");
}

TEST (emit_update_parameters_note_text)
{
  capture (stdout, "out");
  emit_update_parameters_note ();
  CHECK_STR (stdout_text (),
             "\n"
             "UPDATE controls which existing files in the destination are replaced.\n"
             "'all' is the default operation when an --update option is not specified,\n"
             "and results in all existing files in the destination being replaced.\n"
             "'none' is like the --no-clobber option, in that no files in the\n"
             "destination are replaced, and skipped files do not induce a failure.\n"
             "'none-fail' also ensures no files are replaced in the destination,\n"
             "but any skipped files are diagnosed and induce a failure.\n"
             "'older' is the default operation when --update is specified, and results\n"
             "in files being replaced if they're older than the corresponding source file.\n");
}

TEST (emit_backup_suffix_note_text)
{
  capture (stdout, "out");
  emit_backup_suffix_note ();
  CHECK_STR (stdout_text (),
             "\n"
             "The backup suffix is '~', unless set with --suffix or SIMPLE_BACKUP_SUFFIX.\n"
             "The version control method may be selected via the --backup option or through\n"
             "the VERSION_CONTROL environment variable.  Here are the values:\n"
             "\n"
             "  none, off       never make backups (even if --backup is given)\n"
             "  numbered, t     make numbered backups\n"
             "  existing, nil   numbered if numbered backups exist, simple otherwise\n"
             "  simple, never   always make simple backups\n");
}

TEST (emit_notes_ignore_term_and_stderr)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  capture (stderr, "err");
  emit_mandatory_arg_note ();
  emit_backup_suffix_note ();
  emit_update_parameters_note ();
  char *o = stdout_text ();
  CHECK (strchr (o, '\033') == NULL);   /* no markup */
  CHECK (strncmp (o, "\nMandatory arguments", 20) == 0);
  CHECK (strstr (o, "too.\n\nThe backup suffix is '~'") != NULL);
  CHECK (strstr (o, "simple backups\n\nUPDATE controls") != NULL);
  char const *tail = "if they're older than the corresponding source file.\n";
  size_t n = strlen (o), t = strlen (tail);
  CHECK (n > t && strcmp (o + n - t, tail) == 0);
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}

/* ================= emit_ancillary_info ================= */

#define BUGS \
  "\nReport bugs to: bug-coreutils@gnu.org\n" \
  "GNU coreutils home page: <" PURL ">\n" \
  "General help using GNU software: <https://www.gnu.org/gethelp/>\n"
#define TRANSL "Report any translation bugs to <https://translationproject.org/team/>\n"

TEST (emit_ancillary_info_cp_c_locale)
{
  /* The C locale is not "en_", so the translation-bugs line is printed.  */
  capture (stdout, "out");
  emit_ancillary_info ("cp");
  CHECK_STR (stdout_text (),
             BUGS TRANSL
             "Full documentation <" PURL "cp>\n"
             "or available locally via: info '(coreutils) cp invocation'\n");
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
  /* No en_* locale is installed here; build one from C.utf8's
     LC_MESSAGES under LOCPATH so setlocale (LC_MESSAGES) reports "en_ZZ".  */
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
  emit_ancillary_info ("cp");
  CHECK_STR (stdout_text (),
             BUGS
             "Full documentation <" PURL "cp>\n"
             "or available locally via: info '(coreutils) cp invocation'\n");
}

TEST (emit_ancillary_info_c_utf8_locale_keeps_translation_line)
{
  if (!setlocale (LC_MESSAGES, "C.UTF-8"))
    SKIP ("C.UTF-8 locale unavailable");
  capture (stdout, "out");
  emit_ancillary_info ("cp");
  char *o = stdout_text ();
  CHECK (strstr (o, TRANSL) != NULL);
}

TEST (emit_ancillary_info_no_markup_and_no_stderr)
{
  setenv ("TERM", "xterm", 1);
  capture (stdout, "out");
  capture (stderr, "err");
  emit_ancillary_info ("cp");
  CHECK (strchr (stdout_text (), '\033') == NULL);
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}
