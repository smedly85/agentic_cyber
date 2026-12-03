/* mv.c: mv_main's options and how they reach the move: -b/--backup[=CONTROL]
   and VERSION_CONTROL, -S/--suffix and SIMPLE_BACKUP_SUFFIX, -f/-i/-n (the
   last one wins), -u/--update[=WHEN], -v, --debug, --exchange, --no-copy,
   --strip-trailing-slashes, -Z/--context (SELinux disabled in this build;
   the enabled branch is in test_mv_sefake.c), the combinations main
   rejects, and the terminal prompt that cp_option_init's stdin_tty
   enables.  */
#define main mv_main
#include "mv.c"
#undef main
#include "unit.h"
#include "test_mv_util.h"
#include <pty.h>

SIGNATURE (mv_main, int, int, char **);
SIGNATURE (cp_option_init, void, struct cp_options *);

#define BACKUP_TYPES                                                       \
  "Valid arguments are:\n"                                                 \
  "  - 'none', 'off'\n"                                                    \
  "  - 'simple', 'never'\n"                                                \
  "  - 'existing', 'nil'\n"                                                \
  "  - 'numbered', 't'\n"
#define UPDATE_TYPES                                                       \
  "Valid arguments are:\n"                                                 \
  "  - 'all'\n"                                                            \
  "  - 'none'\n"                                                           \
  "  - 'none-fail'\n"                                                      \
  "  - 'older'\n"
#define NO_BACKUP_COMBO                                                    \
  "mv: cannot combine --backup with --exchange, -n, or --update=none-fail\n" TRY

/* a="A" (new) and b="B" (old) */
static void
pair (void)
{
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
}

/* ---------- -b / --backup / VERSION_CONTROL ---------- */

TEST (flag_b_makes_simple_backup_by_default)
{
  unsetenv ("VERSION_CONTROL");
  unsetenv ("SIMPLE_BACKUP_SUFFIX");
  pair ();
  ino_t old = ino ("b");
  CHECK_INT (MV ("-b", "-v", "a", "b"), 0);
  CHECK_STR (mv_out, "renamed 'a' -> 'b' (backup: 'b~')\n");
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "A");
  CHECK_FILE ("b~", "B");
  CHECK_INT (ino ("b~"), old);          /* the backup is a rename */
  /* no existing destination: no backup */
  write_file ("c", "C", 0644);
  CHECK_INT (MV ("-b", "-v", "c", "e"), 0);
  CHECK_STR (mv_out, "renamed 'c' -> 'e'\n");
  CHECK (!exists ("e~"));
}

TEST (flag_backup_control_values)
{
  unsetenv ("VERSION_CONTROL");
  unsetenv ("SIMPLE_BACKUP_SUFFIX");
  pair ();
  CHECK_INT (MV ("--backup=numbered", "a", "b"), 0);
  CHECK_FILE ("b.~1~", "B");
  write_file ("a", "A2", 0644);
  CHECK_INT (MV ("--backup=t", "a", "b"), 0);
  CHECK_FILE ("b.~2~", "A");
  /* existing/nil: numbered because numbered backups exist */
  write_file ("a", "A3", 0644);
  CHECK_INT (MV ("--backup=existing", "a", "b"), 0);
  CHECK_FILE ("b.~3~", "A2");
  CHECK (!exists ("b~"));
  /* simple/never */
  write_file ("a", "A4", 0644);
  CHECK_INT (MV ("--backup=never", "a", "b"), 0);
  CHECK_FILE ("b~", "A3");
  /* none/off: no backup even with --backup */
  write_file ("a", "A5", 0644);
  CHECK_INT (MV ("--backup=off", "-v", "a", "b"), 0);
  CHECK_STR (mv_out, "renamed 'a' -> 'b'\n");
  CHECK_FILE ("b", "A5");
  CHECK_FILE ("b~", "A3");
  CHECK_INT (count_entries ("."), 5);   /* b b~ b.~1~ b.~2~ b.~3~ */
  /* abbreviations of the value and of the option */
  write_file ("c", "C", 0644);
  write_file ("e", "E", 0644);
  CHECK_INT (MV ("--back=nu", "c", "e"), 0);
  CHECK_FILE ("e.~1~", "E");
}

TEST (flag_backup_existing_without_numbered_is_simple)
{
  unsetenv ("VERSION_CONTROL");
  pair ();
  CHECK_INT (MV ("--backup=nil", "a", "b"), 0);
  CHECK_FILE ("b~", "B");
  /* --backup with no value and -b: VERSION_CONTROL unset = existing */
  write_file ("a", "A2", 0644);
  CHECK_INT (MV ("--backup", "a", "b"), 0);
  CHECK_FILE ("b~", "A");
  /* --backup= (empty) is the same as no value: optarg "" ... */
  write_file ("a", "A3", 0644);
  CHECK_INT (MV ("--backup=", "a", "b"), 0);
  CHECK_FILE ("b~", "A2");
}

