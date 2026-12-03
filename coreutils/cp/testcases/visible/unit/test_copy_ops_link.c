/* create_hard_link (copy.c).  */
#include "copy.c"
#include "unit.h"
#include "test_copy_ops_common.h"

SIGNATURE (create_hard_link, bool, char const *, int, char const *,
           char const *, int, char const *, bool, bool, bool);

static bool
hl (char const *src, char const *dst, bool replace, bool verbose, bool deref)
{
  return create_hard_link (src, AT_FDCWD, src, dst, AT_FDCWD, dst,
                           replace, verbose, deref);
}

TEST (copy_ops_link_creates_hard_link)
{
  write_file ("s", "data", 0640);
  ops_capture ();
  CHECK (hl ("s", "d", false, true, false));
  struct stat s = ops_lstat ("s"), d = ops_lstat ("d");
  CHECK_INT (d.st_ino, s.st_ino);
  CHECK_INT (d.st_dev, s.st_dev);
  CHECK_INT (s.st_nlink, 2);
  CHECK_INT (PERM ("d"), 0640);
  CHECK_STR (read_file ("d"), "data");
  CHECK_STR (ops_grab ("out"), "");      /* verbose only reports removals */
  CHECK_STR (ops_grab ("err"), "");
}

TEST (copy_ops_link_existing_dst_without_replace)
{
  write_file ("s", "data", 0644);
  write_file ("d", "old", 0644);
  ino_t ino = ops_lstat ("d").st_ino;
  ops_capture ();
  CHECK (!hl ("s", "d", false, true, false));
  CHECK_INT (ops_lstat ("d").st_ino, ino);
  CHECK_STR (read_file ("d"), "old");
  CHECK_INT (ops_lstat ("s").st_nlink, 1);
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link 'd' to 's': File exists\n");
  CHECK_STR (ops_grab ("out"), "");
}

TEST (copy_ops_link_existing_dst_replaced_verbose)
{
  write_file ("s", "data", 0644);
  write_file ("d", "old", 0644);
  ops_link ("d", "keep");
  ops_capture ();
  CHECK (hl ("s", "d", true, true, false));
  CHECK_INT (ops_lstat ("d").st_ino, ops_lstat ("s").st_ino);
  CHECK_INT (ops_lstat ("s").st_nlink, 2);
  CHECK_STR (read_file ("d"), "data");
  CHECK_STR (read_file ("keep"), "old");
  CHECK_INT (ops_lstat ("keep").st_nlink, 1);
  CHECK_STR (ops_grab ("out"), "removed 'd'\n");
  CHECK_STR (ops_grab ("err"), "");
  /* no temporary names left behind */
  CHECK_STR (read_file ("s"), "data");
  int n = 0;
  DIR *dir = opendir (".");
  for (struct dirent *e; (e = readdir (dir)); )
    n++;
  closedir (dir);
  CHECK_INT (n, 2 + 5);                    /* . .. s d keep out err */
}

TEST (copy_ops_link_existing_dst_replaced_quiet)
{
  write_file ("s", "data", 0644);
  write_file ("d", "old", 0644);
  ops_capture ();
  CHECK (hl ("s", "d", true, false, false));
  CHECK_INT (ops_lstat ("d").st_ino, ops_lstat ("s").st_ino);
  CHECK_STR (ops_grab ("out"), "");
  CHECK_STR (ops_grab ("err"), "");
}

TEST (copy_ops_link_replace_when_no_dst_is_plain_link)
{
  write_file ("s", "data", 0644);
  ops_capture ();
  CHECK (hl ("s", "d", true, true, false));
  CHECK_INT (ops_lstat ("d").st_ino, ops_lstat ("s").st_ino);
  CHECK_STR (ops_grab ("out"), "");        /* nothing was removed */
}

