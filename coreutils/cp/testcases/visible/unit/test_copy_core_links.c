/* copy() / copy_internal(): symlink sources (-P/-H/-L), --symbolic-link,
   --link, --preserve=links across arguments.  */
#include "copy.c"
#include "unit.h"
#include "test_copy_core_util.h"

TEST (core_link_symlink_copied_with_P)
{
  struct cp_options x; core_opts (&x);
  write_file ("t", "target", 0644);
  CHECK (symlink ("t", "s") == 0);
  bool into;
  CHECK (cp1 ("s", "c", &x, &into));
  CHECK (S_ISLNK (file_mode ("c")));
  CHECK_STR (link_target ("c"), "t");
  CHECK_INT (lst ("t").st_nlink, 1);
}

TEST (core_link_dangling_symlink_copied_with_P)
{
  struct cp_options x; core_opts (&x);
  CHECK (symlink ("missing", "s") == 0);
  bool into;
  CHECK (cp1 ("s", "c", &x, &into));
  CHECK_STR (link_target ("c"), "missing");
}

TEST (core_link_symlink_dereferenced_with_L)
{
  struct cp_options x; core_opts (&x);
  x.dereference = DEREF_ALWAYS;
  write_file ("t", "target", 0640);
  CHECK (symlink ("t", "s") == 0);
  bool into;
  CHECK (cp1 ("s", "c", &x, &into));
  CHECK (S_ISREG (file_mode ("c")));
  CHECK_STR (slurp ("c"), "target");
}

TEST (core_link_dangling_symlink_with_L_fails)
{
  struct cp_options x; core_opts (&x);
  x.dereference = DEREF_ALWAYS;
  CHECK (symlink ("missing", "s") == 0);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", "c", &x, &into));
  CHECK (!exists ("c"));
  CHECK_STR (ERR_TEXT (), "cp: cannot stat 's': No such file or directory\n");
}

TEST (core_link_H_command_line_only)
{
  struct cp_options x; core_opts_r (&x);
  x.dereference = DEREF_COMMAND_LINE_ARGUMENTS;
  make_dir ("real", 0755);
  write_file ("real/f", "x", 0644);
  CHECK (symlink ("f", "real/inner") == 0);
  CHECK (symlink ("real", "top") == 0);
  bool into;
  CHECK (cp1 ("top", "d", &x, &into));
  CHECK (S_ISDIR (file_mode ("d")));              /* top dereferenced */
  CHECK (S_ISLNK (file_mode ("d/inner")));        /* inner kept as link */
  CHECK_STR (link_target ("d/inner"), "f");
}

TEST (core_link_symlink_loop_source_with_L)
{
  struct cp_options x; core_opts (&x);
  x.dereference = DEREF_ALWAYS;
  CHECK (symlink ("loop", "loop") == 0);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("loop", "c", &x, &into));
  CHECK_STR (ERR_TEXT (), "cp: cannot stat 'loop': Too many levels of symbolic links\n");
}

TEST (core_link_symlink_onto_existing_file_P)
{
  /* -P: non-regular source and existing dst -> dst unlinked, link made. */
  struct cp_options x; core_opts (&x);
  CHECK (symlink ("t", "s") == 0);
  write_file ("c", "old", 0644);
  bool into;
  CHECK (cp1 ("s", "c", &x, &into));
  CHECK_STR (link_target ("c"), "t");
}

TEST (core_link_symlink_creation_fails)
{
  struct cp_options x; core_opts (&x);
  CHECK (symlink ("t", "s") == 0);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", "nodir/c", &x, &into));
  CHECK_STR (ERR_TEXT (), "cp: cannot create symbolic link 'nodir/c': No such file or directory\n");
}

TEST (core_link_symlink_update_older_same_link_ok)
{
  /* --update=older, attributes-only (no unlink): dst is already the same
     symlink, so the EEXIST from symlink creation is ignored. */
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_OLDER;
  x.data_copy_required = false;
  CHECK (symlink ("target", "s") == 0);
  CHECK (symlink ("target", "c") == 0);
  set_time ("s", 2000);
  set_time ("c", 1000);
  bool into;
  CHECK (cp1 ("s", "c", &x, &into));
  CHECK_STR (link_target ("c"), "target");
}