TEST (flag_backup_invalid_or_ambiguous_value)
{
  pair ();
  CHECK_INT (MV ("--backup=bogus", "a", "b"), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: invalid argument 'bogus' for 'backup type'\n"
             BACKUP_TYPES TRY);
  CHECK_INT (MV ("--backup=n", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: ambiguous argument 'n' for 'backup type'\n"
             BACKUP_TYPES TRY);
  /* validated after the operands are resolved, before any move */
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
  CHECK_INT (MV ("--backup=bogus", "a"), 1);
  CHECK_STR (mv_err, "mv: missing destination file operand after 'a'\n" TRY);
}

TEST (flag_backup_version_control_environment)
{
  unsetenv ("SIMPLE_BACKUP_SUFFIX");
  pair ();
  setenv ("VERSION_CONTROL", "numbered", 1);
  CHECK_INT (MV ("-b", "a", "b"), 0);
  CHECK_FILE ("b.~1~", "B");
  /* an explicit value wins over the environment */
  write_file ("a", "A2", 0644);
  CHECK_INT (MV ("--backup=simple", "a", "b"), 0);
  CHECK_FILE ("b~", "A");
  /* without -b the environment does nothing */
  write_file ("a", "A3", 0644);
  CHECK_INT (MV ("a", "b"), 0);
  CHECK_INT (count_entries ("."), 3);
  /* "off" in the environment */
  setenv ("VERSION_CONTROL", "off", 1);
  write_file ("a", "A4", 0644);
  CHECK_INT (MV ("-b", "a", "b"), 0);
  CHECK_INT (count_entries ("."), 3);
  /* an invalid environment value */
  setenv ("VERSION_CONTROL", "bogus", 1);
  write_file ("a", "A5", 0644);
  CHECK_INT (MV ("-b", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: invalid argument 'bogus' for '$VERSION_CONTROL'\n"
             BACKUP_TYPES TRY);
  CHECK_FILE ("a", "A5");
  /* ... ignored without -b */
  CHECK_INT (MV ("a", "b"), 0);
  /* an empty one is the default (existing) */
  setenv ("VERSION_CONTROL", "", 1);
  write_file ("a", "A6", 0644);
  CHECK_INT (MV ("-b", "a", "b"), 0);
  CHECK_FILE ("b.~2~", "A5");
}

/* ---------- -S / --suffix / SIMPLE_BACKUP_SUFFIX ---------- */

TEST (flag_suffix_implies_backup)
{
  unsetenv ("VERSION_CONTROL");
  setenv ("SIMPLE_BACKUP_SUFFIX", ".env", 1);
  pair ();
  CHECK_INT (MV ("-S", ".old", "-v", "a", "b"), 0);
  CHECK_STR (mv_out, "renamed 'a' -> 'b' (backup: 'b.old')\n");
  CHECK_FILE ("b.old", "B");
  write_file ("a", "A2", 0644);
  CHECK_INT (MV ("--suffix=_x", "a", "b"), 0);
  CHECK_FILE ("b_x", "A");
  write_file ("a", "A3", 0644);
  CHECK_INT (MV ("--su", "-", "a", "b"), 0);
  CHECK_FILE ("b-", "A2");
  /* the last -S wins */
  write_file ("a", "A4", 0644);
  CHECK_INT (MV ("-S", ".1", "-S", ".2", "a", "b"), 0);
  CHECK_FILE ("b.2", "A3");
  CHECK (!exists ("b.1"));
}

TEST (flag_suffix_environment_and_fallback)
{
  unsetenv ("VERSION_CONTROL");
  pair ();
  setenv ("SIMPLE_BACKUP_SUFFIX", ".bak", 1);
  CHECK_INT (MV ("-b", "a", "b"), 0);
  CHECK_FILE ("b.bak", "B");
  /* an empty -S falls back to "~" (not to the environment) */
  write_file ("a", "A2", 0644);
  CHECK_INT (MV ("-S", "", "a", "b"), 0);
  CHECK_FILE ("b~", "A");
  /* a suffix containing '/' is not a suffix: "~" */
  write_file ("a", "A3", 0644);
  CHECK_INT (MV ("-S", "x/y", "--backup=simple", "a", "b"), 0);
  CHECK_FILE ("b~", "A2");
  CHECK (!exists ("bx"));
  /* an environment suffix with '/' or empty: "~" too */
  setenv ("SIMPLE_BACKUP_SUFFIX", "../z", 1);
  write_file ("a", "A4", 0644);
  CHECK_INT (MV ("-b", "a", "b"), 0);
  CHECK_FILE ("b~", "A3");
  setenv ("SIMPLE_BACKUP_SUFFIX", "", 1);
  write_file ("a", "A5", 0644);
  CHECK_INT (MV ("-b", "a", "b"), 0);
  CHECK_FILE ("b~", "A4");
}

TEST (flag_suffix_with_numbered_control)
{
  /* -S makes backups, the CONTROL still decides their names */
  unsetenv ("VERSION_CONTROL");
  pair ();
  CHECK_INT (MV ("-S", ".s", "--backup=numbered", "a", "b"), 0);
  CHECK_FILE ("b.~1~", "B");
  CHECK (!exists ("b.s"));
}

TEST (flag_backup_of_directory_and_into_target_directory)
{
  unsetenv ("VERSION_CONTROL");
  unsetenv ("SIMPLE_BACKUP_SUFFIX");
  make_dir ("d", 0755);
  write_file ("d/f", "old", 0644);
  write_file ("f", "new", 0644);
  CHECK_INT (MV ("-b", "f", "d"), 0);
  CHECK_FILE ("d/f", "new");
  CHECK_FILE ("d/f~", "old");
  /* an empty directory destination is backed up too */
  make_dir ("s", 0755);
  make_dir ("t", 0755);
  write_file ("s/x", "X", 0644);
  CHECK_INT (MV ("-bT", "s", "t"), 0);
  CHECK (IS_DIR ("t~"));
  CHECK_FILE ("t/x", "X");
}

/* ---------- combinations main rejects ---------- */

TEST (flag_backup_rejected_combinations)
{
  pair ();
  CHECK_INT (MV ("-b", "--exchange", "a", "b"), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, NO_BACKUP_COMBO);
  CHECK_INT (MV ("-b", "-n", "a", "b"), 1);
  CHECK_STR (mv_err, NO_BACKUP_COMBO);
  CHECK_INT (MV ("-n", "--backup=numbered", "a", "b"), 1);
  CHECK_STR (mv_err, NO_BACKUP_COMBO);
  CHECK_INT (MV ("-S", "x", "--update=none", "a", "b"), 1);
  CHECK_STR (mv_err, NO_BACKUP_COMBO);
  CHECK_INT (MV ("--update=none-fail", "-b", "a", "b"), 1);
  CHECK_STR (mv_err, NO_BACKUP_COMBO);
  /* checked before the backup type: an invalid CONTROL is not reported */
  CHECK_INT (MV ("--backup=bogus", "-n", "a", "b"), 1);
  CHECK_STR (mv_err, NO_BACKUP_COMBO);
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
  /* ... but after the operand checks */
  CHECK_INT (MV ("-b", "-n", "a"), 1);
  CHECK_STR (mv_err, "mv: missing destination file operand after 'a'\n" TRY);
}

TEST (flag_backup_allowed_combinations)
{
  unsetenv ("VERSION_CONTROL");
  unsetenv ("SIMPLE_BACKUP_SUFFIX");
  pair ();
  /* -f after -n cancels it: backups are allowed again */
  CHECK_INT (MV ("-n", "-f", "-b", "-v", "a", "b"), 0);
  CHECK_STR (mv_out, "renamed 'a' -> 'b' (backup: 'b~')\n");
  CHECK_FILE ("b~", "B");
  /* --update=all/older, -i with backups */
  write_file ("a", "A2", 0644);
  CHECK_INT (MV ("--update=all", "-b", "a", "b"), 0);
  CHECK_FILE ("b~", "A");
  write_file ("a", "A3", 0644);
  set_times ("b", 100, 100);
  CHECK_INT (MV ("-u", "-b", "a", "b"), 0);
  CHECK_FILE ("b~", "A2");
  /* --backup=none with -n: still rejected (make_backups is set) */
  write_file ("a", "A4", 0644);
  CHECK_INT (MV ("--backup=none", "-n", "a", "b"), 1);
  CHECK_STR (mv_err, NO_BACKUP_COMBO);
}

/* ---------- -f / -i / -n ---------- */

TEST (flag_i_prompts_on_existing_destination)
{
  pair ();
  mv_stdin = "n\n";
  CHECK_INT (MV ("-i", "a", "b"), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: overwrite 'b'? ");
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
  /* EOF is "no" */
  mv_stdin = "";
  CHECK_INT (MV ("-i", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: overwrite 'b'? ");
  /* a closed stdin: the failed read leaves stdin's error flag set, and
     close_stdin (atexit) reports it */
  mv_stdin = "closed";
  CHECK_INT (MV ("--interactive", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: overwrite 'b'? "
             "mv: error closing file: Bad file descriptor\n");
  mv_stdin = NULL;
  CHECK_FILE ("a", "A");
  /* yes */
  mv_stdin = "y\n";
  CHECK_INT (MV ("-i", "-v", "a", "b"), 0);
  CHECK_STR (mv_err, "mv: overwrite 'b'? ");
  CHECK_STR (mv_out, "renamed 'a' -> 'b'\n");
  CHECK_FILE ("b", "A");
  /* no destination: no prompt */
  CHECK_INT (MV ("-i", "b", "c"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("c", "A");
}

TEST (flag_i_prompts_per_file_into_directory)
{
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  make_dir ("d", 0755);
  write_file ("d/a", "old a", 0644);
  write_file ("d/b", "old b", 0644);
  mv_stdin = "no\nyes\n";
  CHECK_INT (MV ("-i", "a", "b", "d"), 1);
  CHECK_STR (mv_err, "mv: overwrite 'd/a'? mv: overwrite 'd/b'? ");
  CHECK_FILE ("a", "A");
  CHECK_FILE ("d/a", "old a");
  CHECK_FILE ("d/b", "B");
}

TEST (flag_last_of_f_i_n_wins)
{
  pair ();
  /* -i then -f: no prompt */
  mv_stdin = "n\n";
  CHECK_INT (MV ("-i", "-f", "a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "A");
  /* -f then -i: prompt */
  write_file ("a", "A2", 0644);
  CHECK_INT (MV ("--force", "-i", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: overwrite 'b'? ");
  /* -i then -n: silently skipped, success */
  CHECK_INT (MV ("-i", "-n", "a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("a", "A2");
  /* -n then -i: prompt */
  CHECK_INT (MV ("-n", "-i", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: overwrite 'b'? ");
  /* bundled: the last letter wins */
  CHECK_INT (MV ("-nif", "a", "b"), 0);
  CHECK_FILE ("b", "A2");
}

TEST (flag_n_skips_existing)
{
  pair ();
  CHECK_INT (MV ("-n", "-v", "a", "b"), 0);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "");
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
  CHECK_INT (MV ("--no-clobber", "a", "c"), 0);
  CHECK_FILE ("c", "A");
  /* -n forces --update=none, whatever --update said before or after */
  write_file ("a", "A2", 0644);
  set_times ("b", 1, 1);
  CHECK_INT (MV ("-u", "-n", "a", "b"), 0);
  CHECK_FILE ("b", "B");
  CHECK_INT (MV ("-n", "--update=all", "a", "b"), 0);
  CHECK_FILE ("b", "B");
  CHECK_INT (MV ("-n", "--update=none-fail", "a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("a", "A2");
}

TEST (flag_n_into_directory_moves_only_new)
{
  make_dir ("d", 0755);
  write_file ("d/a", "old", 0644);
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  CHECK_INT (MV ("-n", "a", "b", "d"), 0);
  CHECK_FILE ("d/a", "old");
  CHECK_FILE ("d/b", "B");
  CHECK_FILE ("a", "A");
}

TEST (flag_f_on_write_protected_destination)
{
  pair ();
  CHECK (chmod ("b", 0444) == 0);
  /* stdin is not a terminal: no prompt even without -f */
  mv_stdin = "n\n";
  CHECK_INT (MV ("a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "A");
  CHECK_INT (PERM ("b"), 0644);
}

/* Run MV with a pseudo-terminal as stdin, TEXT already typed.  */
static int
mv_on_tty (char const *text, char const *const *args)
{
  int m, s;
  if (openpty (&m, &s, NULL, NULL, NULL) != 0)
    SKIP ("no pseudo-terminal: %s", strerror (errno));
  if (*text && write (m, text, strlen (text)) != (ssize_t) strlen (text))
    UNIT_FAIL ("write to pty: %s", strerror (errno));
  int saved = dup (STDIN_FILENO);
  CHECK (dup2 (s, STDIN_FILENO) == STDIN_FILENO);
  mv_stdin = NULL;
  int rc = run_mv_v (args);
  CHECK (dup2 (saved, STDIN_FILENO) == STDIN_FILENO);
  close (saved);
  close (s);
  close (m);
  return rc;
}
#define MV_TTY(text, ...) mv_on_tty (text, (char const *const[]) { __VA_ARGS__, NULL })

TEST (flag_tty_prompts_for_write_protected_destination)
{
  if (geteuid () == 0)
    SKIP ("root can write any file: no write-protection prompt");
  pair ();
  CHECK (chmod ("b", 0444) == 0);
  CHECK_INT (MV_TTY ("n\n", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: replace 'b', overriding mode 0444 (r--r--r--)? ");
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
  CHECK_INT (MV_TTY ("y\n", "-v", "a", "b"), 0);
  CHECK_STR (mv_err, "mv: replace 'b', overriding mode 0444 (r--r--r--)? ");
  CHECK_STR (mv_out, "renamed 'a' -> 'b'\n");
  CHECK_FILE ("b", "A");
}

TEST (flag_tty_no_prompt_with_f_or_writable_destination)
{
  if (geteuid () == 0)
    SKIP ("root can write any file: no write-protection prompt");
  pair ();
  /* writable destination: no prompt on a terminal */
  CHECK_INT (MV_TTY ("n\n", "a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "A");
  /* -f: no prompt for a write-protected one */
  write_file ("a", "A2", 0644);
  CHECK (chmod ("b", 0400) == 0);
  CHECK_INT (MV_TTY ("n\n", "-f", "a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "A2");
  /* -n on a terminal: silently skipped */
  write_file ("a", "A3", 0644);
  CHECK (chmod ("b", 0400) == 0);
  CHECK_INT (MV_TTY ("y\n", "-n", "a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("a", "A3");
  /* -i on a terminal and a write-protected file: the mode prompt */
  CHECK_INT (MV_TTY ("n\n", "-i", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: replace 'b', overriding mode 0400 (r--------)? ");
}

/* ---------- -u / --update ---------- */

TEST (flag_u_replaces_only_older)
{
  pair ();
  set_times ("a", 1000, 1000);
  set_times ("b", 2000, 2000);
  CHECK_INT (MV ("-u", "-v", "a", "b"), 0);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "");
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
  CHECK_INT (MV ("--update", "a", "b"), 0);
  CHECK_FILE ("a", "A");
  CHECK_INT (MV ("--update=older", "a", "b"), 0);
  CHECK_FILE ("a", "A");
  set_times ("a", 3000, 3000);
  CHECK_INT (MV ("-u", "-v", "a", "b"), 0);
  CHECK_STR (mv_out, "renamed 'a' -> 'b'\n");
  CHECK_FILE ("b", "A");
  /* a missing destination is always replaced */
  CHECK_INT (MV ("-u", "b", "c"), 0);
  CHECK_FILE ("c", "A");
}

TEST (flag_update_all_none_none_fail)
{
  pair ();
  set_times ("a", 1000, 1000);
  set_times ("b", 2000, 2000);
  CHECK_INT (MV ("--update=none", "a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "B");
  CHECK_INT (MV ("--update=none-fail", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: not replacing 'b'\n");
  CHECK_FILE ("b", "B");
  CHECK_INT (MV ("--update=none-fail", "a", "c"), 0);
  CHECK_FILE ("c", "A");
  CHECK_INT (MV ("--update=all", "c", "b"), 0);  /* older source: moved */
  CHECK_FILE ("b", "A");
  /* the last --update wins; -u after --update=none means older */
  write_file ("a", "A2", 0644);
  set_times ("a", 5000, 5000);
  CHECK_INT (MV ("--update=none", "-u", "a", "b"), 0);
  CHECK_FILE ("b", "A2");
  /* abbreviated values */
  write_file ("a", "A3", 0644);
  CHECK_INT (MV ("--update=none-", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: not replacing 'b'\n");
  CHECK_INT (MV ("--update=a", "a", "b"), 0);
  CHECK_FILE ("b", "A3");
}

TEST (flag_update_invalid_values)
{
  pair ();
  CHECK_INT (MV ("--update=bogus", "a", "b"), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: invalid argument 'bogus' for '--update'\n"
             UPDATE_TYPES TRY);
  CHECK_INT (MV ("--update=no", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: ambiguous argument 'no' for '--update'\n"
             UPDATE_TYPES TRY);
  CHECK_INT (MV ("--update=", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: ambiguous argument '' for '--update'\n"
             UPDATE_TYPES TRY);
  /* checked when parsed: before the operand count */
  CHECK_INT (MV ("--update=x"), 1);
  CHECK_STR (mv_err, "mv: invalid argument 'x' for '--update'\n"
             UPDATE_TYPES TRY);
  /* -u takes no argument */
  CHECK_INT (MV ("-uolder", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: invalid option -- 'o'\n" TRY);
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
}

/* ---------- -v / --debug ---------- */

TEST (flag_verbose_and_debug)
{
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("--verbose", "a", "b"), 0);
  CHECK_STR (mv_out, "renamed 'a' -> 'b'\n");
  CHECK_STR (mv_err, "");
  /* --debug implies -v; a rename has nothing more to explain */
  CHECK_INT (MV ("--debug", "b", "c"), 0);
  CHECK_STR (mv_out, "renamed 'b' -> 'c'\n");
  CHECK_STR (mv_err, "");
  CHECK_INT (MV ("--deb", "c", "d"), 0);
  CHECK_STR (mv_out, "renamed 'c' -> 'd'\n");
}

TEST (flag_debug_cross_device_explains_copy)
{
  shm_dir ();
  write_file (shm ("q"), "hi\n", 0644);
  int rc = MV ("--debug", shm ("q"), "h");
  char *dbg = strdup (mv_out);
  char head[1200], tail[1200];
  snprintf (head, sizeof head, "copied '%s' -> 'h'\ncopy offload: ", shm ("q"));
  snprintf (tail, sizeof tail, "\nremoved '%s'\n", shm ("q"));
  write_file (shm ("r"), "r\n", 0644);
  int rc2 = MV ("-v", shm ("r"), "i");
  char want2[1200];
  snprintf (want2, sizeof want2, "copied '%s' -> 'i'\nremoved '%s'\n",
            shm ("r"), shm ("r"));
  shm_cleanup ();
  CHECK_INT (rc, 0);
  /* the values on the offload line depend on the kernel (copy_file_range
     between the two tmpfs mounts); check its frame */
  CHECK (strncmp (dbg, head, strlen (head)) == 0);
  CHECK_CONTAINS (dbg, ", reflink: ");
  CHECK_CONTAINS (dbg, ", sparse detection: ");
  CHECK (strlen (dbg) > strlen (tail)
         && strcmp (dbg + strlen (dbg) - strlen (tail), tail) == 0);
  CHECK_INT (rc2, 0);
  CHECK_STR (mv_out, want2);
  CHECK_FILE ("h", "hi\n");
  CHECK_FILE ("i", "r\n");
}

/* ---------- --exchange ---------- */

TEST (flag_exchange_two_files)
{
  write_file ("a", "A", 0600);
  write_file ("b", "B", 0644);
  ino_t ia = ino ("a"), ib = ino ("b");
  CHECK_INT (MV ("--exchange", "-v", "a", "b"), 0);
  CHECK_STR (mv_out, "exchanged 'a' <-> 'b'\n");
  CHECK_STR (mv_err, "");
  CHECK_FILE ("a", "B");
  CHECK_FILE ("b", "A");
  CHECK_INT (ino ("a"), ib);
  CHECK_INT (ino ("b"), ia);
  /* -T: a file with a directory */
  make_dir ("d", 0700);
  CHECK_INT (MV ("--exchange", "-T", "a", "d"), 0);
  CHECK (IS_DIR ("a"));
  CHECK_FILE ("d", "B");
}

TEST (flag_exchange_into_directory)
{
  /* with --exchange main does not try its own rename, so an existing
     directory as the last operand is a target directory: SOURCE is
     exchanged with DIR/SOURCE */
  write_file ("f", "outer", 0644);
  make_dir ("d", 0755);
  write_file ("d/f", "inner", 0644);
  CHECK_INT (MV ("-v", "--exchange", "f", "d"), 0);
  CHECK_STR (mv_out, "exchanged 'f' <-> 'd/f'\n");
  CHECK_FILE ("f", "inner");
  CHECK_FILE ("d/f", "outer");
}

TEST (flag_exchange_failures)
{
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("--exchange", "a", "a"), 1);
  CHECK_STR (mv_err, "mv: 'a' and 'a' are the same file\n");
  CHECK_INT (MV ("--exchange", "nosuch", "a"), 1);
  CHECK_STR (mv_err, "mv: cannot stat 'nosuch': No such file or directory\n");
  CHECK_FILE ("a", "A");
}

/* An exchange with a missing destination should fail like
   renameat2 (RENAME_EXCHANGE) does, with ENOENT.  copy_internal skips that
   rename (rename_errno is still -1: main does not try its own rename with
   --exchange) and passes -1 to error (), so the message ends in
   "Unknown error -1".  The same copy.c bug is documented by cp's unit test
   core_mv_exchange_missing_dst; upstream sets rename_errno = ENOENT there
   after 9.11.  */
TEST_XFAIL (flag_exchange_missing_destination,
            "src/copy.c:1755: an ENOENT lstat of the destination leaves "
            "rename_errno at -1 with --exchange, and copy.c:2239 reports "
            "error (0, -1, \"cannot exchange %s and %s\")")
{
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("--exchange", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: cannot exchange 'a' and 'b': No such file or directory\n");
}

/* What 9.11 does output (pins the current behaviour), also into a
   directory and with several sources.  */
TEST_GNU_PIN (flag_exchange_missing_destination_current_output, "flag_exchange_missing_destination")
{
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("--exchange", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: cannot exchange 'a' and 'b': Unknown error -1\n");
  CHECK_FILE ("a", "A");
  CHECK (!exists ("b"));
  make_dir ("d", 0755);
  write_file ("c", "C", 0644);
  write_file ("d/c", "DC", 0644);
  CHECK_INT (MV ("-v", "--exchange", "c", "a", "d"), 1);
  CHECK_STR (mv_out, "exchanged 'c' <-> 'd/c'\n");
  CHECK_STR (mv_err, "mv: cannot exchange 'a' and 'd/a': Unknown error -1\n");
}

/* ---------- --no-copy ---------- */

TEST (flag_no_copy_same_device_renames)
{
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("--no-copy", "-v", "a", "b"), 0);
  CHECK_STR (mv_out, "renamed 'a' -> 'b'\n");
  CHECK_FILE ("b", "A");
}

TEST (flag_no_copy_cross_device_fails)
{
  shm_dir ();
  write_file (shm ("q"), "Q", 0644);
  make_dir ("d", 0755);
  int rc1 = MV ("--no-copy", shm ("q"), "qq");
  char e1[1200];
  snprintf (e1, sizeof e1, "mv: cannot move '%s' to 'qq': "
            "Invalid cross-device link\n", shm ("q"));
  char *got1 = strdup (mv_err);
  int rc2 = MV ("--no-copy", shm ("q"), "d");
  char e2[1200];
  snprintf (e2, sizeof e2, "mv: cannot move '%s' to 'd/q': "
            "Invalid cross-device link\n", shm ("q"));
  bool left = exists (shm ("q"));
  shm_cleanup ();
  CHECK_INT (rc1, 1);
  CHECK_STR (got1, e1);
  CHECK_INT (rc2, 1);
  CHECK_STR (mv_err, e2);
  CHECK (left);
  CHECK (!exists ("qq") && !exists ("d/q"));
}

/* ---------- --strip-trailing-slashes ---------- */

TEST (flag_strip_trailing_slashes_into_directory)
{
  /* a symlink to a directory with a trailing slash: stripped, the symlink
     itself is moved */
  make_dir ("real", 0755);
  CHECK (symlink ("real", "l") == 0);
  make_dir ("d", 0755);
  CHECK_INT (MV ("--strip-trailing-slashes", "-v", "l/", "d"), 0);
  CHECK_STR (mv_out, "renamed 'l' -> 'd/l'\n");
  CHECK_STR (link_target ("d/l"), "real");
  CHECK (IS_DIR ("real"));
  /* a file named with a slash */
  write_file ("f", "F", 0644);
  CHECK_INT (MV ("--strip", "f//", "d"), 0);
  CHECK_FILE ("d/f", "F");
  /* without the option: "f/" is not a directory */
  write_file ("g", "G", 0644);
  CHECK_INT (MV ("g/", "d"), 1);
  CHECK_STR (mv_err, "mv: cannot stat 'g/': Not a directory\n");
}

TEST (flag_strip_trailing_slashes_with_t)
{
  write_file ("f", "F", 0644);
  make_dir ("d", 0755);
  CHECK_INT (MV ("--strip-trailing-slashes", "-v", "-t", "d/", "f/"), 0);
  /* the -t directory keeps its slash in the reported name */
  CHECK_STR (mv_out, "renamed 'f' -> 'd/f'\n");
  CHECK_FILE ("d/f", "F");
}

TEST (flag_strip_trailing_slashes_directory_rename)
{
  /* a real directory renamed with slashes works with or without */
  make_dir ("s", 0755);
  CHECK_INT (MV ("--strip-trailing-slashes", "s/", "t/"), 0);
  CHECK (IS_DIR ("t") && !exists ("s"));
  CHECK_INT (MV ("t/", "u/"), 0);
  CHECK (IS_DIR ("u"));
}

/* With two operands main tries renameat2 (RENAME_NOREPLACE) on the operands
   as given (mv.c:477-480) and stores its errno in x.rename_errno; the
   trailing slashes are stripped only afterwards (mv.c:517-519), and copy ()
   reuses the stored errno instead of renaming the stripped names
   (copy.c:1651-1658).  So "mv --strip-trailing-slashes SYMLINK/ NEW"
   fails with ENOTDIR instead of renaming the symlink, although the same
   operand into a directory works (flag_strip_trailing_slashes_into_
   directory).  Present in 9.11 and in upstream master.  */
TEST_XFAIL (flag_strip_trailing_slashes_two_operands,
            "src/mv.c:477-480 renames the unstripped operands and caches the "
            "errno; the slashes are stripped at mv.c:517-519 and copy.c:1651 "
            "never retries: 'cannot move 'l' to 'x': Not a directory'")
{
  make_dir ("real", 0755);
  CHECK (symlink ("real", "l") == 0);
  CHECK_INT (MV ("--strip-trailing-slashes", "l/", "x"), 0);
  CHECK_STR (mv_err, "");
  CHECK_STR (link_target ("x"), "real");
  CHECK (!exists ("l"));
}

/* What 9.11 does (pins the current behaviour).  */
TEST_GNU_PIN (flag_strip_trailing_slashes_two_operands_current_output, "flag_strip_trailing_slashes_two_operands")
{
  make_dir ("real", 0755);
  CHECK (symlink ("real", "l") == 0);
  CHECK_INT (MV ("--strip-trailing-slashes", "l/", "x"), 1);
  CHECK_STR (mv_err, "mv: cannot move 'l' to 'x': Not a directory\n");
  CHECK_STR (link_target ("l"), "real");
  CHECK (!exists ("x"));
  write_file ("k", "K", 0644);
  CHECK_INT (MV ("--strip-trailing-slashes", "k/", "kk/"), 1);
  CHECK_STR (mv_err, "mv: cannot move 'k' to 'kk': Not a directory\n");
  CHECK_FILE ("k", "K");
  /* the destination is stripped too: with three operands it is the
     target, which is never stripped, but a two-operand DEST is */
  write_file ("j", "J", 0644);
  write_file ("jj", "old", 0644);
  CHECK_INT (MV ("--strip-trailing-slashes", "-v", "j", "jj/"), 0);
  CHECK_STR (mv_out, "renamed 'j' -> 'jj'\n");
  CHECK_FILE ("jj", "J");
}

/* ---------- -Z / --context (SELinux disabled) ---------- */

TEST (flag_context_ignored_without_selinux)
{
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("-Z", "-v", "a", "b"), 0);
  CHECK_STR (mv_out, "renamed 'a' -> 'b'\n");
  CHECK_STR (mv_err, "");
  CHECK_INT (MV ("--context", "b", "c"), 0);
  CHECK_STR (mv_err, "");
  CHECK_INT (MV ("--con", "c", "d"), 0);
  CHECK_FILE ("d", "A");
  /* --context takes no argument in mv (unlike cp/mkdir) */
  CHECK_INT (MV ("--context=x", "d", "e"), 1);
  CHECK_STR (mv_err, "mv: option '--context' doesn't allow an argument\n" TRY);
  CHECK_FILE ("d", "A");
}

/* ---------- bundles and abbreviations ---------- */

TEST (flag_bundles_and_abbreviations)
{
  unsetenv ("VERSION_CONTROL");
  unsetenv ("SIMPLE_BACKUP_SUFFIX");
  pair ();
  CHECK_INT (MV ("-fvb", "a", "b"), 0);
  CHECK_STR (mv_out, "renamed 'a' -> 'b' (backup: 'b~')\n");
  write_file ("a", "A2", 0644);
  CHECK_INT (MV ("-vS.k", "a", "b"), 0);     /* attached -S argument */
  CHECK_STR (mv_out, "renamed 'a' -> 'b' (backup: 'b.k')\n");
  make_dir ("d", 0755);
  CHECK_INT (MV ("-vtd", "b"), 0);
  CHECK_STR (mv_out, "renamed 'b' -> 'd/b'\n");
  CHECK_INT (MV ("--verb", "--for", "--int", "--f", "d/b", "c"), 0);
  CHECK_STR (mv_out, "renamed 'd/b' -> 'c'\n");
  CHECK_INT (MV ("--no-t", "--no-cl", "--no-co", "--str", "--up=o", "c", "e"), 0);
  CHECK_FILE ("e", "A2");
  CHECK_FILE ("b~", "B");
  CHECK_FILE ("b.k", "A");
}

/* ---------- long option names, each spelled in full ---------- */

/* Every long option name is exactly what --help documents: the name with
   any one more letter or '-' is an unknown option, so the table entry
   cannot be a longer name that the documented one merely abbreviates.  */
TEST (flag_long_names_are_exact)
{
  static char const *const names[] = {
    "backup", "context", "debug", "exchange", "force", "interactive",
    "no-clobber", "no-copy", "no-target-directory",
    "strip-trailing-slashes", "suffix", "target-directory", "update",
    "verbose", "help", "version",
  };
  write_file ("a", "A", 0644);
  static char const extra[] = "abcdefghijklmnopqrstuvwxyz-";
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    for (char const *e = extra; *e; e++)
      {
        char opt[64], want[160];
        snprintf (opt, sizeof opt, "--%s%c", names[i], *e);
        snprintf (want, sizeof want, "mv: unrecognized option '%s'\n" TRY,
                  opt);
        CHECK_INT (MV (opt, "a", "b"), 1);
        CHECK_STR (mv_out, "");
        CHECK_STR (mv_err, want);
      }
  CHECK_FILE ("a", "A");
  CHECK (!exists ("b"));
}

TEST (flag_long_force_overrides_interactive)
{
  /* --force is -f: it cancels an earlier -i, so nothing is asked */
  pair ();
  mv_stdin = "n\n";
  CHECK_INT (MV ("-i", "--force", "a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "A");
  CHECK (!exists ("a"));
  /* --interactive is -i: it asks, and "n" declines */
  write_file ("a", "A2", 0644);
  CHECK_INT (MV ("-f", "--interactive", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: overwrite 'b'? ");
  CHECK_FILE ("b", "A");
}

TEST (flag_long_no_clobber_keeps_existing)
{
  /* --no-clobber is -n: an existing destination is kept, silently */
  pair ();
  CHECK_INT (MV ("--no-clobber", "-v", "a", "b"), 0);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "");
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
  /* and it cancels an earlier -f or -i */
  mv_stdin = "y\n";
  CHECK_INT (MV ("-i", "--no-clobber", "a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "B");
  CHECK_INT (MV ("-f", "--no-clobber", "a", "b"), 0);
  CHECK_FILE ("b", "B");
  CHECK_FILE ("a", "A");
}

/* --strip-trailing-slashes strips the SOURCE operands only: a last operand
   used as the target directory keeps its slashes.  "///" shows it, since
   file_name_concat keeps an all-slash directory name as given ("d//" would
   be joined as "d/a" either way).  */
TEST (flag_strip_trailing_slashes_keeps_target_operand)
{
  if (geteuid () == 0)
    SKIP ("root can write to /");
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  CHECK_INT (MV ("--strip-trailing-slashes", "a", "///"), 1);
  CHECK_CONTAINS (mv_err, "'///a'");
  CHECK_INT (MV ("--strip-trailing-slashes", "a", "b", "///"), 1);
  CHECK_CONTAINS (mv_err, "'///a'");
  CHECK_CONTAINS (mv_err, "'///b'");
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
}
