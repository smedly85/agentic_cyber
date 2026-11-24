/* cp.c: do_copy, called directly with a prepared cp_options.  */
#define main cp_main
#include "cp.c"
#undef main
#include "unit.h"
#include "test_cp_util.h"

SIGNATURE (do_copy, bool, int, char **, char const *, bool,
           struct cp_options *);

static struct cp_options
opts (void)
{
  struct cp_options x;
  unsetenv ("POSIXLY_CORRECT");
  cp_option_init (&x);
  x.dereference = DEREF_ALWAYS;     /* as main would set for non -R */
  hash_init ();
  return x;
}

/* argv-like writable array */
static char **
av (int n, ...)
{
  va_list ap;
  va_start (ap, n);
  char **v = calloc (n + 1, sizeof *v);
  for (int i = 0; i < n; i++)
    v[i] = strdup (va_arg (ap, char const *));
  va_end (ap);
  return v;
}

#define DO(rc, n, files, tdir, notd, xp) \
  RUN_CAPTURED (rc, do_copy (n, files, tdir, notd, xp))

static char const try_help[] = "Try 'cp --help' for more information.\n";

TEST (do_copy_no_operands)
{
  struct cp_options x = opts ();
  int rc;
  DO (rc, 0, av (0), NULL, false, &x);
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (cp_err, "cp: missing file operand\nTry 'cp --help' for more information.\n");
  CHECK_STR (cp_out, "");
  /* -t DIR with no sources is the same error */
  make_dir ("d", 0755);
  DO (rc, 0, av (0), "d", false, &x);
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (cp_err, "cp: missing file operand\nTry 'cp --help' for more information.\n");
  DO (rc, -1, av (0), "d", true, &x);
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_CONTAINS (cp_err, "missing file operand");
}

TEST (do_copy_missing_destination)
{
  struct cp_options x = opts ();
  int rc;
  write_file ("a b", "x", 0644);
  DO (rc, 1, av (1, "a b"), NULL, false, &x);
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (cp_err, "cp: missing destination file operand after 'a b'\n"
                     "Try 'cp --help' for more information.\n");
  DO (rc, 1, av (1, "a b"), NULL, true, &x);
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_CONTAINS (cp_err, "missing destination file operand after 'a b'");
  CHECK (!exists ("b"));
}

TEST (do_copy_one_source_with_target_dir)
{
  struct cp_options x = opts ();
  write_file ("a", "hello", 0640);
  make_dir ("d", 0755);
  char **f = av (1, "a");
  CHECK (do_copy (1, f, "d", false, &x));
  CHECK_FILE ("d/a", "hello");
  CHECK_INT (PERM ("d/a"), 0640);
  CHECK (x.dest_info == NULL);    /* hash tables only for >= 2 files */
  CHECK (x.src_info == NULL);
  CHECK_STR (f[0], "a");
}

TEST (do_copy_two_sources_init_hashes)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  make_dir ("d", 0755);
  CHECK (do_copy (2, av (2, "a", "b"), "d", false, &x));
  CHECK_FILE ("d/a", "A");
  CHECK_FILE ("d/b", "B");
  CHECK (x.dest_info != NULL);
  CHECK (x.src_info != NULL);
}

TEST (do_copy_last_operand_is_directory)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  make_dir ("d", 0755);
  CHECK (do_copy (3, av (3, "a", "b", "d"), NULL, false, &x));
  CHECK_FILE ("d/a", "A");
  CHECK_FILE ("d/b", "B");
  CHECK (x.dest_info != NULL);
  /* 2 operands, last a dir: n_files becomes 1, no hash tables */
  struct cp_options y = opts ();
  make_dir ("e", 0755);
  CHECK (do_copy (2, av (2, "a", "e"), NULL, false, &y));
  CHECK_FILE ("e/a", "A");
  CHECK (y.dest_info == NULL);
}