TEST (copy_ops_link_replace_same_inode)
{
  write_file ("s", "data", 0644);
  ops_link ("s", "d");
  ops_capture ();
  CHECK (hl ("s", "d", true, true, false));
  CHECK_INT (ops_lstat ("s").st_nlink, 2);
  CHECK_INT (ops_lstat ("d").st_ino, ops_lstat ("s").st_ino);
  CHECK_STR (ops_grab ("out"), "removed 'd'\n");
}

TEST (copy_ops_link_replace_dst_directory_fails)
{
  write_file ("s", "data", 0644);
  make_dir ("d", 0755);
  ops_capture ();
  CHECK (!hl ("s", "d", true, true, false));
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_INT (ops_lstat ("s").st_nlink, 1);
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link 'd' to 's': Is a directory\n");
  CHECK_STR (ops_grab ("out"), "");
}

TEST (copy_ops_link_source_missing)
{
  ops_capture ();
  CHECK (!hl ("nosuch", "d", false, false, false));
  CHECK (!exists ("d"));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link 'd' to 'nosuch': No such file or directory\n");
}

TEST (copy_ops_link_source_directory)
{
  make_dir ("s", 0755);
  ops_capture ();
  CHECK (!hl ("s", "d", false, false, false));
  CHECK (!exists ("d"));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link 'd' to 's': Operation not permitted\n");
}

TEST (copy_ops_link_dst_parent_missing_or_unwritable)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  write_file ("s", "data", 0644);
  make_dir ("ro", 0555);
  write_file ("f", "", 0644);
  ops_capture ();
  CHECK (!hl ("s", "nodir/d", false, false, false));
  CHECK (!hl ("s", "ro/d", true, false, false));
  CHECK (!hl ("s", "f/d", false, false, false));
  CHECK_INT (ops_lstat ("s").st_nlink, 1);
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link 'nodir/d' to 's': No such file or directory\n"
             "cp: cannot create hard link 'ro/d' to 's': Permission denied\n"
             "cp: cannot create hard link 'f/d' to 's': Not a directory\n");
}

TEST (copy_ops_link_replace_in_unwritable_dir)
{
  if (geteuid () == 0)
    SKIP ("root bypasses permission checks");
  /* replace needs a temporary name next to dst: EACCES from that */
  write_file ("s", "data", 0644);
  make_dir ("ro", 0755);
  write_file ("ro/d", "old", 0644);
  chmod ("ro", 0555);
  ops_capture ();
  CHECK (!hl ("s", "ro/d", true, true, false));
  CHECK_STR (read_file ("ro/d"), "old");
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link 'ro/d' to 's': Permission denied\n");
  CHECK_STR (ops_grab ("out"), "");
}

TEST (copy_ops_link_name_too_long)
{
  write_file ("s", "data", 0644);
  char name[300];
  memset (name, 'n', 299);
  name[299] = '\0';
  ops_capture ();
  CHECK (!hl ("s", name, false, false, false));
  char *err = ops_grab ("err");
  CHECK (strstr (err, "': File name too long\n") != NULL);
  CHECK (strstr (err, "cp: cannot create hard link 'nnn") == err);
}

TEST (copy_ops_link_symlink_not_dereferenced)
{
  write_file ("f", "target", 0644);
  ops_symlink ("f", "s");
  CHECK (hl ("s", "d", false, false, false));
  CHECK (S_ISLNK (file_mode ("d")));
  CHECK_INT (ops_lstat ("d").st_ino, ops_lstat ("s").st_ino);
  CHECK_INT (ops_lstat ("s").st_nlink, 2);
  CHECK_INT (ops_lstat ("f").st_nlink, 1);
}

TEST (copy_ops_link_symlink_dereferenced)
{
  write_file ("f", "target", 0644);
  ops_symlink ("f", "s");
  CHECK (hl ("s", "d", false, false, true));
  CHECK (S_ISREG (file_mode ("d")));
  CHECK_INT (ops_lstat ("d").st_ino, ops_lstat ("f").st_ino);
  CHECK_INT (ops_lstat ("f").st_nlink, 2);
  CHECK_INT (ops_lstat ("s").st_nlink, 1);
}

