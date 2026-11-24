/* cp.c: cp_main option parsing and its effect on copies, -t/-T/--parents,
   errors and exit codes.  */
#define main cp_main
#include "cp.c"
#undef main
#include "unit.h"
#include "test_cp_util.h"

SIGNATURE (cp_main, int, int, char **);

#define TRY "Try 'cp --help' for more information.\n"

/* ---------- operands, -t, -T ---------- */

TEST (main_copy_file)
{
  umask (022);
  write_file ("a", "hello\n", 0751);
  CHECK_INT (CP ("a", "b"), 0);
  CHECK_STR (cp_out, "");
  CHECK_STR (cp_err, "");
  CHECK_FILE ("b", "hello\n");
  CHECK_INT (PERM ("b"), 0751 & ~022);
}

TEST (main_copy_into_directory)
{
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  make_dir ("d", 0755);
  CHECK_INT (CP ("a", "b", "d"), 0);
  CHECK_FILE ("d/a", "A");
  CHECK_FILE ("d/b", "B");
}

TEST (main_target_directory_option)
{
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  make_dir ("d", 0755);
  CHECK_INT (CP ("-t", "d", "a", "b"), 0);
  CHECK_FILE ("d/a", "A");
  CHECK_FILE ("d/b", "B");
  make_dir ("e", 0755);
  CHECK_INT (CP ("a", "--target-directory=e"), 0);
  CHECK_FILE ("e/a", "A");
  make_dir ("f", 0755);
  CHECK_INT (CP ("-tf", "a"), 0);
  CHECK_FILE ("f/a", "A");
}

TEST (main_multiple_target_directories)
{
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  make_dir ("e", 0755);
  CHECK_INT (CP ("-t", "d", "-t", "e", "a"), 1);
  CHECK_STR (cp_err, "cp: multiple target directories specified\n");
  CHECK (!exists ("d/a") && !exists ("e/a"));
  /* even the same directory twice */
  CHECK_INT (CP ("-t", "d", "-t", "d", "a"), 1);
  CHECK_STR (cp_err, "cp: multiple target directories specified\n");
}

TEST (main_target_directory_errors)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("-t", "nosuch", "a"), 1);
  CHECK_STR (cp_err, "cp: target directory 'nosuch': No such file or directory\n");
  CHECK_INT (CP ("-t", "a", "a"), 1);
  CHECK_STR (cp_err, "cp: target directory 'a': Not a directory\n");
  CHECK_INT (CP ("-t", "d"), 1);
  CHECK_STR (cp_err, "cp: missing file operand\n" TRY);
}

TEST (main_t_with_T)
{
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  CHECK_INT (CP ("-T", "-t", "d", "a"), 1);
  CHECK_STR (cp_err, "cp: cannot combine --target-directory (-t) and "
                     "--no-target-directory (-T)\n");
  CHECK (!exists ("d/a"));
}

TEST (main_no_target_directory)
{
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  CHECK_INT (CP ("-T", "a", "d"), 1);
  CHECK_STR (cp_err, "cp: cannot overwrite directory 'd' with non-directory 'a'\n");
  CHECK_INT (CP ("--no-target-directory", "a", "b"), 0);
  CHECK_FILE ("b", "A");
  CHECK_INT (CP ("-T", "a", "b", "c"), 1);
  CHECK_STR (cp_err, "cp: extra operand 'c'\n" TRY);
  CHECK (!exists ("c"));
}

TEST (main_T_recursive_merges)
{
  make_dir ("src", 0755);
  write_file ("src/f", "F", 0644);
  make_dir ("dst", 0755);
  CHECK_INT (CP ("-RT", "src", "dst"), 0);
  CHECK_FILE ("dst/f", "F");
  CHECK (!exists ("dst/src"));
}

TEST (main_last_operand_not_directory)
{
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  CHECK_INT (CP ("a", "b", "c"), 1);
  CHECK_STR (cp_err, "cp: target 'c': No such file or directory\n");
  CHECK_INT (CP ("a", "a", "b"), 1);
  CHECK_STR (cp_err, "cp: target 'b': Not a directory\n");
  CHECK_FILE ("b", "B");
}

TEST (main_double_dash_and_dash_names)
{
  write_file ("-x", "dash", 0644);
  CHECK_INT (CP ("--", "-x", "-y"), 0);
  CHECK_FILE ("-y", "dash");
  /* options after operands are still options (GNU permutation) */
  CHECK_INT (CP ("./-x", "z", "-v"), 0);
  CHECK_STR (cp_out, "'./-x' -> 'z'\n");
  /* ... unless POSIXLY_CORRECT */
  setenv ("POSIXLY_CORRECT", "1", 1);
  make_dir ("-v", 0755);
  CHECK_INT (CP ("./-x", "-v"), 0);
  unsetenv ("POSIXLY_CORRECT");
  CHECK_STR (cp_out, "");
  CHECK_FILE ("-v/-x", "dash");
}

TEST (main_missing_source)
{
  CHECK_INT (CP ("nosuch", "b"), 1);
  CHECK_STR (cp_err, "cp: cannot stat 'nosuch': No such file or directory\n");
  CHECK (!exists ("b"));
}

TEST (main_partial_failure_exit_1)
{
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  CHECK_INT (CP ("nosuch", "a", "d"), 1);
  CHECK_FILE ("d/a", "A");
}

TEST (main_same_file)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("a", "a"), 1);
  CHECK_STR (cp_err, "cp: 'a' and 'a' are the same file\n");
  CHECK_INT (CP ("a", "./a"), 1);
  CHECK_STR (cp_err, "cp: 'a' and './a' are the same file\n");
  CHECK_FILE ("a", "A");
}

TEST (main_unreadable_source)
{
  if (geteuid () == 0)
    SKIP ("root reads anything");
  write_file ("a", "A", 0000);
  CHECK_INT (CP ("a", "b"), 1);
  CHECK_STR (cp_err, "cp: cannot open 'a' for reading: Permission denied\n");
  CHECK (!exists ("b"));
}

