/* copy_dir (copy.c): recursive copy of a directory's entries.  */
#include "copy.c"
#include "unit.h"
#include "test_copy_ops_common.h"

SIGNATURE (copy_dir, bool, char const *, char const *, int, char const *,
           bool, const struct stat *, struct dir_list *,
           const struct cp_options *, bool *, bool *);

/* cp -R defaults (-P semantics).  */
static void
dir_opts (struct cp_options *x)
{
  ops_opts (x);
  x->recursive = true;
  hash_init ();
}

/* copy_dir SRC into existing/new DST (cwd-relative) as copy_internal
   would: SRC's stat, SRC as the only ancestor.  */
static bool
cdir (char const *src, char const *dst, bool new_dst,
      struct cp_options const *x, bool *first, bool *into)
{
  struct stat sb = ops_stat (src);
  struct dir_list anc = { NULL, sb.st_ino, sb.st_dev };
  top_level_src_name = src;
  top_level_dst_name = dst;
  return copy_dir (src, dst, AT_FDCWD, dst, new_dst, &sb, &anc, x,
                   first, into);
}

static int
count_entries (char const *dir)
{
  int n = 0;
  DIR *d = opendir (dir);
  if (!d)
    return -1;
  for (struct dirent *e; (e = readdir (d)); )
    if (strcmp (e->d_name, ".") != 0 && strcmp (e->d_name, ".."))
      n++;
  closedir (d);
  return n;
}

static void
make_tree (void)
{
  make_dir ("s", 0755);
  write_file ("s/a", "alpha", 0640);
  write_file ("s/.hidden", "dot", 0600);
  make_dir ("s/sub", 0750);
  write_file ("s/sub/c", "gamma", 0644);
  make_dir ("s/sub/empty", 0700);
  ops_symlink ("a", "s/lnk");
}

TEST (copy_ops_dir_copies_whole_tree)
{
  struct cp_options x; dir_opts (&x);
  umask (022);
  make_tree ();
  make_dir ("d", 0700);
  bool first = false, into = false;
  ops_capture ();
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK_STR (ops_grab ("err"), "");
  CHECK_STR (ops_grab ("out"), "");
  CHECK (!into);
  CHECK (first);                  /* d/sub was the first directory created */
  CHECK_INT (count_entries ("d"), 4);
  CHECK_STR (read_file ("d/a"), "alpha");
  CHECK_STR (read_file ("d/.hidden"), "dot");
  CHECK_STR (read_file ("d/sub/c"), "gamma");
  CHECK (S_ISDIR (file_mode ("d/sub")));
  CHECK (S_ISDIR (file_mode ("d/sub/empty")));
  CHECK_INT (count_entries ("d/sub/empty"), 0);
  CHECK (S_ISLNK (file_mode ("d/lnk")));
  char buf[16] = { 0 };
  CHECK_INT (readlink ("d/lnk", buf, sizeof buf - 1), 1);
  CHECK_STR (buf, "a");
  /* modes: source mode & ~umask (no -p) */
  CHECK_INT (PERM ("d/a"), 0640);
  CHECK_INT (PERM ("d/sub"), 0750);
  CHECK_INT (PERM ("d/sub/empty"), 0700);
  /* the source is untouched */
  CHECK_INT (count_entries ("s"), 4);
  CHECK_STR (read_file ("s/a"), "alpha");
  /* the first created directory was recorded in the cp-hash table */
  struct stat ds = ops_lstat ("d/sub");
  CHECK_STR (src_to_dest_lookup (ds.st_ino, ds.st_dev), "d/sub");
  struct stat de = ops_lstat ("d/sub/empty");
  CHECK (src_to_dest_lookup (de.st_ino, de.st_dev) == NULL);
}

TEST (copy_ops_dir_first_dir_flag_files_only)
{
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  write_file ("s/a", "1", 0644);
  write_file ("s/b", "2", 0644);
  make_dir ("d", 0755);
  bool first = false, into = false;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK (!first);
  CHECK (!into);
  CHECK_STR (read_file ("d/b"), "2");
  /* a true flag survives a pass that creates no directory */
  make_dir ("e", 0755);
  first = true;
  CHECK (cdir ("s", "e", true, &x, &first, &into));
  CHECK (first);
}

