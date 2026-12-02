/* remove.c: the error paths no real file system produces on demand.  The
   system calls remove.c makes are wrapped at compile time, in this test TU
   only: the headers are included first, then each name is redefined to a
   wrapper that calls the real function unless a test arms a failure, then
   remove.c (and the system.h helpers it compiles) is included.
     fts_read NULL with errno set, fts_close failure   -> rm's diagnostics
     can_write_any_file true (as for root)             -> write_protected_non_symlink
     unlinkat EROFS + fstatat ENOENT/EACCES, EPERM ... -> excise's errno handling
     faccessat errors other than EACCES                 -> write_protected_non_symlink
     fdopendir / readdir failures                       -> directory_status  */
#include <config.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "xfts.h"
#include "write-any-file.h"

static int read_fail_at;      /* fts_read call number that returns NULL */
static int read_fail_errno;
static int read_calls;
static int close_fail_errno;  /* fts_close fails (after closing) */
static bool force_can_write;
static int unlink_errno;      /* unlinkat fails without removing */
static int fstat_errno;       /* fstatat fails */
static int faccess_errno;     /* faccessat fails */
static int fdopendir_errno;
static int readdir_errno;     /* readdir returns NULL with this errno */
static int readdir_entry_errno; /* readdir returns an entry but sets errno */
static int fstat_calls, faccess_calls;

/* Watching the traversal: the stream's options, the working directory after
   every fts_read, and the fts_info of each entry rm sees.  */
static bool watch;
static int seen_options = -1;
static int cwd_changes;
static int nsok_seen, f_seen;
static char watch_cwd[4096];

static FTSENT *
t_fts_read (FTS *fts)
{
  if (++read_calls == read_fail_at)
    {
      errno = read_fail_errno;
      return NULL;
    }
  FTSENT *e = fts_read (fts);
  if (watch)
    {
      int saved = errno;
      char now[sizeof watch_cwd];
      seen_options = fts->fts_options;
      if (!getcwd (now, sizeof now) || strcmp (now, watch_cwd) != 0)
        cwd_changes++;
      if (e && e->fts_info == FTS_NSOK)
        nsok_seen++;
      if (e && e->fts_info == FTS_F)
        f_seen++;
      errno = saved;
    }
  return e;
}

static int
t_fts_close (FTS *fts)
{
  int r = fts_close (fts);
  if (close_fail_errno)
    {
      errno = close_fail_errno;
      return -1;
    }
  return r;
}

static bool
t_can_write_any_file (void)
{
  return force_can_write || can_write_any_file ();
}

static int
t_unlinkat (int fd, char const *name, int flag)
{
  if (unlink_errno)
    {
      errno = unlink_errno;
      return -1;
    }
  return unlinkat (fd, name, flag);
}

static int
t_fstatat (int fd, char const *name, struct stat *st, int flag)
{
  fstat_calls++;
  if (fstat_errno)
    {
      errno = fstat_errno;
      return -1;
    }
  return fstatat (fd, name, st, flag);
}

static int
t_faccessat (int fd, char const *name, int mode, int flag)
{
  faccess_calls++;
  if (faccess_errno)
    {
      errno = faccess_errno;
      return -1;
    }
  return faccessat (fd, name, mode, flag);
}

static DIR *
t_fdopendir (int fd)
{
  if (fdopendir_errno)
    {
      errno = fdopendir_errno;
      return NULL;
    }
  return fdopendir (fd);
}

static struct dirent *
t_readdir (DIR *d)
{
  if (readdir_errno)
    {
      errno = readdir_errno;
      return NULL;
    }
  struct dirent *e = readdir (d);
  if (e && readdir_entry_errno)
    errno = readdir_entry_errno;
  return e;
}

/* config.h (no include guard; remove.c includes it again) maps fts_read and
   fts_close to gnulib's rpl_ names, so the wrappers go on those.  */
#define rpl_fts_read t_fts_read
#define rpl_fts_close t_fts_close
#define can_write_any_file t_can_write_any_file
#undef unlinkat
#define unlinkat t_unlinkat
#undef fstatat
#define fstatat t_fstatat
#undef faccessat
#define faccessat t_faccessat
#undef fdopendir
#define fdopendir t_fdopendir
#undef readdir
#define readdir t_readdir

#include "remove.c"
#include "unit.h"
#include "test_remove_util.h"