TEST (main_name_too_long)
{
  write_file ("a", "A", 0644);
  char name[400];
  memset (name, 'n', 300);
  name[300] = '\0';
  CHECK_INT (CP ("a", name), 1);
  CHECK_CONTAINS (cp_err, "File name too long");
}

TEST (main_eloop_destination)
{
  write_file ("a", "A", 0644);
  CHECK (symlink ("l2", "l1") == 0);
  CHECK (symlink ("l1", "l2") == 0);
  CHECK_INT (CP ("a", "l1"), 1);
  CHECK_CONTAINS (cp_err, "Too many levels of symbolic links");
  CHECK_STR (link_target ("l1"), "l2");
}

/* ---------- -r / -R / -a / -d / -P / -L / -H ---------- */

TEST (main_directory_needs_recursive)
{
  make_dir ("d", 0755);
  CHECK_INT (CP ("d", "e"), 1);
  CHECK_STR (cp_err, "cp: -r not specified; omitting directory 'd'\n");
  CHECK (!exists ("e"));
}

TEST (main_recursive_variants)
{
  make_dir ("d", 0755);
  make_dir ("d/s", 0700);
  write_file ("d/s/f", "F", 0640);
  CHECK_INT (CP ("-r", "d", "e1"), 0);
  CHECK_FILE ("e1/s/f", "F");
  CHECK_INT (CP ("-R", "d", "e2"), 0);
  CHECK_FILE ("e2/s/f", "F");
  CHECK_INT (CP ("--recursive", "d", "e3"), 0);
  CHECK_FILE ("e3/s/f", "F");
  CHECK_INT (PERM ("e3/s"), 0700);
}

TEST (main_recursive_into_itself)
{
  make_dir ("d", 0755);
  CHECK_INT (CP ("-R", "d", "d"), 1);
  CHECK_STR (cp_err, "cp: cannot copy a directory, 'd', into itself, 'd/d'\n");
}

TEST (main_recursive_default_no_dereference)
{
  make_dir ("d", 0755);
  write_file ("t", "T", 0644);
  CHECK (symlink ("../t", "d/l") == 0);
  CHECK_INT (CP ("-R", "d", "e"), 0);
  CHECK_STR (link_target ("e/l"), "../t");
  /* -L follows */
  CHECK_INT (CP ("-RL", "d", "f"), 0);
  CHECK (S_ISREG (file_mode ("f/l")));
  CHECK_FILE ("f/l", "T");
  /* --dereference spelled out */
  CHECK_INT (CP ("-R", "--dereference", "d", "g"), 0);
  CHECK (S_ISREG (file_mode ("g/l")));
}

TEST (main_nonrecursive_default_dereference)
{
  write_file ("t", "T", 0644);
  CHECK (symlink ("t", "l") == 0);
  CHECK_INT (CP ("l", "c"), 0);
  CHECK (S_ISREG (file_mode ("c")));
  CHECK_FILE ("c", "T");
  CHECK_INT (CP ("-P", "l", "p"), 0);
  CHECK_STR (link_target ("p"), "t");
  CHECK_INT (CP ("--no-dereference", "l", "q"), 0);
  CHECK_STR (link_target ("q"), "t");
  CHECK_INT (CP ("-d", "l", "r"), 0);
  CHECK_STR (link_target ("r"), "t");
}

TEST (main_dangling_symlink_source)
{
  CHECK (symlink ("nowhere", "l") == 0);
  CHECK_INT (CP ("l", "c"), 1);
  CHECK_STR (cp_err, "cp: cannot stat 'l': No such file or directory\n");
  CHECK_INT (CP ("-P", "l", "c"), 0);
  CHECK_STR (link_target ("c"), "nowhere");
}

TEST (main_H_follows_command_line_only)
{
  make_dir ("real", 0755);
  write_file ("t", "T", 0644);
  CHECK (symlink ("../t", "real/inner") == 0);
  CHECK (symlink ("real", "top") == 0);
  CHECK_INT (CP ("-RH", "top", "out"), 0);
  CHECK (S_ISDIR (file_mode ("out")));             /* followed */
  CHECK_STR (link_target ("out/inner"), "../t");  /* not followed */
  /* -H then -P: last wins */
  CHECK_INT (CP ("-R", "-H", "-P", "top", "out2"), 0);
  CHECK_STR (link_target ("out2"), "real");
}

TEST (main_recursive_hard_link_dereferences)
{
  /* -R -l without -P/-L: dereference defaults to ALWAYS */
  make_dir ("d", 0755);
  write_file ("t", "T", 0644);
  CHECK (symlink ("../t", "d/l") == 0);
  write_file ("d/f", "F", 0644);
  CHECK_INT (CP ("-Rl", "d", "e"), 0);
  CHECK_INT (lst ("e/f").st_ino, lst ("d/f").st_ino);
  CHECK (S_ISREG (file_mode ("e/l")));
  CHECK_INT (lst ("e/l").st_ino, lst ("t").st_ino);
  /* with -P the symlink itself is hard linked/copied */
  CHECK_INT (CP ("-RlP", "d", "g"), 0);
  CHECK (S_ISLNK (file_mode ("g/l")));
}

TEST (main_d_preserves_hard_links)
{
  write_file ("a", "A", 0644);
  CHECK (link ("a", "b") == 0);
  make_dir ("d", 0755);
  make_dir ("e", 0755);
  CHECK_INT (CP ("-d", "a", "b", "d"), 0);
  CHECK_INT (lst ("d/a").st_ino, lst ("d/b").st_ino);
  CHECK_INT (lst ("d/a").st_nlink, 2);
  CHECK_INT (CP ("a", "b", "e"), 0);
  CHECK (lst ("e/a").st_ino != lst ("e/b").st_ino);
}