TEST (copy_ops_dir_first_dir_flag_already_set_no_record)
{
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  make_dir ("s/sub", 0755);
  write_file ("s/sub/f", "x", 0644);
  make_dir ("d", 0755);
  bool first = true, into = false;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK (first);
  struct stat ds = ops_lstat ("d/sub");
  CHECK (src_to_dest_lookup (ds.st_ino, ds.st_dev) == NULL);
}

TEST (copy_ops_dir_first_dir_flag_reset_by_empty_subdir)
{
  /* The flag returned is "a directory was created during this call",
     ORed over the entries; an entry that is an empty directory reports
     false from its own (empty) copy_dir, so a true input comes back
     false.  Siblings read the caller's flag, so no extra directory is
     recorded because of it.  */
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  make_dir ("s/sub", 0755);
  make_dir ("d", 0755);
  bool first = true, into = false;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK (!first);
  struct stat ds = ops_lstat ("d/sub");
  CHECK (src_to_dest_lookup (ds.st_ino, ds.st_dev) == NULL);
}

TEST (copy_ops_dir_each_sibling_dir_recorded_when_flag_false)
{
  /* Siblings all see the caller's (false) flag, so every directory
     created directly in this call is recorded in the cp-hash table;
     nested ones are not.  */
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  make_dir ("s/a", 0755);
  make_dir ("s/a/n", 0755);
  write_file ("s/a/n/f", "1", 0644);
  make_dir ("s/b", 0755);
  write_file ("s/b/f", "2", 0644);
  make_dir ("d", 0755);
  bool first = false, into = false;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK (first);
  struct stat a = ops_lstat ("d/a"), b = ops_lstat ("d/b"),
              n = ops_lstat ("d/a/n");
  CHECK_STR (src_to_dest_lookup (a.st_ino, a.st_dev), "d/a");
  CHECK_STR (src_to_dest_lookup (b.st_ino, b.st_dev), "d/b");
  CHECK (src_to_dest_lookup (n.st_ino, n.st_dev) == NULL);
}

TEST (copy_ops_dir_empty_directory)
{
  /* No entries: nothing copied; *first is replaced by "no directory
     created in this call" (false) and *copy_into_self is left as is.  */
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  make_dir ("d", 0755);
  bool first = true, into = true;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK (!first);
  CHECK (into);
  CHECK_INT (count_entries ("d"), 0);
  first = false; into = false;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK (!first);
  CHECK (!into);
}

TEST (copy_ops_dir_source_missing)
{
  struct cp_options x; dir_opts (&x);
  make_dir ("d", 0755);
  struct stat sb = ops_stat ("d");
  bool first = true, into = true;
  ops_capture ();
  CHECK (!copy_dir ("nosuch", "d", AT_FDCWD, "d", true, &sb, NULL, &x,
                    &first, &into));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot access 'nosuch': No such file or directory\n");
  CHECK (first);                 /* untouched on early failure */
  CHECK (into);
  CHECK_INT (count_entries ("d"), 0);
}

TEST (copy_ops_dir_source_not_a_directory)
{
  struct cp_options x; dir_opts (&x);
  write_file ("f", "x", 0644);
  make_dir ("d", 0755);
  bool first = false, into = false;
  ops_capture ();
  CHECK (!cdir ("f", "d", true, &x, &first, &into));
  CHECK_STR (ops_grab ("err"), "cp: cannot access 'f': Not a directory\n");
  CHECK (!first);
  CHECK (!into);
}

TEST (copy_ops_dir_source_unreadable)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  write_file ("s/a", "x", 0644);
  chmod ("s", 0311);             /* searchable, not readable */
  make_dir ("d", 0755);
  bool first = false, into = false;
  ops_capture ();
  CHECK (!cdir ("s", "d", true, &x, &first, &into));
  CHECK_STR (ops_grab ("err"), "cp: cannot access 's': Permission denied\n");
  CHECK_INT (count_entries ("d"), 0);
}

TEST (copy_ops_dir_partial_failure_continues)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  write_file ("s/a", "1", 0644);
  write_file ("s/bad", "2", 0000);
  write_file ("s/c", "3", 0644);
  make_dir ("d", 0755);
  bool first = false, into = false;
  ops_capture ();
  CHECK (!cdir ("s", "d", true, &x, &first, &into));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot open 's/bad' for reading: Permission denied\n");
  CHECK (!into);
  CHECK_STR (read_file ("d/a"), "1");
  CHECK_STR (read_file ("d/c"), "3");
  CHECK (!exists ("d/bad"));
}

