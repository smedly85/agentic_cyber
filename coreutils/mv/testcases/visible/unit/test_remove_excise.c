/* remove.c: excise, the one function that deletes (unlinkat relative to the
   stream's virtual working directory), with its -v output, its EROFS and
   unreadable-directory errno fix-ups, -f's ignorable errors and the
   ancestor marking that stops the parents being prompted for.  excise reads
   only fts_cwd_fd and the entry, so hand-built ones are used; EROFS and EPERM
   come from the container's read-only /proc/sys and from /proc/self.  */
#include "remove.c"
#include "unit.h"
#include "test_remove_util.h"

SIGNATURE (excise, enum RM_status, FTS *, FTSENT *, struct rm_options const *, bool);

/* An entry NAME at level 2 under a fake root chain, so ancestor marking can
   be checked: N[1] is the root (level 0), N[2] its child (level 1).  */
static FTSENT *n[3];

static FTSENT *
entry (char const *accpath, char const *path, unsigned short info)
{
  FTSENT *parent = fake_chain (2, n);
  return fake_ent (accpath, path, 2, parent, info);
}

static bool
ancestors_marked (void)
{
  return n[1]->fts_number == 1 && n[2]->fts_number == 1 && n[0]->fts_number == 0;
}

static bool
ancestors_clear (void)
{
  return n[0]->fts_number == 0 && n[1]->fts_number == 0 && n[2]->fts_number == 0;
}

TEST (excise_removes_file_silently)
{
  write_file ("f", "x", 0644);
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  begin_capture ();
  FTSENT *e = entry ("f", "f", FTS_F);
  CHECK_INT (excise (&fts, e, &x, false), RM_OK);
  CHECK (!exists ("f"));
  CHECK_STR (out (), "");
  CHECK_STR (err (), "");
  CHECK (ancestors_clear ());
}

TEST (excise_removes_every_non_directory_type)
{
  write_file ("ro", "", 0000);
  make_fifo ("p");
  make_socket ("s");
  make_symlink ("nowhere", "dl");
  make_dir ("t", 0755);
  make_symlink ("t", "ld");
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  char const *names[] = { "ro", "p", "s", "dl", "ld" };
  for (size_t i = 0; i < countof (names); i++)
    {
      CHECK_INT (excise (&fts, entry (names[i], names[i], FTS_F), &x, false), RM_OK);
      CHECK (!exists (names[i]));
    }
  CHECK (exists ("t"));   /* a symlink to a directory is unlinked, not followed */
}

TEST (excise_removes_empty_directory)
{
  make_dir ("d", 0755);
  make_dir ("ro", 0000);
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  CHECK_INT (excise (&fts, entry ("d", "d", FTS_DP), &x, true), RM_OK);
  CHECK_INT (excise (&fts, entry ("ro", "ro", FTS_DNR), &x, true), RM_OK);
  CHECK (!exists ("d") && !exists ("ro"));
}

TEST (excise_verbose)
{
  write_file ("f", "", 0644);
  make_dir ("d", 0755);
  write_file ("a b", "", 0644);
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  x.verbose = true;
  begin_capture ();
  /* The message names fts_path; the removal uses fts_accpath.  */
  CHECK_INT (excise (&fts, entry ("f", "top/f", FTS_F), &x, false), RM_OK);
  CHECK_INT (excise (&fts, entry ("d", "top/d", FTS_DP), &x, true), RM_OK);
  CHECK_INT (excise (&fts, entry ("a b", "a b", FTS_F), &x, false), RM_OK);
  CHECK_STR (out (), "removed 'top/f'\nremoved directory 'top/d'\nremoved 'a b'\n");
  CHECK_STR (err (), "");
}

TEST (excise_verbose_silent_on_failure)
{
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  x.verbose = true;
  begin_capture ();
  CHECK_INT (excise (&fts, entry ("missing", "missing", FTS_NS), &x, false), RM_ERROR);
  CHECK_STR (out (), "");
  CHECK_STR (err (), "mv: cannot remove 'missing': No such file or directory\n");
}

TEST (excise_relative_to_cwd_fd)
{
  make_dir ("p", 0755);
  write_file ("p/f", "", 0644);
  write_file ("f", "", 0644);
  int fd = open ("p", O_RDONLY | O_DIRECTORY);
  FTS fts = fake_fts (fd);
  struct rm_options x = plain_opts ();
  CHECK_INT (excise (&fts, entry ("f", "p/f", FTS_F), &x, false), RM_OK);
  CHECK (!exists ("p/f"));
  CHECK (exists ("f"));
  close (fd);
}

