/* copy() / copy_internal(): directories: recursion, permissions, directory
   into itself, repeated sources, cycles, -x, hard-linked directories.  */
#include "copy.c"
#include "unit.h"
#include "test_copy_core_util.h"

TEST (core_dir_recursive_tree)
{
  struct cp_options x; core_opts_r (&x);
  umask (022);
  make_dir ("s", 0755);
  make_dir ("s/sub", 0750);
  write_file ("s/f", "top", 0644);
  write_file ("s/sub/g", "deep", 0600);
  CHECK (symlink ("../f", "s/sub/l") == 0);
  CHECK (mkfifo ("s/p", 0644) == 0);
  bool into = true, first;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK (!into);
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_INT (file_mode ("d") & 07777, 0755);
  CHECK_INT (file_mode ("d/sub") & 07777, 0750);
  CHECK_STR (slurp ("d/f"), "top");
  CHECK_STR (slurp ("d/sub/g"), "deep");
  CHECK_INT (file_mode ("d/sub/g") & 07777, 0600);
  CHECK_STR (link_target ("d/sub/l"), "../f");
  CHECK (S_ISFIFO (file_mode ("d/p")));
  /* the created top dir is remembered (first dir per command-line arg) */
  struct stat sd = lst ("d");
  CHECK_STR (src_to_dest_lookup (sd.st_ino, sd.st_dev), "d");
  /* and the source dir is remembered as copied to "d" */
  struct stat ss = lst ("s");
  CHECK_STR (src_to_dest_lookup (ss.st_ino, ss.st_dev), "d");
  (void) first;
}

TEST (core_dir_verbose)
{
  struct cp_options x; core_opts_r (&x);
  x.verbose = true;
  make_dir ("s", 0755);
  write_file ("s/f", "x", 0644);
  CAP_OUT ();
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_STR (OUT_TEXT (), "'s' -> 'd'\n's/f' -> 'd/f'\n");
}

TEST (core_dir_existing_dir_merge_no_verbose_for_dir)
{
  struct cp_options x; core_opts_r (&x);
  x.verbose = true;
  make_dir ("s", 0700);
  write_file ("s/f", "x", 0644);
  make_dir ("d", 0755);
  write_file ("d/keep", "k", 0644);
  CAP_OUT ();
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_STR (slurp ("d/keep"), "k");
  CHECK_STR (slurp ("d/f"), "x");
  CHECK_INT (file_mode ("d") & 07777, 0755);    /* existing dir mode kept */
  CHECK_STR (OUT_TEXT (), "'s/f' -> 'd/f'\n");
}

TEST (core_dir_readonly_source_dir)
{
  /* A 0500 source dir: the copy is made u+rwx while filling it, then
     restored to 0500. */
  struct cp_options x; core_opts_r (&x);
  umask (022);
  make_dir ("s", 0755);
  write_file ("s/f", "x", 0644);
  CHECK (chmod ("s", 0500) == 0);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_STR (slurp ("d/f"), "x");
  CHECK_INT (file_mode ("d") & 07777, 0500);
}

TEST (core_dir_omitted_group_other_write_restored)
{
  /* Directories are created without g+w,o+w and those are re-added only
     if the umask allows. */
  struct cp_options x; core_opts_r (&x);
  umask (0);
  make_dir ("s", 0777);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_INT (file_mode ("d") & 07777, 0777);
}

TEST (core_dir_omitted_permissions_masked)
{
  struct cp_options x; core_opts_r (&x);
  umask (002);
  make_dir ("s", 0777);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_INT (file_mode ("d") & 07777, 0775);
}

TEST (core_dir_preserve_mode)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_mode = true;
  umask (077);
  make_dir ("s", 0751);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_INT (file_mode ("d") & 07777, 0751);
}

TEST (core_dir_preserve_mode_existing_dir)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_mode = true;
  make_dir ("s", 0751);
  make_dir ("d", 0700);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_INT (file_mode ("d") & 07777, 0751);
}

TEST (core_dir_preserve_all_attrs)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_mode = x.preserve_timestamps = x.preserve_ownership = true;
  x.require_preserve = true;
  make_dir ("s", 0770);
  write_file ("s/f", "x", 0640);
  set_time ("s/f", 12345);
  set_time ("s", 54321);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_INT (file_mode ("d") & 07777, 0770);
  CHECK_INT (file_mode ("d/f") & 07777, 0640);
  CHECK_INT (lst ("d").st_mtime, 54321);
  CHECK_INT (lst ("d/f").st_mtime, 12345);
  CHECK_INT (lst ("d").st_uid, getuid ());
  CHECK_INT (lst ("d").st_gid, lst ("s").st_gid);
}