TEST (main_archive)
{
  umask (077);
  make_dir ("d", 0755);
  write_file ("d/f", "F", 0754);
  set_times ("d/f", 1000000, 2000000);
  CHECK (symlink ("f", "d/l") == 0);
  CHECK (link ("d/f", "d/h") == 0);
  CHECK (mkfifo ("d/p", 0640) == 0);
  CHECK (chmod ("d/p", 0640) == 0);
  set_times ("d", 3000000, 4000000);
  CHECK_INT (CP ("-a", "d", "e"), 0);
  CHECK_STR (cp_err, "");
  CHECK_INT (PERM ("e"), 0755);
  CHECK_INT (PERM ("e/f"), 0754);
  CHECK_INT (lst ("e/f").st_mtime, 2000000);
  CHECK_INT (lst ("e/f").st_atime, 1000000);
  CHECK_INT (lst ("e").st_mtime, 4000000);
  CHECK_STR (link_target ("e/l"), "f");
  CHECK_INT (lst ("e/h").st_ino, lst ("e/f").st_ino);
  CHECK (S_ISFIFO (file_mode ("e/p")));
  CHECK_INT (PERM ("e/p"), 0640);
  CHECK_INT (CP ("--archive", "d", "e2"), 0);
  CHECK_INT (PERM ("e2/f"), 0754);
}

TEST (main_archive_no_preserve_mode)
{
  umask (022);
  write_file ("f", "F", 0700);
  set_times ("f", 5, 6);
  CHECK_INT (CP ("-a", "--no-preserve=mode", "f", "g"), 0);
  CHECK_INT (PERM ("g"), 0644);   /* default mode under umask 022 */
  CHECK_INT (lst ("g").st_mtime, 6);
  /* --no-preserve=all keeps nothing; links not preserved either */
  CHECK_INT (CP ("-a", "--no-preserve=all", "f", "h"), 0);
  CHECK (lst ("h").st_mtime != 6);
}

TEST (main_preserve_options)
{
  umask (077);
  write_file ("f", "F", 0754);
  set_times ("f", 50, 60);
  CHECK_INT (CP ("-p", "f", "p"), 0);
  CHECK_INT (PERM ("p"), 0754);
  CHECK_INT (lst ("p").st_mtime, 60);
  CHECK_INT (CP ("--preserve", "f", "q"), 0);
  CHECK_INT (PERM ("q"), 0754);
  CHECK_INT (lst ("q").st_mtime, 60);
  CHECK_INT (CP ("--preserve=timestamps", "f", "r"), 0);
  CHECK_INT (PERM ("r"), 0700);
  CHECK_INT (lst ("r").st_mtime, 60);
  CHECK_INT (CP ("--preserve=mode", "f", "s"), 0);
  CHECK_INT (PERM ("s"), 0754);
  CHECK (lst ("s").st_mtime != 60);
  CHECK_INT (CP ("--preserve=ownership", "f", "o"), 0);
  CHECK_INT (lst ("o").st_uid, geteuid ());
  CHECK_INT (CP ("f", "plain"), 0);
  CHECK_INT (PERM ("plain"), 0700);
  CHECK (lst ("plain").st_mtime != 60);
  CHECK_INT (CP ("-p", "--no-preserve=timestamps", "f", "t"), 0);
  CHECK (lst ("t").st_mtime != 60);
  CHECK_INT (PERM ("t"), 0754);
}

TEST (main_preserve_links_option)
{
  write_file ("a", "A", 0644);
  CHECK (link ("a", "b") == 0);
  make_dir ("d", 0755);
  CHECK_INT (CP ("--preserve=links", "a", "b", "d"), 0);
  CHECK_INT (lst ("d/a").st_ino, lst ("d/b").st_ino);
}

TEST (main_preserve_invalid)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("--preserve=bogus", "a", "b"), 1);
  CHECK_CONTAINS (cp_err, "cp: invalid argument 'bogus' for '--preserve'\n");
  CHECK_CONTAINS (cp_err, TRY);
  CHECK_INT (CP ("a", "b", "--no-preserve"), 1);   /* requires argument */
  CHECK_CONTAINS (cp_err, "requires an argument");
  CHECK (!exists ("b"));
}

TEST (main_preserve_context_without_selinux)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("--preserve=context", "a", "b"), 1);
  CHECK_STR (cp_err, "cp: cannot preserve security context without an "
                     "SELinux-enabled kernel\n");
  CHECK (!exists ("b"));
  /* turning it back off afterwards is fine */
  CHECK_INT (CP ("--preserve=context", "--no-preserve=context", "a", "b"), 0);
  CHECK_FILE ("b", "A");
  /* -a does not require it */
  CHECK_INT (CP ("-a", "a", "c"), 0);
}

TEST (main_preserve_xattr_without_support)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("--preserve=xattr", "a", "b"), 1);
  CHECK_STR (cp_err, "cp: cannot preserve extended attributes, cp is built "
                     "without xattr support\n");
  CHECK (!exists ("b"));
  CHECK_INT (CP ("--preserve=all", "a", "c"), 0);   /* xattr not required */
  CHECK_FILE ("c", "A");
}

/* ---------- -f, -i, -n, -u, --remove-destination ---------- */

TEST (main_force_replaces_unwritable)
{
  if (geteuid () == 0)
    SKIP ("root can write read-only files");
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0444);
  CHECK_INT (CP ("a", "b"), 1);
  CHECK_STR (cp_err, "cp: cannot create regular file 'b': Permission denied\n");
  CHECK_FILE ("b", "old");
  ino_t ino = lst ("b").st_ino;
  CHECK_INT (CP ("-f", "a", "b"), 0);
  CHECK_FILE ("b", "new");
  CHECK (lst ("b").st_ino != ino);
  CHECK_INT (PERM ("b"), 0644);
}

TEST (main_remove_destination)
{
  write_file ("a", "new", 0600);
  write_file ("other", "old", 0644);
  CHECK (link ("other", "b") == 0);
  CHECK_INT (CP ("--remove-destination", "a", "b"), 0);
  CHECK_FILE ("b", "new");
  CHECK_FILE ("other", "old");
  CHECK (lst ("b").st_ino != lst ("other").st_ino);
  CHECK_INT (lst ("other").st_nlink, 1);
  /* without it, the shared inode is overwritten */
  write_file ("c", "x", 0644);
  CHECK (link ("c", "c2") == 0);
  CHECK_INT (CP ("a", "c"), 0);
  CHECK_FILE ("c2", "new");
}