TEST (excise_errors_are_reported_and_mark_ancestors)
{
  write_file ("f", "", 0644);
  make_dir ("d", 0755);
  make_dir ("n", 0755);
  write_file ("n/x", "", 0644);
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  struct { char const *name; bool is_dir; char const *msg; } t[] = {
    { "missing", false, "mv: cannot remove 'missing': No such file or directory\n" },
    { "f", true, "mv: cannot remove 'f': Not a directory\n" },
    { "d", false, "mv: cannot remove 'd': Is a directory\n" },
    { "n", true, "mv: cannot remove 'n': Directory not empty\n" },
    { "f/x", false, "mv: cannot remove 'f/x': Not a directory\n" },
    { "", false, "mv: cannot remove '': No such file or directory\n" },
  };
  for (size_t i = 0; i < countof (t); i++)
    {
      begin_capture ();
      FTSENT *e = entry (t[i].name, t[i].name, FTS_F);
      CHECK_INT (excise (&fts, e, &x, t[i].is_dir), RM_ERROR);
      CHECK_STR (err (), t[i].msg);
      CHECK (ancestors_marked ());
      CHECK_INT (e->fts_number, 0);
    }
  CHECK (exists ("f") && exists ("d") && exists ("n/x"));
}

TEST (excise_permission_denied)
{
  skip_if_root ();
  make_dir ("p", 0755);
  write_file ("p/f", "", 0644);
  make_dir ("p/e", 0755);
  CHECK_INT (chmod ("p", 0555), 0);
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  x.ignore_missing_files = true;   /* EACCES is never ignorable */
  begin_capture ();
  CHECK_INT (excise (&fts, entry ("p/f", "p/f", FTS_F), &x, false), RM_ERROR);
  CHECK (ancestors_marked ());
  CHECK_INT (excise (&fts, entry ("p/e", "p/e", FTS_DP), &x, true), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'p/f': Permission denied\n"
                     "mv: cannot remove 'p/e': Permission denied\n");
  CHECK (exists ("p/f") && exists ("p/e"));
}

TEST (excise_operation_not_permitted)
{
  /* /proc/self/comm cannot be unlinked (EPERM), nor /proc/self/task removed.  */
  struct stat st;
  if (lstat ("/proc/self/comm", &st) != 0)
    SKIP ("no /proc");
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  x.ignore_missing_files = true;
  begin_capture ();
  CHECK_INT (excise (&fts, entry ("/proc/self/comm", "/proc/self/comm", FTS_F),
                     &x, false), RM_ERROR);
  CHECK_INT (excise (&fts, entry ("/proc/self/task", "/proc/self/task", FTS_DP),
                     &x, true), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove '/proc/self/comm': Operation not permitted\n"
                     "mv: cannot remove '/proc/self/task': Operation not permitted\n");
}

TEST (excise_ignore_missing)
{
  write_file ("f", "", 0644);
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  x.ignore_missing_files = true;
  x.verbose = true;
  begin_capture ();
  CHECK_INT (excise (&fts, entry ("missing", "missing", FTS_NS), &x, false), RM_OK);
  CHECK (ancestors_clear ());
  CHECK_INT (excise (&fts, entry ("f/x", "f/x", FTS_NS), &x, false), RM_OK);
  CHECK_INT (excise (&fts, entry ("missing", "missing", FTS_DP), &x, true), RM_OK);
  CHECK_INT (excise (&fts, entry ("", "", FTS_NS), &x, false), RM_OK);
  CHECK (ancestors_clear ());
  CHECK_STR (out (), "");   /* nothing was removed, so -v says nothing */
  CHECK_STR (err (), "");
  /* ENOTDIR from is_dir on a file is "missing" too, so -f hides it.  */
  CHECK_INT (excise (&fts, entry ("f", "f", FTS_DP), &x, true), RM_OK);
  CHECK (exists ("f"));
}