SIGNATURE (rm, enum RM_status, char *const *, struct rm_options const *);
SIGNATURE (excise, enum RM_status, FTS *, FTSENT *, struct rm_options const *, bool);
SIGNATURE (write_protected_non_symlink, int, int, char const *, struct stat *);
SIGNATURE (directory_status, int, int, char const *);
SIGNATURE (prompt, enum RM_status, FTS const *, FTSENT const *, bool,
           struct rm_options const *, enum Prompt_action, int *);

static struct rm_options
mv_opts (void)
{
  struct rm_options x;
  mv_rm_options (&x);
  return x;
}

static enum RM_status
rm1 (char const *name, struct rm_options const *x)
{
  char *files[] = { (char *) name, NULL };
  return rm (files, x);
}

/* ---- rm: fts_read and fts_close failures ---- */

TEST (rm_fts_read_fails_immediately)
{
  write_file ("f", "", 0644);
  read_fail_at = 1;
  read_fail_errno = EIO;
  struct rm_options x = mv_opts ();
  begin_capture ();
  CHECK_INT (rm1 ("f", &x), RM_ERROR);
  CHECK_STR (err (), "mv: fts_read failed: Input/output error\n");
  CHECK (exists ("f"));
  CHECK_INT (read_calls, 1);   /* the loop stops at the first NULL */
}

TEST (rm_fts_read_fails_mid_traversal)
{
  make_dir ("d", 0755);
  make_dir ("d/s", 0755);
  write_file ("d/s/f", "", 0644);
  read_fail_at = 4;   /* d, d/s, d/s/f, then failure before d/s post-order */
  read_fail_errno = ENOMEM;
  struct rm_options x = mv_opts ();
  x.verbose = true;
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_ERROR);
  CHECK_STR (out (), "removed 'd/s/f'\n");
  CHECK_STR (err (), "mv: fts_read failed: Cannot allocate memory\n");
  CHECK (exists ("d/s") && !exists ("d/s/f"));
}

TEST (rm_fts_read_end_without_errno)
{
  write_file ("f", "", 0644);
  read_fail_at = 1;
  read_fail_errno = 0;   /* a NULL with errno 0 is the normal end */
  struct rm_options x = mv_opts ();
  begin_capture ();
  CHECK_INT (rm1 ("f", &x), RM_OK);
  CHECK_STR (err (), "");
  CHECK (exists ("f"));
}

TEST (rm_fts_close_fails)
{
  write_file ("f", "", 0644);
  close_fail_errno = EBADF;
  struct rm_options x = mv_opts ();
  x.verbose = true;
  begin_capture ();
  CHECK_INT (rm1 ("f", &x), RM_ERROR);   /* even though the file is gone */
  CHECK_STR (out (), "removed 'f'\n");
  CHECK_STR (err (), "mv: fts_close failed: Bad file descriptor\n");
  CHECK (!exists ("f"));
}

TEST (rm_fts_read_and_close_both_fail)
{
  write_file ("f", "", 0644);
  read_fail_at = 1;
  read_fail_errno = EIO;
  close_fail_errno = EINTR;
  struct rm_options x = mv_opts ();
  begin_capture ();
  CHECK_INT (rm1 ("f", &x), RM_ERROR);
  CHECK_STR (err (), "mv: fts_read failed: Input/output error\n"
                     "mv: fts_close failed: Interrupted system call\n");
}

TEST (rm_fts_close_failure_overrides_declined)
{
  write_file ("f", "", 0644);
  close_fail_errno = EIO;
  struct rm_options x = plain_opts ();
  x.interactive = RMI_ALWAYS;
  set_stdin ("n\n");
  begin_capture ();
  CHECK_INT (rm1 ("f", &x), RM_ERROR);
  CHECK (exists ("f"));
}

TEST (rm_no_files_never_opens_a_stream)
{
  close_fail_errno = EIO;
  read_fail_at = 1;
  read_fail_errno = EIO;
  char *files[] = { NULL };
  struct rm_options x = mv_opts ();
  begin_capture ();
  CHECK_INT (rm (files, &x), RM_OK);
  CHECK_INT (read_calls, 0);
  CHECK_STR (err (), "");
}

/* ---- can_write_any_file (root, or PRIV_FILE_DAC_WRITE) ---- */