TEST (core_link_symlink_update_older_different_link_fails)
{
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_OLDER;
  x.data_copy_required = false;
  CHECK (symlink ("target", "s") == 0);
  CHECK (symlink ("TARGET", "c") == 0);
  set_time ("s", 2000);
  set_time ("c", 1000);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", "c", &x, &into));
  CHECK_STR (link_target ("c"), "TARGET");
  CHECK_STR (ERR_TEXT (), "cp: cannot create symbolic link 'c': File exists\n");
}

TEST (core_link_symlink_update_older_different_length_fails)
{
  struct cp_options x; core_opts (&x);
  x.update = UPDATE_OLDER;
  x.data_copy_required = false;
  CHECK (symlink ("target", "s") == 0);
  CHECK (symlink ("tgt", "c") == 0);
  set_time ("s", 2000);
  set_time ("c", 1000);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", "c", &x, &into));
  CHECK_STR (link_target ("c"), "tgt");
}

TEST (core_link_symlink_attr_only_with_force_replaces)
{
  struct cp_options x; core_opts (&x);
  x.data_copy_required = false;
  x.unlink_dest_after_failed_open = true;
  CHECK (symlink ("new", "s") == 0);
  CHECK (symlink ("old", "c") == 0);
  bool into;
  CHECK (cp1 ("s", "c", &x, &into));
  CHECK_STR (link_target ("c"), "new");
}

TEST (core_link_symlink_preserve_timestamps_and_owner)
{
  struct cp_options x; core_opts (&x);
  x.preserve_timestamps = x.preserve_ownership = true;
  x.require_preserve = true;
  CHECK (symlink ("t", "s") == 0);
  set_time ("s", 424242);
  bool into;
  CHECK (cp1 ("s", "c", &x, &into));
  CHECK_INT (lst ("c").st_mtime, 424242);
  CHECK_INT (lst ("c").st_uid, getuid ());
  CHECK_INT (lst ("c").st_gid, lst ("s").st_gid);
}

TEST (core_link_symlink_preserve_ownership_foreign_group)
{
  /* lchown to a group we are not in fails with EPERM; that is ok for
     non-root (chown_failure_ok), the link is still made. */
  struct cp_options x; core_opts (&x);
  x.preserve_ownership = true;
  x.require_preserve = true;
  CHECK (symlink ("t", "s") == 0);
  if (geteuid () == 0)
    SKIP ("root may chown to anything");
  /* fake a foreign owner by calling copy_internal on a symlink owned by us
     is not possible; instead use /proc/self/root-like system symlink */
  struct stat st;
  char const *sys = NULL;
  char const *cands[] = { "/proc/1/cwd", "/bin", "/lib", "/sbin", "/lib64" };
  /* The link must also be readable (/proc/1/cwd is not when PID 1 is root's). */
  char lbuf[256];
  for (size_t i = 0; i < sizeof cands / sizeof *cands; i++)
    if (lstat (cands[i], &st) == 0 && S_ISLNK (st.st_mode)
        && st.st_uid != geteuid () && readlink (cands[i], lbuf, sizeof lbuf) >= 0)
      { sys = cands[i]; break; }
  if (!sys)
    SKIP ("no symlink owned by another user available");
  bool into;
  CHECK (cp1 (sys, "c", &x, &into));
  CHECK (S_ISLNK (file_mode ("c")));
  CHECK_INT (lst ("c").st_uid, geteuid ());
}

TEST (core_link_symlink_preserve_ownership_privileged_flag_fails)
{
  /* With chown_privileges claimed (as root would), a failing lchown is an
     error and require_preserve makes the copy fail. */
  struct cp_options x; core_opts (&x);
  x.preserve_ownership = true;
  x.require_preserve = true;
  x.chown_privileges = true;
  if (geteuid () == 0)
    SKIP ("root may chown to anything");
  struct stat st;
  char const *sys = NULL;
  char const *cands[] = { "/bin", "/lib", "/sbin", "/lib64" };
  for (size_t i = 0; i < sizeof cands / sizeof *cands; i++)
    if (lstat (cands[i], &st) == 0 && S_ISLNK (st.st_mode)
        && st.st_uid != geteuid ())
      { sys = cands[i]; break; }
  if (!sys)
    SKIP ("no symlink owned by another user available");
  CAP_ERR ();
  bool into;
  CHECK (!cp1 (sys, "c", &x, &into));
  CHECK_CONTAINS (ERR_TEXT (), "cp: failed to preserve ownership for c: Operation not permitted");
  x.require_preserve = false;
  x.dest_info = NULL; x.src_info = NULL;
  CHECK (unlink ("c") == 0);
  CHECK (cp1 (sys, "c", &x, &into));       /* warning only */
  CHECK (S_ISLNK (file_mode ("c")));
}