TEST (main_interactive_no)
{
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_stdin ("n\n");
  /* declining is reported through the exit status (9.x behaviour) */
  CHECK_INT (CP ("-i", "a", "b"), 1);
  CHECK_STR (cp_err, "cp: overwrite 'b'? ");
  CHECK_STR (cp_out, "");
  CHECK_FILE ("b", "old");
  /* EOF on stdin counts as "no" */
  set_stdin ("");
  CHECK_INT (CP ("-i", "a", "b"), 1);
  CHECK_FILE ("b", "old");
}

TEST (main_interactive_yes)
{
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_stdin ("y\n");
  CHECK_INT (CP ("--interactive", "a", "b"), 0);
  CHECK_STR (cp_err, "cp: overwrite 'b'? ");
  CHECK_FILE ("b", "new");
}

TEST (main_interactive_no_prompt_for_new_dest)
{
  write_file ("a", "new", 0644);
  set_stdin ("");
  CHECK_INT (CP ("-i", "a", "b"), 0);
  CHECK_STR (cp_err, "");
  CHECK_FILE ("b", "new");
}

TEST (main_no_clobber)
{
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CHECK_INT (CP ("-n", "a", "b"), 0);
  CHECK_STR (cp_err, "");
  CHECK_FILE ("b", "old");
  CHECK_INT (CP ("--no-clobber", "a", "b"), 0);
  CHECK_FILE ("b", "old");
  CHECK_INT (CP ("-n", "a", "c"), 0);
  CHECK_FILE ("c", "new");
}

TEST (main_n_and_i_last_wins)
{
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  set_stdin ("y\n");
  /* -n then -i: -i wins, but -n has already forced update=none */
  CHECK_INT (CP ("-n", "-i", "a", "b"), 0);
  CHECK_STR (cp_err, "cp: overwrite 'b'? ");
  CHECK_FILE ("b", "new");
  write_file ("b", "old", 0644);
  set_stdin ("y\n");
  CHECK_INT (CP ("-i", "-n", "a", "b"), 0);
  CHECK_STR (cp_err, "");
  CHECK_FILE ("b", "old");
}

TEST (main_update_variants)
{
  write_file ("a", "new", 0644);
  set_times ("a", 1000, 1000);
  write_file ("b", "old", 0644);
  set_times ("b", 2000, 2000);       /* dest newer */
  CHECK_INT (CP ("-u", "a", "b"), 0);
  CHECK_FILE ("b", "old");
  CHECK_INT (CP ("--update", "a", "b"), 0);
  CHECK_FILE ("b", "old");
  CHECK_INT (CP ("--update=older", "a", "b"), 0);
  CHECK_FILE ("b", "old");
  CHECK_INT (CP ("--update=none", "a", "b"), 0);
  CHECK_FILE ("b", "old");
  CHECK_INT (CP ("--update=none-fail", "a", "b"), 1);
  CHECK_STR (cp_err, "cp: not replacing 'b'\n");
  CHECK_FILE ("b", "old");
  CHECK_INT (CP ("--update=all", "a", "b"), 0);
  CHECK_FILE ("b", "new");
  /* dest older: -u copies */
  write_file ("c", "old", 0644);
  set_times ("c", 10, 10);
  CHECK_INT (CP ("-u", "a", "c"), 0);
  CHECK_FILE ("c", "new");
  /* abbreviation */
  write_file ("e", "old", 0644);
  CHECK_INT (CP ("--update=none-", "a", "e"), 1);
  CHECK_FILE ("e", "old");
}

TEST (main_update_invalid)
{
  write_file ("a", "new", 0644);
  CHECK_INT (CP ("--update=sometimes", "a", "b"), 1);
  CHECK_CONTAINS (cp_err, "cp: invalid argument 'sometimes' for '--update'\n");
  CHECK_CONTAINS (cp_err, "'none-fail'");
  CHECK_INT (CP ("--update=none", "a", "b"), 0);   /* creates when missing */
  CHECK_FILE ("b", "new");
  /* "none" is a prefix of "none-fail" but an exact match wins; "no" is
     ambiguous */
  CHECK_INT (CP ("--update=no", "a", "c"), 1);
  CHECK_CONTAINS (cp_err, "ambiguous argument 'no' for '--update'");
}

/* ---------- backups ---------- */

TEST (main_backup_simple)
{
  unsetenv ("VERSION_CONTROL");
  unsetenv ("SIMPLE_BACKUP_SUFFIX");
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CHECK_INT (CP ("-b", "a", "b"), 0);
  CHECK_FILE ("b", "new");
  CHECK_FILE ("b~", "old");
}

TEST (main_backup_numbered_and_suffix)
{
  unsetenv ("VERSION_CONTROL");
  unsetenv ("SIMPLE_BACKUP_SUFFIX");
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CHECK_INT (CP ("--backup=numbered", "a", "b"), 0);
  CHECK_FILE ("b.~1~", "old");
  CHECK_INT (CP ("--backup=t", "a", "b"), 0);
  CHECK_FILE ("b.~2~", "new");
  write_file ("c", "old", 0644);
  CHECK_INT (CP ("-S", ".bak", "a", "c"), 0);     /* -S implies backups */
  CHECK_FILE ("c.bak", "old");
  write_file ("e", "old", 0644);
  CHECK_INT (CP ("--suffix=.orig", "--backup=simple", "a", "e"), 0);
  CHECK_FILE ("e.orig", "old");
  CHECK (!exists ("e~"));
  write_file ("f", "old", 0644);
  CHECK_INT (CP ("--backup=none", "a", "f"), 0);
  CHECK_FILE ("f", "new");
  CHECK (!exists ("f~"));
}

