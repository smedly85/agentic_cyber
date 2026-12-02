/* copy.c in move mode under injected system-call results.  This file defines
   renameat2, renameat, fstatat, mkdirat, fchmodat, chmod, readlink and
   utimensat itself; the test executable's definitions take precedence over
   libc's, so copy.o and gnulib (renameatu, lchmodat, areadlink_with_size,
   qcopy_acl, backupfile) call them.  Each forwards to libc (dlsym RTLD_NEXT)
   unless a test arms a fault for that call.  This reaches what a normal user
   cannot set up on two tmpfs file systems:
   - a rename that fails with EXDEV on one file system, and every errno the
     final rename can report (EDQUOT, ENOSPC, EMLINK, ETXTBSY, EIO, ...);
   - a kernel or file system without renameat2 (ENOSYS / EINVAL), where
     gnulib's renameatu emulates RENAME_NOREPLACE and refuses RENAME_EXCHANGE;
   - failures after a directory, symlink or special file was created on the
     copy path (stat, chmod, readlink, utimensat) and a failed un-backup.  */
#include "copy.c"
#include "unit.h"
#include "test_movecopy_util.h"

#include <dlfcn.h>

SIGNATURE (copy, bool, char const *, char const *, int, char const *, int,
           const struct cp_options *, bool *, bool *);
SIGNATURE (copy_internal, bool, char const *, char const *, int, char const *,
           int, struct stat const *, struct dir_list *,
           const struct cp_options *, bool, bool *, bool *, bool *);
SIGNATURE (abandon_move, bool, const struct cp_options *, char const *, int,
           char const *, struct stat const *);
SIGNATURE (restore_default_fscreatecon_or_die, void, void);

/* ---- interposed system calls ---- */

