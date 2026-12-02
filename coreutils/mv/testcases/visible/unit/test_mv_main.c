/* mv.c: mv_main operand handling: the operand counts, -t / -T, how the last
   operand is resolved as a target directory (main's own RENAME_NOREPLACE
   attempt for two operands, target_directory_operand, "."), destination
   names built from the source's last component, the dest_info table for
   several sources, every diagnostic main itself prints, and the exit
   status.  Option behaviour is in test_mv_flags.c.  */
#define main mv_main
#include "mv.c"
#undef main
#include "unit.h"
#include "test_mv_util.h"

SIGNATURE (mv_main, int, int, char **);
SIGNATURE (do_move, bool, char const *, char const *, int, char const *,
           const struct cp_options *);

/* ---------- operand counts ---------- */

TEST (main_no_operands)
{
  CHECK_INT (MV0 (), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: missing file operand\n" TRY);
  /* options alone still count no operands */
  CHECK_INT (MV ("-v", "-f"), 1);
  CHECK_STR (mv_err, "mv: missing file operand\n" TRY);
  CHECK_INT (MV ("--"), 1);
  CHECK_STR (mv_err, "mv: missing file operand\n" TRY);
}

TEST (main_one_operand)
{
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("a"), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: missing destination file operand after 'a'\n" TRY);
  CHECK_FILE ("a", "A");
  /* the operand is quoted for the shell; it need not exist */
  CHECK_INT (MV ("it's here"), 1);
  CHECK_STR (mv_err, "mv: missing destination file operand after "
             "\"it's here\"\n" TRY);
  /* -T does not change the count */
  CHECK_INT (MV ("-T", "a"), 1);
  CHECK_STR (mv_err, "mv: missing destination file operand after 'a'\n" TRY);
}

TEST (main_target_directory_with_no_sources)
{
  make_dir ("d", 0755);
  CHECK_INT (MV ("-t", "d"), 1);
  CHECK_STR (mv_err, "mv: missing file operand\n" TRY);
  /* checked before the directory itself */
  CHECK_INT (MV ("-t", "nosuch"), 1);
  CHECK_STR (mv_err, "mv: missing file operand\n" TRY);
}

/* ---------- two operands: rename ---------- */

TEST (main_rename_file)
{
  write_file ("a", "hello\n", 0751);
  ino_t i = ino ("a");
  CHECK_INT (MV ("a", "b"), 0);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "");
  CHECK (!exists ("a"));
  CHECK_FILE ("b", "hello\n");
  CHECK_INT (ino ("b"), i);
  CHECK_INT (PERM ("b"), 0751);          /* the umask does not apply */
}