TEST (core_dir_preserve_ownership_existing_same_owner)
{
  /* Existing dir with same owner: set_owner is skipped, omitted perms 0. */
  struct cp_options x; core_opts_r (&x);
  x.preserve_ownership = true;
  umask (0);
  make_dir ("s", 0777);
  make_dir ("d", 0700);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_INT (file_mode ("d") & 07777, 0700);
}

TEST (core_dir_preserve_ownership_new_restores_group_other)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_ownership = true;
  umask (0);
  make_dir ("s", 0755);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_INT (file_mode ("d") & 07777, 0755);
}

TEST (core_dir_explicit_no_preserve_mode)
{
  struct cp_options x; core_opts_r (&x);
  x.explicit_no_preserve_mode = true;
  umask (027);
  cached_umask ();
  make_dir ("s", 0700);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_INT (file_mode ("d") & 07777, 0750);
}

TEST (core_dir_explicit_no_preserve_mode_keeps_setgid)
{
  /* The set-group-ID bit a new dir inherits from its parent is kept. */
  struct cp_options x; core_opts_r (&x);
  x.explicit_no_preserve_mode = true;
  umask (022);
  cached_umask ();
  make_dir ("s", 0700);
  make_dir ("p", 0755);
  if (chmod ("p", 02755) != 0 || !(file_mode ("p") & S_ISGID))
    SKIP ("cannot set the set-group-ID bit on a directory here");
  bool into;
  CHECK (cp1 ("s", "p/d", &x, &into));
  CHECK_INT (file_mode ("p/d") & 07777, 02755);
}

TEST (core_dir_explicit_no_preserve_mode_existing_untouched)
{
  struct cp_options x; core_opts_r (&x);
  x.explicit_no_preserve_mode = true;
  make_dir ("s", 0777);
  make_dir ("d", 0700);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_INT (file_mode ("d") & 07777, 0700);
}

TEST (core_dir_set_mode)
{
  struct cp_options x; core_opts_r (&x);
  x.set_mode = true;
  x.mode = 0711;
  make_dir ("s", 0755);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_INT (file_mode ("d") & 07777, 0711);
}

TEST (core_dir_cannot_create)
{
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  make_dir ("ro", 0555);
  if (geteuid () == 0)
    SKIP ("root ignores directory permissions");
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", "ro/d", &x, &into));
  CHECK (!exists ("ro/d"));
  CHECK_STR (ERR_TEXT (), "cp: cannot create directory 'ro/d': Permission denied\n");
  struct stat ss = lst ("s");
  CHECK (src_to_dest_lookup (ss.st_ino, ss.st_dev) == NULL);   /* forgotten */
}

TEST (core_dir_unreadable_source_dir)
{
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  make_dir ("s/locked", 0000);
  if (geteuid () == 0)
    SKIP ("root can read mode-000 directories");
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", "d", &x, &into));
  CHECK (S_ISDIR (file_mode ("d/locked")));     /* created, contents failed */
  CHECK_INT (file_mode ("d/locked") & 07777, 0000);
  CHECK_STR (ERR_TEXT (), "cp: cannot access 's/locked': Permission denied\n");
}

TEST (core_dir_partial_failure_continues)
{
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  write_file ("s/a", "a", 0644);
  write_file ("s/b", "b", 0000);
  write_file ("s/c", "c", 0644);
  if (geteuid () == 0)
    SKIP ("root can read mode-000 files");
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", "d", &x, &into));
  CHECK_STR (slurp ("d/a"), "a");
  CHECK_STR (slurp ("d/c"), "c");
  CHECK (!exists ("d/b"));
}

TEST (core_dir_into_itself)
{
  struct cp_options x; core_opts_r (&x);
  make_dir ("a", 0755);
  write_file ("a/f", "x", 0644);
  CAP_ERR ();
  bool into = false;
  CHECK (!cp1 ("a", "a/sub", &x, &into));
  CHECK (into);
  CHECK (S_ISDIR (file_mode ("a/sub")));
  CHECK_STR (slurp ("a/sub/f"), "x");
  CHECK (!exists ("a/sub/sub/sub"));
  CHECK_STR (ERR_TEXT (), "cp: cannot copy a directory, 'a', into itself, 'a/sub'\n");
}

TEST (core_dir_onto_itself)
{
  struct cp_options x; core_opts_r (&x);
  make_dir ("a", 0755);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("a", "a", &x, &into));
  CHECK_STR (ERR_TEXT (), "cp: 'a' and 'a' are the same file\n");
}