TEST (wpns_can_write_any_file_short_circuits)
{
  force_can_write = true;
  write_file ("ro", "", 0444);
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "ro", &st), 0);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "missing", &st), 0);
  CHECK_INT (st.st_atim.tv_nsec, -1);   /* nothing was looked up */
  CHECK_INT (fstat_calls, 0);
  CHECK_INT (faccess_calls, 0);
}

TEST (prompt_can_write_any_file_never_asks_on_terminal)
{
  force_can_write = true;
  make_dir ("d", 0755);
  write_file ("d/ro", "", 0444);
  make_dir ("d/rodir", 0555);
  struct rm_options x = plain_opts ();
  x.recursive = true;
  x.interactive = RMI_SOMETIMES;
  x.stdin_tty = true;
  set_stdin ("n\n");
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_OK);
  CHECK_STR (err (), "");
  CHECK (!exists ("d"));
  CHECK_INT (getchar (), 'n');
}

TEST (prompt_can_write_any_file_still_asks_with_always)
{
  force_can_write = true;
  write_file ("ro", "", 0444);
  struct rm_options x = plain_opts ();
  x.interactive = RMI_ALWAYS;
  set_stdin ("y\n");
  begin_capture ();
  CHECK_INT (rm1 ("ro", &x), RM_OK);
  CHECK_STR (err (), "mv: remove regular empty file 'ro'? ");   /* not "write-protected" */
  CHECK (!exists ("ro"));
}

/* ---- excise: unlinkat errors ---- */

static FTSENT *
entry (char const *name, unsigned short info)
{
  FTSENT *n[3];
  return fake_ent (name, name, 2, fake_chain (2, n), info);
}