TEST (main_rename_onto_existing_file)
{
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0600);
  ino_t i = ino ("a");
  CHECK_INT (MV ("a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "A");
  CHECK_INT (ino ("b"), i);
  CHECK_INT (PERM ("b"), 0644);
}

TEST (main_rename_directory_and_symlink)
{
  make_dir ("d", 0700);
  write_file ("d/f", "F", 0644);
  CHECK (symlink ("d", "l") == 0);
  CHECK_INT (MV ("d", "e"), 0);
  CHECK_FILE ("e/f", "F");
  /* a symlink is moved, never followed (it now dangles) */
  CHECK_INT (MV ("l", "m"), 0);
  CHECK_STR (link_target ("m"), "d");
  CHECK (!exists ("l"));
  CHECK (IS_DIR ("e"));
}

TEST (main_missing_source)
{
  CHECK_INT (MV ("nosuch", "b"), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: cannot stat 'nosuch': No such file or directory\n");
  CHECK (!exists ("b"));
}

TEST (main_same_file)
{
  write_file ("m", "M", 0644);
  CHECK_INT (MV ("m", "m"), 1);
  CHECK_STR (mv_err, "mv: 'm' and 'm' are the same file\n");
  CHECK_INT (MV ("m", "./m"), 1);
  CHECK_STR (mv_err, "mv: 'm' and './m' are the same file\n");
  CHECK_FILE ("m", "M");
}

TEST (main_source_with_trailing_slash_must_be_directory)
{
  write_file ("k", "K", 0644);
  CHECK_INT (MV ("k/", "kk"), 1);
  CHECK_STR (mv_err, "mv: cannot stat 'k/': Not a directory\n");
  CHECK_FILE ("k", "K");
  make_dir ("d", 0755);
  CHECK_INT (MV ("d/", "e"), 0);
  CHECK (IS_DIR ("e") && !exists ("d"));
}

TEST (main_destination_in_unsearchable_directory)
{
  if (geteuid () == 0)
    SKIP ("root ignores directory permissions");
  write_file ("m", "M", 0644);
  make_dir ("p", 0600);
  CHECK_INT (MV ("m", "p/q"), 1);
  CHECK_STR (mv_err, "mv: cannot stat 'p/q': Permission denied\n");
  CHECK_FILE ("m", "M");
}

/* ---------- the last operand as a target directory ---------- */

TEST (main_two_operands_into_existing_directory)
{
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  ino_t i = ino ("a");
  CHECK_INT (MV ("a", "d"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("d/a", "A");
  CHECK_INT (ino ("d/a"), i);
  /* a symlink to a directory is a target directory too */
  CHECK (symlink ("d", "ld") == 0);
  write_file ("b", "B", 0644);
  CHECK_INT (MV ("b", "ld"), 0);
  CHECK_FILE ("d/b", "B");
  CHECK_STR (link_target ("ld"), "d");
  /* a directory into a directory */
  make_dir ("s", 0755);
  CHECK_INT (MV ("s", "d"), 0);
  CHECK (IS_DIR ("d/s"));
  /* with a trailing slash on the target */
  write_file ("c", "C", 0644);
  CHECK_INT (MV ("c", "d/"), 0);
  CHECK_FILE ("d/c", "C");
}

TEST (main_dot_target_is_working_directory)
{
  make_dir ("d", 0755);
  write_file ("d/a", "A", 0644);
  write_file ("d/b", "B", 0644);
  CHECK_INT (MV ("d/a", "."), 0);
  CHECK_FILE ("a", "A");
  CHECK_INT (MV ("-v", "d/b", "./"), 0);
  CHECK_STR (mv_out, "renamed 'd/b' -> './b'\n");
  CHECK_FILE ("b", "B");
  CHECK_INT (MV ("-t", ".", "d"), 1);   /* d is already here */
  CHECK_STR (mv_err, "mv: 'd' and './d' are the same file\n");
}

TEST (main_several_sources_into_directory)
{
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  make_dir ("c", 0755);
  make_dir ("d", 0755);
  CHECK_INT (MV ("-v", "a", "b", "c", "d"), 0);
  CHECK_STR (mv_out, "renamed 'a' -> 'd/a'\nrenamed 'b' -> 'd/b'\n"
             "renamed 'c' -> 'd/c'\n");
  CHECK_STR (mv_err, "");
  CHECK_FILE ("d/a", "A");
  CHECK_FILE ("d/b", "B");
  CHECK (IS_DIR ("d/c"));
}

TEST (main_last_operand_not_a_directory)
{
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  CHECK_INT (MV ("a", "b", "c"), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: target 'c': No such file or directory\n");
  CHECK_INT (MV ("a", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: target 'b': Not a directory\n");
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
  CHECK (symlink ("nowhere", "dl") == 0);
  CHECK_INT (MV ("a", "b", "dl"), 1);
  CHECK_STR (mv_err, "mv: target 'dl': No such file or directory\n");
  /* a target in an unsearchable directory: EACCES */
  if (geteuid () != 0)
    {
      make_dir ("p", 0600);
      CHECK_INT (MV ("a", "b", "p/q"), 1);
      CHECK_STR (mv_err, "mv: target 'p/q': Permission denied\n");
    }
  CHECK_FILE ("a", "A");
}

TEST (main_target_symlink_loop)
{
  write_file ("a", "A", 0644);
  CHECK (symlink ("l2", "l1") == 0);
  CHECK (symlink ("l1", "l2") == 0);
  CHECK_INT (MV ("a", "a", "l1"), 1);
  CHECK_STR (mv_err, "mv: target 'l1': Too many levels of symbolic links\n");
  /* with two operands the loop itself is replaced (it is not followed) */
  CHECK_INT (MV ("a", "l1"), 0);
  CHECK_FILE ("l1", "A");
  CHECK_STR (link_target ("l2"), "l1");
}

TEST (main_basename_of_source_names_destination)
{
  make_dir ("x", 0755);
  make_dir ("x/y", 0755);
  write_file ("x/y/f", "F", 0644);
  make_dir ("t", 0755);
  CHECK_INT (MV ("-v", "x/y/f", "t"), 0);
  CHECK_STR (mv_out, "renamed 'x/y/f' -> 't/f'\n");
  /* trailing slashes on the source are removed from the new name only */
  CHECK_INT (MV ("-v", "x/y//", "t"), 0);
  CHECK_STR (mv_out, "renamed 'x/y//' -> 't/y'\n");
  CHECK (IS_DIR ("t/y"));
  /* file_name_concat joins with one slash, whatever the target ends in */
  make_dir ("u", 0755);
  CHECK_INT (MV ("-v", "x", "u//"), 0);
  CHECK_STR (mv_out, "renamed 'x' -> 'u/x'\n");
  CHECK (IS_DIR ("u/x"));
}

TEST (main_moving_dot_or_dotdot_is_busy)
{
  make_dir ("w", 0755);
  make_dir ("w/d", 0755);
  CHECK (chdir ("w") == 0);
  CHECK_INT (MV (".", "d"), 1);
  CHECK_STR (mv_err, "mv: cannot move '.' to 'd/.': Device or resource busy\n");
  CHECK_INT (MV ("..", "d"), 1);
  CHECK_STR (mv_err, "mv: cannot move '..' to 'd/..': Device or resource busy\n");
  CHECK (IS_DIR ("d"));
}

TEST (main_directory_into_itself)
{
  make_dir ("d", 0755);
  write_file ("d/f", "F", 0644);
  CHECK_INT (MV ("d", "d/x"), 1);
  CHECK_STR (mv_err, "mv: cannot move 'd' to a subdirectory of itself, 'd/x'\n");
  CHECK_INT (MV ("d", "d"), 1);
  CHECK_STR (mv_err, "mv: cannot move 'd' to a subdirectory of itself, 'd/d'\n");
  CHECK_INT (count_entries ("d"), 1);
  /* with other sources, the rest still move and the status is 1 */
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("d", "a", "d"), 1);
  CHECK_FILE ("d/a", "A");
}

TEST (main_partial_failure_exit_1)
{
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  CHECK_INT (MV ("nosuch", "a", "d"), 1);
  CHECK_STR (mv_err, "mv: cannot stat 'nosuch': No such file or directory\n");
  CHECK_FILE ("d/a", "A");
  /* the failing operand last: earlier ones moved */
  write_file ("b", "B", 0644);
  CHECK_INT (MV ("b", "nosuch", "d"), 1);
  CHECK_FILE ("d/b", "B");
}

TEST (main_will_not_overwrite_just_moved)
{
  /* dest_info is set up for two or more sources: the second file named f
     would replace the first */
  make_dir ("a", 0755);
  make_dir ("b", 0755);
  make_dir ("c", 0755);
  write_file ("a/f", "A", 0644);
  write_file ("b/f", "B", 0644);
  CHECK_INT (MV ("a/f", "b/f", "c"), 1);
  CHECK_STR (mv_err, "mv: will not overwrite just-created 'c/f' with 'b/f'\n");
  CHECK_FILE ("c/f", "A");
  CHECK_FILE ("b/f", "B");
  /* the same through -t */
  write_file ("a/g", "A", 0644);
  write_file ("b/g", "B", 0644);
  CHECK_INT (MV ("-t", "c", "a/g", "b/g"), 1);
  CHECK_STR (mv_err, "mv: will not overwrite just-created 'c/g' with 'b/g'\n");
  /* a single source into an existing name is a plain replace */
  write_file ("c/h", "old", 0644);
  write_file ("a/h", "new", 0644);
  CHECK_INT (MV ("a/h", "c"), 0);
  CHECK_FILE ("c/h", "new");
}

TEST (main_same_source_twice)
{
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  /* the second time the source is gone */
  CHECK_INT (MV ("a", "a", "d"), 1);
  CHECK_STR (mv_err, "mv: cannot stat 'a': No such file or directory\n");
  CHECK_FILE ("d/a", "A");
}

/* ---------- -t ---------- */

TEST (main_target_directory_option)
{
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  make_dir ("d", 0755);
  CHECK_INT (MV ("-t", "d", "a", "b"), 0);
  CHECK_FILE ("d/a", "A");
  CHECK_FILE ("d/b", "B");
  make_dir ("e", 0755);
  CHECK_INT (MV ("d/a", "--target-directory=e"), 0);
  CHECK_FILE ("e/a", "A");
  make_dir ("f", 0755);
  CHECK_INT (MV ("-tf", "d/b"), 0);           /* attached argument */
  CHECK_FILE ("f/b", "B");
  CHECK_INT (MV ("--target=e", "f/b"), 0);    /* abbreviated */
  CHECK_FILE ("e/b", "B");
  /* one source with -t: no dest_info, still a move into the directory */
  CHECK_INT (MV ("-t", "d", "e"), 0);
  CHECK (IS_DIR ("d/e"));
}

TEST (main_target_directory_through_symlink_and_dot)
{
  make_dir ("d", 0755);
  CHECK (symlink ("d", "l") == 0);
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("-t", "l", "a"), 0);
  CHECK_FILE ("d/a", "A");
  CHECK_INT (MV ("-v", "-t", ".", "d/a"), 0);
  CHECK_STR (mv_out, "renamed 'd/a' -> './a'\n");
  CHECK_FILE ("a", "A");
}

TEST (main_multiple_target_directories)
{
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  make_dir ("e", 0755);
  CHECK_INT (MV ("-t", "d", "-t", "e", "a"), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: multiple target directories specified\n");
  CHECK (!exists ("d/a") && !exists ("e/a"));
  /* even the same directory twice, and before operands are counted */
  CHECK_INT (MV ("-t", "d", "-t", "d"), 1);
  CHECK_STR (mv_err, "mv: multiple target directories specified\n");
  CHECK_FILE ("a", "A");
}

TEST (main_target_directory_errors)
{
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("-t", "nosuch", "a"), 1);
  CHECK_STR (mv_err, "mv: target directory 'nosuch': No such file or directory\n");
  CHECK_INT (MV ("-t", "a", "a"), 1);
  CHECK_STR (mv_err, "mv: target directory 'a': Not a directory\n");
  CHECK_INT (MV ("--target-directory=", "a"), 1);
  CHECK_STR (mv_err, "mv: target directory '': No such file or directory\n");
  if (geteuid () != 0)
    {
      make_dir ("p", 0600);
      CHECK_INT (MV ("-t", "p/q", "a"), 1);
      CHECK_STR (mv_err, "mv: target directory 'p/q': Permission denied\n");
    }
  CHECK_FILE ("a", "A");
  CHECK_INT (MV ("a", "-t"), 1);
  CHECK_STR (mv_err, "mv: option requires an argument -- 't'\n" TRY);
}

/* ---------- -T ---------- */

TEST (main_t_with_T)
{
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  CHECK_INT (MV ("-T", "-t", "d", "a"), 1);
  CHECK_STR (mv_err, "mv: cannot combine --target-directory (-t) and "
             "--no-target-directory (-T)\n");
  CHECK_INT (MV ("-t", "d", "--no-target-directory", "a", "b", "c"), 1);
  CHECK_STR (mv_err, "mv: cannot combine --target-directory (-t) and "
             "--no-target-directory (-T)\n");
  CHECK (!exists ("d/a"));
}

TEST (main_no_target_directory)
{
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  CHECK_INT (MV ("-T", "a", "d"), 1);
  CHECK_STR (mv_err, "mv: cannot overwrite directory 'd' with non-directory 'a'\n");
  CHECK_INT (MV ("--no-target-directory", "a", "b"), 0);
  CHECK_FILE ("b", "A");
  CHECK_INT (MV ("-T", "b", "c", "e"), 1);
  CHECK_STR (mv_err, "mv: extra operand 'e'\n" TRY);
  CHECK_INT (MV ("-T", "b", "c", "it's", "z"), 1);
  CHECK_STR (mv_err, "mv: extra operand \"it's\"\n" TRY);
  CHECK_FILE ("b", "A");
  CHECK (!exists ("c"));
}

TEST (main_T_directory_replaces_empty_directory)
{
  make_dir ("src", 0755);
  write_file ("src/f", "F", 0644);
  make_dir ("dst", 0755);
  ino_t i = ino ("src");
  CHECK_INT (MV ("-T", "src", "dst"), 0);
  CHECK_INT (ino ("dst"), i);
  CHECK_FILE ("dst/f", "F");
  CHECK (!exists ("dst/src"));
  /* a non-empty destination directory is not replaced */
  make_dir ("s2", 0755);
  CHECK_INT (MV ("-T", "s2", "dst"), 1);
  CHECK_STR (mv_err, "mv: cannot overwrite 'dst': Directory not empty\n");
  /* -T and a symlink to a directory: the symlink is replaced */
  CHECK (symlink ("dst", "ln") == 0);
  write_file ("g", "G", 0644);
  CHECK_INT (MV ("-T", "g", "ln"), 0);
  CHECK_FILE ("ln", "G");
  CHECK (IS_DIR ("dst"));
}

/* ---------- options and operands ---------- */

TEST (main_double_dash_and_dash_names)
{
  write_file ("-x", "dash", 0644);
  CHECK_INT (MV ("--", "-x", "-y"), 0);
  CHECK_FILE ("-y", "dash");
  /* options after operands are still options (GNU permutation) */
  CHECK_INT (MV ("./-y", "z", "-v"), 0);
  CHECK_STR (mv_out, "renamed './-y' -> 'z'\n");
  /* ... unless POSIXLY_CORRECT */
  setenv ("POSIXLY_CORRECT", "1", 1);
  make_dir ("-v", 0755);
  CHECK_INT (MV ("z", "-v"), 0);
  CHECK_STR (mv_out, "");
  CHECK_FILE ("-v/z", "dash");
}

TEST (main_unknown_options)
{
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("-q", "a", "b"), 1);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: invalid option -- 'q'\n" TRY);
  CHECK_INT (MV ("--frobnicate", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: unrecognized option '--frobnicate'\n" TRY);
  CHECK_INT (MV ("-r", "a", "b"), 1);   /* a cp option */
  CHECK_STR (mv_err, "mv: invalid option -- 'r'\n" TRY);
  CHECK_INT (MV ("--verbose=yes", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: option '--verbose' doesn't allow an argument\n" TRY);
  CHECK_INT (MV ("--exchange=1", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: option '--exchange' doesn't allow an argument\n" TRY);
  CHECK_INT (MV ("a", "-S"), 1);
  CHECK_STR (mv_err, "mv: option requires an argument -- 'S'\n" TRY);
  CHECK_INT (MV ("a", "--suffix"), 1);
  CHECK_STR (mv_err, "mv: option '--suffix' requires an argument\n" TRY);
  CHECK_INT (MV ("a", "--target-directory"), 1);
  CHECK_STR (mv_err, "mv: option '--target-directory' requires an argument\n" TRY);
  /* nothing moved */
  CHECK_FILE ("a", "A");
  CHECK (!exists ("b"));
}

TEST (main_ambiguous_long_options)
{
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("--no", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: option '--no' is ambiguous; possibilities: "
             "'--no-clobber' '--no-copy' '--no-target-directory'\n" TRY);
  CHECK_INT (MV ("--no-c", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: option '--no-c' is ambiguous; possibilities: "
             "'--no-clobber' '--no-copy'\n" TRY);
  CHECK_INT (MV ("--ver", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: option '--ver' is ambiguous; possibilities: "
             "'--verbose' '--version'\n" TRY);
  CHECK_INT (MV ("--s", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: option '--s' is ambiguous; possibilities: "
             "'--strip-trailing-slashes' '--suffix'\n" TRY);
  write_file ("b", "B", 0644);
  CHECK_INT (MV ("--e", "a", "b"), 0);  /* --exchange: unique */
  CHECK_FILE ("a", "B");
  CHECK_FILE ("b", "A");
}

TEST (main_exit_status_and_stdout_errors)
{
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  close (fd);
  write_file ("a", "A", 0644);
  /* -v to a full device: the move happens, close_stdout fails it */
  mv_stdout = "/dev/full";
  CHECK_INT (MV ("-v", "a", "b"), 1);
  CHECK_STR (mv_err, "mv: write error: No space left on device\n");
  CHECK_FILE ("b", "A");
  /* without -v nothing is written: success */
  CHECK_INT (MV ("b", "c"), 0);
  CHECK_STR (mv_err, "");
  mv_stdout = "closed";
  CHECK_INT (MV ("-v", "c", "d"), 1);
  CHECK_STR (mv_err, "mv: write error: Bad file descriptor\n");
  CHECK_FILE ("d", "A");
  CHECK_INT (MV ("d", "e"), 0);
  CHECK_STR (mv_err, "");
}

TEST (main_closed_stdin_and_stderr)
{
  write_file ("a", "A", 0644);
  mv_stdin = "closed";
  CHECK_INT (MV ("a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "A");
  /* a failure with stderr closed still exits 1 */
  mv_stderr = "closed";
  CHECK_INT (MV ("nosuch", "c"), 1);
  CHECK_INT (MV ("b", "c"), 0);
  CHECK_FILE ("c", "A");
}

TEST (main_returns_instead_of_exiting)
{
  /* mv_main returns its status (main_exit is a return in main); the
     atexit handlers then run at the child's exit */
  write_file ("a", "A", 0644);
  int rc;
  RUN_CAPTURED (rc, mv_main (3, (char *[]) { "mv", "a", "b", NULL }) + 40);
  CHECK_INT (rc, 40);
  CHECK_FILE ("b", "A");
  RUN_CAPTURED (rc, mv_main (3, (char *[]) { "mv", "a", "b", NULL }) + 40);
  CHECK_INT (rc, 41);
  CHECK_STR (mv_err, "mv: cannot stat 'a': No such file or directory\n");
}

TEST (main_program_name_from_argv0)
{
  /* usage text uses the full argv[0]; error () its base name */
  mv_argv0 = "/usr/bin/gmv";
  CHECK_INT (MV0 (), 1);
  CHECK_STR (mv_err, "gmv: missing file operand\n"
             "Try '/usr/bin/gmv --help' for more information.\n");
}

/* ---------- cross-device moves through main ---------- */

TEST (main_cross_device_move_into_directory)
{
  shm_dir ();
  write_file (shm ("f"), "F", 0640);
  make_dir (shm ("t"), 0750);
  write_file (shm ("t/g"), "G", 0644);
  make_dir ("d", 0755);
  int rc = MV (shm ("f"), shm ("t"), "d");
  bool gone = !exists (shm ("f")) && !exists (shm ("t"));
  shm_cleanup ();
  CHECK_INT (rc, 0);
  CHECK_STR (mv_err, "");
  CHECK (gone);
  CHECK_FILE ("d/f", "F");
  CHECK_INT (PERM ("d/f"), 0640);
  CHECK_FILE ("d/t/g", "G");
  CHECK_INT (PERM ("d/t"), 0750);
}

TEST (main_cross_device_two_operands)
{
  shm_dir ();
  write_file (shm ("f"), "F", 0644);
  write_file ("old", "O", 0644);
  int rc1 = MV (shm ("f"), "new");
  write_file (shm ("g"), "G", 0644);
  int rc2 = MV (shm ("g"), "old");
  shm_cleanup ();
  CHECK_INT (rc1, 0);
  CHECK_INT (rc2, 0);
  CHECK_FILE ("new", "F");
  CHECK_FILE ("old", "G");
}

/* main's own target diagnostics quote the name for the shell (quoteaf), as
   do the operand diagnostics: a name with an apostrophe is double-quoted,
   not backslash-escaped.  */
TEST (main_target_diagnostics_quote_for_shell)
{
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  CHECK_INT (MV ("-t", "it's", "a"), 1);
  CHECK_STR (mv_err, "mv: target directory \"it's\": No such file or directory\n");
  write_file ("it's", "Q", 0644);
  CHECK_INT (MV ("a", "b", "it's"), 1);
  CHECK_STR (mv_err, "mv: target \"it's\": Not a directory\n");
  CHECK_INT (MV ("-T", "a", "b", "it's"), 1);
  CHECK_STR (mv_err, "mv: extra operand \"it's\"\n" TRY);
  CHECK_INT (MV ("it's"), 1);
  CHECK_STR (mv_err, "mv: missing destination file operand after \"it's\"\n" TRY);
  CHECK_FILE ("a", "A");
  CHECK_FILE ("b", "B");
  CHECK_FILE ("it's", "Q");
}