TEST (copy_ops_dir_unreadable_subdir_reported)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  make_dir ("s/sub", 0755);
  write_file ("s/sub/f", "x", 0644);
  chmod ("s/sub", 0300);
  write_file ("s/ok", "y", 0644);
  make_dir ("d", 0755);
  bool first = false, into = false;
  ops_capture ();
  CHECK (!cdir ("s", "d", true, &x, &first, &into));
  CHECK_STR (ops_grab ("err"), "cp: cannot access 's/sub': Permission denied\n");
  CHECK (S_ISDIR (file_mode ("d/sub")));   /* created, but empty */
  CHECK_INT (PERM ("d/sub"), 0300);        /* temporary u+rwx undone */
  chmod ("d/sub", 0700);
  CHECK_INT (count_entries ("d/sub"), 0);
  CHECK_STR (read_file ("d/ok"), "y");
}

TEST (copy_ops_dir_deref_command_line_only_applies_to_top)
{
  /* -H: entries found during recursion are not dereferenced; the
     caller's options are not modified.  */
  struct cp_options x; dir_opts (&x);
  x.dereference = DEREF_COMMAND_LINE_ARGUMENTS;
  make_dir ("s", 0755);
  write_file ("s/f", "data", 0644);
  ops_symlink ("f", "s/l");
  make_dir ("d", 0755);
  bool first = false, into = false;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK (S_ISLNK (file_mode ("d/l")));
  CHECK_INT (x.dereference, DEREF_COMMAND_LINE_ARGUMENTS);
}

TEST (copy_ops_dir_deref_always_follows_entries)
{
  struct cp_options x; dir_opts (&x);
  x.dereference = DEREF_ALWAYS;
  make_dir ("s", 0755);
  write_file ("s/f", "data", 0644);
  ops_symlink ("f", "s/l");
  make_dir ("t", 0755);
  write_file ("t/in", "inner", 0644);
  ops_symlink ("../t", "s/dl");
  make_dir ("d", 0755);
  bool first = false, into = false;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK (S_ISREG (file_mode ("d/l")));
  CHECK_STR (read_file ("d/l"), "data");
  CHECK (S_ISDIR (file_mode ("d/dl")));
  CHECK_STR (read_file ("d/dl/in"), "inner");
  CHECK_INT (x.dereference, DEREF_ALWAYS);
}

TEST (copy_ops_dir_deref_always_dangling_entry_fails)
{
  struct cp_options x; dir_opts (&x);
  x.dereference = DEREF_ALWAYS;
  make_dir ("s", 0755);
  ops_symlink ("nowhere", "s/l");
  make_dir ("d", 0755);
  bool first = false, into = false;
  ops_capture ();
  CHECK (!cdir ("s", "d", true, &x, &first, &into));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot stat 's/l': No such file or directory\n");
  CHECK (!exists ("d/l"));
}

TEST (copy_ops_dir_cyclic_symlink_detected_via_ancestors)
{
  struct cp_options x; dir_opts (&x);
  x.dereference = DEREF_ALWAYS;
  make_dir ("s", 0755);
  write_file ("s/f", "x", 0644);
  ops_symlink (".", "s/loop");
  make_dir ("d", 0755);
  bool first = false, into = false;
  ops_capture ();
  CHECK (!cdir ("s", "d", true, &x, &first, &into));
  CHECK_STR (ops_grab ("err"), "cp: cannot copy cyclic symbolic link 's/loop'\n");
  CHECK (!exists ("d/loop"));
  CHECK_STR (read_file ("d/f"), "x");
  CHECK (!into);
}

TEST (copy_ops_dir_copy_into_itself)
{
  /* Like cp -R s s/x: s/x is the first directory created for the
     command-line argument, so it is in the cp-hash table.  */
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  make_dir ("s/x", 0755);
  struct stat xs = ops_lstat ("s/x");
  CHECK (remember_copied ("s/x", xs.st_ino, xs.st_dev) == NULL);
  struct stat sb = ops_stat ("s");
  struct dir_list anc = { NULL, sb.st_ino, sb.st_dev };
  top_level_src_name = "s";
  top_level_dst_name = "s/x";
  bool first = true, into = false;
  ops_capture ();
  CHECK (!copy_dir ("s", "s/x", AT_FDCWD, "s/x", false, &sb, &anc, &x,
                    &first, &into));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot copy a directory, 's', into itself, 's/x'\n");
  CHECK (into);
  CHECK (!exists ("s/x/x"));
  CHECK_INT (count_entries ("s/x"), 0);
}

