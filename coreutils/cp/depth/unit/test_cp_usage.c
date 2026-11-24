/* cp.c: usage, and --help / --version through cp_main.  */
#define main cp_main
#include "cp.c"
#undef main
#include "unit.h"
#include "test_cp_util.h"

SIGNATURE (usage, void, int);
SIGNATURE (cp_main, int, int, char **);

static char const try_help[] = "Try 'cp --help' for more information.\n";

static void
check_full_help (char const *out)
{
  static char const hdr[] =
    "Usage: cp [OPTION]... [-T] SOURCE DEST\n"
    "  or:  cp [OPTION]... SOURCE... DIRECTORY\n"
    "  or:  cp [OPTION]... -t DIRECTORY SOURCE...\n"
    "Copy SOURCE to DEST, or multiple SOURCE(s) to DIRECTORY.\n"
    "\n"
    "Mandatory arguments to long options are mandatory for short options too.\n"
    "  -a, --archive\n";
  if (strncmp (out, hdr, sizeof hdr - 1) != 0)
    UNIT_FAIL ("help header: %.400s", out);
  static char const *const pieces[] = {
    "  -a, --archive\n", "same as -dR --preserve=all\n",
    "      --attributes-only\n", "      --backup[=CONTROL]\n", "  -b\n",
    "      --copy-contents\n", "  -d\n", "      --debug\n", "  -f, --force\n",
    "  -i, --interactive\n", "  -H\n", "  -L, --dereference\n",
    "  -P, --no-dereference\n", "      --keep-directory-symlink\n",
    "  -l, --link\n", "  -n, --no-clobber\n", "  -p\n",
    "      --preserve[=ATTR_LIST]\n", "      --no-preserve=ATTR_LIST\n",
    "      --parents\n", "  -R, -r, --recursive\n", "      --reflink[=WHEN]\n",
    "      --remove-destination\n", "      --sparse=WHEN\n",
    "      --strip-trailing-slashes\n", "  -s, --symbolic-link\n",
    "  -S, --suffix=SUFFIX\n", "  -t, --target-directory=DIRECTORY\n",
    "  -T, --no-target-directory\n", "      --update[=UPDATE]\n",
    "UPDATE={all,none,none-fail,older(default)}\n", "  -u\n",
    "  -v, --verbose\n", "  -x, --one-file-system\n", "  -Z\n",
    "      --context[=CTX]\n", "--help", "--version",
    "ATTR_LIST is a comma-separated list of attributes.",
    "'all' for all\nattributes.\n",
    "Use --sparse=never to inhibit creation of sparse files.\n",
    "UPDATE controls which existing files in the destination are replaced.",
    "With --reflink[=always] cp will fail if CoW is not\n",
    "The backup suffix is '~', unless set with --suffix or SIMPLE_BACKUP_SUFFIX.",
    "  numbered, t     make numbered backups\n",
    "As a special case, cp makes a backup of SOURCE when the force and backup\n",
    "regular file.\n",
    "Report bugs to: bug-coreutils@gnu.org\n",
    "GNU coreutils home page: <https://www.gnu.org/software/coreutils/>\n",
    "General help using GNU software: <https://www.gnu.org/gethelp/>\n",
    "Full documentation <https://www.gnu.org/software/coreutils/cp>\n",
  };
  for (size_t i = 0; i < sizeof pieces / sizeof *pieces; i++)
    CHECK_CONTAINS (out, pieces[i]);
  /* the options appear in this order */
  char const *a = strstr (out, "-a, --archive"), *z = strstr (out, "  -Z\n");
  char const *note = strstr (out, "As a special case");
  CHECK (a && z && note && a < z && z < note);
  static char const tail[] = "or available locally via: info '(coreutils) cp invocation'\n";
  size_t lo = strlen (out), lt = sizeof tail - 1;
  CHECK (lo > lt && strcmp (out + lo - lt, tail) == 0);
}

TEST (usage_success_prints_help_and_exits_0)
{
  int rc;
  RUN_CAPTURED (rc, (usage (EXIT_SUCCESS), 99));
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "");
  check_full_help (cp_out);
  CHECK (cp_out[strlen (cp_out) - 1] == '\n');
}

TEST (usage_failure_prints_try_help)
{
  int rc;
  RUN_CAPTURED (rc, (usage (EXIT_FAILURE), 99));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (cp_out, "");
  CHECK_STR (cp_err, try_help);
}

TEST (usage_other_status_is_exit_status)
{
  int rc;
  RUN_CAPTURED (rc, (usage (2), 99));
  CHECK_INT (rc, 2);
  CHECK_STR (cp_err, try_help);
  CHECK_STR (cp_out, "");
  RUN_CAPTURED (rc, (usage (125), 99));
  CHECK_INT (rc, 125);
  CHECK_STR (cp_err, try_help);
}

TEST (usage_uses_program_name)
{
  int rc;
  RUN_CAPTURED (rc, (set_program_name ("/opt/bin/mycp"), usage (0), 99));
  CHECK_INT (rc, 0);
  CHECK_CONTAINS (cp_out, "Usage: /opt/bin/mycp [OPTION]... [-T] SOURCE DEST\n"
                          "  or:  /opt/bin/mycp [OPTION]... SOURCE... DIRECTORY\n"
                          "  or:  /opt/bin/mycp [OPTION]... -t DIRECTORY SOURCE...\n");
  RUN_CAPTURED (rc, (set_program_name ("xcp"), usage (1), 99));
  CHECK_INT (rc, 1);
  CHECK_STR (cp_err, "Try 'xcp --help' for more information.\n");
}