TEST (copy_ops_link_dangling_symlink)
{
  ops_symlink ("nowhere", "s");
  ops_capture ();
  CHECK (hl ("s", "d", false, false, false));     /* link the symlink */
  CHECK (S_ISLNK (file_mode ("d")));
  CHECK (!hl ("s", "e", false, false, true));     /* follow: ENOENT */
  CHECK (!exists ("e"));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link 'e' to 's': No such file or directory\n");
}

TEST (copy_ops_link_symlink_loop_dereferenced)
{
  ops_symlink ("loop", "loop");
  ops_capture ();
  CHECK (!hl ("loop", "d", false, false, true));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link 'd' to 'loop': Too many levels of symbolic links\n");
}

TEST (copy_ops_link_fifo)
{
  if (mkfifo ("s", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  CHECK (hl ("s", "d", false, false, false));
  CHECK (S_ISFIFO (file_mode ("d")));
  CHECK_INT (ops_lstat ("d").st_ino, ops_lstat ("s").st_ino);
}

TEST (copy_ops_link_dirfds_and_relnames)
{
  make_dir ("a", 0755);
  make_dir ("b", 0755);
  write_file ("a/s", "data", 0644);
  int afd = open ("a", O_RDONLY | O_DIRECTORY);
  int bfd = open ("b", O_RDONLY | O_DIRECTORY);
  CHECK (create_hard_link ("a/s", afd, "s", "b/d", bfd, "d",
                           false, false, false));
  CHECK_INT (ops_lstat ("b/d").st_ino, ops_lstat ("a/s").st_ino);
  CHECK (!exists ("d") && !exists ("s"));
  /* error names come from src_name/dst_name, not the relative names */
  ops_capture ();
  CHECK (!create_hard_link ("a/s", afd, "s", "b/d", bfd, "d",
                            false, false, false));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link 'b/d' to 'a/s': File exists\n");
  close (afd); close (bfd);
}

TEST (copy_ops_link_null_src_name_derived_from_dst_name)
{
  /* src_name == NULL: the diagnostic uses DST_NAME with its DST_RELNAME
     suffix replaced by SRC_RELNAME.  */
  make_dir ("dir", 0755);
  int dfd = open ("dir", O_RDONLY | O_DIRECTORY);
  char const *dst_name = "top/dir/new";
  ops_capture ();
  CHECK (!create_hard_link (NULL, dfd, "missing", dst_name, dfd,
                            dst_name + 8, false, false, false));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link 'top/dir/new' to 'top/dir/missing': "
             "No such file or directory\n");
  /* relname is the whole name: prefix is empty */
  ops_capture ();
  CHECK (!create_hard_link (NULL, dfd, "sub/x", "new", dfd, "new",
                            false, false, false));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link 'new' to 'sub/x': "
             "No such file or directory\n");
  /* success with NULL src_name */
  write_file ("dir/old", "x", 0644);
  CHECK (create_hard_link (NULL, dfd, "old", "dir/new", dfd, "new",
                           false, false, false));
  CHECK_INT (ops_lstat ("dir/new").st_ino, ops_lstat ("dir/old").st_ino);
  close (dfd);
}

TEST (copy_ops_link_quoting_in_messages)
{
  write_file ("a b", "x", 0644);
  write_file ("it's", "y", 0644);
  ops_capture ();
  CHECK (!hl ("a b", "it's", false, false, false));
  CHECK_STR (ops_grab ("err"),
             "cp: cannot create hard link \"it's\" to 'a b': File exists\n");
  ops_capture ();
  CHECK (hl ("a b", "it's", true, true, false));
  CHECK_STR (ops_grab ("out"), "removed \"it's\"\n");
}
