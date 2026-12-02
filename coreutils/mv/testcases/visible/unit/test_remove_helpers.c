/* remove.c's small helpers: the fstatat cache (cache_fstatat, cache_stat_init),
   write_protected_non_symlink, get_dir_status, nonexistent_file_errno,
   ignorable_missing, mark_ancestor_dirs, fts_skip_tree, and the system.h
   helpers remove.o carries (dot_or_dotdot, readdir_ignoring_dot_and_dotdot,
   directory_status).  */
#include "remove.c"
#include "unit.h"
#include "test_remove_util.h"

SIGNATURE (cache_fstatat, int, int, char const *, struct stat *, int);
SIGNATURE (cache_stat_init, struct stat *, struct stat *);
SIGNATURE (write_protected_non_symlink, int, int, char const *, struct stat *);
SIGNATURE (get_dir_status, int, FTS const *, FTSENT const *, int *);
SIGNATURE (nonexistent_file_errno, bool, int);
SIGNATURE (ignorable_missing, bool, struct rm_options const *, int);
SIGNATURE (fts_skip_tree, void, FTS *, FTSENT *);
SIGNATURE (mark_ancestor_dirs, void, FTSENT *);
SIGNATURE (dot_or_dotdot, bool, char const *);
SIGNATURE (readdir_ignoring_dot_and_dotdot, struct dirent const *, DIR *);
SIGNATURE (directory_status, int, int, char const *);

/* ---- cache_stat_init ---- */

TEST (cache_stat_init_marks_unfilled_and_returns_arg)
{
  struct stat st;
  memset (&st, 0x5a, sizeof st);
  struct stat before = st;
  CHECK (cache_stat_init (&st) == &st);
  CHECK_INT (st.st_atim.tv_nsec, -1);
  /* Nothing else is touched.  */
  st.st_atim.tv_nsec = before.st_atim.tv_nsec;
  CHECK (memcmp (&st, &before, sizeof st) == 0);
}

/* ---- cache_fstatat ---- */

TEST (cache_fstatat_fills_on_first_call)
{
  write_file ("f", "abc", 0640);
  struct stat st, ref;
  cache_stat_init (&st);
  CHECK_INT (cache_fstatat (AT_FDCWD, "f", &st, AT_SYMLINK_NOFOLLOW), 0);
  CHECK_INT (lstat ("f", &ref), 0);
  CHECK_INT (st.st_ino, ref.st_ino);
  CHECK_INT (st.st_dev, ref.st_dev);
  CHECK_INT (st.st_size, 3);
  CHECK_INT (st.st_mode, ref.st_mode);
  CHECK (0 <= st.st_atim.tv_nsec);
}

TEST (cache_fstatat_cached_success_skips_the_call)
{
  write_file ("f", "abc", 0644);
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (cache_fstatat (AT_FDCWD, "f", &st, 0), 0);
  ino_t ino = st.st_ino;
  CHECK_INT (unlink ("f"), 0);
  errno = 1234;
  CHECK_INT (cache_fstatat (AT_FDCWD, "f", &st, 0), 0);
  CHECK_INT (st.st_ino, ino);
  CHECK_INT (st.st_size, 3);
  CHECK_INT (errno, 1234);   /* errno untouched on a cached hit */
}

TEST (cache_fstatat_any_nonnegative_nsec_is_a_hit)
{
  struct stat st;
  memset (&st, 0, sizeof st);
  st.st_atim.tv_nsec = 0;
  st.st_ino = 77;
  CHECK_INT (cache_fstatat (AT_FDCWD, "missing", &st, 0), 0);
  CHECK_INT (st.st_ino, 77);
  st.st_atim.tv_nsec = 999999999;
  CHECK_INT (cache_fstatat (AT_FDCWD, "missing", &st, 0), 0);
}

TEST (cache_fstatat_failure_is_recorded)
{
  struct stat st;
  cache_stat_init (&st);
  errno = 0;
  CHECK_INT (cache_fstatat (AT_FDCWD, "missing", &st, 0), -1);
  CHECK_ERRNO (ENOENT);
  CHECK_INT (st.st_atim.tv_nsec, -2);
  CHECK_INT (st.st_ino, ENOENT);
}