TEST (core_dir_source_specified_twice)
{
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  write_file ("s/f", "x", 0644);
  make_dir ("d", 0755);
  bool into;
  CHECK (cp1 ("s", "d/s", &x, &into));
  CAP_ERR ();
  CHECK (cp1 ("s", "d/s", &x, &into));
  CHECK (!into);
  CHECK_STR (ERR_TEXT (), "cp: warning: source directory 's' specified more than once\n");
}

TEST (core_dir_source_twice_different_dst)
{
  /* The same command-line dir copied to a second, different destination in
     one run is treated as a hard-linked directory and refused. */
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  write_file ("s/f", "x", 0644);
  bool into;
  CHECK (cp1 ("s", "d1", &x, &into));
  CAP_ERR ();
  CHECK (!cp1 ("s", "d2", &x, &into));
  CHECK (!exists ("d2"));
  CHECK_STR (slurp ("d1/f"), "x");
  CHECK_STR (ERR_TEXT (), "cp: will not create hard link 'd2' to directory 'd1'\n");
}

TEST (core_dir_will_not_hardlink_directory)
{
  /* A directory reached (not on the command line) whose inode was already
     copied elsewhere is refused. */
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  make_dir ("d", 0755);
  bool into;
  CHECK (cp1 ("s", "d/one", &x, &into));
  CAP_ERR ();
  bool first = false, rs;
  CHECK (!copy_internal ("s", "d/two", AT_FDCWD, "d/two", 0, NULL, NULL, &x,
                         false, &first, &into, &rs));
  CHECK (!exists ("d/two"));
  CHECK_STR (ERR_TEXT (), "cp: will not create hard link 'd/two' to directory 'd/one'\n");
}

TEST (core_dir_seen_again_with_deref_always_copies)
{
  /* cp -RL: the same dir reached twice through symlinks is copied twice. */
  struct cp_options x; core_opts_r (&x);
  x.dereference = DEREF_ALWAYS;
  make_dir ("c", 0755);
  write_file ("c/f", "x", 0644);
  make_dir ("s", 0755);
  CHECK (symlink ("../c", "s/l1") == 0);
  CHECK (symlink ("../c", "s/l2") == 0);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK (S_ISDIR (file_mode ("d/l1")));
  CHECK (S_ISDIR (file_mode ("d/l2")));
  CHECK_STR (slurp ("d/l1/f"), "x");
  CHECK_STR (slurp ("d/l2/f"), "x");
}

TEST (core_dir_seen_again_deref_command_line)
{
  /* cp -RH a b d where a and b are symlinks to the same dir: both copied. */
  struct cp_options x; core_opts_r (&x);
  x.dereference = DEREF_COMMAND_LINE_ARGUMENTS;
  make_dir ("c", 0755);
  write_file ("c/f", "x", 0644);
  CHECK (symlink ("c", "a") == 0);
  CHECK (symlink ("c", "b") == 0);
  make_dir ("d", 0755);
  bool into;
  CHECK (cp1 ("a", "d/a", &x, &into));
  CHECK (cp1 ("b", "d/b", &x, &into));
  CHECK_STR (slurp ("d/a/f"), "x");
  CHECK_STR (slurp ("d/b/f"), "x");
}

TEST (core_dir_cyclic_symlink)
{
  struct cp_options x; core_opts_r (&x);
  x.dereference = DEREF_ALWAYS;
  make_dir ("s", 0755);
  make_dir ("s/sub", 0755);
  CHECK (symlink ("..", "s/sub/up") == 0);
  write_file ("s/f", "x", 0644);
  CAP_ERR ();
  bool into = true;
  CHECK (!cp1 ("s", "d", &x, &into));
  CHECK (!into);
  CHECK_STR (slurp ("d/f"), "x");
  CHECK (S_ISDIR (file_mode ("d/sub")));
  CHECK (!exists ("d/sub/up"));
  CHECK_STR (ERR_TEXT (), "cp: cannot copy cyclic symbolic link 's/sub/up'\n");
}

TEST (core_dir_one_file_system_crossing)
{
  /* -x: a directory whose parent is on another device is created empty. */
  struct cp_options x; core_opts_r (&x);
  x.one_file_system = true;
  make_dir ("s", 0755);
  write_file ("s/f", "x", 0644);
  struct stat parent = lst (".");
  parent.st_dev += 1;
  bool first = false, into, rs;
  CHECK (copy_internal ("s", "d", AT_FDCWD, "d", 0, &parent, NULL, &x, false,
                        &first, &into, &rs));
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK (!exists ("d/f"));
  CHECK (first);
}