TEST (core_link_symbolic_link_absolute)
{
  struct cp_options x; core_opts (&x);
  x.symbolic_link = true;
  write_file ("f", "x", 0644);
  char cwd[4096], src[4200];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (src, sizeof src, "%s/f", cwd);
  make_dir ("sub", 0755);
  bool into;
  CHECK (cp1 (src, "sub/l", &x, &into));
  CHECK_STR (link_target ("sub/l"), src);
}

TEST (core_link_symbolic_link_relative_in_cwd)
{
  struct cp_options x; core_opts (&x);
  x.symbolic_link = true;
  write_file ("f", "x", 0644);
  bool into;
  CHECK (cp1 ("f", "l", &x, &into));
  CHECK_STR (link_target ("l"), "f");
  CHECK_STR (slurp ("l"), "x");
}

TEST (core_link_symbolic_link_relative_dst_dot_slash)
{
  /* "./l": parent "." is the current dir by inode comparison. */
  struct cp_options x; core_opts (&x);
  x.symbolic_link = true;
  write_file ("f", "x", 0644);
  bool into;
  CHECK (cp1 ("f", "./l", &x, &into));
  CHECK_STR (link_target ("l"), "f");
}

TEST (core_link_symbolic_link_relative_other_dir)
{
  struct cp_options x; core_opts (&x);
  x.symbolic_link = true;
  write_file ("f", "x", 0644);
  make_dir ("sub", 0755);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("f", "sub/l", &x, &into));
  CHECK (!exists ("sub/l"));
  CHECK_STR (ERR_TEXT (), "cp: sub/l: can make relative symbolic links only in current directory\n");
}

TEST (core_link_symbolic_link_relative_dirfd_is_cwd)
{
  /* dst_dirfd refers to "." itself: still the current directory. */
  struct cp_options x; core_opts (&x);
  x.symbolic_link = true;
  write_file ("f", "x", 0644);
  int dfd = open (".", O_RDONLY | O_DIRECTORY);
  bool into, rs;
  CHECK (copy ("f", "l", dfd, "l", 0, &x, &into, &rs));
  CHECK_STR (link_target ("l"), "f");
  close (dfd);
}

TEST (core_link_symbolic_link_parent_missing)
{
  /* If the parent cannot be stat'ed, it is assumed to be the cwd; the
     symlink creation then fails. */
  struct cp_options x; core_opts (&x);
  x.symbolic_link = true;
  write_file ("f", "x", 0644);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("f", "nodir/l", &x, &into));
  CHECK_STR (ERR_TEXT (), "cp: cannot create symbolic link 'nodir/l' to 'f': No such file or directory\n");
}

TEST (core_link_symbolic_link_existing_dst)
{
  struct cp_options x; core_opts (&x);
  x.symbolic_link = true;
  write_file ("f", "x", 0644);
  write_file ("l", "old", 0644);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("f", "l", &x, &into));
  CHECK_STR (slurp ("l"), "old");
  CHECK_STR (ERR_TEXT (), "cp: cannot create symbolic link 'l' to 'f': File exists\n");
}

TEST (core_link_symbolic_link_existing_dst_force)
{
  struct cp_options x; core_opts (&x);
  x.symbolic_link = true;
  x.unlink_dest_after_failed_open = true;
  write_file ("f", "x", 0644);
  write_file ("l", "old", 0644);
  bool into;
  CHECK (cp1 ("f", "l", &x, &into));
  CHECK_STR (link_target ("l"), "f");
}