TEST (cache_fstatat_cached_failure_replays_errno)
{
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (cache_fstatat (AT_FDCWD, "missing", &st, 0), -1);
  write_file ("missing", "", 0644);   /* now it exists: still the old answer */
  errno = 0;
  CHECK_INT (cache_fstatat (AT_FDCWD, "missing", &st, 0), -1);
  CHECK_ERRNO (ENOENT);
  CHECK_INT (st.st_atim.tv_nsec, -2);
}

TEST (cache_fstatat_preset_failure_below_minus_one)
{
  /* Any tv_nsec < -1 is a stored failure whose errno is in st_ino.  */
  struct stat st;
  memset (&st, 0, sizeof st);
  write_file ("f", "", 0644);
  st.st_atim.tv_nsec = -7;
  st.st_ino = ELOOP;
  errno = 0;
  CHECK_INT (cache_fstatat (AT_FDCWD, "f", &st, 0), -1);
  CHECK_ERRNO (ELOOP);
  CHECK_INT (st.st_atim.tv_nsec, -7);
}

TEST (cache_fstatat_errno_kinds)
{
  write_file ("f", "", 0644);
  make_symlink ("loop", "loop");
  struct { char const *name; int flag; int err; } cases[] = {
    { "f/x", 0, ENOTDIR },
    { "loop", 0, ELOOP },
    { "", 0, ENOENT },
    { "nodir/x", 0, ENOENT },
  };
  for (size_t i = 0; i < countof (cases); i++)
    {
      struct stat st;
      cache_stat_init (&st);
      errno = 0;
      CHECK_INT (cache_fstatat (AT_FDCWD, cases[i].name, &st, cases[i].flag), -1);
      CHECK_ERRNO (cases[i].err);
      CHECK_INT (st.st_ino, cases[i].err);
    }
}

TEST (cache_fstatat_honours_flag)
{
  write_file ("f", "", 0644);
  make_symlink ("f", "l");
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (cache_fstatat (AT_FDCWD, "l", &st, AT_SYMLINK_NOFOLLOW), 0);
  CHECK (S_ISLNK (st.st_mode));
  cache_stat_init (&st);
  CHECK_INT (cache_fstatat (AT_FDCWD, "l", &st, 0), 0);
  CHECK (S_ISREG (st.st_mode));
  /* A dangling link: lstat works, stat fails.  */
  make_symlink ("nowhere", "dl");
  cache_stat_init (&st);
  CHECK_INT (cache_fstatat (AT_FDCWD, "dl", &st, AT_SYMLINK_NOFOLLOW), 0);
  cache_stat_init (&st);
  errno = 0;
  CHECK_INT (cache_fstatat (AT_FDCWD, "dl", &st, 0), -1);
  CHECK_ERRNO (ENOENT);
}

TEST (cache_fstatat_relative_to_fd)
{
  make_dir ("d", 0755);
  write_file ("d/f", "12345", 0644);
  int fd = open ("d", O_RDONLY | O_DIRECTORY);
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (cache_fstatat (fd, "f", &st, 0), 0);
  CHECK_INT (st.st_size, 5);
  cache_stat_init (&st);
  CHECK_INT (cache_fstatat (AT_FDCWD, "f", &st, 0), -1);
  CHECK_ERRNO (ENOENT);
  close (fd);
}

TEST (cache_fstatat_bad_fd)
{
  struct stat st;
  cache_stat_init (&st);
  errno = 0;
  CHECK_INT (cache_fstatat (-1, "f", &st, 0), -1);
  CHECK_ERRNO (EBADF);
  CHECK_INT (st.st_ino, EBADF);
}

/* ---- write_protected_non_symlink ---- */

TEST (wpns_writable_file_is_zero)
{
  skip_if_root ();
  write_file ("f", "x", 0644);
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "f", &st), 0);
  CHECK (S_ISREG (st.st_mode));   /* the status was cached in *BUF */
  CHECK_INT (st.st_size, 1);
}

TEST (wpns_write_only_file_is_writable)
{
  skip_if_root ();
  write_file ("f", "", 0200);
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "f", &st), 0);
}

TEST (wpns_readonly_file_is_one)
{
  skip_if_root ();
  write_file ("f", "", 0444);
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "f", &st), 1);
  CHECK_INT (st.st_mode & 07777, 0444);
}

TEST (wpns_owner_bits_decide)
{
  /* AT_EACCESS with the file's owner: only the owner bits count, even when
     group and others may write.  */
  skip_if_root ();
  write_file ("f", "", 0466);
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "f", &st), 1);
  write_file ("g", "", 0600);
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "g", &st), 0);
}