TEST (main_backup_env)
{
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  setenv ("VERSION_CONTROL", "numbered", 1);
  CHECK_INT (CP ("--backup", "a", "b"), 0);
  CHECK_FILE ("b.~1~", "old");
  setenv ("VERSION_CONTROL", "simple", 1);
  setenv ("SIMPLE_BACKUP_SUFFIX", ".s", 1);
  CHECK_INT (CP ("-b", "a", "b"), 0);
  CHECK_FILE ("b.s", "new");
  /* VERSION_CONTROL is not consulted without -b */
  write_file ("c", "old", 0644);
  CHECK_INT (CP ("a", "c"), 0);
  CHECK (!exists ("c.s") && !exists ("c.~1~"));
  setenv ("VERSION_CONTROL", "bogus", 1);
  CHECK_INT (CP ("-b", "a", "b"), 1);
  CHECK_CONTAINS (cp_err, "invalid argument 'bogus' for '$VERSION_CONTROL'");
}

TEST (main_backup_invalid)
{
  unsetenv ("VERSION_CONTROL");
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CHECK_INT (CP ("--backup=sometimes", "a", "b"), 1);
  CHECK_CONTAINS (cp_err, "cp: invalid argument 'sometimes' for 'backup type'\n");
  CHECK_FILE ("b", "old");
}

TEST (main_backup_conflicts)
{
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  CHECK_INT (CP ("-b", "-n", "a", "b"), 1);
  CHECK_STR (cp_err, "cp: --backup is mutually exclusive with -n or "
                     "--update=none-fail\n" TRY);
  CHECK_INT (CP ("-S", "x", "--update=none", "a", "b"), 1);
  CHECK_CONTAINS (cp_err, "mutually exclusive");
  CHECK_INT (CP ("--backup", "--update=none-fail", "a", "b"), 1);
  CHECK_CONTAINS (cp_err, "mutually exclusive");
  set_times ("a", 3000, 3000);
  set_times ("b", 1000, 1000);
  CHECK_INT (CP ("-b", "--update=older", "a", "b"), 0);  /* fine */
  CHECK_FILE ("b~", "old");
  CHECK_FILE ("b", "new");
}

TEST (main_force_backup_same_file)
{
  unsetenv ("VERSION_CONTROL");
  unsetenv ("SIMPLE_BACKUP_SUFFIX");
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("-f", "-b", "a", "a"), 0);
  CHECK_FILE ("a", "A");
  CHECK_FILE ("a~", "A");
  CHECK_INT (CP ("--force", "--backup=numbered", "a", "a"), 0);
  CHECK_FILE ("a.~1~", "A");
}

/* ---------- links ---------- */

TEST (main_hard_link)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("-l", "a", "b"), 0);
  CHECK_INT (lst ("a").st_ino, lst ("b").st_ino);
  CHECK_INT (CP ("--link", "a", "c"), 0);
  CHECK_INT (lst ("c").st_nlink, 3);
}

TEST (main_symbolic_link)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("-s", "a", "b"), 0);
  CHECK_STR (link_target ("b"), "a");
  CHECK_INT (CP ("--symbolic-link", "a", "c"), 0);
  CHECK_STR (link_target ("c"), "a");
  make_dir ("d", 0755);
  CHECK_INT (CP ("-s", "a", "d/x"), 1);
  CHECK_STR (cp_err, "cp: d/x: can make relative symbolic links only in "
                     "current directory\n");
}

TEST (main_link_and_symlink_conflict)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("-l", "-s", "a", "b"), 1);
  CHECK_STR (cp_err, "cp: cannot make both hard and symbolic links\n" TRY);
  CHECK (!exists ("b"));
}

/* ---------- --parents ---------- */

TEST (main_parents)
{
  umask (022);
  make_dir ("a", 0755);
  make_dir ("a/b", 0711);
  write_file ("a/b/f", "F", 0644);
  make_dir ("d", 0755);
  CHECK_INT (CP ("--parents", "a/b/f", "d"), 0);
  CHECK_FILE ("d/a/b/f", "F");
  CHECK_INT (PERM ("d/a/b"), 0711);
  CHECK_INT (CP ("--path", "a/b/f", "-v", "-t", "e"), 1);
  CHECK_STR (cp_err, "cp: target directory 'e': No such file or directory\n");
  make_dir ("e", 0755);
  CHECK_INT (CP ("--path", "a/b/f", "-v", "-t", "e"), 0);
  CHECK_STR (cp_out, "a -> e/a\na/b -> e/a/b\n'a/b/f' -> 'e/a/b/f'\n");
}

TEST (main_parents_needs_directory)
{
  make_dir ("a", 0755);
  write_file ("a/f", "F", 0644);
  CHECK_INT (CP ("--parents", "a/f", "x"), 1);
  CHECK_STR (cp_err, "cp: with --parents, the destination must be a directory\n" TRY);
  CHECK (!exists ("x"));
}

TEST (main_parents_preserve_dir_attrs)
{
  umask (077);
  make_dir ("a", 0750);
  write_file ("a/f", "F", 0640);
  set_times ("a", 7000, 8000);
  make_dir ("d", 0755);
  CHECK_INT (CP ("--parents", "-p", "a/f", "d"), 0);
  CHECK_INT (PERM ("d/a"), 0750);
  CHECK_INT (lst ("d/a").st_mtime, 8000);
  CHECK_INT (PERM ("d/a/f"), 0640);
}

TEST (main_parents_existing_not_dir)
{
  make_dir ("a", 0755);
  write_file ("a/f", "F", 0644);
  make_dir ("d", 0755);
  write_file ("d/a", "X", 0644);
  CHECK_INT (CP ("--parents", "a/f", "d"), 1);
  CHECK_STR (cp_err, "cp: 'd/a' exists but is not a directory\n");
}

TEST (main_parents_recursive_dir)
{
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  write_file ("a/b/f", "F", 0644);
  make_dir ("d", 0755);
  CHECK_INT (CP ("-R", "--parents", "a/b/", "d"), 0);
  CHECK_FILE ("d/a/b/f", "F");
}

/* ---------- --strip-trailing-slashes, --keep-directory-symlink ---------- */