TEST (do_copy_two_operands_file_to_file)
{
  struct cp_options x = opts ();
  write_file ("a", "new", 0600);
  write_file ("b", "old-content", 0644);
  ino_t ino = lst ("b").st_ino;
  CHECK (do_copy (2, av (2, "a", "b"), NULL, false, &x));
  CHECK_FILE ("b", "new");
  CHECK_INT (lst ("b").st_ino, ino);      /* overwritten in place */
  CHECK_INT (PERM ("b"), 0644);           /* existing mode kept */
  CHECK_FILE ("a", "new");
}

TEST (do_copy_two_operands_new_destination)
{
  struct cp_options x = opts ();
  umask (022);
  write_file ("a", "data", 0666);
  CHECK (do_copy (2, av (2, "a", "new"), NULL, false, &x));
  CHECK_FILE ("new", "data");
  CHECK_INT (PERM ("new"), 0644);
}

TEST (do_copy_three_operands_last_missing)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  int rc;
  DO (rc, 3, av (3, "a", "b", "c"), NULL, false, &x);
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (cp_err, "cp: target 'c': No such file or directory\n");
  CHECK (!exists ("c"));
}

TEST (do_copy_three_operands_last_is_file)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  write_file ("c", "C", 0644);
  int rc;
  DO (rc, 3, av (3, "a", "b", "c"), NULL, false, &x);
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (cp_err, "cp: target 'c': Not a directory\n");
  CHECK_FILE ("c", "C");
}

TEST (do_copy_target_directory_errors)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  write_file ("f", "F", 0644);
  int rc;
  DO (rc, 1, av (1, "a"), "nosuch", false, &x);
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (cp_err, "cp: target directory 'nosuch': No such file or directory\n");
  DO (rc, 1, av (1, "a"), "f", false, &x);
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (cp_err, "cp: target directory 'f': Not a directory\n");
  CHECK_FILE ("f", "F");
}

TEST (do_copy_target_dir_unsearchable)
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  make_dir ("d", 0000);
  int rc;
  /* the directory opens (O_PATH) but creating inside fails */
  DO (rc, 1, av (1, "a"), "d", false, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: cannot stat 'd/a': Permission denied\n");
  chmod ("d", 0755);
  CHECK (!exists ("d/a"));
}

TEST (do_copy_t_and_T_conflict)
{
  struct cp_options x = opts ();
  make_dir ("d", 0755);
  write_file ("a", "A", 0644);
  int rc;
  DO (rc, 1, av (1, "a"), "d", true, &x);
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (cp_err, "cp: cannot combine --target-directory (-t) and "
                     "--no-target-directory (-T)\n");
  CHECK (!exists ("d/a"));
}

TEST (do_copy_T_extra_operand)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  int rc;
  DO (rc, 3, av (3, "a", "b", "c d"), NULL, true, &x);
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (cp_err, "cp: extra operand 'c d'\nTry 'cp --help' for more information.\n");
  CHECK_FILE ("b", "B");
}

TEST (do_copy_T_onto_directory)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  int rc;
  DO (rc, 2, av (2, "a", "d"), NULL, true, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: cannot overwrite directory 'd' with non-directory 'a'\n");
  CHECK (!exists ("d/a"));
}

TEST (do_copy_T_file_to_file)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  CHECK (do_copy (2, av (2, "a", "b"), NULL, true, &x));
  CHECK_FILE ("b", "A");
}

TEST (do_copy_T_dir_into_existing_dir_merges)
{
  struct cp_options x = opts ();
  x.recursive = true;
  x.dereference = DEREF_NEVER;
  x.copy_as_regular = false;
  make_dir ("src", 0755);
  write_file ("src/f", "F", 0644);
  make_dir ("dst", 0755);
  CHECK (do_copy (2, av (2, "src", "dst"), NULL, true, &x));
  CHECK_FILE ("dst/f", "F");
  CHECK (!exists ("dst/src"));
}