TEST (core_dir_one_file_system_same_device)
{
  struct cp_options x; core_opts_r (&x);
  x.one_file_system = true;
  make_dir ("s", 0755);
  write_file ("s/f", "x", 0644);
  struct stat parent = lst (".");
  bool first = false, into, rs;
  CHECK (copy_internal ("s", "d", AT_FDCWD, "d", 0, &parent, NULL, &x, false,
                        &first, &into, &rs));
  CHECK_STR (slurp ("d/f"), "x");
}

TEST (core_dir_first_dir_flag_already_set)
{
  /* When *first_dir_created is already true, the new dir isn't remembered. */
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  bool first = true, into, rs;
  CHECK (copy_internal ("s", "d", AT_FDCWD, "d", 0, NULL, NULL, &x, false,
                        &first, &into, &rs));
  /* copy_dir recomputes the flag from the (empty) children: false */
  CHECK (!first);
  struct stat sd = lst ("d");
  CHECK (src_to_dest_lookup (sd.st_ino, sd.st_dev) == NULL);
}

TEST (core_dir_ancestor_detected)
{
  /* An ANCESTORS list containing the source dir: cyclic link diagnostic. */
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  struct stat ss = lst ("s");
  struct dir_list anc = { NULL, ss.st_ino, ss.st_dev };
  CAP_ERR ();
  bool first = false, into, rs;
  CHECK (!copy_internal ("s", "d", AT_FDCWD, "d", 0, NULL, &anc, &x, false,
                         &first, &into, &rs));
  CHECK (!exists ("d"));
  CHECK_STR (ERR_TEXT (), "cp: cannot copy cyclic symbolic link 's'\n");
}

TEST (core_dir_nonexistent_dst_hint)
{
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  bool into, rs;
  CHECK (copy ("s", "d", AT_FDCWD, "d", 1, &x, &into, &rs));
  CHECK (S_ISDIR (file_mode ("d")));
}

TEST (core_dir_hard_link_mode_creates_dirs)
{
  /* cp -rl: dirs are created, files are hard links. */
  struct cp_options x; core_opts_r (&x);
  x.hard_link = true;
  make_dir ("s", 0755);
  write_file ("s/f", "x", 0644);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK (!same_ino ("s", "d"));
  CHECK (same_ino ("s/f", "d/f"));
}

TEST (core_dir_symbolic_link_mode_absolute)
{
  /* cp -rs with an absolute source creates dirs and absolute symlinks. */
  struct cp_options x; core_opts_r (&x);
  x.symbolic_link = true;
  make_dir ("s", 0755);
  write_file ("s/f", "x", 0644);
  char cwd[4096], src[4200], f[4300];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (src, sizeof src, "%s/s", cwd);
  snprintf (f, sizeof f, "%s/s/f", cwd);
  bool into;
  CHECK (cp1 (src, "d", &x, &into));
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_STR (link_target ("d/f"), f);
}

TEST (core_dir_hardlinks_preserved_in_tree)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_links = true;
  make_dir ("s", 0755);
  write_file ("s/a", "x", 0644);
  CHECK (link ("s/a", "s/b") == 0);
  write_file ("s/c", "y", 0644);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK (same_ino ("d/a", "d/b"));
  CHECK (!same_ino ("d/a", "s/a"));
  CHECK_INT (lst ("d/a").st_nlink, 2);
  CHECK_INT (lst ("d/c").st_nlink, 1);
}

TEST (core_dir_hardlinks_not_preserved_by_default)
{
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  write_file ("s/a", "x", 0644);
  CHECK (link ("s/a", "s/b") == 0);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK (!same_ino ("d/a", "d/b"));
  CHECK_STR (slurp ("d/b"), "x");
}

TEST (core_dir_copy_dir_onto_dir_symlink_keep)
{
  /* --keep-directory-symlink: a dst symlink to a dir is followed. */
  struct cp_options x; core_opts_r (&x);
  x.copy_as_regular = true;
  x.keep_directory_symlink = true;
  make_dir ("s", 0755);
  write_file ("s/f", "x", 0644);
  make_dir ("real", 0755);
  CHECK (symlink ("real", "d") == 0);
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_STR (link_target ("d"), "real");
  CHECK_STR (slurp ("real/f"), "x");
}

TEST (core_dir_copy_dir_onto_dir_symlink_no_keep)
{
  struct cp_options x; core_opts_r (&x);
  make_dir ("s", 0755);
  make_dir ("real", 0755);
  CHECK (symlink ("real", "d") == 0);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", "d", &x, &into));
  CHECK_STR (ERR_TEXT (), "cp: cannot overwrite non-directory 'd' with directory 's'\n");
}