TEST (main_strip_trailing_slashes)
{
  make_dir ("real", 0755);
  write_file ("real/f", "F", 0644);
  CHECK (symlink ("real", "lnk") == 0);
  make_dir ("d", 0755);
  CHECK_INT (CP ("-R", "--strip-trailing-slashes", "lnk/", "d"), 0);
  CHECK_STR (link_target ("d/lnk"), "real");
  make_dir ("e", 0755);
  CHECK_INT (CP ("-R", "lnk/", "e"), 0);
  CHECK (S_ISDIR (file_mode ("e/lnk")));
}

static void
keep_symlink_setup (void)
{
  make_dir ("src", 0755);
  make_dir ("src/sub", 0755);
  write_file ("src/sub/f", "F", 0644);
  make_dir ("dst", 0755);
  make_dir ("elsewhere", 0755);
  CHECK (symlink ("../elsewhere", "dst/sub") == 0);
}

TEST (main_keep_directory_symlink_default_refuses)
{
  keep_symlink_setup ();
  CHECK_INT (CP ("-RT", "src", "dst"), 1);
  CHECK_STR (cp_err, "cp: cannot overwrite non-directory 'dst/sub' with "
                     "directory 'src/sub'\n");
  CHECK (!exists ("elsewhere/f"));
  CHECK_STR (link_target ("dst/sub"), "../elsewhere");
}

TEST (main_keep_directory_symlink_with_copy_contents)
{
  keep_symlink_setup ();
  CHECK_INT (CP ("-RT", "--copy-contents", "--keep-directory-symlink",
                 "src", "dst"), 0);
  CHECK_STR (cp_err, "");
  CHECK_FILE ("elsewhere/f", "F");
  CHECK_STR (link_target ("dst/sub"), "../elsewhere");
}

TEST_XFAIL (main_keep_directory_symlink,
            "--keep-directory-symlink is ignored with plain -R: copy.c's "
            "use_lstat test only consults x->keep_directory_symlink when "
            "x->copy_as_regular is true, and cp_main sets copy_as_regular = "
            "copy_contents for -R, so without --copy-contents the existing "
            "dst/sub -> dir symlink is lstat'ed and cp fails with "
            "'cannot overwrite non-directory' instead of following it")
{
  keep_symlink_setup ();
  CHECK_INT (CP ("-RT", "--keep-directory-symlink", "src", "dst"), 0);
  CHECK_FILE ("elsewhere/f", "F");
  CHECK_STR (link_target ("dst/sub"), "../elsewhere");
}

/* ---------- --sparse, --reflink, --attributes-only, --copy-contents ---------- */

static void
make_sparse (char const *name, off_t size)
{
  int fd = open (name, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK (fd >= 0);
  CHECK (ftruncate (fd, size) == 0);
  CHECK (pwrite (fd, "x", 1, size - 1) == 1);
  close (fd);
}

TEST (main_sparse_modes)
{
  off_t sz = 4 * 1024 * 1024;
  make_sparse ("s", sz);
  CHECK_INT (CP ("--sparse=never", "s", "n"), 0);
  CHECK_INT (lst ("n").st_size, sz);
  CHECK (lst ("n").st_blocks * 512 >= sz);
  CHECK_INT (CP ("--sparse=auto", "s", "a"), 0);
  CHECK_INT (lst ("a").st_size, sz);
  CHECK (lst ("a").st_blocks * 512 < sz / 2);
  CHECK_INT (CP ("--sparse=always", "s", "w"), 0);
  CHECK (lst ("w").st_blocks * 512 < sz / 2);
  /* a fully written zero file becomes sparse only with always */
  int fd = open ("z", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  static char zeros[1 << 20];
  for (int i = 0; i < 4; i++)
    CHECK (write (fd, zeros, sizeof zeros) == sizeof zeros);
  close (fd);
  CHECK_INT (CP ("--sparse=always", "z", "zs"), 0);
  CHECK_INT (lst ("zs").st_size, sz);
  CHECK (lst ("zs").st_blocks * 512 < sz / 2);
  CHECK_INT (CP ("--sparse=auto", "z", "za"), 0);
  CHECK (lst ("za").st_blocks * 512 >= sz);
  char *c = read_file ("n");
  CHECK (c[sz - 1] == 'x' && c[0] == 0);
  free (c);
}

TEST (main_sparse_invalid)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("--sparse=sometimes", "a", "b"), 1);
  CHECK_CONTAINS (cp_err, "cp: invalid argument 'sometimes' for '--sparse'\n");
  CHECK_CONTAINS (cp_err, "Valid arguments are:\n  - 'never'\n  - 'auto'\n  - 'always'\n");
  CHECK_INT (CP ("--sparse=a", "a", "b"), 1);
  CHECK_CONTAINS (cp_err, "ambiguous argument 'a' for '--sparse'");
  CHECK_INT (CP ("--sparse=ne", "a", "b"), 0);
  CHECK_FILE ("b", "A");
}

TEST (main_reflink_modes)
{
  write_file ("a", "A", 0644);
  /* tmpfs has no FICLONE: --reflink (=always) fails */
  CHECK_INT (CP ("--reflink", "a", "b"), 1);
  CHECK_CONTAINS (cp_err, "cp: failed to clone 'b' from 'a'");
  CHECK_INT (CP ("--reflink=always", "a", "c"), 1);
  CHECK_CONTAINS (cp_err, "failed to clone");
  CHECK_INT (CP ("--reflink=auto", "a", "d"), 0);
  CHECK_FILE ("d", "A");
  CHECK_INT (CP ("--reflink=never", "a", "e"), 0);
  CHECK_FILE ("e", "A");
  CHECK_INT (CP ("--reflink=bogus", "a", "f"), 1);
  CHECK_CONTAINS (cp_err, "invalid argument 'bogus' for '--reflink'");
  CHECK (!exists ("f"));
}

TEST (main_reflink_sparse_conflict)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("--reflink=always", "--sparse=never", "a", "b"), 1);
  CHECK_STR (cp_err, "cp: --reflink can be used only with --sparse=auto\n" TRY);
  CHECK_INT (CP ("--reflink", "--sparse=always", "a", "b"), 1);
  CHECK_STR (cp_err, "cp: --reflink can be used only with --sparse=auto\n" TRY);
  /* --reflink=auto with --sparse=never is accepted (reflink disabled) */
  CHECK_INT (CP ("--reflink=auto", "--sparse=never", "a", "b"), 0);
  CHECK_FILE ("b", "A");
  /* later --reflink=never makes it fine */
  CHECK_INT (CP ("--reflink", "--reflink=never", "--sparse=never", "a", "c"), 0);
}