TEST (wpns_readonly_directory_is_one)
{
  skip_if_root ();
  make_dir ("d", 0555);
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "d", &st), 1);
  CHECK (S_ISDIR (st.st_mode));
  make_dir ("e", 0700);
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "e", &st), 0);
}

TEST (wpns_special_files)
{
  skip_if_root ();
  make_fifo ("p");
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "p", &st), 0);
  CHECK (S_ISFIFO (st.st_mode));
  CHECK_INT (chmod ("p", 0400), 0);
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "p", &st), 1);
  make_socket ("s");
  CHECK_INT (chmod ("s", 0500), 0);
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "s", &st), 1);
  CHECK (S_ISSOCK (st.st_mode));
}

TEST (wpns_symlink_is_never_write_protected)
{
  skip_if_root ();
  write_file ("ro", "", 0444);
  make_symlink ("ro", "l");
  make_symlink ("nowhere", "dangling");
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "l", &st), 0);
  CHECK (S_ISLNK (st.st_mode));   /* lstat, not stat */
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "dangling", &st), 0);
  CHECK (S_ISLNK (st.st_mode));
}

TEST (wpns_stat_failure_is_minus_one)
{
  skip_if_root ();
  write_file ("f", "", 0644);
  struct { char const *name; int err; } cases[] = {
    { "missing", ENOENT }, { "f/x", ENOTDIR }, { "", ENOENT },
  };
  for (size_t i = 0; i < countof (cases); i++)
    {
      struct stat st;
      cache_stat_init (&st);
      errno = 0;
      CHECK_INT (write_protected_non_symlink (AT_FDCWD, cases[i].name, &st), -1);
      CHECK_ERRNO (cases[i].err);
      CHECK_INT (st.st_atim.tv_nsec, -2);   /* the failure is cached */
    }
}

TEST (wpns_unsearchable_parent_is_minus_one_eacces)
{
  /* lstat itself fails with EACCES: that is -1 (unknown), not 1.  */
  skip_if_root ();
  make_dir ("d", 0755);
  write_file ("d/f", "", 0444);
  CHECK_INT (chmod ("d", 0600), 0);
  struct stat st;
  cache_stat_init (&st);
  errno = 0;
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "d/f", &st), -1);
  CHECK_ERRNO (EACCES);
}

TEST (wpns_uses_cached_status)
{
  /* A cached lstat result that says "symlink" short-circuits, even for a
     name that does not exist; a cached failure is replayed.  */
  skip_if_root ();
  struct stat st;
  memset (&st, 0, sizeof st);
  st.st_mode = S_IFLNK | 0777;
  st.st_atim.tv_nsec = 0;
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "missing", &st), 0);
  write_file ("ro", "", 0444);
  memset (&st, 0, sizeof st);
  st.st_atim.tv_nsec = -2;
  st.st_ino = EIO;
  errno = 0;
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "ro", &st), -1);
  CHECK_ERRNO (EIO);
}

TEST (wpns_relative_to_fd)
{
  skip_if_root ();
  make_dir ("d", 0755);
  write_file ("d/f", "", 0444);
  write_file ("f", "", 0644);
  int fd = open ("d", O_RDONLY | O_DIRECTORY);
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (fd, "f", &st), 1);
  close (fd);
}

TEST (wpns_as_root_is_always_zero)
{
  if (geteuid () != 0)
    SKIP ("needs root: can_write_any_file is true only for euid 0");
  write_file ("ro", "", 0444);
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "ro", &st), 0);
  CHECK_INT (st.st_atim.tv_nsec, -1);   /* returns before any stat */
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "missing", &st), 0);
}

/* ---- dot_or_dotdot ---- */

TEST (dot_or_dotdot_table)
{
  struct { char const *s; bool r; } t[] = {
    { ".", true }, { "..", true }, { "./", true }, { "../", true },
    { ".//", true }, { "./x", true }, { "../x", true },
    { "", false }, { "a", false }, { ".a", false }, { "..a", false },
    { "...", false }, { "/.", false }, { "/..", false }, { " .", false },
    { ".\\", false }, { "x/.", false },
  };
  for (size_t i = 0; i < countof (t); i++)
    if (dot_or_dotdot (t[i].s) != t[i].r)
      UNIT_FAIL ("dot_or_dotdot (\"%s\") != %d", t[i].s, t[i].r);
}