TEST (do_copy_dangling_symlink_destination)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  CHECK (symlink ("target", "lnk") == 0);
  int rc;
  DO (rc, 2, av (2, "a", "lnk"), NULL, false, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: not writing through dangling symlink 'lnk'\n");
  CHECK (!exists ("target"));
  CHECK_STR (link_target ("lnk"), "target");
  /* POSIXLY_CORRECT semantics */
  x.open_dangling_dest_symlink = true;
  CHECK (do_copy (2, av (2, "a", "lnk"), NULL, false, &x));
  CHECK_FILE ("target", "A");
  CHECK_STR (link_target ("lnk"), "target");
}

TEST (do_copy_parents_needs_directory)
{
  struct cp_options x = opts ();
  parents_option = true;
  write_file ("a", "A", 0644);
  int rc;
  DO (rc, 2, av (2, "a", "b"), NULL, false, &x);
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (cp_err, "cp: with --parents, the destination must be a directory\n"
                     "Try 'cp --help' for more information.\n");
  CHECK (!exists ("b"));
}

TEST (do_copy_parents_creates_tree_verbose)
{
  struct cp_options x = opts ();
  parents_option = true;
  x.verbose = true;
  umask (022);
  make_dir ("a", 0755);
  make_dir ("a/b", 0700);
  write_file ("a/b/f", "F", 0600);
  make_dir ("d", 0755);
  char **f = av (1, "a/b/f");
  int rc;
  DO (rc, 1, f, "d", false, &x);
  CHECK_INT (rc, 1);
  CHECK_STR (cp_out, "a -> d/a\na/b -> d/a/b\n'a/b/f' -> 'd/a/b/f'\n");
  CHECK_STR (cp_err, "");
  CHECK_FILE ("d/a/b/f", "F");
  CHECK_INT (PERM ("d/a"), 0755);
  CHECK_INT (PERM ("d/a/b"), 0700);
  CHECK_STR (f[0], "a/b/f");
}

TEST (do_copy_parents_restores_unwritable_parent_mode)
{
  struct cp_options x = opts ();
  parents_option = true;
  umask (022);
  make_dir ("a", 0755);
  write_file ("a/f", "F", 0644);
  chmod ("a", 0555);
  make_dir ("d", 0755);
  CHECK (do_copy (1, av (1, "a/f"), "d", false, &x));
  CHECK_FILE ("d/a/f", "F");
  CHECK_INT (PERM ("d/a"), 0555);      /* restored by re_protect */
  chmod ("d/a", 0755);
  chmod ("a", 0755);
}

TEST (do_copy_parents_preserve_timestamps_on_dirs)
{
  struct cp_options x = opts ();
  parents_option = true;
  x.preserve_timestamps = true;
  make_dir ("a", 0755);
  write_file ("a/f", "F", 0644);
  set_times ("a/f", 7, 8);
  set_times ("a", 100, 200);
  make_dir ("d", 0755);
  CHECK (do_copy (1, av (1, "a/f"), "d", false, &x));
  CHECK_INT (lst ("d/a").st_mtime, 200);
  CHECK_INT (lst ("d/a").st_atime, 100);
  CHECK_INT (lst ("d/a/f").st_mtime, 8);
}

TEST (do_copy_parents_trailing_slash_source_dir)
{
  struct cp_options x = opts ();
  parents_option = true;
  x.recursive = true;
  x.dereference = DEREF_NEVER;
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  write_file ("a/b/f", "F", 0644);
  make_dir ("d", 0755);
  char **f = av (1, "a/b//");
  CHECK (do_copy (1, f, "d", false, &x));
  CHECK_FILE ("d/a/b/f", "F");
  CHECK_STR (f[0], "a/b//");    /* only a private copy is stripped */
}