TEST (main_sparse_never_disables_reflink_debug)
{
  write_file ("a", "AAAA", 0644);
  CHECK_INT (CP ("--debug", "--sparse=never", "a", "b"), 0);
  CHECK_CONTAINS (cp_out, "reflink: no");
  CHECK_INT (CP ("--debug", "a", "c"), 0);
  CHECK_CONTAINS (cp_out, "reflink: unsupported");
}

TEST (main_attributes_only)
{
  write_file ("a", "data", 0751);
  set_times ("a", 11, 22);
  CHECK_INT (CP ("--attributes-only", "a", "b"), 0);
  CHECK_INT (lst ("b").st_size, 0);
  write_file ("c", "keep", 0600);
  CHECK_INT (CP ("--attributes-only", "-p", "a", "c"), 0);
  CHECK_FILE ("c", "keep");
  CHECK_INT (PERM ("c"), 0751);
  CHECK_INT (lst ("c").st_mtime, 22);
}

TEST (main_copy_contents_fifo)
{
  make_dir ("d", 0755);
  CHECK (mkfifo ("d/p", 0644) == 0);
  write_file ("d/f", "F", 0644);
  CHECK_INT (CP ("-R", "d", "e"), 0);
  CHECK (S_ISFIFO (file_mode ("e/p")));
  fflush (NULL);
  pid_t w = fork ();
  if (w == 0)
    {
      int fd = open ("d/p", O_WRONLY);
      if (write (fd, "piped", 5) != 5)
        _exit (1);
      close (fd);
      _exit (0);
    }
  CHECK_INT (CP ("-R", "--copy-contents", "d", "g"), 0);
  waitpid (w, NULL, 0);
  CHECK (S_ISREG (file_mode ("g/p")));
  CHECK_FILE ("g/p", "piped");
  CHECK_FILE ("g/f", "F");
}

TEST (main_nonrecursive_fifo_read_as_regular)
{
  CHECK (mkfifo ("p", 0644) == 0);
  fflush (NULL);
  pid_t w = fork ();
  if (w == 0)
    {
      int fd = open ("p", O_WRONLY);
      if (write (fd, "fifo!", 5) != 5)
        _exit (1);
      close (fd);
      _exit (0);
    }
  CHECK_INT (CP ("p", "out"), 0);
  waitpid (w, NULL, 0);
  CHECK (S_ISREG (file_mode ("out")));
  CHECK_FILE ("out", "fifo!");
}

/* ---------- -v, --debug, -x, -Z ---------- */

TEST (main_verbose)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("-v", "a", "b"), 0);
  CHECK_STR (cp_out, "'a' -> 'b'\n");
  CHECK_STR (cp_err, "");
  unsetenv ("VERSION_CONTROL");
  CHECK_INT (CP ("--verbose", "-b", "a", "b"), 0);
  CHECK_STR (cp_out, "'a' -> 'b' (backup: 'b~')\n");
}

TEST (main_debug_implies_verbose)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("--debug", "a", "b"), 0);
  CHECK (strncmp (cp_out, "'a' -> 'b'", 10) == 0);
  CHECK_CONTAINS (cp_out, "copy offload:");
  CHECK_CONTAINS (cp_out, "sparse detection:");
  CHECK_FILE ("b", "A");
  CHECK_INT (CP ("-v", "a", "c"), 0);
  CHECK (!strstr (cp_out, "copy offload"));
}

TEST (main_one_file_system)
{
  make_dir ("d", 0755);
  make_dir ("d/s", 0755);
  write_file ("d/s/f", "F", 0644);
  CHECK_INT (CP ("-Rx", "d", "e"), 0);
  CHECK_FILE ("e/s/f", "F");
  CHECK_INT (CP ("-R", "--one-file-system", "d", "g"), 0);
  CHECK_FILE ("g/s/f", "F");
}

TEST (main_context_options_without_selinux)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("-Z", "a", "b"), 0);          /* silently ignored */
  CHECK_STR (cp_err, "");
  CHECK_FILE ("b", "A");
  CHECK_INT (CP ("--context", "a", "c"), 0);
  CHECK_STR (cp_err, "");
  CHECK_INT (CP ("--context=system_u:object_r:tmp_t:s0", "a", "d"), 0);
  CHECK_STR (cp_err, "cp: warning: ignoring --context; it requires an "
                     "SELinux-enabled kernel\n");
  CHECK_FILE ("d", "A");
  /* -Z overrides the context part of -a (no error) */
  CHECK_INT (CP ("-a", "-Z", "a", "e"), 0);
  CHECK_STR (cp_err, "");
}

TEST (main_utf8_locale)
{
  cp_locale = "C.UTF-8";
  CHECK_INT (CP ("--version"), 0);
  if (!strstr (cp_out, "Torbj\303\266rn"))
    SKIP ("C.UTF-8 locale not available");
  CHECK_CONTAINS (cp_out, "Written by Torbj\303\266rn Granlund, David MacKenzie, and Jim Meyering.\n");
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("--sparse=bogus", "a", "b"), 1);
  CHECK_CONTAINS (cp_err, "cp: invalid argument \342\200\230bogus\342\200\231 for "
                          "\342\200\230--sparse\342\200\231\n");
  /* file names use shell quoting regardless of locale */
  CHECK_INT (CP ("nosuch", "b"), 1);
  CHECK_STR (cp_err, "cp: cannot stat 'nosuch': No such file or directory\n");
}

TEST (main_preserve_context_with_Z_still_fails)
{
  write_file ("a", "A", 0644);
  CHECK_INT (CP ("--preserve=context", "-Z", "a", "b"), 1);
  CHECK_STR (cp_err, "cp: cannot preserve security context without an "
                     "SELinux-enabled kernel\n");
}