/* ---- readdir_ignoring_dot_and_dotdot ---- */

TEST (readdir_ignoring_skips_only_dot_and_dotdot)
{
  make_dir ("d", 0755);
  write_file ("d/.hidden", "", 0644);
  write_file ("d/..x", "", 0644);
  write_file ("d/...", "", 0644);
  write_file ("d/a", "", 0644);
  DIR *dir = opendir ("d");
  int seen = 0, mask = 0;
  struct dirent const *e;
  errno = 0;
  while ((e = readdir_ignoring_dot_and_dotdot (dir)))
    {
      seen++;
      if (streq (e->d_name, ".hidden")) mask |= 1;
      else if (streq (e->d_name, "..x")) mask |= 2;
      else if (streq (e->d_name, "...")) mask |= 4;
      else if (streq (e->d_name, "a")) mask |= 8;
      else UNIT_FAIL ("unexpected entry %s", e->d_name);
    }
  CHECK_INT (errno, 0);
  CHECK_INT (seen, 4);
  CHECK_INT (mask, 15);
  /* At the end it keeps returning NULL.  */
  CHECK (readdir_ignoring_dot_and_dotdot (dir) == NULL);
  closedir (dir);
}

TEST (readdir_ignoring_empty_dir_is_null)
{
  make_dir ("d", 0755);
  DIR *dir = opendir ("d");
  errno = 0;
  CHECK (readdir_ignoring_dot_and_dotdot (dir) == NULL);
  CHECK_INT (errno, 0);
  closedir (dir);
}

/* ---- directory_status ---- */

TEST (directory_status_empty_nonempty)
{
  make_dir ("e", 0755);
  make_dir ("n", 0755);
  write_file ("n/.x", "", 0644);   /* a dot file counts */
  CHECK_INT (directory_status (AT_FDCWD, "e"), DS_EMPTY);
  CHECK_INT (directory_status (AT_FDCWD, "n"), DS_NONEMPTY);
  CHECK_INT (DS_EMPTY, -1);
  CHECK_INT (DS_NONEMPTY, 0);
  CHECK_INT (DS_UNKNOWN, -2);
}

TEST (directory_status_errors)
{
  write_file ("f", "", 0644);
  make_dir ("d", 0755);
  make_symlink ("d", "ld");
  CHECK_INT (directory_status (AT_FDCWD, "missing"), ENOENT);
  CHECK_INT (directory_status (AT_FDCWD, "f"), ENOTDIR);
  /* O_NOFOLLOW together with O_DIRECTORY: Linux says ENOTDIR.  */
  CHECK_INT (directory_status (AT_FDCWD, "ld"), ENOTDIR);
  CHECK_INT (directory_status (AT_FDCWD, "f/x"), ENOTDIR);
  CHECK_INT (directory_status (-1, "d"), EBADF);
}

TEST (directory_status_unreadable)
{
  skip_if_root ();
  make_dir ("d", 0755);
  CHECK_INT (chmod ("d", 0300), 0);
  CHECK_INT (directory_status (AT_FDCWD, "d"), EACCES);
  /* Readable but unsearchable is enough to list it.  */
  make_dir ("r", 0755);
  write_file ("r/x", "", 0644);
  CHECK_INT (chmod ("r", 0400), 0);
  CHECK_INT (directory_status (AT_FDCWD, "r"), DS_NONEMPTY);
}

TEST (directory_status_relative_to_fd_and_no_fd_leak)
{
  make_dir ("p", 0755);
  make_dir ("p/e", 0755);
  int fd = open ("p", O_RDONLY | O_DIRECTORY);
  int before = first_free_fd ();
  CHECK_INT (directory_status (fd, "e"), DS_EMPTY);
  CHECK_INT (directory_status (fd, "nope"), ENOENT);
  CHECK_INT (directory_status (AT_FDCWD, "e"), ENOENT);
  CHECK_INT (first_free_fd (), before);
  close (fd);
}

TEST (directory_status_emfile)
{
  make_dir ("e", 0755);
  limit_fds (first_free_fd ());
  CHECK_INT (directory_status (AT_FDCWD, "e"), EMFILE);
}

/* ---- get_dir_status ---- */