TEST (usage_stdout_write_error)
{
  /* --help to a full device: close_stdout (atexit) reports it, exit 1 */
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  close (fd);
  int rc;
  RUN_CAPTURED (rc, (freopen ("/dev/full", "w", stdout),
                     cp_main (2, (char *[]) { "cp", "--help", NULL })));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_CONTAINS (cp_err, "write error");
  /* usage (EXIT_FAILURE) writes only to stderr: unaffected */
  RUN_CAPTURED (rc, (freopen ("/dev/full", "w", stdout), usage (1), 0));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (cp_err, try_help);
}

TEST (main_help)
{
  CHECK_INT (CP ("--help"), 0);
  CHECK_STR (cp_err, "");
  check_full_help (cp_out);
  /* identical to usage (EXIT_SUCCESS) */
  char *viaopt = strdup (cp_out);
  int rc;
  RUN_CAPTURED (rc, (usage (0), 1));
  CHECK_STR (cp_out, viaopt);
}

TEST (main_help_wins_over_later_args)
{
  /* --help is acted on when parsed: later bad options are never seen */
  CHECK_INT (CP ("--help", "--bogus", "-q"), 0);
  CHECK_CONTAINS (cp_out, "Usage: cp ");
  CHECK_STR (cp_err, "");
  /* an earlier invalid option fails first */
  CHECK_INT (CP ("-q", "--help"), 1);
  CHECK_STR (cp_out, "");
  CHECK_STR (cp_err, "cp: invalid option -- 'q'\nTry 'cp --help' for more information.\n");
}

TEST (main_help_abbreviated)
{
  CHECK_INT (CP ("--he"), 0);
  CHECK_CONTAINS (cp_out, "Usage: cp ");
}

TEST (main_version)
{
  CHECK_INT (CP ("--version"), 0);
  CHECK_STR (cp_err, "");
  CHECK (strncmp (cp_out, "cp (GNU coreutils) 9.11\n", 24) == 0);
  CHECK_CONTAINS (cp_out, "Copyright (C) ");
  CHECK_CONTAINS (cp_out, "Free Software Foundation, Inc.");
  CHECK_CONTAINS (cp_out, "License GPLv3+");
  CHECK_CONTAINS (cp_out,
                  "Written by Torbjorn Granlund, David MacKenzie, and Jim Meyering.\n");
  /* --version also ignores operands */
  CHECK_INT (CP ("--version", "nosuch", "x"), 0);
  CHECK (!exists ("x"));
  CHECK_INT (CP ("--vers"), 0);
  CHECK_CONTAINS (cp_out, "9.11");
}

TEST (main_ambiguous_long_option)
{
  /* --re matches --recursive, --reflink, --remove-destination */
  CHECK_INT (CP ("--re", "a", "b"), 1);
  CHECK_CONTAINS (cp_err, "cp: option '--re' is ambiguous; possibilities:");
  CHECK_CONTAINS (cp_err, "'--recursive'");
  CHECK_CONTAINS (cp_err, "'--reflink'");
  CHECK_CONTAINS (cp_err, "'--remove-destination'");
  CHECK_CONTAINS (cp_err, try_help);
  CHECK_STR (cp_out, "");
}

TEST (main_unknown_long_option)
{
  CHECK_INT (CP ("--frobnicate", "a", "b"), 1);
  CHECK_STR (cp_err, "cp: unrecognized option '--frobnicate'\n"
                     "Try 'cp --help' for more information.\n");
}

TEST (main_option_with_disallowed_argument)
{
  CHECK_INT (CP ("--verbose=yes", "a", "b"), 1);
  CHECK_STR (cp_err, "cp: option '--verbose' doesn't allow an argument\n"
                     "Try 'cp --help' for more information.\n");
}

TEST (main_option_missing_argument)
{
  CHECK_INT (CP ("a", "-t"), 1);
  CHECK_STR (cp_err, "cp: option requires an argument -- 't'\n"
                     "Try 'cp --help' for more information.\n");
  CHECK_INT (CP ("a", "--sparse"), 1);
  CHECK_STR (cp_err, "cp: option '--sparse' requires an argument\n"
                     "Try 'cp --help' for more information.\n");
  CHECK_INT (CP ("a", "-S"), 1);
  CHECK_STR (cp_err, "cp: option requires an argument -- 'S'\n"
                     "Try 'cp --help' for more information.\n");
}

TEST (main_no_operands)
{
  CHECK_INT (CP (NULL), 1);
  CHECK_STR (cp_err, "cp: missing file operand\nTry 'cp --help' for more information.\n");
  CHECK_STR (cp_out, "");
}

TEST (main_one_operand)
{
  write_file ("a", "x", 0644);
  CHECK_INT (CP ("a"), 1);
  CHECK_STR (cp_err, "cp: missing destination file operand after 'a'\n"
                     "Try 'cp --help' for more information.\n");
  /* -v, options alone still count operands */
  CHECK_INT (CP ("-v", "-R"), 1);
  CHECK_STR (cp_err, "cp: missing file operand\nTry 'cp --help' for more information.\n");
}