TEST (copy_ops_dir_existing_destination_merged)
{
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  write_file ("s/a", "new", 0644);
  make_dir ("s/sub", 0755);
  write_file ("s/sub/b", "newb", 0644);
  make_dir ("d", 0755);
  write_file ("d/a", "old old old", 0600);
  write_file ("d/extra", "keep", 0644);
  make_dir ("d/sub", 0700);
  write_file ("d/sub/other", "o", 0644);
  ino_t ino = ops_lstat ("d/a").st_ino;
  bool first = false, into = false;
  CHECK (cdir ("s", "d", false, &x, &first, &into));
  CHECK_STR (read_file ("d/a"), "new");
  CHECK_INT (ops_lstat ("d/a").st_ino, ino);    /* overwritten in place */
  CHECK_INT (PERM ("d/a"), 0600);
  CHECK_STR (read_file ("d/extra"), "keep");
  CHECK_STR (read_file ("d/sub/b"), "newb");
  CHECK_STR (read_file ("d/sub/other"), "o");
  CHECK_INT (PERM ("d/sub"), 0700);             /* existing dir kept */
  CHECK (!first);                               /* nothing mkdir'ed */
}

TEST (copy_ops_dir_new_dst_flag_propagates_to_entries)
{
  /* new_dst == true promises the entries do not exist: an existing
     file then makes the O_EXCL create fail.  */
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  write_file ("s/a", "new", 0644);
  make_dir ("d", 0755);
  write_file ("d/a", "old", 0644);
  bool first = false, into = false;
  ops_capture ();
  CHECK (!cdir ("s", "d", true, &x, &first, &into));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create regular file 'd/a': File exists\n");
  CHECK_STR (read_file ("d/a"), "old");
}

TEST (copy_ops_dir_verbose_names_and_dirfd)
{
  struct cp_options x; dir_opts (&x);
  x.verbose = true;
  make_dir ("s", 0755);
  write_file ("s/a", "1", 0644);
  make_dir ("o2", 0755);
  make_dir ("o2/d", 0755);
  int dfd = open ("o2", O_RDONLY | O_DIRECTORY);
  struct stat sb = ops_stat ("s");
  bool first = false, into = false;
  ops_capture ();
  /* trailing slashes on the names are not doubled */
  CHECK (copy_dir ("s/", "o2/d", dfd, "d", true, &sb, NULL, &x,
                   &first, &into));
  CHECK_STR (ops_grab ("out"), "'s/a' -> 'o2/d/a'\n");
  CHECK_STR (ops_grab ("err"), "");
  CHECK_STR (read_file ("o2/d/a"), "1");
  CHECK (!exists ("d"));
  close (dfd);
}

TEST (copy_ops_dir_relname_offset_kept_for_entries)
{
  /* dst_relname points inside dst_name; entries are created relative to
     the dirfd using the same offset into the concatenated name.  */
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  make_dir ("s/sub", 0755);
  write_file ("s/sub/f", "deep", 0644);
  make_dir ("p", 0755);
  make_dir ("p/q", 0755);
  int dfd = open ("p", O_RDONLY | O_DIRECTORY);
  char const *dst = "IGNORED/q";
  struct stat sb = ops_stat ("s");
  bool first = false, into = false;
  ops_capture ();
  CHECK (copy_dir ("s", dst, dfd, dst + 8, true, &sb, NULL, &x,
                   &first, &into));
  CHECK_STR (ops_grab ("err"), "");
  CHECK_STR (read_file ("p/q/sub/f"), "deep");
  CHECK (first);
  struct stat ss = ops_lstat ("p/q/sub");
  CHECK_STR (src_to_dest_lookup (ss.st_ino, ss.st_dev), "q/sub");
  close (dfd);
}