#define REAL(name) \
  static __typeof__ (name) *real_##name; \
  if (!real_##name) real_##name = (__typeof__ (name) *) dlsym (RTLD_NEXT, #name)

/* renameat2: fail calls whose flags equal f_r2_flags (-1: any) with
   f_r2_errno, after letting f_r2_skip matching calls through; f_r2_count
   limits how many calls fail (0: all). */
static int f_r2_errno, f_r2_flags = -1, f_r2_skip, f_r2_count, f_r2_failed;
static int r2_calls;
static unsigned r2_flags[64];
static int f_renameat_errno;            /* fail every renameat */
static int renameat_calls;

/* Path-keyed faults: the call fails when its path argument equals the name. */
static char const *f_fstatat_name;      /* fstatat, only after mkdirat (name) */
static bool f_fstatat_after_create;     /* ... or after mknod/mkfifo/mkdir */
static bool created;
static char const *f_fchmodat_name;
static char const *f_chmod_name;
static char const *f_readlink_name;
static char const *f_utimensat_name;
static int f_errno = EIO;

static bool
is (char const *armed, char const *path)
{
  return armed && path && streq (armed, path);
}

int
renameat2 (int ofd, char const *o, int nfd, char const *n, unsigned int flags)
{
  REAL (renameat2);
  if (r2_calls < 64)
    r2_flags[r2_calls] = flags;
  r2_calls++;
  if (f_r2_errno && (f_r2_flags < 0 || (unsigned) f_r2_flags == flags))
    {
      if (0 < f_r2_skip)
        f_r2_skip--;
      else if (!f_r2_count || f_r2_failed < f_r2_count)
        {
          f_r2_failed++;
          errno = f_r2_errno;
          return -1;
        }
    }
  return real_renameat2 (ofd, o, nfd, n, flags);
}

int
renameat (int ofd, char const *o, int nfd, char const *n)
{
  REAL (renameat);
  renameat_calls++;
  if (f_renameat_errno)
    {
      errno = f_renameat_errno;
      return -1;
    }
  return real_renameat (ofd, o, nfd, n);
}

/* Added by the verification pass: name-keyed failures of mkdirat, mknodat,
   unlinkat and symlinkat, the mode mkdirat was asked for, and failing
   futimens (copy_reg's fdutimensat).  */
static char const *f_mkdirat_name;
static char const *f_mknodat_name;
static char const *f_unlinkat_name;
static char const *f_symlinkat_name;
static int f_futimens_errno;
static char const *w_mkdirat_name;      /* record the mode for this path */
static mode_t w_mkdirat_mode = (mode_t) -1;

int
mkdirat (int fd, char const *p, mode_t mode)
{
  REAL (mkdirat);
  if (is (w_mkdirat_name, p))
    w_mkdirat_mode = mode;
  if (is (f_mkdirat_name, p))
    {
      errno = f_errno;
      return -1;
    }
  int r = real_mkdirat (fd, p, mode);
  if (r == 0 && is (f_fstatat_name, p))
    created = true;
  return r;
}

int
mknodat (int fd, char const *p, mode_t mode, dev_t dev)
{
  REAL (mknodat);
  if (is (f_mknodat_name, p))
    {
      errno = f_errno;
      return -1;
    }
  int r = real_mknodat (fd, p, mode, dev);
  if (r == 0 && is (f_fstatat_name, p))
    created = true;
  return r;
}

int
unlinkat (int fd, char const *p, int flags)
{
  REAL (unlinkat);
  if (is (f_unlinkat_name, p))
    {
      errno = f_errno;
      return -1;
    }
  return real_unlinkat (fd, p, flags);
}

int
symlinkat (char const *t, int fd, char const *p)
{
  REAL (symlinkat);
  if (is (f_symlinkat_name, p))
    {
      errno = f_errno;
      return -1;
    }
  return real_symlinkat (t, fd, p);
}

static int f_chown_errno;                /* fail fchown and fchownat */

int
fchownat (int fd, char const *p, uid_t u, gid_t g, int flags)
{
  REAL (fchownat);
  if (f_chown_errno)
    {
      errno = f_chown_errno;
      return -1;
    }
  return real_fchownat (fd, p, u, g, flags);
}

int
fchown (int fd, uid_t u, gid_t g)
{
  REAL (fchown);
  if (f_chown_errno)
    {
      errno = f_chown_errno;
      return -1;
    }
  return real_fchown (fd, u, g);
}

int
futimens (int fd, struct timespec const ts[2])
{
  REAL (futimens);
  if (f_futimens_errno)
    {
      errno = f_futimens_errno;
      return -1;
    }
  return real_futimens (fd, ts);
}

int
fstatat (int fd, char const *restrict p, struct stat *restrict st, int flags)
{
  REAL (fstatat);
  if (is (f_fstatat_name, p) && (created || !f_fstatat_after_create))
    {
      errno = f_errno;
      return -1;
    }
  return real_fstatat (fd, p, st, flags);
}

int
fchmodat (int fd, char const *p, mode_t mode, int flags)
{
  REAL (fchmodat);
  if (is (f_fchmodat_name, p))
    {
      errno = f_errno;
      return -1;
    }
  return real_fchmodat (fd, p, mode, flags);
}

int
chmod (char const *p, mode_t mode)
{
  REAL (chmod);
  if (is (f_chmod_name, p))
    {
      errno = f_errno;
      return -1;
    }
  return real_chmod (p, mode);
}

ssize_t
readlink (char const *restrict p, char *restrict buf, size_t size)
{
  REAL (readlink);
  if (is (f_readlink_name, p))
    {
      errno = f_errno;
      return -1;
    }
  return real_readlink (p, buf, size);
}

int
utimensat (int fd, char const *p, struct timespec const ts[2], int flags)
{
  REAL (utimensat);
  if (is (f_utimensat_name, p))
    {
      errno = f_errno;
      return -1;
    }
  return real_utimensat (fd, p, ts, flags);
}

/* ======================= EXDEV on one file system ======================= */

TEST (mvf_exdev_file_copies_then_mv_removes)
{
  /* Both renames fail with EXDEV (as when rename is not implemented between
     two places): copy + remove, new inode on the same device. */
  struct cp_options x; mc_opts (&x);
  x.verbose = true;
  write_file ("a", "data", 0640);
  mc_set_times ("a", 5, 6, 7, 8);
  ino_t ino = mc_lst ("a").st_ino;
  f_r2_errno = EXDEV;
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (!rs);
  CHECK (exists ("a"));
  CHECK_STR (OUT_TEXT (), "copied 'a' -> 'b'\n");
  CHECK_INT (r2_calls, 1);
  CHECK_INT (r2_flags[0], RENAME_NOREPLACE);
  CHECK (mc_lst ("b").st_ino != ino);
  CHECK_MODE ("b", 0640);
  CHECK_INT (mc_lst ("b").st_mtim.tv_nsec, 8);
  CHECK (unlink ("b") == 0);
  CHECK (mc_move ("a", "b", &x));
  CHECK (!exists ("a"));
  CHECK_STR (mc_slurp ("b"), "data");
}

TEST (mvf_exdev_existing_dest_two_renames)
{
  /* NOREPLACE says EEXIST (real), then the plain rename says EXDEV: the
     destination is removed and the file copied. */
  struct cp_options x; mc_opts (&x);
  write_file ("a", "new", 0644);
  write_file ("b", "old", 0644);
  f_r2_errno = EXDEV;
  f_r2_flags = 0;
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (!rs);
  CHECK_INT (r2_calls, 2);
  CHECK_INT (r2_flags[0], RENAME_NOREPLACE);
  CHECK_INT (r2_flags[1], 0);
  CHECK_STR (mc_slurp ("b"), "new");
  CHECK (exists ("a"));
}

TEST (mvf_exdev_directory)
{
  struct cp_options x; mc_opts (&x);
  x.verbose = true;
  make_dir ("s", 0750);
  write_file ("s/f", "F", 0600);
  f_r2_errno = EXDEV;
  f_r2_flags = RENAME_NOREPLACE;
  CAP_OUT ();
  CHECK (mc_move ("s", "d", &x));
  CHECK_STR (OUT_TEXT (), "created directory 'd'\ncopied 's/f' -> 'd/f'\n"
                          "removed 's/f'\nremoved directory 's'\n");
  CHECK_MODE ("d", 0750);
  CHECK (!exists ("s"));
}

TEST (mvf_exdev_directory_into_itself)
{
  /* If rename cannot tell, the copy notices a directory copied into itself;
     mv then fails and removes nothing. */
  struct cp_options x; mc_opts (&x);
  make_dir ("s", 0755);
  write_file ("s/f", "F", 0644);
  f_r2_errno = EXDEV;
  CAP_ERR ();
  bool into = false, rs = true;
  bool ok = mc_move_at ("s", "s/sub", AT_FDCWD, "s/sub", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK (into);
  CHECK_STR (err, "mv: cannot copy a directory, 's', into itself, 's/sub'\n");
  CHECK (exists ("s/f"));
}

TEST (mvf_exdev_no_copy)
{
  struct cp_options x; mc_opts (&x);
  x.no_copy = true;
  write_file ("a", "A", 0644);
  f_r2_errno = EXDEV;
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("a", "b", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot move 'a' to 'b': Invalid cross-device link\n");
  CHECK (!exists ("b"));
}

TEST (mvf_exdev_mkdir_fails)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  make_dir ("s", 0755);
  make_dir ("ro", 0555);
  f_r2_errno = EXDEV;
  CAP_ERR ();
  bool ok = mc_move ("s", "ro/s", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot create directory 'ro/s': Permission denied\n");
  CHECK (exists ("s"));
}

TEST (mvf_exdev_fifo_create_fails)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_fifo ("p", 0644);
  make_dir ("ro", 0555);
  f_r2_errno = EXDEV;
  CAP_ERR ();
  bool ok = mc_move ("p", "ro/p", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot create fifo 'ro/p': Permission denied\n");
}

TEST (mvf_exdev_socket_create_fails)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_socket ("so");
  make_dir ("ro", 0555);
  f_r2_errno = EXDEV;
  CAP_ERR ();
  bool ok = mc_move ("so", "ro/so", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot create special file 'ro/so': Permission denied\n");
}

TEST (mvf_exdev_symlink_create_fails)
{
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_symlink ("t", "s");
  make_dir ("ro", 0555);
  f_r2_errno = EXDEV;
  CAP_ERR ();
  bool ok = mc_move ("s", "ro/s", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot create symbolic link 'ro/s': Permission denied\n");
}

/* ======================= how the final rename's errno is reported ======================= */

static void
final_rename_error (int err, char const *want)
{
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  f_r2_errno = err;
  f_r2_flags = 0;
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("a", "b", &x, &into, &rs);
  char const *got = ERR_TEXT ();
  CHECK (!ok);
  CHECK (!rs);
  CHECK (!into);
  CHECK_STR (got, want);
  CHECK_STR (mc_slurp ("a"), "A");
  CHECK_STR (mc_slurp ("b"), "B");
}

TEST (mvf_final_rename_edquot)
{
  final_rename_error (EDQUOT, "mv: cannot overwrite 'b': Disk quota exceeded\n");
}
TEST (mvf_final_rename_eexist)
{
  final_rename_error (EEXIST, "mv: cannot overwrite 'b': File exists\n");
}
TEST (mvf_final_rename_eisdir)
{
  final_rename_error (EISDIR, "mv: cannot overwrite 'b': Is a directory\n");
}
TEST (mvf_final_rename_emlink)
{
  final_rename_error (EMLINK, "mv: cannot overwrite 'b': Too many links\n");
}
TEST (mvf_final_rename_enospc)
{
  final_rename_error (ENOSPC, "mv: cannot overwrite 'b': No space left on device\n");
}
TEST (mvf_final_rename_etxtbsy)
{
  final_rename_error (ETXTBSY, "mv: cannot overwrite 'b': Text file busy\n");
}
TEST (mvf_final_rename_enotempty)
{
  final_rename_error (ENOTEMPTY, "mv: cannot overwrite 'b': Directory not empty\n");
}
TEST (mvf_final_rename_eio)
{
  final_rename_error (EIO, "mv: cannot move 'a' to 'b': Input/output error\n");
}
TEST (mvf_final_rename_eperm)
{
  final_rename_error (EPERM, "mv: cannot move 'a' to 'b': Operation not permitted\n");
}
TEST (mvf_final_rename_ebusy)
{
  final_rename_error (EBUSY, "mv: cannot move 'a' to 'b': Device or resource busy\n");
}
TEST (mvf_final_rename_erofs)
{
  final_rename_error (EROFS, "mv: cannot move 'a' to 'b': Read-only file system\n");
}

TEST (mvf_first_rename_error_new_dest)
{
  /* A NOREPLACE failure other than EEXIST/EXDEV with no destination: the
     error is reported as is (no second rename). */
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  f_r2_errno = ENOSPC;
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("a", "b", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_INT (r2_calls, 1);
  CHECK_STR (err, "mv: cannot overwrite 'b': No space left on device\n");
}

TEST (mvf_first_rename_error_existing_dest_retried)
{
  /* NOREPLACE fails with EIO but the destination exists: treated as EEXIST
     and the plain rename is tried (and succeeds). */
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  f_r2_errno = EIO;
  f_r2_flags = RENAME_NOREPLACE;
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_INT (r2_calls, 2);
  CHECK_STR (mc_slurp ("b"), "A");
}

TEST (mvf_exchange_errors)
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  f_r2_errno = ENOSPC;
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("a", "b", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_INT (r2_calls, 1);
  CHECK_INT (r2_flags[0], RENAME_EXCHANGE);
  CHECK_STR (err, "mv: cannot exchange 'a' and 'b': No space left on device\n");
}

TEST (mvf_exchange_exdev_never_copies)
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  f_r2_errno = EXDEV;
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("a", "b", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot exchange 'a' and 'b': Invalid cross-device link\n");
  CHECK_STR (mc_slurp ("b"), "B");
}

/* ======================= no renameat2 (old kernel / file system) ======================= */

TEST (mvf_no_renameat2_new_dest)
{
  /* renameat2 -> ENOSYS: renameatu checks the destination with fstatat and
     falls back to renameat. */
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  ino_t ino = mc_lst ("a").st_ino;
  f_r2_errno = ENOSYS;
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_INT (renameat_calls, 1);
  CHECK_INT (mc_lst ("b").st_ino, ino);
}

TEST (mvf_no_renameat2_existing_dest)
{
  struct cp_options x; mc_opts (&x);
  x.verbose = true;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  f_r2_errno = ENOSYS;
  CAP_OUT ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_INT (r2_calls, 2);
  CHECK_INT (renameat_calls, 1);           /* only the plain rename */
  CHECK_STR (mc_slurp ("b"), "A");
  CHECK_STR (OUT_TEXT (), "renamed 'a' -> 'b'\n");
}

TEST (mvf_no_renameat2_update_none)
{
  struct cp_options x; mc_opts (&x);
  x.update = UPDATE_NONE;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  f_r2_errno = EINVAL;                      /* flag not supported */
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK (rs);
  CHECK_INT (renameat_calls, 0);
  CHECK_STR (mc_slurp ("b"), "B");
}

TEST (mvf_no_renameat2_dir_into_itself)
{
  struct cp_options x; mc_opts (&x);
  make_dir ("d", 0755);
  f_r2_errno = ENOSYS;
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("d", "d/sub", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (ok);
  CHECK (into);
  CHECK_STR (err, "mv: cannot move 'd' to a subdirectory of itself, 'd/sub'\n");
}

TEST (mvf_no_renameat2_exchange_unsupported)
{
  struct cp_options x; mc_opts (&x);
  x.exchange = true;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  f_r2_errno = ENOSYS;
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("a", "b", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_INT (renameat_calls, 0);
  CHECK_STR (err, "mv: cannot exchange 'a' and 'b': Operation not supported\n");
  CHECK_STR (mc_slurp ("a"), "A");
}

TEST (mvf_no_renameat2_backup)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = numbered_backups;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  f_r2_errno = ENOSYS;
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (mc_slurp ("b"), "A");
  CHECK_STR (mc_slurp ("b.~1~"), "B");
}

/* ======================= un-backup ======================= */

TEST (mvf_unbackup_fails)
{
  /* Cross-device move with --backup of an unreadable source: the copy fails
     and the backup cannot be renamed back. */
  struct cp_options x; mc_opts (&x);
  mc_need_non_root ();
  mc_xdev ();
  x.backup_type = simple_backups;
  write_file ("a", "secret", 0200);
  write_file ("X/a", "old", 0644);
  f_renameat_errno = EIO;
  CAP_ERR ();
  bool ok = mc_move ("a", "X/a", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot open 'a' for reading: Permission denied\n"
                  "mv: cannot un-backup 'X/a': Input/output error\n");
  CHECK_STR (mc_slurp ("X/a~"), "old");
  CHECK (!exists ("X/a"));
}

TEST (mvf_unbackup_after_mkdir_failure)
{
  /* EXDEV for a directory onto an existing directory with --backup: the
     backup is made, mkdir fails (injected EIO via fstatat right after it),
     and the backup is renamed back. */
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  x.verbose = true;
  make_dir ("s", 0755);
  make_dir ("d", 0700);
  write_file ("d/keep", "K", 0644);
  f_r2_errno = EXDEV;
  f_r2_flags = 0;
  f_r2_skip = 1;                            /* the backup rename works */
  f_fstatat_name = "d";
  f_fstatat_after_create = true;
  CAP_OUT ();
  CAP_ERR ();
  bool ok = mc_move ("s", "d", &x);
  char const *err = ERR_TEXT ();
  f_fstatat_name = NULL;
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot stat 'd': Input/output error\n");
  CHECK_STR (OUT_TEXT (), "'d~' -> 'd' (unbackup)\n");   /* not announced yet */
  CHECK (exists ("s"));
}

/* ============== failures after the copy created the destination ============== */

TEST (mvf_mkdir_then_stat_fails)
{
  struct cp_options x; mc_opts (&x);
  make_dir ("s", 0755);
  f_r2_errno = EXDEV;
  f_fstatat_name = "d";
  f_fstatat_after_create = true;
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("s", "d", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  f_fstatat_name = NULL;
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot stat 'd': Input/output error\n");
  CHECK (S_ISDIR (file_mode ("d")));        /* created, then abandoned */
}

TEST (mvf_mkdir_then_chmod_fails)
{
  /* A 0500 directory is created without owner write, so copy_internal adds
     u+rwx with lchmodat; that failing abandons the directory. */
  struct cp_options x; mc_opts (&x);
  make_dir ("s", 0500);
  f_r2_errno = EXDEV;
  f_fchmodat_name = "d";
  f_errno = EPERM;
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("s", "d", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  f_fchmodat_name = NULL;
  CHECK (!ok);
  CHECK_STR (err, "mv: setting permissions for 'd': Operation not permitted\n");
  mc_chmod ("s", 0755);
}

TEST (mvf_readlink_fails)
{
  struct cp_options x; mc_opts (&x);
  mc_symlink ("target", "s");
  f_r2_errno = EXDEV;
  f_readlink_name = "s";
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("s", "t", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  f_readlink_name = NULL;
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot read symbolic link 's': Input/output error\n");
  CHECK (!exists ("t"));
  CHECK (exists ("s"));
}

TEST (mvf_utimensat_fails_warns_only)
{
  /* mv does not require preservation: the copy succeeds with a diagnostic,
     so do_move goes on to remove the source. */
  struct cp_options x; mc_opts (&x);
  mc_fifo ("p", 0640);
  f_r2_errno = EXDEV;
  f_utimensat_name = "q";
  CAP_ERR ();
  bool ok = mc_move ("p", "q", &x);
  char const *err = ERR_TEXT ();
  CHECK (ok);
  CHECK_STR (err, "mv: preserving times for 'q': Input/output error\n");
  CHECK (S_ISFIFO (file_mode ("q")));
  CHECK (!exists ("p"));
}

TEST (mvf_utimensat_fails_required)
{
  struct cp_options x; mc_opts (&x);
  x.require_preserve = true;
  mc_fifo ("p", 0640);
  f_r2_errno = EXDEV;
  f_utimensat_name = "q";
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("p", "q", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: preserving times for 'q': Input/output error\n");
}

TEST (mvf_mode_copy_fails_warns_only)
{
  /* xcopy_acl (here: chmod) failing on a special file: diagnosed, and fatal
     only with require_preserve. */
  struct cp_options x; mc_opts (&x);
  mc_fifo ("p", 0640);
  f_r2_errno = EXDEV;
  f_chmod_name = "q";
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("p", "q", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (ok);
  CHECK_STR (err, "mv: preserving permissions for 'q': Input/output error\n");
}

TEST (mvf_mode_copy_fails_required)
{
  struct cp_options x; mc_opts (&x);
  x.require_preserve = true;
  mc_fifo ("p", 0640);
  f_r2_errno = EXDEV;
  f_chmod_name = "q";
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("p", "q", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: preserving permissions for 'q': Input/output error\n");
}

TEST (mvf_symlink_times_fail_on_copy)
{
  struct cp_options x; mc_opts (&x);
  mc_symlink ("t", "s");
  f_r2_errno = EXDEV;
  f_utimensat_name = "u";
  CAP_ERR ();
  bool ok = mc_move ("s", "u", &x);
  char const *err = ERR_TEXT ();
  CHECK (ok);
  CHECK_STR (err, "mv: preserving times for 'u': Input/output error\n");
  CHECK_STR (mc_link_target ("u"), "t");
}

/* ===== cp-only branches of the same tail (move_mode off), for completeness ===== */

static void
cp_like (struct cp_options *x)
{
  mc_opts (x);
  x->move_mode = false;
  x->preserve_mode = false;             /* cp -R --preserve=ownership */
}

TEST (mvf_cp_omitted_permissions_stat_fails)
{
  /* Not preserving the mode, but ownership: group/other bits are omitted at
     creation and re-added after a stat; that stat failing is fatal. */
  struct cp_options x; cp_like (&x);
  umask (022);
  mc_fifo ("p", 0644);
  f_fstatat_name = "q";
  f_fstatat_after_create = true;
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("p", "q", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  f_fstatat_name = NULL;
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot stat 'q': Input/output error\n");
}

TEST (mvf_cp_omitted_permissions_chmod_fails)
{
  struct cp_options x; cp_like (&x);
  umask (022);
  mc_fifo ("p", 0644);
  f_fchmodat_name = "q";
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("p", "q", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (ok);                              /* only a warning without -p */
  CHECK_STR (err, "mv: preserving permissions for 'q': Input/output error\n");
  CHECK_MODE ("q", 0600);                  /* still without group/other */
}

TEST (mvf_cp_omitted_permissions_chmod_fails_required)
{
  struct cp_options x; cp_like (&x);
  x.require_preserve = true;
  umask (022);
  mc_fifo ("p", 0644);
  f_fchmodat_name = "q";
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("p", "q", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: preserving permissions for 'q': Input/output error\n");
}

TEST (mvf_cp_no_preserve_mode_chmod_fails)
{
  /* cp --no-preserve=mode of a special file: the default permissions are set
     with xset_acl (here: chmod), and its failure is fatal. */
  struct cp_options x; cp_like (&x);
  x.explicit_no_preserve_mode = true;
  umask (022);
  mc_fifo ("p", 0600);
  f_chmod_name = "q";
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("p", "q", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: setting permissions for 'q': Input/output error\n");
  f_chmod_name = NULL;
  CHECK (mc_copy ("p", "r", &x, &into, &rs));
  CHECK_MODE ("r", 0644);                  /* 0666 & ~umask */
}

/* restore_default_fscreatecon_or_die: without SELinux support gnulib's
   setfscreatecon stub fails with ENOTSUP, so the function always exits.  mv
   never gets there, because it sets preserve_security_context only when
   SELinux is enabled.  */
TEST (mvf_restore_fscreatecon_dies_without_selinux)
{
  CAP_ERR ();
  CHECK_EXITS (EXIT_FAILURE, restore_default_fscreatecon_or_die ());
  CHECK_STR (ERR_TEXT (), "mv: failed to restore the default file creation context: Operation not supported\n");
}

TEST (mvf_restore_fscreatecon_on_symlink_copy)
{
  /* Reached on a cross-device symlink copy when preserving the context. */
  struct cp_options x; mc_opts (&x);
  x.preserve_security_context = true;
  mc_symlink ("t", "s");
  f_r2_errno = EXDEV;
  CAP_ERR ();
  bool into, rs;
  CHECK_EXITS (EXIT_FAILURE, mc_copy ("s", "u", &x, &into, &rs));
  CHECK_CONTAINS (ERR_TEXT (), "mv: failed to restore the default file creation context: Operation not supported\n");
}

/* ============ added by independent verification (mutation testing) ============ */

TEST (mvf_update_none_fail_stats_neither_file)
{
  /* With --update=none-fail (and none) after the NOREPLACE rename's EEXIST,
     copy_internal stats neither the source (copy.c:1661-1664) nor the
     destination (copy.c:1729-1731): a stat failure on either cannot change
     the outcome. */
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  char const *names[] = { "a", "b" };
  for (int i = 0; i < 2; i++)
    {
      f_fstatat_name = names[i];
      x.update = UPDATE_NONE_FAIL;
      CAP_ERR ();
      bool into, rs;
      bool ok = mc_copy ("a", "b", &x, &into, &rs);
      char const *err = ERR_TEXT ();
      CHECK (!ok);
      CHECK (rs);
      CHECK_STR (err, "mv: not replacing 'b'\n");
      x.update = UPDATE_NONE;
      CAP_ERR ();
      ok = mc_copy ("a", "b", &x, &into, &rs);
      err = ERR_TEXT ();
      CHECK (ok);
      CHECK (rs);
      CHECK_STR (err, "");
      f_fstatat_name = NULL;
    }
  CHECK_STR (mc_slurp ("a"), "A");
  CHECK_STR (mc_slurp ("b"), "B");
}

TEST (mvf_failed_rename_forgets_hard_link)
{
  /* mv a b d/ with a, b hard links and d/a, d/b existing: a's inode is
     remembered as d/a (copy.c:2069-2071), then its final rename fails, and
     forget_created (copy.c:2263) drops the entry, so b is renamed normally
     instead of being turned into a link to the old d/a. */
  struct cp_options x; mc_opts_multi (&x);
  write_file ("a", "L", 0644);
  mc_link ("a", "b");
  make_dir ("d", 0755);
  write_file ("d/a", "DA", 0644);
  write_file ("d/b", "DB", 0644);
  f_r2_errno = EIO;
  f_r2_flags = 0;
  f_r2_count = 1;
  CAP_ERR ();
  bool ok = mc_move ("a", "d/a", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot move 'a' to 'd/a': Input/output error\n");
  x.last_file = true;
  CHECK (mc_move ("b", "d/b", &x));
  CHECK_STR (mc_slurp ("d/b"), "L");
  CHECK (mc_same_ino ("a", "d/b"));
  CHECK_STR (mc_slurp ("d/a"), "DA");
}

TEST (mvf_xdev_unlink_failure_forgets_hard_link)
{
  /* As above, but across devices: removing the old d/a fails
     ("inter-device move failed", copy.c:2272-2281) and forgets a's inode, so
     b is copied rather than linked to the old d/a. */
  struct cp_options x; mc_opts_multi (&x);
  write_file ("a", "L", 0644);
  mc_link ("a", "b");
  make_dir ("d", 0755);
  write_file ("d/a", "DA", 0644);
  write_file ("d/b", "DB", 0644);
  f_r2_errno = EXDEV;
  f_unlinkat_name = "d/a";
  CAP_ERR ();
  bool ok = mc_move ("a", "d/a", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: inter-device move failed: 'a' to 'd/a'; unable to "
                  "remove target: Input/output error\n");
  x.last_file = true;
  CHECK (mc_move ("b", "d/b", &x));
  f_unlinkat_name = NULL;
  CHECK_STR (mc_slurp ("d/b"), "L");
  CHECK_STR (mc_slurp ("d/a"), "DA");
  CHECK (!exists ("b"));
  CHECK (exists ("a"));
}

TEST (mvf_create_failure_forgets_hard_link)
{
  /* Hard-linked sockets moved across devices: creating d/a fails, un_backup
     forgets the inode (copy.c:2758-2759), and b is then created as a socket
     of its own instead of a hard link to the missing d/a. */
  struct cp_options x; mc_opts_multi (&x);
  mc_socket ("a");
  mc_link ("a", "b");
  make_dir ("d", 0755);
  f_r2_errno = EXDEV;
  f_mknodat_name = "d/a";
  CAP_ERR ();
  bool ok = mc_move ("a", "d/a", &x);
  char const *err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot create special file 'd/a': Input/output error\n");
  x.last_file = true;
  CAP_ERR ();
  ok = mc_move ("b", "d/b", &x);
  err = ERR_TEXT ();
  CHECK (ok);
  CHECK_STR (err, "");
  CHECK (S_ISSOCK (mc_lst ("d/b").st_mode));
  CHECK (!exists ("d/a"));
}

TEST (mvf_mkdir_failure_restores_backup)
{
  /* The cross-device copy of a directory fails at mkdir itself: the backup
     made of the destination is renamed back (goto un_backup, copy.c:2366). */
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  x.verbose = true;
  make_dir ("s", 0755);
  make_dir ("d", 0700);
  f_r2_errno = EXDEV;
  f_r2_flags = 0;
  f_r2_skip = 1;                            /* the backup rename works */
  f_mkdirat_name = "d";
  CAP_OUT ();
  CAP_ERR ();
  bool ok = mc_move ("s", "d", &x);
  char const *err = ERR_TEXT ();
  f_mkdirat_name = NULL;
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot create directory 'd': Input/output error\n");
  CHECK_STR (OUT_TEXT (), "'d~' -> 'd' (unbackup)\n");
  CHECK (exists ("d"));
  CHECK (!exists ("d~"));
  CHECK (exists ("s"));
}

TEST (mvf_mkdir_mode_omits_group_and_other)
{
  /* A directory copied across devices is created without group/other
     permissions (copy.c:2306-2311, 2362) and gets its mode only once it is
     filled. */
  struct cp_options x; mc_opts (&x);
  umask (0);
  make_dir ("s", 0775);
  write_file ("s/f", "F", 0644);
  f_r2_errno = EXDEV;
  w_mkdirat_name = "t";
  CHECK (mc_move ("s", "t", &x));
  CHECK_INT (w_mkdirat_mode, 0700);
  CHECK_MODE ("t", 0775);
  CHECK_STR (mc_slurp ("t/f"), "F");
}

TEST (mvf_readlink_failure_restores_backup)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  mc_symlink ("new", "s");
  mc_symlink ("old", "t");
  f_r2_errno = EXDEV;
  f_r2_flags = 0;
  f_r2_skip = 1;
  f_readlink_name = "s";
  CAP_ERR ();
  bool ok = mc_move ("s", "t", &x);
  char const *err = ERR_TEXT ();
  f_readlink_name = NULL;
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot read symbolic link 's': Input/output error\n");
  CHECK_STR (mc_link_target ("t"), "old");
  CHECK (!exists ("t~"));
}

TEST (mvf_symlink_create_failure_restores_backup)
{
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  mc_symlink ("new", "s");
  mc_symlink ("old", "t");
  f_r2_errno = EXDEV;
  f_r2_flags = 0;
  f_r2_skip = 1;
  f_symlinkat_name = "t";
  CAP_ERR ();
  bool ok = mc_move ("s", "t", &x);
  char const *err = ERR_TEXT ();
  f_symlinkat_name = NULL;
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot create symbolic link 't': Input/output error\n");
  CHECK_STR (mc_link_target ("t"), "old");
  CHECK (!exists ("t~"));
  CHECK_STR (mc_link_target ("s"), "new");
}

TEST (mvf_unbackup_relative_to_dest_dirfd)
{
  /* mv -b s d/ with DST_DIRFD: un_backup renames the relative backup name
     ("t~" in d, copy.c:2763-2764) back. */
  struct cp_options x; mc_opts (&x);
  x.backup_type = simple_backups;
  make_dir ("d", 0755);
  mc_symlink ("new", "s");
  mc_symlink ("old", "d/t");
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  f_r2_errno = EXDEV;
  f_r2_flags = 0;
  f_r2_skip = 1;
  f_readlink_name = "s";
  CAP_ERR ();
  bool into, rs;
  bool ok = copy ("s", "d/t", dfd, "t", 0, &x, &into, &rs);
  char const *err = ERR_TEXT ();
  f_readlink_name = NULL;
  CHECK (!ok);
  CHECK_STR (err, "mv: cannot read symbolic link 's': Input/output error\n");
  CHECK_STR (mc_link_target ("d/t"), "old");
  CHECK (!exists ("d/t~"));
}

TEST (mvf_copy_reg_futimens_fails)
{
  /* A regular file copied across devices whose timestamps cannot be set:
     mv only warns (copy.c:1058-1066); with require_preserve it fails. */
  struct cp_options x; mc_opts (&x);
  write_file ("a", "A", 0644);
  f_r2_errno = EXDEV;
  f_futimens_errno = EIO;
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("a", "b", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (ok);
  CHECK (!rs);
  CHECK_STR (err, "mv: preserving times for 'b': Input/output error\n");
  CHECK_STR (mc_slurp ("b"), "A");
  x.require_preserve = true;
  CAP_ERR ();
  ok = mc_copy ("a", "c", &x, &into, &rs);
  err = ERR_TEXT ();
  CHECK (!ok);
  CHECK_STR (err, "mv: preserving times for 'c': Input/output error\n");
}

TEST (mvf_child_dir_into_itself_names_top_level)
{
  /* The top-level rename of s to s/sub/d reports EXDEV (injected once), so s
     is copied; its child s/sub is then renamed into the new s/sub/d/sub,
     which fails with EINVAL.  The diagnostic names the command-line operands
     (top_level_src_name, top_level_dst_name: copy.c:2196-2198) and
     *COPY_INTO_SELF is set. */
  struct cp_options x; mc_opts (&x);
  make_dir ("s", 0755);
  make_dir ("s/sub", 0755);
  f_r2_errno = EXDEV;
  f_r2_count = 1;
  CAP_ERR ();
  bool into, rs;
  bool ok = mc_copy ("s", "s/sub/d", &x, &into, &rs);
  char const *err = ERR_TEXT ();
  CHECK (ok);
  CHECK (into);
  CHECK (!rs);
  CHECK_STR (err, "mv: cannot move 's' to a subdirectory of itself, 's/sub/d'\n");
  CHECK (exists ("s/sub/d"));
}

TEST (mvf_chown_failure_warns_or_fails)
{
  /* An ownership change that fails with an error other than EPERM/EINVAL
     (chown_failure_ok) is reported after a cross-device copy: a warning for
     mv, a failure when preservation is required (set_owner returning -1,
     copy.c:2663-2664; symlinks: lchownat, copy.c:2573-2586, whose message
     does not quote the name). */
  struct cp_options x; mc_opts (&x);
  mc_fifo ("p", 0640);
  mc_fifo ("p2", 0640);
  mc_symlink ("t", "s");
  mc_symlink ("t", "s2");
  f_r2_errno = EXDEV;
  f_chown_errno = EIO;
  CAP_ERR ();
  bool into, rs;
  CHECK (mc_copy ("p", "q", &x, &into, &rs));
  CHECK (mc_copy ("s", "l", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (),
             "mv: failed to preserve ownership for 'q': Input/output error\n"
             "mv: failed to preserve ownership for l: Input/output error\n");
  CHECK (S_ISFIFO (mc_lst ("q").st_mode));
  CHECK_STR (mc_link_target ("l"), "t");
  x.require_preserve = true;
  CAP_ERR ();
  CHECK (!mc_copy ("p2", "q2", &x, &into, &rs));
  CHECK (!mc_copy ("s2", "l2", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (),
             "mv: failed to preserve ownership for 'q2': Input/output error\n"
             "mv: failed to preserve ownership for l2: Input/output error\n");
}

TEST (mvf_copy_reg_chown_failure_other_group)
{
  /* copy_reg changes ownership only when owner or group differ
     (copy.c:1071): a file of a supplementary group whose fchown fails is
     reported, and fails when preservation is required. */
  struct cp_options x; mc_opts (&x);
  gid_t groups[64];
  int n = getgroups (64, groups);
  gid_t other = (gid_t) -1;
  for (int i = 0; i < n; i++)
    if (groups[i] != getegid ())
      other = groups[i];
  if (other == (gid_t) -1)
    SKIP ("needs a supplementary group to change a file's group");
  write_file ("a", "A", 0640);
  write_file ("a2", "A", 0640);
  CHECK (chown ("a", -1, other) == 0);
  CHECK (chown ("a2", -1, other) == 0);
  f_r2_errno = EXDEV;
  f_chown_errno = EIO;
  CAP_ERR ();
  bool into, rs;
  CHECK (mc_copy ("a", "b", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (),
             "mv: failed to preserve ownership for 'b': Input/output error\n");
  x.require_preserve = true;
  CAP_ERR ();
  CHECK (!mc_copy ("a2", "b2", &x, &into, &rs));
  CHECK_STR (ERR_TEXT (),
             "mv: failed to preserve ownership for 'b2': Input/output error\n");
}