/* ---------- stdin is closed at exit ---------- */

TEST (main_posixly_correct_dangling_destination)
{
  write_file ("a", "A", 0644);
  CHECK (symlink ("target", "lnk") == 0);
  CHECK_INT (CP ("a", "lnk"), 1);
  CHECK_STR (cp_err, "cp: not writing through dangling symlink 'lnk'\n");
  CHECK (!exists ("target"));
  setenv ("POSIXLY_CORRECT", "1", 1);
  CHECK_INT (CP ("a", "lnk"), 0);
  unsetenv ("POSIXLY_CORRECT");
  CHECK_FILE ("target", "A");
}

TEST (main_stdout_write_error_on_verbose)
{
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  close (fd);
  write_file ("a", "A", 0644);
  int rc;
  RUN_CAPTURED (rc, (freopen ("/dev/full", "w", stdout),
                     exit (cp_main (4, (char *[]) { strdup ("cp"), strdup ("-v"),
                                              strdup ("a"), strdup ("b"),
                                              NULL })), 0));
  CHECK_INT (rc, 1);
  CHECK_CONTAINS (cp_err, "write error");
  CHECK_FILE ("b", "A");
}

/* ---------- added by the independent verifier ---------- */

/* A readable, root-owned set-user-ID regular file, or NULL.  */
static char const *
root_setuid_file (void)
{
  static char const *const cands[] = { "/usr/bin/passwd", "/usr/bin/su",
    "/usr/bin/mount", "/usr/bin/umount", "/usr/bin/chsh", "/bin/su", NULL };
  for (int i = 0; cands[i]; i++)
    {
      struct stat st;
      if (stat (cands[i], &st) == 0 && S_ISREG (st.st_mode)
          && (st.st_mode & S_ISUID) && st.st_uid == 0
          && access (cands[i], R_OK) == 0)
        return cands[i];
    }
  return NULL;
}

TEST (main_preserve_ownership_failure_drops_setuid)
{
  /* -p, -a and --preserve=ownership try to give the copy to root; that
     fails for a normal user (tolerated), and then the set-user-ID bit is
     NOT carried over.  Without ownership preservation it would be.  */
  if (geteuid () == 0)
    SKIP ("root can chown");
  char const *s = root_setuid_file ();
  if (!s)
    SKIP ("no readable root-owned set-user-ID file in this image");
  mode_t perm = fst (s).st_mode & 07777;
  CHECK_INT (CP ("-p", s, "p"), 0);
  CHECK_STR (cp_err, "");
  CHECK_INT (PERM ("p"), perm & ~(S_ISUID | S_ISGID | S_ISVTX));
  CHECK_INT (lst ("p").st_uid, geteuid ());
  CHECK_INT (CP ("-a", s, "a"), 0);
  CHECK_STR (cp_err, "");
  CHECK_INT (PERM ("a"), perm & ~(S_ISUID | S_ISGID | S_ISVTX));
  /* --preserve=mode alone keeps the bit (nothing was chowned) */
  CHECK_INT (CP ("--preserve=mode", s, "m"), 0);
  CHECK_INT (PERM ("m"), perm);
  CHECK_INT (CP ("--preserve=mode,ownership", s, "o"), 0);
  CHECK_INT (PERM ("o"), perm & ~(S_ISUID | S_ISGID | S_ISVTX));
}

TEST (main_require_preserve_makes_failures_fatal)
{
  /* Copying onto /dev/null (owned by root): writing works, but preserving
     its times fails with EPERM.  -p, -a and --preserve=ATTR all set
     require_preserve, so that failure makes cp exit 1.  */
  if (geteuid () == 0)
    SKIP ("root may change /dev/null's times");
  struct stat dn;
  if (stat ("/dev/null", &dn) != 0 || !S_ISCHR (dn.st_mode)
      || dn.st_uid == geteuid () || access ("/dev/null", W_OK) != 0)
    SKIP ("/dev/null is not a writable device owned by someone else");
  write_file ("f", "F", 0644);
  CHECK_INT (CP ("-p", "f", "/dev/null"), 1);
  CHECK_STR (cp_err,
             "cp: preserving times for '/dev/null': Operation not permitted\n");
  CHECK_INT (CP ("--preserve=timestamps", "f", "/dev/null"), 1);
  CHECK_STR (cp_err,
             "cp: preserving times for '/dev/null': Operation not permitted\n");
  CHECK_INT (CP ("-a", "f", "/dev/null"), 1);
  CHECK_INT (CP ("--preserve", "f", "/dev/null"), 1);
  CHECK_STR (cp_err,
             "cp: preserving times for '/dev/null': Operation not permitted\n");
  /* plain copy: no attributes, success */
  CHECK_INT (CP ("f", "/dev/null"), 0);
  CHECK_STR (cp_err, "");
}

TEST (main_one_file_system_skips_other_fs)
{
  /* -x: a directory on another file system (reached through a followed
     symlink) is created but its contents are not copied.  */
  char shm[64];
  snprintf (shm, sizeof shm, "/dev/shm/cpunit-x-%d", (int) getpid ());
  struct stat here, there;
  if (stat (".", &here) != 0 || stat ("/dev/shm", &there) != 0
      || here.st_dev == there.st_dev || mkdir (shm, 0755) != 0)
    SKIP ("no writable /dev/shm on a separate file system");
  char inner[96];
  snprintf (inner, sizeof inner, "%s/f", shm);
  write_file (inner, "F", 0644);
  make_dir ("d", 0755);
  write_file ("d/local", "L", 0644);
  CHECK (symlink (shm, "d/m") == 0);
  int rx = CP ("-RLx", "d", "e");
  int ry = CP ("-RL", "d", "g");
  unlink (inner);
  rmdir (shm);
  CHECK_INT (rx, 0);
  CHECK_INT (ry, 0);
  CHECK_FILE ("e/local", "L");
  CHECK (S_ISDIR (file_mode ("e/m")));
  CHECK (!exists ("e/m/f"));
  CHECK_FILE ("g/m/f", "F");
}