TEST (excise_erofs_on_missing_file_becomes_enoent)
{
  unlink_errno = EROFS;
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  begin_capture ();
  CHECK_INT (excise (&fts, entry ("missing", FTS_NS), &x, false), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'missing': No such file or directory\n");
  x.ignore_missing_files = true;
  begin_capture ();
  CHECK_INT (excise (&fts, entry ("missing", FTS_NS), &x, false), RM_OK);
  CHECK_INT (excise (&fts, entry ("missing", FTS_DP), &x, true), RM_OK);
  CHECK_STR (err (), "");
}

TEST (excise_erofs_on_existing_file_stays_erofs)
{
  unlink_errno = EROFS;
  write_file ("f", "", 0644);
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  x.ignore_missing_files = true;
  begin_capture ();
  CHECK_INT (excise (&fts, entry ("f", FTS_F), &x, false), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'f': Read-only file system\n");
  CHECK (exists ("f"));
}

TEST (excise_erofs_with_other_stat_error_stays_erofs)
{
  /* Only a stat ENOENT proves the file is missing; ENOTDIR, EACCES, ...
     leave EROFS, so -f does not hide it.  */
  unlink_errno = EROFS;
  int errs[] = { EACCES, ENOTDIR, ELOOP, EIO };
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  x.ignore_missing_files = true;
  for (size_t i = 0; i < countof (errs); i++)
    {
      fstat_errno = errs[i];
      begin_capture ();
      CHECK_INT (excise (&fts, entry ("f", FTS_F), &x, false), RM_ERROR);
      CHECK_STR (err (), "mv: cannot remove 'f': Read-only file system\n");
    }
}

TEST (excise_stat_only_after_erofs)
{
  write_file ("f", "", 0644);
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  begin_capture ();
  unlink_errno = EACCES;
  CHECK_INT (excise (&fts, entry ("f", FTS_F), &x, false), RM_ERROR);
  CHECK_INT (fstat_calls, 0);
  unlink_errno = 0;
  CHECK_INT (excise (&fts, entry ("f", FTS_F), &x, false), RM_OK);
  CHECK_INT (fstat_calls, 0);
  unlink_errno = EROFS;
  CHECK_INT (excise (&fts, entry ("g", FTS_F), &x, false), RM_ERROR);
  CHECK_INT (fstat_calls, 1);
}

TEST (excise_other_unlink_errors)
{
  struct { int e; bool ignorable; char const *msg; } t[] = {
    { EPERM, false, "mv: cannot remove 'f': Operation not permitted\n" },
    { EBUSY, false, "mv: cannot remove 'f': Device or resource busy\n" },
    { EIO, false, "mv: cannot remove 'f': Input/output error\n" },
    { ELOOP, false, "mv: cannot remove 'f': Too many levels of symbolic links\n" },
    { ENAMETOOLONG, false, "mv: cannot remove 'f': File name too long\n" },
    { EINVAL, true, "mv: cannot remove 'f': Invalid argument\n" },
    { EILSEQ, true, "mv: cannot remove 'f': Invalid or incomplete multibyte or wide character\n" },
    { ENOENT, true, "mv: cannot remove 'f': No such file or directory\n" },
  };
  write_file ("f", "", 0644);
  FTS fts = fake_fts (AT_FDCWD);
  for (size_t i = 0; i < countof (t); i++)
    {
      unlink_errno = t[i].e;
      struct rm_options x = plain_opts ();
      begin_capture ();
      CHECK_INT (excise (&fts, entry ("f", FTS_F), &x, false), RM_ERROR);
      CHECK_STR (err (), t[i].msg);
      x.ignore_missing_files = true;
      begin_capture ();
      CHECK_INT (excise (&fts, entry ("f", FTS_F), &x, false),
                 t[i].ignorable ? RM_OK : RM_ERROR);
      CHECK_STR (err (), t[i].ignorable ? "" : t[i].msg);
    }
  CHECK (exists ("f"));
}

TEST (excise_unreadable_dir_maps_eexist)
{
  /* Solaris 10's rmdir EEXIST is mapped like ENOTEMPTY.  */
  unlink_errno = EEXIST;
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  FTSENT *e = entry ("d", FTS_DNR);
  e->fts_errno = EACCES;
  begin_capture ();
  CHECK_INT (excise (&fts, e, &x, true), RM_ERROR);
  e = entry ("d", FTS_DP);
  e->fts_errno = EACCES;
  CHECK_INT (excise (&fts, e, &x, true), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'd': Permission denied\n"
                     "mv: cannot remove 'd': File exists\n");
}

TEST (rm_mv_unlink_failure_keeps_tree)
{
  make_dir ("d", 0755);
  write_file ("d/f", "", 0644);
  unlink_errno = EBUSY;
  struct rm_options x = mv_opts ();
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_ERROR);
  /* d is not attempted after its child failed.  */
  CHECK_STR (err (), "mv: cannot remove 'd/f': Device or resource busy\n");
}

/* ---- write_protected_non_symlink: faccessat errors ---- */

TEST (wpns_faccessat_errors)
{
  if (geteuid () == 0)
    SKIP ("as root can_write_any_file returns before faccessat");
  write_file ("f", "", 0644);
  int errs[] = { EROFS, EPERM, ETXTBSY, EIO, EINVAL };
  for (size_t i = 0; i < countof (errs); i++)
    {
      faccess_errno = errs[i];
      struct stat st;
      cache_stat_init (&st);
      errno = 0;
      CHECK_INT (write_protected_non_symlink (AT_FDCWD, "f", &st), -1);
      CHECK_ERRNO (errs[i]);
    }
  faccess_errno = EACCES;
  struct stat st;
  cache_stat_init (&st);
  CHECK_INT (write_protected_non_symlink (AT_FDCWD, "f", &st), 1);
}

TEST (prompt_faccessat_error_is_reported)
{
  if (geteuid () == 0)
    SKIP ("as root can_write_any_file returns before faccessat");
  write_file ("f", "", 0644);
  faccess_errno = EROFS;
  struct rm_options x = plain_opts ();
  x.interactive = RMI_SOMETIMES;
  x.stdin_tty = true;
  FTS fts = fake_fts (AT_FDCWD);
  FTSENT *e = fake_ent ("f", "f", 1, NULL, FTS_F);
  int ds = DS_UNKNOWN;
  begin_capture ();
  CHECK_INT (prompt (&fts, e, false, &x, PA_REMOVE_DIR, &ds), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'f': Read-only file system\n");
}

/* ---- directory_status: fdopendir and readdir failures ---- */

TEST (directory_status_fdopendir_failure)
{
  make_dir ("d", 0755);
  fdopendir_errno = ENOMEM;
  int before = first_free_fd ();
  CHECK_INT (directory_status (AT_FDCWD, "d"), ENOMEM);
  CHECK_INT (first_free_fd (), before);   /* the descriptor was closed */
}

TEST (directory_status_readdir_failure)
{
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  readdir_errno = EIO;
  int before = first_free_fd ();
  CHECK_INT (directory_status (AT_FDCWD, "d"), EIO);
  CHECK_INT (first_free_fd (), before);
  make_dir ("e", 0755);
  CHECK_INT (directory_status (AT_FDCWD, "e"), EIO);   /* not "empty" */
}

TEST (directory_status_entry_with_errno)
{
  /* An entry was read, so the directory is nonempty, but a stray errno from
     readdir is returned as the status.  */
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  readdir_entry_errno = EOVERFLOW;
  CHECK_INT (directory_status (AT_FDCWD, "d"), EOVERFLOW);
}

TEST (readdir_ignoring_passes_errors_through)
{
  make_dir ("d", 0755);
  DIR *dir = opendir ("d");
  readdir_errno = EBADF;
  errno = 0;
  CHECK (readdir_ignoring_dot_and_dotdot (dir) == NULL);
  CHECK_ERRNO (EBADF);
  closedir (dir);
}

TEST (prompt_reports_directory_status_error)
{
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  readdir_errno = EIO;
  struct rm_options x = plain_opts ();
  x.recursive = true;
  x.interactive = RMI_ALWAYS;
  FTS fts = fake_fts (AT_FDCWD);
  FTSENT *e = fake_ent ("d", "d", 0, NULL, FTS_D);
  int ds = DS_UNKNOWN;
  begin_capture ();
  CHECK_INT (prompt (&fts, e, true, &x, PA_DESCEND_INTO_DIR, &ds), RM_ERROR);
  CHECK_INT (ds, EIO);
  CHECK_STR (err (), "mv: cannot remove 'd': Input/output error\n");
}

/* ---- the stream rm opens ---- */

static void
start_watch (void)
{
  if (!getcwd (watch_cwd, sizeof watch_cwd))
    UNIT_FAIL ("getcwd: %s", strerror (errno));
  watch = true;
}

TEST (rm_opens_stream_with_virtual_cwd_and_no_stat)
{
  /* rm traverses with FTS_CWDFD | FTS_NOSTAT | FTS_PHYSICAL (remove.c:607-609),
     plus FTS_XDEV only for --one-file-system (mv: never).  Observable effects:
     the process working directory never changes during the traversal (mv
     sets require_restore_cwd and later operands may be relative), and the
     non-directories are not stat'ed (fts_info FTS_NSOK, never FTS_F).  */
  make_dir ("d", 0755);
  make_dir ("d/s", 0755);
  write_file ("d/s/f", "", 0644);
  write_file ("d/g", "", 0644);
  struct rm_options x = mv_opts ();
  start_watch ();
  begin_capture ();
  CHECK_INT (rm1 ("d", &x), RM_OK);
  CHECK (!exists ("d"));
  CHECK_INT (cwd_changes, 0);
  CHECK_INT (seen_options & (FTS_OPTIONMASK & ~FTS_NOCHDIR),
             FTS_CWDFD | FTS_NOSTAT | FTS_PHYSICAL);
  CHECK_INT (f_seen, 0);
  CHECK_INT (nsok_seen, 2);
  CHECK_STR (err (), "");
}

TEST (rm_one_file_system_adds_xdev)
{
  make_dir ("d", 0755);
  write_file ("d/f", "", 0644);
  struct rm_options x = mv_opts ();
  x.one_file_system = true;
  start_watch ();
  CHECK_INT (rm1 ("d", &x), RM_OK);
  CHECK_INT (seen_options & (FTS_OPTIONMASK & ~FTS_NOCHDIR),
             FTS_CWDFD | FTS_NOSTAT | FTS_PHYSICAL | FTS_XDEV);
  CHECK_INT (cwd_changes, 0);
  CHECK (!exists ("d"));
}

TEST (excise_erofs_dangling_symlink_is_not_missing)
{
  /* The "is it really missing?" check after EROFS uses lstat
     (AT_SYMLINK_NOFOLLOW, remove.c:413): a dangling symlink exists, so the
     EROFS stands and -f does not hide it.  */
  unlink_errno = EROFS;
  make_symlink ("nowhere", "dl");
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = plain_opts ();
  x.ignore_missing_files = true;
  begin_capture ();
  CHECK_INT (excise (&fts, entry ("dl", FTS_SL), &x, false), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'dl': Read-only file system\n");
  struct stat st;
  CHECK_INT (lstat ("dl", &st), 0);
}