TEST (get_dir_status_computes_and_caches)
{
  make_dir ("e", 0755);
  FTS fts = fake_fts (AT_FDCWD);
  FTSENT *ent = fake_ent ("e", "PATH", 1, NULL, FTS_D);
  int ds = DS_UNKNOWN;
  CHECK_INT (get_dir_status (&fts, ent, &ds), DS_EMPTY);
  CHECK_INT (ds, DS_EMPTY);
  /* Cached: a later change is not seen.  */
  write_file ("e/x", "", 0644);
  CHECK_INT (get_dir_status (&fts, ent, &ds), DS_EMPTY);
  ds = DS_UNKNOWN;
  CHECK_INT (get_dir_status (&fts, ent, &ds), DS_NONEMPTY);
  CHECK_INT (ds, DS_NONEMPTY);
}

TEST (get_dir_status_preset_value_is_returned)
{
  FTS fts = fake_fts (AT_FDCWD);
  FTSENT *ent = fake_ent ("missing", "missing", 1, NULL, FTS_D);
  int vals[] = { DS_EMPTY, DS_NONEMPTY, EACCES, EIO };
  for (size_t i = 0; i < countof (vals); i++)
    {
      int ds = vals[i];
      CHECK_INT (get_dir_status (&fts, ent, &ds), vals[i]);
      CHECK_INT (ds, vals[i]);
    }
  int ds = DS_UNKNOWN;
  CHECK_INT (get_dir_status (&fts, ent, &ds), ENOENT);
  CHECK_INT (ds, ENOENT);
}

TEST (get_dir_status_uses_cwd_fd_and_accpath)
{
  make_dir ("p", 0755);
  make_dir ("p/n", 0755);
  write_file ("p/n/x", "", 0644);
  int fd = open ("p", O_RDONLY | O_DIRECTORY);
  FTS fts = fake_fts (fd);
  /* fts_path is only for messages; fts_accpath is what is opened.  */
  FTSENT *ent = fake_ent ("n", "does-not-exist", 1, NULL, FTS_D);
  int ds = DS_UNKNOWN;
  CHECK_INT (get_dir_status (&fts, ent, &ds), DS_NONEMPTY);
  close (fd);
}

/* ---- nonexistent_file_errno / ignorable_missing ---- */

TEST (nonexistent_file_errno_exact_set)
{
  for (int e = 0; e < 4096; e++)
    {
      bool want = e == ENOENT || e == ENOTDIR || e == EINVAL || e == EILSEQ;
      if (nonexistent_file_errno (e) != want)
        UNIT_FAIL ("nonexistent_file_errno (%d) != %d", e, want);
    }
  /* Explicitly not: the file may exist.  */
  CHECK (!nonexistent_file_errno (ELOOP));
  CHECK (!nonexistent_file_errno (ENAMETOOLONG));
  CHECK (!nonexistent_file_errno (EACCES));
  CHECK (!nonexistent_file_errno (EROFS));
  CHECK (!nonexistent_file_errno (-1));
}

TEST (ignorable_missing_needs_both)
{
  struct rm_options x = plain_opts ();
  int errs[] = { 0, ENOENT, ENOTDIR, EINVAL, EILSEQ, EACCES, EPERM, ELOOP,
                 EROFS, ENOTEMPTY, EISDIR };
  for (size_t i = 0; i < countof (errs); i++)
    {
      x.ignore_missing_files = false;
      CHECK (!ignorable_missing (&x, errs[i]));
      x.ignore_missing_files = true;
      CHECK_INT (ignorable_missing (&x, errs[i]),
                 nonexistent_file_errno (errs[i]));
    }
}

TEST (ignorable_missing_with_mv_options_is_false)
{
  /* mv never ignores missing files (rm_option_init: -f is not passed on).  */
  struct rm_options x;
  mv_rm_options (&x);
  CHECK (!ignorable_missing (&x, ENOENT));
  CHECK (!ignorable_missing (&x, ENOTDIR));
}

/* ---- mark_ancestor_dirs ---- */