TEST (do_copy_parents_failure_continues)
{
  struct cp_options x = opts ();
  parents_option = true;
  make_dir ("a", 0755);
  write_file ("a/f", "F", 0644);
  write_file ("g", "G", 0644);
  make_dir ("d", 0755);
  write_file ("d/a", "file in the way", 0644);
  int rc;
  DO (rc, 2, av (2, "a/f", "g"), "d", false, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: 'd/a' exists but is not a directory\n");
  CHECK_FILE ("d/a", "file in the way");
  CHECK_FILE ("d/g", "G");                     /* next operand still copied */
}

TEST (do_copy_parents_re_protect_failure)
{
  /* the copy succeeds but re_protect cannot restore a parent's mode: the
     source dir was removed?  Simulate: parent restore with --preserve=mode
     where the copy itself fails, re_protect still runs.  */
  struct cp_options x = opts ();
  parents_option = true;
  x.preserve_mode = true;
  make_dir ("a", 0750);
  make_dir ("d", 0755);
  int rc;
  DO (rc, 1, av (1, "a/missing"), "d", false, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: cannot stat 'a/missing': No such file or directory\n");
  /* the parent was still created and re-protected to the source mode */
  CHECK_INT (PERM ("d/a"), 0750);
}

TEST (do_copy_strip_trailing_slashes)
{
  struct cp_options x = opts ();
  remove_trailing_slashes = true;
  x.recursive = true;
  x.dereference = DEREF_NEVER;
  make_dir ("real", 0755);
  write_file ("real/f", "F", 0644);
  CHECK (symlink ("real", "lnk") == 0);
  make_dir ("d", 0755);
  char **f = av (1, "lnk///");
  CHECK (do_copy (1, f, "d", false, &x));
  CHECK_STR (f[0], "lnk");                  /* argument modified in place */
  CHECK_STR (link_target ("d/lnk"), "real");  /* symlink itself copied */
}

TEST (do_copy_trailing_slash_kept_follows_symlink)
{
  struct cp_options x = opts ();
  remove_trailing_slashes = false;
  x.recursive = true;
  x.dereference = DEREF_NEVER;
  make_dir ("real", 0755);
  write_file ("real/f", "F", 0644);
  CHECK (symlink ("real", "lnk") == 0);
  make_dir ("d", 0755);
  char **f = av (1, "lnk/");
  CHECK (do_copy (1, f, "d", false, &x));
  CHECK_STR (f[0], "lnk/");
  CHECK (S_ISDIR (file_mode ("d/lnk")));
  CHECK_FILE ("d/lnk/f", "F");
}

TEST (do_copy_dotdot_source_not_into_parent)
{
  struct cp_options x = opts ();
  x.recursive = true;
  x.dereference = DEREF_NEVER;
  make_dir ("top", 0755);
  make_dir ("top/a", 0755);
  write_file ("top/f", "F", 0644);
  make_dir ("d", 0755);
  CHECK (do_copy (1, av (1, "top/a/.."), "d", false, &x));
  CHECK_FILE ("d/f", "F");
  CHECK (S_ISDIR (file_mode ("d/a")));
  CHECK (!exists ("f"));          /* not copied into d/.. */
  CHECK (!exists ("d/.."  "/a"));
}

TEST (do_copy_force_backup_same_file)
{
  struct cp_options x = opts ();
  x.unlink_dest_after_failed_open = true;
  x.backup_type = simple_backups;
  set_simple_backup_suffix (NULL);
  write_file ("a", "A", 0640);
  ino_t ino = lst ("a").st_ino;
  CHECK (do_copy (2, av (2, "a", "a"), NULL, false, &x));
  CHECK_FILE ("a", "A");
  CHECK_INT (lst ("a").st_ino, ino);   /* original untouched */
  CHECK_FILE ("a~", "A");               /* "cp -f -b a a" == "cp -f a a~" */
  CHECK (lst ("a~").st_ino != ino);
  CHECK_INT (x.backup_type, simple_backups);   /* caller's options intact */
  CHECK (!exists ("a~~"));
}

TEST (do_copy_force_backup_numbered)
{
  struct cp_options x = opts ();
  x.unlink_dest_after_failed_open = true;
  x.backup_type = numbered_backups;
  write_file ("a", "A", 0644);
  CHECK (do_copy (2, av (2, "a", "a"), NULL, false, &x));
  CHECK_FILE ("a.~1~", "A");
  CHECK (do_copy (2, av (2, "a", "a"), NULL, false, &x));
  CHECK_FILE ("a.~2~", "A");
  CHECK (!exists ("a.~3~"));
}

TEST (do_copy_force_backup_existing_dest_special_cases)
{
  /* Not a regular file: the special case does not apply. */
  struct cp_options x = opts ();
  x.unlink_dest_after_failed_open = true;
  x.backup_type = simple_backups;
  set_simple_backup_suffix (NULL);
  CHECK (mkfifo ("p", 0644) == 0);
  int rc;
  DO (rc, 2, av (2, "p", "p"), NULL, false, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: 'p' and 'p' are the same file\n");
  CHECK (!exists ("p~"));
  /* Missing file: new_dst, special case skipped -> cannot stat. */
  DO (rc, 2, av (2, "nosuch", "nosuch"), NULL, false, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: cannot stat 'nosuch': No such file or directory\n");
  CHECK (!exists ("nosuch~"));
}

TEST (do_copy_same_file_without_backup)
{
  struct cp_options x = opts ();
  x.unlink_dest_after_failed_open = true;
  write_file ("a", "A", 0644);
  int rc;
  DO (rc, 2, av (2, "a", "a"), NULL, false, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: 'a' and 'a' are the same file\n");
  CHECK_FILE ("a", "A");
  /* backup without force: copy.c handles it (same name, not the
     do_copy special case) */
  struct cp_options y = opts ();
  y.backup_type = simple_backups;
  set_simple_backup_suffix (NULL);
  DO (rc, 2, av (2, "a", "a"), NULL, false, &y);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: 'a' and 'a' are the same file\n");
  CHECK (!exists ("a~"));
}

TEST (do_copy_continue_after_failure)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  int rc;
  DO (rc, 3, av (3, "nosuch", "a", "d"), NULL, false, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: cannot stat 'nosuch': No such file or directory\n");
  CHECK_FILE ("d/a", "A");
}

TEST (do_copy_source_twice_warns)
{
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  int rc;
  DO (rc, 3, av (3, "a", "./a", "d"), NULL, false, &x);
  CHECK_INT (rc, 1);
  CHECK_STR (cp_err, "cp: warning: source file './a' specified more than once\n");
  CHECK_FILE ("d/a", "A");
}

TEST (do_copy_same_basename_twice)
{
  struct cp_options x = opts ();
  make_dir ("x", 0755);
  make_dir ("y", 0755);
  write_file ("x/f", "X", 0644);
  write_file ("y/f", "Y", 0644);
  make_dir ("d", 0755);
  int rc;
  DO (rc, 3, av (3, "x/f", "y/f", "d"), NULL, false, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: will not overwrite just-created 'd/f' with 'y/f'\n");
  CHECK_FILE ("d/f", "X");
}

TEST (do_copy_directory_into_itself)
{
  struct cp_options x = opts ();
  x.recursive = true;
  x.dereference = DEREF_NEVER;
  make_dir ("d", 0755);
  make_dir ("d/sub", 0755);
  int rc;
  DO (rc, 2, av (2, "d", "d/sub"), NULL, false, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: cannot copy a directory, 'd', into itself, 'd/sub/d'\n");
  CHECK (S_ISDIR (file_mode ("d/sub/d")));
  CHECK (!exists ("d/sub/d/sub/d"));
}

TEST (do_copy_directory_without_recursive)
{
  struct cp_options x = opts ();
  make_dir ("d", 0755);
  make_dir ("e", 0755);
  int rc;
  DO (rc, 2, av (2, "d", "e"), NULL, false, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err, "cp: -r not specified; omitting directory 'd'\n");
  CHECK (!exists ("e/d"));
}

TEST (do_copy_absolute_source_with_target)
{
  char cwd[4096];
  CHECK (getcwd (cwd, sizeof cwd));
  struct cp_options x = opts ();
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  char abs[8192];
  snprintf (abs, sizeof abs, "%s/a", cwd);
  CHECK (do_copy (1, av (1, abs), "d", false, &x));
  CHECK_FILE ("d/a", "A");
}

TEST (do_copy_parents_absolute_source)
{
  char cwd[4096];
  CHECK (getcwd (cwd, sizeof cwd));
  struct cp_options x = opts ();
  parents_option = true;
  make_dir ("a", 0755);
  write_file ("a/f", "A", 0644);
  make_dir ("d", 0755);
  char abs[8192], dst[8192];
  snprintf (abs, sizeof abs, "%s/a/f", cwd);
  snprintf (dst, sizeof dst, "d%s/a/f", cwd);
  CHECK (do_copy (1, av (1, abs), "d", false, &x));
  CHECK_FILE (dst, "A");
}

/* ---------- added by the independent verifier ---------- */

TEST (do_copy_remove_destination_replaces_dangling_symlink)
{
  /* A dangling DEST makes target_directory_operand fail with ENOENT, so
     copy() is told the destination "may not exist" (-1), not "does not
     exist" (1): with --remove-destination it still lstats DEST, removes
     the symlink and creates a regular file there.  */
  struct cp_options x = opts ();
  x.unlink_dest_before_opening = true;
  write_file ("a", "A", 0644);
  CHECK (symlink ("target", "lnk") == 0);
  int rc;
  DO (rc, 2, av (2, "a", "lnk"), NULL, false, &x);
  CHECK_INT (rc, 1);
  CHECK_STR (cp_err, "");
  CHECK (S_ISREG (file_mode ("lnk")));
  CHECK_FILE ("lnk", "A");
  CHECK (!exists ("target"));
}

TEST (do_copy_directory_onto_dangling_symlink)
{
  /* Directory source: copy() lstats the dangling DEST and refuses to
     replace a non-directory, rather than trying mkdir on it.  */
  struct cp_options x = opts ();
  x.recursive = true;
  x.dereference = DEREF_NEVER;
  make_dir ("d", 0755);
  CHECK (symlink ("target", "lnk") == 0);
  int rc;
  DO (rc, 2, av (2, "d", "lnk"), NULL, false, &x);
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err,
             "cp: cannot overwrite non-directory 'lnk' with directory 'd'\n");
  CHECK_STR (link_target ("lnk"), "target");
  CHECK (!exists ("target"));
}

TEST (do_copy_force_backup_same_file_overwrites_existing_backup)
{
  /* "cp -fb a a" becomes "cp -f a a~" with backups OFF: an existing a~
     is overwritten, not itself backed up to a~~.  */
  struct cp_options x = opts ();
  x.unlink_dest_after_failed_open = true;
  x.backup_type = simple_backups;
  set_simple_backup_suffix (NULL);
  write_file ("a", "A", 0644);
  write_file ("a~", "OLD", 0644);
  int rc;
  DO (rc, 2, av (2, "a", "a"), NULL, false, &x);
  CHECK_INT (rc, 1);
  CHECK_STR (cp_err, "");
  CHECK_FILE ("a", "A");
  CHECK_FILE ("a~", "A");
  CHECK (!exists ("a~~"));
}

TEST (do_copy_trailing_slash_not_in_destination_name)
{
  /* Without --strip-trailing-slashes the source keeps "dir/", but the
     destination name built from its last component does not.  */
  struct cp_options x = opts ();
  remove_trailing_slashes = false;
  x.recursive = true;
  x.dereference = DEREF_NEVER;
  x.verbose = true;
  make_dir ("src", 0755);
  write_file ("src/f", "F", 0644);
  make_dir ("d", 0755);
  int rc;
  DO (rc, 1, av (1, "src//"), "d", false, &x);
  CHECK_INT (rc, 1);
  CHECK_STR (cp_out, "'src//' -> 'd/src'\n'src/f' -> 'd/src/f'\n");
  CHECK_FILE ("d/src/f", "F");
}