TEST (copy_ops_dir_special_files_and_many_entries)
{
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  char name[64];
  for (int i = 0; i < 300; i++)
    {
      snprintf (name, sizeof name, "s/file%03d", i);
      write_file (name, name + 2, 0644);
    }
  bool fifo = mkfifo ("s/fifo", 0640) == 0;
  make_dir ("d", 0755);
  bool first = false, into = false;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK_INT (count_entries ("d"), 300 + fifo);
  for (int i = 0; i < 300; i += 37)
    {
      snprintf (name, sizeof name, "d/file%03d", i);
      CHECK_STR (read_file (name), name + 2);
    }
  if (fifo)
    CHECK (S_ISFIFO (file_mode ("d/fifo")));
}

TEST (copy_ops_dir_preserve_options_apply_to_entries)
{
  struct cp_options x; dir_opts (&x);
  x.preserve_mode = true;
  x.preserve_timestamps = true;
  umask (077);
  make_dir ("s", 0755);
  write_file ("s/a", "1", 0754);
  ops_set_times ("s/a", 100000, 0, 200000, 5);
  make_dir ("d", 0755);
  bool first = false, into = false;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK_INT (PERM ("d/a"), 0754);
  CHECK_INT (ops_lstat ("d/a").st_mtim.tv_sec, 200000);
  CHECK_INT (ops_lstat ("d/a").st_mtim.tv_nsec, 5);
}

TEST (copy_ops_dir_hard_link_mode_links_entries)
{
  struct cp_options x; dir_opts (&x);
  x.hard_link = true;
  make_dir ("s", 0755);
  write_file ("s/a", "1", 0644);
  make_dir ("d", 0755);
  bool first = false, into = false;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK_INT (ops_lstat ("d/a").st_ino, ops_lstat ("s/a").st_ino);
  CHECK_INT (ops_lstat ("s/a").st_nlink, 2);
}

/* ---- verifier additions ---- */

TEST (copy_ops_dir_copy_into_self_flag_only_ored)
{
  /* *copy_into_self is only ever set, never cleared, by copy_dir.  */
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  write_file ("s/a", "alpha", 0644);
  make_dir ("d", 0755);
  bool first = false, into = true;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK (into);                        /* still set */
  CHECK (!first);
  CHECK_STR (read_file ("d/a"), "alpha");
}

TEST (copy_ops_dir_copy_into_itself_stops_at_that_entry)
{
  /* Entries after the one that is the destination itself are not copied
     (savedir sorts by inode; tmpfs numbers inodes in creation order).  */
  struct cp_options x; dir_opts (&x);
  make_dir ("s", 0755);
  make_dir ("s/x", 0755);
  write_file ("s/zz", "later", 0644);
  CHECK (ops_lstat ("s/zz").st_ino > ops_lstat ("s/x").st_ino);
  struct stat xs = ops_lstat ("s/x");
  CHECK (remember_copied ("s/x", xs.st_ino, xs.st_dev) == NULL);
  struct stat sb = ops_stat ("s");
  struct dir_list anc = { NULL, sb.st_ino, sb.st_dev };
  top_level_src_name = "s";
  top_level_dst_name = "s/x";
  bool first = true, into = false;
  ops_capture ();
  CHECK (!copy_dir ("s", "s/x", AT_FDCWD, "s/x", false, &sb, &anc, &x,
                    &first, &into));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot copy a directory, 's', into itself, 's/x'\n");
  CHECK (into);
  CHECK (!exists ("s/x/zz"));
  CHECK_INT (count_entries ("s/x"), 0);
}

TEST (copy_ops_dir_entries_are_not_command_line_args)
{
  /* Entries are copied with command_line_arg = false: they are not recorded
     in the source (cp a a d/) or destination (just-created) sets.  */
  struct cp_options x; dir_opts (&x);
  src_info_init (&x);
  dest_info_init (&x);
  make_dir ("s", 0755);
  write_file ("s/a", "alpha", 0644);
  make_dir ("d", 0755);
  bool first = false, into = false;
  CHECK (cdir ("s", "d", true, &x, &first, &into));
  CHECK_STR (read_file ("d/a"), "alpha");
  struct stat sa = ops_lstat ("s/a"), da = ops_lstat ("d/a");
  CHECK (!seen_file (x.src_info, "s/a", &sa));
  CHECK (!seen_file (x.dest_info, "d/a", &da));
  CHECK_INT (hash_get_n_entries (x.src_info), 0);
  CHECK_INT (hash_get_n_entries (x.dest_info), 0);
}