TEST (mark_ancestor_dirs_marks_every_ancestor_down_to_root)
{
  FTSENT *n[5];
  FTSENT *leaf = fake_chain (4, n);   /* n[1] root (level 0) .. n[4] level 3 */
  FTSENT *ent = fake_ent ("f", "f", 4, leaf, FTS_F);
  mark_ancestor_dirs (ent);
  CHECK_INT (ent->fts_number, 0);     /* the entry itself is not marked */
  for (int i = 1; i <= 4; i++)
    CHECK_INT (n[i]->fts_number, 1);
  CHECK_INT (n[0]->fts_number, 0);    /* the root's parent (level -1) is not */
}

TEST (mark_ancestor_dirs_stops_at_marked)
{
  FTSENT *n[5];
  FTSENT *leaf = fake_chain (4, n);
  n[2]->fts_number = 7;   /* already marked: it and above stay as they are */
  FTSENT *ent = fake_ent ("f", "f", 4, leaf, FTS_F);
  mark_ancestor_dirs (ent);
  CHECK_INT (n[4]->fts_number, 1);
  CHECK_INT (n[3]->fts_number, 1);
  CHECK_INT (n[2]->fts_number, 7);
  CHECK_INT (n[1]->fts_number, 0);
}

TEST (mark_ancestor_dirs_on_root_entry_is_noop)
{
  FTSENT *n[2];
  FTSENT *root = fake_chain (1, n);
  mark_ancestor_dirs (root);
  CHECK_INT (n[0]->fts_number, 0);
  CHECK_INT (root->fts_number, 0);
}

TEST (mark_ancestor_dirs_real_tree)
{
  make_dir ("d", 0755);
  make_dir ("d/e", 0755);
  write_file ("d/e/f", "", 0644);
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  FTSENT *f = read_until (fts, "d/e/f");
  mark_ancestor_dirs (f);
  CHECK_INT (f->fts_parent->fts_number, 1);
  CHECK_INT (f->fts_parent->fts_parent->fts_number, 1);
  /* fts hands back the marks on the post-order visits.  */
  FTSENT *e = read_until (fts, "d/e");
  CHECK_INT (e->fts_info, FTS_DP);
  CHECK_INT (e->fts_number, 1);
  FTSENT *d = read_until (fts, "d");
  CHECK_INT (d->fts_info, FTS_DP);
  CHECK_INT (d->fts_number, 1);
  CHECK_INT (fts_close (fts), 0);
}

/* ---- fts_skip_tree ---- */

TEST (fts_skip_tree_skips_contents_and_postorder)
{
  make_dir ("d", 0755);
  make_dir ("d/sub", 0755);
  write_file ("d/f", "", 0644);
  write_file ("z", "", 0644);
  char *files[] = { (char *) "d", (char *) "z", NULL };
  FTS *fts = real_fts (files, false);
  FTSENT *d = fts_read (fts);
  CHECK_STR (d->fts_path, "d");
  CHECK_INT (d->fts_info, FTS_D);
  fts_skip_tree (fts, d);
  /* Neither d's entries nor d's post-order visit come back: the next entry
     is the next command-line argument.  */
  FTSENT *e = fts_read (fts);
  CHECK (e != NULL);
  CHECK_STR (e->fts_path, "z");
  errno = 0;
  CHECK (fts_read (fts) == NULL);
  CHECK_INT (errno, 0);
  CHECK_INT (fts_close (fts), 0);
  CHECK (exists ("d/f") && exists ("d/sub") && exists ("z"));
}

TEST (fts_skip_tree_nested_dir)
{
  make_dir ("d", 0755);
  make_dir ("d/s", 0755);
  write_file ("d/s/x", "", 0644);
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  FTSENT *s = read_until (fts, "d/s");
  CHECK_INT (s->fts_info, FTS_D);
  fts_skip_tree (fts, s);
  FTSENT *e;
  int n = 0;
  while ((e = fts_read (fts)))
    {
      n++;
      CHECK (!streq (e->fts_path, "d/s/x"));
      CHECK (!streq (e->fts_path, "d/s"));
      CHECK_STR (e->fts_path, "d");
      CHECK_INT (e->fts_info, FTS_DP);
    }
  CHECK_INT (n, 1);
  CHECK_INT (fts_close (fts), 0);
}

TEST (fts_skip_tree_on_last_entry_ends_stream)
{
  make_dir ("d", 0755);
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  FTSENT *d = fts_read (fts);
  fts_skip_tree (fts, d);
  errno = 0;
  CHECK (fts_read (fts) == NULL);
  CHECK_INT (errno, 0);
  CHECK_INT (fts_close (fts), 0);
}