TEST (core_link_symbolic_link_existing_symlink_dst_ok)
{
  /* Recreating a destination symlink (cp -s over an existing link to src)
     is allowed by the same-file check but fails without -f. */
  struct cp_options x; core_opts (&x);
  x.symbolic_link = true;
  x.unlink_dest_after_failed_open = true;
  write_file ("f", "x", 0644);
  CHECK (symlink ("f", "l") == 0);
  bool into;
  CHECK (cp1 ("f", "l", &x, &into));
  CHECK_STR (link_target ("l"), "f");
}

TEST (core_link_symbolic_link_preserve_timestamps)
{
  struct cp_options x; core_opts (&x);
  x.symbolic_link = true;
  x.preserve_timestamps = true;
  write_file ("f", "x", 0644);
  set_time ("f", 5555);
  bool into;
  CHECK (cp1 ("f", "l", &x, &into));
  CHECK_INT (lst ("l").st_mtime, 5555);       /* set on the link itself */
}

TEST (core_link_hard_link)
{
  struct cp_options x; core_opts (&x);
  x.hard_link = true;
  write_file ("f", "x", 0644);
  bool into;
  CHECK (cp1 ("f", "h", &x, &into));
  CHECK (same_ino ("f", "h"));
  CHECK_INT (lst ("f").st_nlink, 2);
  struct stat sh = lst ("h");
  CHECK (seen_file (x.dest_info, "h", &sh));
}

TEST (core_link_hard_link_existing_fails)
{
  struct cp_options x; core_opts (&x);
  x.hard_link = true;
  write_file ("f", "x", 0644);
  write_file ("h", "old", 0644);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("f", "h", &x, &into));
  CHECK_STR (slurp ("h"), "old");
  CHECK_STR (ERR_TEXT (), "cp: cannot create hard link 'h' to 'f': File exists\n");
}

TEST (core_link_hard_link_existing_force)
{
  struct cp_options x; core_opts (&x);
  x.hard_link = true;
  x.unlink_dest_after_failed_open = true;
  write_file ("f", "x", 0644);
  write_file ("h", "old", 0644);
  bool into;
  CHECK (cp1 ("f", "h", &x, &into));
  CHECK (same_ino ("f", "h"));
}

TEST (core_link_hard_link_existing_interactive_yes)
{
  struct cp_options x; core_opts (&x);
  x.hard_link = true;
  x.interactive = I_ASK_USER;
  write_file ("f", "x", 0644);
  write_file ("h", "old", 0644);
  set_stdin ("y\n");
  CAP_ERR ();
  bool into;
  CHECK (cp1 ("f", "h", &x, &into));
  CHECK (same_ino ("f", "h"));
  CHECK_STR (ERR_TEXT (), "cp: overwrite 'h'? ");
}

TEST (core_link_hard_link_symlink_P)
{
  /* -l -P: the hard link is to the symlink itself. */
  struct cp_options x; core_opts (&x);
  x.hard_link = true;
  write_file ("t", "x", 0644);
  CHECK (symlink ("t", "s") == 0);
  bool into;
  CHECK (cp1 ("s", "h", &x, &into));
  CHECK (S_ISLNK (file_mode ("h")));
  CHECK (same_ino ("s", "h"));
}

TEST (core_link_hard_link_symlink_L)
{
  struct cp_options x; core_opts (&x);
  x.hard_link = true;
  x.dereference = DEREF_ALWAYS;
  write_file ("t", "x", 0644);
  CHECK (symlink ("t", "s") == 0);
  bool into;
  CHECK (cp1 ("s", "h", &x, &into));
  CHECK (S_ISREG (file_mode ("h")));
  CHECK (same_ino ("t", "h"));
}

TEST (core_link_hard_link_to_symlink_onto_its_target_dst)
{
  /* cp -l --no-deref s t where s -> t: same-file check with -P computes
     the referents; returns early without touching t. */
  struct cp_options x; core_opts (&x);
  x.hard_link = true;
  write_file ("t", "x", 0644);
  CHECK (symlink ("t", "s") == 0);
  CHECK (symlink ("t", "s2") == 0);
  bool into;
  CHECK (cp1 ("s", "t", &x, &into));
  CHECK (S_ISREG (file_mode ("t")));
  CHECK_STR (slurp ("t"), "x");
}