TEST (excise_read_only_file_system)
{
  /* Docker mounts /proc/sys read-only: unlinkat gives EROFS even for a name
     that does not exist; excise turns that into ENOENT.  */
  struct stat st;
  if (lstat ("/proc/sys/kernel/hostname", &st) != 0
      || unlinkat (AT_FDCWD, "/proc/sys/kernel/hostname", 0) == 0
      || errno != EROFS)
    SKIP ("/proc/sys is not mounted read-only here");
  errno = 0;
  if (unlinkat (AT_FDCWD, "/proc/sys/kernel/no-such-file", 0) == 0 || errno != EROFS)
    SKIP ("unlinkat of a missing name on /proc/sys is not EROFS here");
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  begin_capture ();
  CHECK_INT (excise (&fts, entry ("/proc/sys/kernel/hostname", "H", FTS_F),
                     &x, false), RM_ERROR);
  CHECK_INT (excise (&fts, entry ("/proc/sys/kernel/no-such-file", "M", FTS_NS),
                     &x, false), RM_ERROR);
  CHECK_INT (excise (&fts, entry ("/proc/sys/kernel", "K", FTS_DP), &x, true),
             RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'H': Read-only file system\n"
                     "mv: cannot remove 'M': No such file or directory\n"
                     "mv: cannot remove 'K': Read-only file system\n");
  /* With -f the mapped ENOENT is ignored; a real EROFS is not.  */
  x.ignore_missing_files = true;
  begin_capture ();
  CHECK_INT (excise (&fts, entry ("/proc/sys/kernel/no-such-file", "M", FTS_NS),
                     &x, false), RM_OK);
  CHECK_INT (excise (&fts, entry ("/proc/sys/kernel/hostname", "H", FTS_F),
                     &x, false), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'H': Read-only file system\n");
}

TEST (excise_unreadable_dir_uses_earlier_errno)
{
  /* For FTS_DNR, rmdir's ENOTEMPTY/EISDIR/ENOTDIR are replaced by the error
     that made the directory unreadable.  */
  make_dir ("n", 0755);
  write_file ("n/x", "", 0644);
  write_file ("f", "", 0644);
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  begin_capture ();
  FTSENT *e = entry ("n", "n", FTS_DNR);
  e->fts_errno = EACCES;
  CHECK_INT (excise (&fts, e, &x, true), RM_ERROR);         /* ENOTEMPTY */
  CHECK (ancestors_marked ());
  e = entry ("n", "n", FTS_DNR);
  e->fts_errno = EMFILE;
  CHECK_INT (excise (&fts, e, &x, false), RM_ERROR);        /* EISDIR */
  e = entry ("f", "f", FTS_DNR);
  e->fts_errno = EIO;
  CHECK_INT (excise (&fts, e, &x, true), RM_ERROR);         /* ENOTDIR */
  CHECK_STR (err (), "mv: cannot remove 'n': Permission denied\n"
                     "mv: cannot remove 'n': Too many open files\n"
                     "mv: cannot remove 'f': Input/output error\n");
}

TEST (excise_unreadable_dir_mapping_limits)
{
  make_dir ("n", 0755);
  write_file ("n/x", "", 0644);
  write_file ("f", "", 0644);
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  begin_capture ();
  /* No earlier errno: rmdir's own.  */
  FTSENT *e = entry ("n", "n", FTS_DNR);
  CHECK_INT (excise (&fts, e, &x, true), RM_ERROR);
  /* Not FTS_DNR: rmdir's own.  */
  e = entry ("n", "n", FTS_DP);
  e->fts_errno = EACCES;
  CHECK_INT (excise (&fts, e, &x, true), RM_ERROR);
  /* An error other than the three: kept.  */
  e = entry ("missing", "missing", FTS_DNR);
  e->fts_errno = EACCES;
  CHECK_INT (excise (&fts, e, &x, true), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'n': Directory not empty\n"
                     "mv: cannot remove 'n': Directory not empty\n"
                     "mv: cannot remove 'missing': No such file or directory\n");
  /* With -f an ignorable rmdir error wins before any mapping: ENOTDIR
     (is_dir on a file) is ignored even for FTS_DNR.  */
  x.ignore_missing_files = true;
  begin_capture ();
  e = entry ("f", "f", FTS_DNR);
  e->fts_errno = EACCES;
  CHECK_INT (excise (&fts, e, &x, true), RM_OK);
  CHECK_STR (err (), "");
}

TEST (excise_read_only_check_is_relative_to_cwd_fd)
{
  /* The fstatat that decides whether an EROFS name is really missing
     (remove.c:412) looks in the stream's directory, not the process's:
     "hostname" exists only under /proc/sys/kernel, "no-such-file" only in
     the test's working directory.  */
  struct stat st;
  if (lstat ("/proc/sys/kernel/hostname", &st) != 0
      || unlinkat (AT_FDCWD, "/proc/sys/kernel/hostname", 0) == 0
      || errno != EROFS)
    SKIP ("/proc/sys is not mounted read-only here");
  errno = 0;
  if (unlinkat (AT_FDCWD, "/proc/sys/kernel/no-such-file", 0) == 0 || errno != EROFS)
    SKIP ("unlinkat of a missing name on /proc/sys is not EROFS here");
  int fd = open ("/proc/sys/kernel", O_RDONLY | O_DIRECTORY);
  if (fd < 0)
    UNIT_FAIL ("open /proc/sys/kernel: %s", strerror (errno));
  write_file ("no-such-file", "", 0644);
  FTS fts = fake_fts (fd);
  struct rm_options x = plain_opts ();
  x.ignore_missing_files = true;
  begin_capture ();
  CHECK_INT (excise (&fts, entry ("hostname", "H", FTS_F), &x, false), RM_ERROR);
  CHECK (ancestors_marked ());
  CHECK_INT (excise (&fts, entry ("no-such-file", "M", FTS_NS), &x, false), RM_OK);
  CHECK (ancestors_clear ());
  CHECK_STR (err (), "mv: cannot remove 'H': Read-only file system\n");
  CHECK (exists ("no-such-file"));
  close (fd);
}