TEST (core_link_preserve_links_across_arguments)
{
  struct cp_options x; core_opts (&x);
  x.preserve_links = true;
  write_file ("a", "x", 0644);
  CHECK (link ("a", "b") == 0);
  make_dir ("d", 0755);
  bool into;
  CHECK (cp1 ("a", "d/a", &x, &into));
  CHECK (cp1 ("b", "d/b", &x, &into));
  CHECK (same_ino ("d/a", "d/b"));
  CHECK (!same_ino ("a", "d/a"));
}

TEST (core_link_preserve_links_verbose_relink)
{
  /* The second link replaces an existing d/b and verbose reports it. */
  struct cp_options x; core_opts (&x);
  x.preserve_links = true;
  write_file ("a", "x", 0644);
  CHECK (link ("a", "b") == 0);
  make_dir ("d", 0755);
  bool into;
  CHECK (cp1 ("a", "d/a", &x, &into));
  write_file ("d/b", "old", 0644);
  x.verbose = true;
  CAP_OUT ();
  CHECK (cp1 ("b", "d/b", &x, &into));
  CHECK (same_ino ("d/a", "d/b"));
  CHECK_STR (OUT_TEXT (), "'b' -> 'd/b'\nremoved 'd/b'\n");
}

TEST (core_link_preserve_links_relink_fails)
{
  struct cp_options x; core_opts (&x);
  x.preserve_links = true;
  write_file ("a", "x", 0644);
  CHECK (link ("a", "b") == 0);
  make_dir ("d", 0755);
  make_dir ("e", 0555);
  if (geteuid () == 0)
    SKIP ("root ignores directory permissions");
  bool into;
  CHECK (cp1 ("a", "d/a", &x, &into));
  CAP_ERR ();
  CHECK (!cp1 ("b", "e/b", &x, &into));
  CHECK (!exists ("e/b"));
  CHECK_STR (ERR_TEXT (), "cp: cannot create hard link 'e/b' to 'd/a': Permission denied\n");
  /* mapping kept since the earlier copy did succeed */
  struct stat sa = lst ("a");
  CHECK_STR (src_to_dest_lookup (sa.st_ino, sa.st_dev), "d/a");
}

TEST (core_link_preserve_links_H_symlink_to_other_arg)
{
  /* cp -H --preserve=links f s d where s -> f: d/s is a hard link of d/f */
  struct cp_options x; core_opts (&x);
  x.preserve_links = true;
  x.dereference = DEREF_COMMAND_LINE_ARGUMENTS;
  write_file ("f", "x", 0644);
  CHECK (symlink ("f", "s") == 0);
  make_dir ("d", 0755);
  bool into;
  CHECK (cp1 ("f", "d/f", &x, &into));
  CHECK (cp1 ("s", "d/s", &x, &into));
  CHECK (S_ISREG (file_mode ("d/s")));
  CHECK (same_ino ("d/f", "d/s"));
}

TEST (core_link_preserve_links_L)
{
  struct cp_options x; core_opts (&x);
  x.preserve_links = true;
  x.dereference = DEREF_ALWAYS;
  write_file ("f", "x", 0644);
  CHECK (symlink ("f", "s") == 0);
  make_dir ("d", 0755);
  bool into;
  CHECK (cp1 ("f", "d/f", &x, &into));
  CHECK (cp1 ("s", "d/s", &x, &into));
  CHECK (same_ino ("d/f", "d/s"));
}

TEST (core_link_preserve_links_with_hard_link_mode)
{
  /* -l with --preserve=links: no remembering needed, both are links. */
  struct cp_options x; core_opts (&x);
  x.preserve_links = true;
  x.hard_link = true;
  write_file ("a", "x", 0644);
  CHECK (link ("a", "b") == 0);
  make_dir ("d", 0755);
  bool into;
  CHECK (cp1 ("a", "d/a", &x, &into));
  CHECK (cp1 ("b", "d/b", &x, &into));
  CHECK (same_ino ("a", "d/b"));
  struct stat sa = lst ("a");
  CHECK (src_to_dest_lookup (sa.st_ino, sa.st_dev) == NULL);
}
