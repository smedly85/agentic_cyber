/* copy.c filesystem helpers: follow_fstatat, source_is_dst_backup,
   writable_destination, abandon_move, fchmod_or_lchmod, fchown_or_lchown,
   set_owner, set_author.  */
#include "copy.c"
#include "unit.h"

#include <limits.h>
#include <signal.h>
#include <time.h>

SIGNATURE (follow_fstatat, int, int, char const *, struct stat *, int);
SIGNATURE (source_is_dst_backup, bool, char const *, struct stat const *,
           int, char const *);
SIGNATURE (writable_destination, bool, int, char const *, mode_t);
SIGNATURE (abandon_move, bool, const struct cp_options *, char const *, int,
           char const *, struct stat const *);
SIGNATURE (fchmod_or_lchmod, int, int, int, char const *, mode_t);
SIGNATURE (fchown_or_lchown, int, int, int, char const *, uid_t, gid_t);
SIGNATURE (set_owner, int, const struct cp_options *, char const *, int,
           char const *, int, struct stat const *, bool, struct stat const *);
SIGNATURE (set_author, void, char const *, int, const struct stat *);

static void
need_nonroot (void)
{
  if (geteuid () == 0)
    SKIP ("needs an unprivileged user (root bypasses permission checks)");
}

static struct stat
lst (char const *p)
{
  struct stat st;
  if (lstat (p, &st) != 0)
    UNIT_FAIL ("lstat %s: %s", p, strerror (errno));
  return st;
}

static void
pause_for_ctime (void)
{
  struct timespec ts = { 0, 20 * 1000 * 1000 };
  nanosleep (&ts, NULL);
}

static bool
same_ctime (struct stat const *a, struct stat const *b)
{
  return a->st_ctim.tv_sec == b->st_ctim.tv_sec
         && a->st_ctim.tv_nsec == b->st_ctim.tv_nsec;
}

#define CHECK_ABORTS(stmt)                                                  \
  do { fflush (NULL); pid_t p_ = fork ();                                   \
       if (p_ == 0) { stmt; UNIT_EXIT (0); }                                \
       int w_; waitpid (p_, &w_, 0);                                        \
       if (!WIFSIGNALED (w_) || WTERMSIG (w_) != SIGABRT)                   \
         UNIT_FAIL ("%s: expected SIGABRT", #stmt); } while (0)

/* ======================= follow_fstatat ======================= */

TEST (follow_fstatat_regular_file)
{
  write_file ("f", "hello", 0640);
  struct stat st, ref;
  memset (&st, 0xEE, sizeof st);
  CHECK_INT (follow_fstatat (AT_FDCWD, "f", &st, 0), 0);
  CHECK (stat ("f", &ref) == 0);
  CHECK (S_ISREG (st.st_mode));
  CHECK_INT (st.st_mode & 07777, 0640);
  CHECK_INT (st.st_size, 5);
  CHECK (st.st_ino == ref.st_ino && st.st_dev == ref.st_dev);
  CHECK_INT (st.st_uid, geteuid ());
  CHECK_INT (st.st_nlink, 1);
}

TEST (follow_fstatat_symlink_follow_and_nofollow)
{
  write_file ("target", "abc", 0600);
  CHECK (symlink ("target", "link") == 0);
  struct stat st, t;
  CHECK (stat ("target", &t) == 0);
  CHECK_INT (follow_fstatat (AT_FDCWD, "link", &st, 0), 0);
  CHECK (S_ISREG (st.st_mode));
  CHECK (st.st_ino == t.st_ino);
  CHECK_INT (st.st_size, 3);
  CHECK_INT (follow_fstatat (AT_FDCWD, "link", &st, AT_SYMLINK_NOFOLLOW), 0);
  CHECK (S_ISLNK (st.st_mode));
  CHECK (st.st_ino != t.st_ino);
  CHECK_INT (st.st_size, strlen ("target"));
}

TEST (follow_fstatat_dangling_symlink)
{
  CHECK (symlink ("nowhere", "dang") == 0);
  struct stat st;
  errno = 0;
  CHECK_INT (follow_fstatat (AT_FDCWD, "dang", &st, 0), -1);
  CHECK_ERRNO (ENOENT);
  CHECK_INT (follow_fstatat (AT_FDCWD, "dang", &st, AT_SYMLINK_NOFOLLOW), 0);
  CHECK (S_ISLNK (st.st_mode));
}

TEST (follow_fstatat_errors)
{
  struct stat st;
  CHECK_INT (follow_fstatat (AT_FDCWD, "missing", &st, 0), -1);
  CHECK_ERRNO (ENOENT);
  CHECK_INT (follow_fstatat (AT_FDCWD, "", &st, 0), -1);
  CHECK_ERRNO (ENOENT);
  write_file ("file", "", 0644);
  CHECK_INT (follow_fstatat (AT_FDCWD, "file/x", &st, 0), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK (symlink ("loop", "loop") == 0);
  CHECK_INT (follow_fstatat (AT_FDCWD, "loop", &st, 0), -1);
  CHECK_ERRNO (ELOOP);
  char longname[NAME_MAX + 2];
  memset (longname, 'n', sizeof longname - 1);
  longname[sizeof longname - 1] = '\0';
  CHECK_INT (follow_fstatat (AT_FDCWD, longname, &st, 0), -1);
  CHECK_ERRNO (ENAMETOOLONG);
  CHECK_INT (follow_fstatat (-1, "file", &st, 0), -1);
  CHECK_ERRNO (EBADF);
  CHECK_INT (follow_fstatat (AT_FDCWD, "file", &st, 0x40000000), -1);
  CHECK_ERRNO (EINVAL);
}

TEST (follow_fstatat_eacces)
{
  need_nonroot ();
  make_dir ("locked", 0755);
  write_file ("locked/f", "", 0644);
  CHECK (chmod ("locked", 0) == 0);
  struct stat st;
  CHECK_INT (follow_fstatat (AT_FDCWD, "locked/f", &st, 0), -1);
  CHECK_ERRNO (EACCES);
  CHECK (chmod ("locked", 0755) == 0);
}

TEST (follow_fstatat_relative_to_dirfd)
{
  make_dir ("d", 0755);
  write_file ("d/inner", "12", 0644);
  write_file ("inner", "123456", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  struct stat st;
  CHECK_INT (follow_fstatat (dfd, "inner", &st, 0), 0);
  CHECK_INT (st.st_size, 2);            /* d/inner, not ./inner */
  CHECK_INT (follow_fstatat (dfd, "../inner", &st, 0), 0);
  CHECK_INT (st.st_size, 6);
  /* absolute names ignore dirfd (even a bad one) */
  CHECK_INT (follow_fstatat (-1, "/", &st, 0), 0);
  CHECK (S_ISDIR (st.st_mode));
  /* empty name + AT_EMPTY_PATH stats dirfd itself */
  CHECK_INT (follow_fstatat (dfd, "", &st, AT_EMPTY_PATH), 0);
  CHECK (S_ISDIR (st.st_mode));
  /* non-directory dirfd */
  int ffd = open ("inner", O_RDONLY);
  CHECK_INT (follow_fstatat (ffd, "x", &st, 0), -1);
  CHECK_ERRNO (ENOTDIR);
  close (ffd);
  close (dfd);
}

TEST (follow_fstatat_special_files)
{
  CHECK (mkfifo ("fifo", 0600) == 0);
  struct stat st;
  CHECK_INT (follow_fstatat (AT_FDCWD, "fifo", &st, 0), 0);
  CHECK (S_ISFIFO (st.st_mode));
  /* character devices are reported as such (no /dev/fd remapping on
     GNU/Linux: DEV_FD_MIGHT_BE_CHR is false) */
  struct stat ref;
  CHECK (stat ("/dev/null", &ref) == 0);
  CHECK_INT (follow_fstatat (AT_FDCWD, "/dev/null", &st, 0), 0);
  CHECK (S_ISCHR (st.st_mode));
  CHECK (st.st_rdev == ref.st_rdev);
  make_dir ("dir", 0700);
  CHECK_INT (follow_fstatat (AT_FDCWD, "dir", &st, 0), 0);
  CHECK (S_ISDIR (st.st_mode));
  CHECK_INT (st.st_mode & 07777, 0700);
}

TEST (follow_fstatat_trailing_slash)
{
  write_file ("f", "", 0644);
  make_dir ("d", 0755);
  CHECK (symlink ("d", "dl") == 0);
  struct stat st;
  CHECK_INT (follow_fstatat (AT_FDCWD, "f/", &st, 0), -1);
  CHECK_ERRNO (ENOTDIR);
  /* "dl/" resolves the link even with AT_SYMLINK_NOFOLLOW */
  CHECK_INT (follow_fstatat (AT_FDCWD, "dl/", &st, AT_SYMLINK_NOFOLLOW), 0);
  CHECK (S_ISDIR (st.st_mode));
}

/* ======================= source_is_dst_backup ======================= */

TEST (source_is_dst_backup_true_for_backup_of_dst)
{
  simple_backup_suffix = "~";
  write_file ("f", "new", 0644);
  write_file ("f~", "old", 0644);
  struct stat src = lst ("f~");
  CHECK (source_is_dst_backup ("f~", &src, AT_FDCWD, "f"));
  CHECK_STR (read_file ("f~"), "old");  /* nothing modified */
  CHECK (exists ("f"));
}

TEST (source_is_dst_backup_false_when_other_inode)
{
  simple_backup_suffix = "~";
  write_file ("f~", "backup", 0644);
  make_dir ("elsewhere", 0755);
  write_file ("elsewhere/f~", "src", 0644);
  struct stat src = lst ("elsewhere/f~");
  CHECK (!source_is_dst_backup ("f~", &src, AT_FDCWD, "f"));
  /* same ino on a different dev must not match either */
  struct stat fake = lst ("f~");
  fake.st_dev ^= 1;
  CHECK (!source_is_dst_backup ("f~", &fake, AT_FDCWD, "f"));
}

TEST (source_is_dst_backup_false_when_backup_missing)
{
  simple_backup_suffix = "~";
  write_file ("src~", "", 0644);
  struct stat src = lst ("src~");
  CHECK (!source_is_dst_backup ("f~", &src, AT_FDCWD, "f"));
  CHECK (!exists ("f~"));               /* no file created */
}

TEST (source_is_dst_backup_name_mismatch)
{
  simple_backup_suffix = "~";
  write_file ("f", "", 0644);
  write_file ("f~", "", 0644);
  struct stat src = lst ("f~");
  /* every name check fails while the inode would match */
  CHECK (!source_is_dst_backup ("f", &src, AT_FDCWD, "f"));       /* too short */
  CHECK (!source_is_dst_backup ("f~~", &src, AT_FDCWD, "f"));     /* too long */
  CHECK (!source_is_dst_backup ("g~", &src, AT_FDCWD, "f"));      /* prefix */
  CHECK (!source_is_dst_backup ("fX", &src, AT_FDCWD, "f"));      /* suffix */
  CHECK (!source_is_dst_backup ("~f", &src, AT_FDCWD, "f"));
  CHECK (!source_is_dst_backup ("", &src, AT_FDCWD, "f"));
}

TEST (source_is_dst_backup_uses_last_component_and_dirfd)
{
  simple_backup_suffix = "~";
  make_dir ("d", 0755);
  make_dir ("d/sub", 0755);
  write_file ("d/sub/f~", "", 0644);
  write_file ("f~", "", 0644);           /* decoy in cwd */
  struct stat src = lst ("d/sub/f~");
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  /* srcbase is compared with the last component of dst_relname, while the
     backup is looked up as dst_relname + suffix relative to dirfd */
  CHECK (source_is_dst_backup ("f~", &src, dfd, "sub/f"));
  CHECK (source_is_dst_backup ("f~", &src, AT_FDCWD, "d/sub/f"));
  CHECK (!source_is_dst_backup ("f~", &src, AT_FDCWD, "f"));   /* decoy */
  CHECK (!source_is_dst_backup ("sub/f~", &src, dfd, "sub/f")); /* base only */
  close (dfd);
}

TEST (source_is_dst_backup_custom_suffix)
{
  simple_backup_suffix = ".orig";
  write_file ("a.txt.orig", "", 0644);
  write_file ("a.txt~", "", 0644);
  struct stat src = lst ("a.txt.orig");
  struct stat tilde = lst ("a.txt~");
  CHECK (source_is_dst_backup ("a.txt.orig", &src, AT_FDCWD, "a.txt"));
  CHECK (!source_is_dst_backup ("a.txt~", &tilde, AT_FDCWD, "a.txt"));
}

TEST (source_is_dst_backup_empty_suffix)
{
  /* With an empty suffix the "backup" is DST itself.  */
  simple_backup_suffix = "";
  write_file ("f", "", 0644);
  struct stat src = lst ("f");
  CHECK (source_is_dst_backup ("f", &src, AT_FDCWD, "f"));
}

TEST (source_is_dst_backup_follows_backup_symlink)
{
  simple_backup_suffix = "~";
  write_file ("real", "", 0644);
  CHECK (symlink ("real", "f~") == 0);
  struct stat real = lst ("real");
  struct stat link = lst ("f~");
  /* fstatat flags 0: the backup name is resolved through the symlink */
  CHECK (source_is_dst_backup ("f~", &real, AT_FDCWD, "f"));
  CHECK (!source_is_dst_backup ("f~", &link, AT_FDCWD, "f"));
  CHECK (symlink ("gone", "g~") == 0);
  struct stat g = lst ("g~");
  CHECK (!source_is_dst_backup ("g~", &g, AT_FDCWD, "g"));
}

TEST (source_is_dst_backup_hard_link)
{
  simple_backup_suffix = "~";
  write_file ("orig", "", 0644);
  CHECK (link ("orig", "f~") == 0);
  struct stat o = lst ("orig");
  CHECK (source_is_dst_backup ("f~", &o, AT_FDCWD, "f"));
}

TEST (source_is_dst_backup_set_simple_backup_suffix_default)
{
  unsetenv ("SIMPLE_BACKUP_SUFFIX");
  set_simple_backup_suffix (NULL);
  CHECK_STR (simple_backup_suffix, "~");
  write_file ("x~", "", 0644);
  struct stat s = lst ("x~");
  CHECK (source_is_dst_backup ("x~", &s, AT_FDCWD, "x"));
}

TEST (source_is_dst_backup_unreadable_dir)
{
  need_nonroot ();
  simple_backup_suffix = "~";
  make_dir ("d", 0755);
  write_file ("d/f~", "", 0644);
  struct stat s = lst ("d/f~");
  CHECK (chmod ("d", 0) == 0);
  CHECK (!source_is_dst_backup ("f~", &s, AT_FDCWD, "d/f"));  /* EACCES */
  CHECK (chmod ("d", 0755) == 0);
  CHECK (source_is_dst_backup ("f~", &s, AT_FDCWD, "d/f"));
}

/* ======================= writable_destination ======================= */

TEST (writable_destination_symlink_always_writable)
{
  /* mode says symlink: no access check at all, even for a missing name */
  CHECK (writable_destination (AT_FDCWD, "does-not-exist", S_IFLNK | 0777));
  CHECK (writable_destination (-1, "x", S_IFLNK));
}

TEST (writable_destination_regular_files)
{
  need_nonroot ();
  write_file ("rw", "", 0644);
  write_file ("ro", "", 0444);
  write_file ("none", "", 0);
  CHECK (writable_destination (AT_FDCWD, "rw", S_IFREG | 0644));
  CHECK (!writable_destination (AT_FDCWD, "ro", S_IFREG | 0444));
  CHECK (!writable_destination (AT_FDCWD, "none", S_IFREG));
  /* the MODE argument only matters for S_ISLNK; access is checked live */
  CHECK (writable_destination (AT_FDCWD, "rw", S_IFREG));
  CHECK (!writable_destination (AT_FDCWD, "ro", S_IFREG | 0777));
  CHECK (writable_destination (AT_FDCWD, "ro", S_IFLNK));
  /* no side effects on the files */
  CHECK_INT (file_mode ("ro") & 07777, 0444);
  CHECK_INT (file_mode ("rw") & 07777, 0644);
}

TEST (writable_destination_missing_and_dirfd)
{
  need_nonroot ();
  CHECK (!writable_destination (AT_FDCWD, "missing", S_IFREG | 0644));
  make_dir ("d", 0755);
  write_file ("d/w", "", 0200);
  write_file ("w", "", 0400);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (writable_destination (dfd, "w", S_IFREG));    /* d/w */
  CHECK (!writable_destination (AT_FDCWD, "w", S_IFREG));
  CHECK (!writable_destination (-1, "w", S_IFREG));    /* EBADF */
  close (dfd);
}

TEST (writable_destination_dirs_and_fifos)
{
  need_nonroot ();
  make_dir ("wd", 0755);
  make_dir ("rd", 0555);
  CHECK (mkfifo ("fifo", 0600) == 0);
  CHECK (mkfifo ("rofifo", 0400) == 0);
  CHECK (writable_destination (AT_FDCWD, "wd", S_IFDIR));
  CHECK (!writable_destination (AT_FDCWD, "rd", S_IFDIR));
  CHECK (writable_destination (AT_FDCWD, "fifo", S_IFIFO));  /* not opened */
  CHECK (!writable_destination (AT_FDCWD, "rofifo", S_IFIFO));
  /* a real symlink to an unwritable file, but described as regular:
     faccessat follows it */
  CHECK (symlink ("rofifo", "lnk") == 0);
  CHECK (!writable_destination (AT_FDCWD, "lnk", S_IFREG));
  CHECK (writable_destination (AT_FDCWD, "lnk", S_IFLNK));
}

TEST (writable_destination_unsearchable_parent)
{
  need_nonroot ();
  make_dir ("p", 0755);
  write_file ("p/f", "", 0666);
  CHECK (chmod ("p", 0) == 0);
  CHECK (!writable_destination (AT_FDCWD, "p/f", S_IFREG));
  CHECK (chmod ("p", 0755) == 0);
  CHECK (writable_destination (AT_FDCWD, "p/f", S_IFREG));
}

/* ======================= abandon_move ======================= */

static struct cp_options
move_opts (void)
{
  struct cp_options x;
  cp_options_default (&x);
  x.move_mode = true;
  x.update = UPDATE_ALL;
  x.interactive = I_UNSPECIFIED;
  return x;
}

TEST (abandon_move_requires_move_mode)
{
  struct cp_options x = move_opts ();
  x.move_mode = false;
  write_file ("d", "", 0644);
  struct stat st = lst ("d");
  CHECK_ABORTS (abandon_move (&x, "d", AT_FDCWD, "d", &st));
}

TEST (abandon_move_update_none)
{
  struct cp_options x = move_opts ();
  write_file ("d", "", 0644);
  struct stat st = lst ("d");
  capture (stderr, "err");
  set_stdin ("y\n");
  x.update = UPDATE_NONE;
  CHECK (abandon_move (&x, "d", AT_FDCWD, "d", &st));
  x.update = UPDATE_NONE_FAIL;
  CHECK (abandon_move (&x, "d", AT_FDCWD, "d", &st));
  /* even with -i: no prompt is issued, stdin not consumed */
  x.interactive = I_ASK_USER;
  CHECK (abandon_move (&x, "d", AT_FDCWD, "d", &st));
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
  CHECK_INT (ftell (stdin), 0);
  CHECK (exists ("d"));
}

TEST (abandon_move_proceeds_by_default)
{
  struct cp_options x = move_opts ();
  write_file ("d", "", 0644);
  struct stat st = lst ("d");
  capture (stderr, "err");
  CHECK (!abandon_move (&x, "d", AT_FDCWD, "d", &st));
  x.update = UPDATE_OLDER;
  CHECK (!abandon_move (&x, "d", AT_FDCWD, "d", &st));
  x.interactive = I_ALWAYS_YES;
  CHECK (!abandon_move (&x, "d", AT_FDCWD, "d", &st));
  x.interactive = I_ALWAYS_SKIP;        /* handled by the caller, not here */
  CHECK (!abandon_move (&x, "d", AT_FDCWD, "d", &st));
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}

TEST (abandon_move_ask_user_yes)
{
  struct cp_options x = move_opts ();
  x.interactive = I_ASK_USER;
  write_file ("dst", "", 0644);
  struct stat st = lst ("dst");
  capture (stderr, "err");
  set_stdin ("y\n");
  CHECK (!abandon_move (&x, "dst file", AT_FDCWD, "dst", &st));
  fflush (stderr);
  CHECK_STR (read_file ("err"), "cp: overwrite 'dst file'? ");
}

TEST (abandon_move_ask_user_no_and_eof)
{
  struct cp_options x = move_opts ();
  x.interactive = I_ASK_USER;
  x.update = UPDATE_OLDER;
  write_file ("dst", "", 0644);
  struct stat st = lst ("dst");
  capture (stderr, "err");
  set_stdin ("n\nyes\n");
  CHECK (abandon_move (&x, "dst", AT_FDCWD, "dst", &st));
  CHECK (!abandon_move (&x, "dst", AT_FDCWD, "dst", &st));  /* "yes" */
  CHECK (abandon_move (&x, "dst", AT_FDCWD, "dst", &st));   /* EOF = no */
  fflush (stderr);
  CHECK_STR (read_file ("err"),
             "cp: overwrite 'dst'? cp: overwrite 'dst'? cp: overwrite 'dst'? ");
  CHECK (exists ("dst"));
}

TEST (abandon_move_ask_user_unwritable_shows_mode)
{
  need_nonroot ();
  struct cp_options x = move_opts ();
  x.interactive = I_ASK_USER;
  write_file ("ro", "", 0444);
  struct stat st = lst ("ro");
  capture (stderr, "err");
  set_stdin ("n\n");
  CHECK (abandon_move (&x, "ro", AT_FDCWD, "ro", &st));
  fflush (stderr);
  CHECK_STR (read_file ("err"),
             "cp: replace 'ro', overriding mode 0444 (r--r--r--)? ");
}

TEST (abandon_move_tty_unwritable_prompts)
{
  need_nonroot ();
  struct cp_options x = move_opts ();
  x.stdin_tty = true;
  write_file ("ro", "", 04550);
  struct stat st = lst ("ro");
  capture (stderr, "err");
  set_stdin ("y\nn\n");
  CHECK (!abandon_move (&x, "ro", AT_FDCWD, "ro", &st));
  CHECK (abandon_move (&x, "ro", AT_FDCWD, "ro", &st));
  fflush (stderr);
  CHECK_STR (read_file ("err"),
             "cp: replace 'ro', overriding mode 4550 (r-sr-x---)? "
             "cp: replace 'ro', overriding mode 4550 (r-sr-x---)? ");
  CHECK_INT (file_mode ("ro") & 07777, 04550);   /* not modified */
}

TEST (abandon_move_tty_writable_no_prompt)
{
  struct cp_options x = move_opts ();
  x.stdin_tty = true;
  write_file ("rw", "", 0600);
  struct stat st = lst ("rw");
  capture (stderr, "err");
  set_stdin ("n\n");
  CHECK (!abandon_move (&x, "rw", AT_FDCWD, "rw", &st));
  /* a symlink destination counts as writable */
  CHECK (symlink ("nowhere", "sl") == 0);
  struct stat sl = lst ("sl");
  CHECK (!abandon_move (&x, "sl", AT_FDCWD, "sl", &sl));
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
  CHECK_INT (ftell (stdin), 0);
}

TEST (abandon_move_not_tty_unwritable_no_prompt)
{
  need_nonroot ();
  struct cp_options x = move_opts ();
  x.stdin_tty = false;
  write_file ("ro", "", 0444);
  struct stat st = lst ("ro");
  capture (stderr, "err");
  CHECK (!abandon_move (&x, "ro", AT_FDCWD, "ro", &st));
  /* -f never prompts, even on a tty */
  x.stdin_tty = true;
  x.interactive = I_ALWAYS_YES;
  CHECK (!abandon_move (&x, "ro", AT_FDCWD, "ro", &st));
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}

TEST (abandon_move_dirfd_relative)
{
  need_nonroot ();
  struct cp_options x = move_opts ();
  x.stdin_tty = true;
  make_dir ("d", 0755);
  write_file ("d/t", "", 0444);
  write_file ("t", "", 0644);
  struct stat st = lst ("d/t");
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  capture (stderr, "err");
  set_stdin ("n\n");
  /* the access check uses dirfd+relname (d/t is read-only) */
  CHECK (abandon_move (&x, "d/t", dfd, "t", &st));
  fflush (stderr);
  CHECK_STR (read_file ("err"),
             "cp: replace 'd/t', overriding mode 0444 (r--r--r--)? ");
  close (dfd);
}

/* ======================= fchmod_or_lchmod ======================= */

TEST (fchmod_or_lchmod_uses_fd)
{
  write_file ("f", "", 0644);
  int fd = open ("f", O_RDONLY);
  CHECK (fd >= 0);
  /* name/dirfd are ignored when desc is valid */
  CHECK_INT (fchmod_or_lchmod (fd, -1, "missing", 0600), 0);
  CHECK_INT (file_mode ("f") & 07777, 0600);
  CHECK_INT (fchmod_or_lchmod (fd, AT_FDCWD, "f", 0), 0);
  CHECK_INT (file_mode ("f") & 07777, 0);
  CHECK_INT (fchmod_or_lchmod (fd, AT_FDCWD, "f", 07777), 0);
  CHECK_INT (file_mode ("f") & 07777, 07777);
  CHECK (S_ISREG (file_mode ("f")));
  close (fd);
}

TEST (fchmod_or_lchmod_bad_fd)
{
  write_file ("f", "", 0644);
  int fd = open ("f", O_RDONLY);
  close (fd);
  CHECK_INT (fchmod_or_lchmod (fd, AT_FDCWD, "f", 0600), -1);
  CHECK_ERRNO (EBADF);
  CHECK_INT (file_mode ("f") & 07777, 0644);   /* name not used */
}

TEST (fchmod_or_lchmod_by_name)
{
  write_file ("f", "", 0644);
  make_dir ("d", 0755);
  write_file ("d/f", "", 0644);
  CHECK_INT (fchmod_or_lchmod (-1, AT_FDCWD, "f", 0751), 0);
  CHECK_INT (file_mode ("f") & 07777, 0751);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK_INT (fchmod_or_lchmod (-1, dfd, "f", 0400), 0);
  CHECK_INT (file_mode ("d/f") & 07777, 0400);
  CHECK_INT (file_mode ("f") & 07777, 0751);
  CHECK_INT (fchmod_or_lchmod (-5, dfd, "f", 0640), 0);   /* any negative */
  CHECK_INT (file_mode ("d/f") & 07777, 0640);
  /* directories too */
  CHECK_INT (fchmod_or_lchmod (-1, AT_FDCWD, "d", 0700), 0);
  CHECK_INT (file_mode ("d") & 07777, 0700);
  close (dfd);
}

TEST (fchmod_or_lchmod_does_not_follow_symlink)
{
  write_file ("t", "", 0644);
  CHECK (symlink ("t", "l") == 0);
  errno = 0;
  int r = fchmod_or_lchmod (-1, AT_FDCWD, "l", 0600);
  CHECK_INT (r, -1);
  CHECK (errno == EOPNOTSUPP || errno == ENOTSUP);
  CHECK_INT (file_mode ("t") & 07777, 0644);   /* target untouched */
  CHECK (S_ISLNK (file_mode ("l")));
  /* dangling symlink: also not followed */
  CHECK (symlink ("none", "dl") == 0);
  CHECK_INT (fchmod_or_lchmod (-1, AT_FDCWD, "dl", 0600), -1);
  CHECK (errno == EOPNOTSUPP || errno == ENOTSUP);
  CHECK (!exists ("none"));
}

TEST (fchmod_or_lchmod_errors)
{
  CHECK_INT (fchmod_or_lchmod (-1, AT_FDCWD, "missing", 0600), -1);
  CHECK_ERRNO (ENOENT);
  write_file ("f", "", 0644);
  CHECK_INT (fchmod_or_lchmod (-1, AT_FDCWD, "f/x", 0600), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_INT (fchmod_or_lchmod (-1, -1, "f", 0600), -1);
  CHECK_ERRNO (EBADF);
  CHECK_INT (file_mode ("f") & 07777, 0644);
}

TEST (fchmod_or_lchmod_permission_errors)
{
  need_nonroot ();
  CHECK_INT (fchmod_or_lchmod (-1, AT_FDCWD, "/dev/null", 0600), -1);
  CHECK_ERRNO (EPERM);
  int fd = open ("/dev/null", O_RDONLY);
  CHECK_INT (fchmod_or_lchmod (fd, AT_FDCWD, "x", 0600), -1);
  CHECK_ERRNO (EPERM);
  close (fd);
  make_dir ("p", 0755);
  write_file ("p/f", "", 0644);
  CHECK (chmod ("p", 0) == 0);
  CHECK_INT (fchmod_or_lchmod (-1, AT_FDCWD, "p/f", 0600), -1);
  CHECK_ERRNO (EACCES);
  CHECK (chmod ("p", 0755) == 0);
  CHECK_INT (file_mode ("p/f") & 07777, 0644);
}

/* ======================= fchown_or_lchown ======================= */

TEST (fchown_or_lchown_uses_fd)
{
  write_file ("f", "", 0644);
  int fd = open ("f", O_RDONLY);
  struct stat before = lst ("f");
  pause_for_ctime ();
  CHECK_INT (fchown_or_lchown (fd, -1, "missing", getuid (), getgid ()), 0);
  struct stat after = lst ("f");
  CHECK_INT (after.st_uid, getuid ());
  CHECK_INT (after.st_gid, getgid ());
  CHECK (!same_ctime (&before, &after));   /* the inode was touched */
  CHECK_INT (fchown_or_lchown (fd, AT_FDCWD, "f", -1, -1), 0);
  close (fd);
  CHECK_INT (fchown_or_lchown (fd, AT_FDCWD, "f", -1, -1), -1);
  CHECK_ERRNO (EBADF);
}

TEST (fchown_or_lchown_by_name_does_not_follow)
{
  CHECK (symlink ("nowhere", "dl") == 0);
  struct stat before = lst ("dl");
  pause_for_ctime ();
  /* lchown on a dangling symlink works: the link itself is changed */
  CHECK_INT (fchown_or_lchown (-1, AT_FDCWD, "dl", getuid (), getgid ()), 0);
  struct stat after = lst ("dl");
  CHECK (S_ISLNK (after.st_mode));
  CHECK (!same_ctime (&before, &after));
  CHECK (!exists ("nowhere"));

  write_file ("t", "", 0644);
  CHECK (symlink ("t", "l") == 0);
  struct stat tb = lst ("t");
  pause_for_ctime ();
  CHECK_INT (fchown_or_lchown (-1, AT_FDCWD, "l", -1, getgid ()), 0);
  struct stat ta = lst ("t");
  CHECK (same_ctime (&tb, &ta));        /* target untouched */
}

TEST (fchown_or_lchown_by_name_dirfd)
{
  make_dir ("d", 0755);
  write_file ("d/f", "", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK_INT (fchown_or_lchown (-1, dfd, "f", getuid (), -1), 0);
  CHECK_INT (fchown_or_lchown (-1, AT_FDCWD, "f", getuid (), -1), -1);
  CHECK_ERRNO (ENOENT);
  CHECK_INT (fchown_or_lchown (-1, -1, "f", getuid (), -1), -1);
  CHECK_ERRNO (EBADF);
  close (dfd);
}

TEST (fchown_or_lchown_eperm)
{
  need_nonroot ();
  write_file ("f", "", 0644);
  int fd = open ("f", O_RDONLY);
  CHECK_INT (fchown_or_lchown (fd, AT_FDCWD, "f", 0, 0), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (fchown_or_lchown (-1, AT_FDCWD, "f", 0, -1), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (lst ("f").st_uid, getuid ());
  close (fd);
}

/* ======================= set_owner ======================= */

static struct stat
fake_src (uid_t uid, gid_t gid, mode_t mode)
{
  struct stat st;
  memset (&st, 0, sizeof st);
  st.st_uid = uid;
  st.st_gid = gid;
  st.st_mode = S_IFREG | mode;
  return st;
}

TEST (set_owner_new_dst_success_fd_and_name)
{
  struct cp_options x;
  cp_options_default (&x);
  write_file ("dst", "", 0640);
  int fd = open ("dst", O_RDONLY);
  struct stat src = fake_src (getuid (), getgid (), 0777);
  struct stat before = lst ("dst");
  pause_for_ctime ();
  capture (stderr, "err");
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", fd, &src, true, NULL), 1);
  struct stat after = lst ("dst");
  CHECK (!same_ctime (&before, &after));
  CHECK_INT (after.st_mode & 07777, 0640);  /* new_dst: mode untouched */
  CHECK_INT (after.st_uid, getuid ());
  close (fd);
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, true, NULL), 1);
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}

TEST (set_owner_chown_eperm_falls_back_to_group)
{
  need_nonroot ();
  struct cp_options x;
  cp_options_default (&x);
  x.require_preserve = true;            /* still OK: chown_failure_ok */
  write_file ("dst", "", 0644);
  struct stat src = fake_src (0, getgid (), 0644);
  struct stat before = lst ("dst");
  pause_for_ctime ();
  capture (stderr, "err");
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, true, NULL), 0);
  struct stat after = lst ("dst");
  /* the full chown failed (no change) but the group-only chown ran */
  CHECK (!same_ctime (&before, &after));
  CHECK_INT (after.st_uid, getuid ());
  CHECK_INT (after.st_gid, getgid ());
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}

TEST (set_owner_group_fallback_changes_group)
{
  need_nonroot ();
  gid_t groups[64];
  int n = getgroups (64, groups);
  gid_t other = (gid_t) -1;
  for (int i = 0; i < n; i++)
    if (groups[i] != getegid ())
      other = groups[i];
  if (other == (gid_t) -1)
    SKIP ("user has no supplementary group to chgrp to");
  struct cp_options x;
  cp_options_default (&x);
  write_file ("dst", "", 0644);
  struct stat src = fake_src (0, other, 0644);
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, true, NULL), 0);
  CHECK_INT (lst ("dst").st_gid, other);
  CHECK_INT (lst ("dst").st_uid, getuid ());
}

TEST (set_owner_group_fallback_failure_ignored)
{
  need_nonroot ();
  struct cp_options x;
  cp_options_default (&x);
  write_file ("dst", "", 0644);
  /* neither uid 0 nor gid 0 are ours: both chowns fail, silently */
  if (getgid () == 0)
    SKIP ("primary group is root");
  struct stat src = fake_src (0, 0, 0644);
  struct stat before = lst ("dst");
  pause_for_ctime ();
  capture (stderr, "err");
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, true, NULL), 0);
  struct stat after = lst ("dst");
  CHECK (same_ctime (&before, &after));
  CHECK_INT (after.st_gid, before.st_gid);
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}

TEST (set_owner_privileged_failure_reported)
{
  need_nonroot ();
  struct cp_options x;
  cp_options_default (&x);
  x.chown_privileges = true;            /* pretend: EPERM is then an error */
  write_file ("dst", "", 0644);
  struct stat src = fake_src (0, getgid (), 0644);
  struct stat before = lst ("dst");
  pause_for_ctime ();
  capture (stderr, "err");
  x.require_preserve = false;
  CHECK_INT (set_owner (&x, "d st", AT_FDCWD, "dst", -1, &src, true, NULL), 0);
  x.require_preserve = true;
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, true, NULL), -1);
  struct stat after = lst ("dst");
  CHECK (same_ctime (&before, &after)); /* no group-only fallback */
  fflush (stderr);
  CHECK_STR (read_file ("err"),
             "cp: failed to preserve ownership for 'd st': Operation not permitted\n"
             "cp: failed to preserve ownership for 'dst': Operation not permitted\n");
}

TEST (set_owner_missing_file_is_error)
{
  struct cp_options x;
  cp_options_default (&x);
  struct stat src = fake_src (getuid (), getgid (), 0644);
  capture (stderr, "err");
  CHECK_INT (set_owner (&x, "gone", AT_FDCWD, "gone", -1, &src, true, NULL), 0);
  x.require_preserve = true;
  CHECK_INT (set_owner (&x, "gone", AT_FDCWD, "gone", -1, &src, true, NULL), -1);
  fflush (stderr);
  CHECK_STR (read_file ("err"),
             "cp: failed to preserve ownership for 'gone': No such file or directory\n"
             "cp: failed to preserve ownership for 'gone': No such file or directory\n");
}

TEST (set_owner_existing_dst_restricts_mode_first)
{
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_mode = true;
  write_file ("dst", "", 0666);
  struct stat dst = lst ("dst");
  struct stat src = fake_src (getuid (), getgid (), 0700);
  /* old & ~new has bits: temp mode = old & new & S_IRWXU = 0600 */
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, false, &dst), 1);
  CHECK_INT (file_mode ("dst") & 07777, 0600);
}

TEST (set_owner_existing_dst_restrict_via_fd)
{
  struct cp_options x;
  cp_options_default (&x);
  x.move_mode = true;
  write_file ("dst", "", 0754);
  int fd = open ("dst", O_RDONLY);
  struct stat dst = lst ("dst");
  struct stat src = fake_src (getuid (), getgid (), 0640);
  CHECK_INT (set_owner (&x, "nonexistent-name", AT_FDCWD, "dst", fd, &src,
                        false, &dst), 1);
  CHECK_INT (file_mode ("dst") & 07777, 0600);   /* 0754 & 0640 & 0700 */
  close (fd);
}

TEST (set_owner_existing_dst_set_mode_uses_x_mode)
{
  struct cp_options x;
  cp_options_default (&x);
  x.set_mode = true;
  x.mode = 0500;
  write_file ("dst", "", 0744);
  struct stat dst = lst ("dst");
  struct stat src = fake_src (getuid (), getgid (), 0777);  /* ignored */
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, false, &dst), 1);
  CHECK_INT (file_mode ("dst") & 07777, 0500);   /* 0744 & 0500 & 0700 */
}

TEST (set_owner_existing_dst_no_restriction_needed)
{
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_mode = true;
  write_file ("dst", "", 0640);
  struct stat dst = lst ("dst");
  struct stat src = fake_src (getuid (), getgid (), 0644);  /* superset */
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, false, &dst), 1);
  CHECK_INT (file_mode ("dst") & 07777, 0640);
  /* without preserve/move/set_mode the mode is never touched */
  cp_options_default (&x);
  struct stat src2 = fake_src (getuid (), getgid (), 0);
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src2, false, &dst), 1);
  CHECK_INT (file_mode ("dst") & 07777, 0640);
}

TEST (set_owner_existing_dst_special_bits_trigger_restriction)
{
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_mode = true;
  write_file ("dst", "", 04755);
  CHECK_INT (file_mode ("dst") & 07777, 04755);
  struct stat dst = lst ("dst");
  /* same mode on both sides, but setuid on the old mode forces the
     restrictive window: 04755 & 04755 & 0700 = 0700 */
  struct stat src = fake_src (getuid (), getgid (), 04755);
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, false, &dst), 1);
  CHECK_INT (file_mode ("dst") & 07777, 0700);

  write_file ("sticky", "", 01777);
  dst = lst ("sticky");
  src = fake_src (getuid (), getgid (), 01777);
  CHECK_INT (set_owner (&x, "sticky", AT_FDCWD, "sticky", -1, &src, false,
                        &dst), 1);
  CHECK_INT (file_mode ("sticky") & 07777, 0700);
}

TEST (set_owner_restriction_failure_enoent)
{
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_mode = true;
  write_file ("dst", "", 0666);
  struct stat dst = lst ("dst");
  CHECK (unlink ("dst") == 0);
  struct stat src = fake_src (getuid (), getgid (), 0600);
  capture (stderr, "err");
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, false, &dst), 0);
  x.require_preserve = true;
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, false, &dst), -1);
  fflush (stderr);
  CHECK_STR (read_file ("err"),
             "cp: clearing permissions for 'dst': No such file or directory\n"
             "cp: clearing permissions for 'dst': No such file or directory\n");
}

TEST (set_owner_restriction_failure_eperm_silent_unless_privileged)
{
  need_nonroot ();
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_mode = true;
  struct stat dst = lst ("/dev/null");
  struct stat src = fake_src (getuid (), getgid (), 0600);
  capture (stderr, "err");
  /* chmod of a file we do not own: EPERM, owner_failure_ok -> silent */
  CHECK_INT (set_owner (&x, "/dev/null", AT_FDCWD, "/dev/null", -1, &src,
                        false, &dst), 0);
  x.require_preserve = true;
  CHECK_INT (set_owner (&x, "/dev/null", AT_FDCWD, "/dev/null", -1, &src,
                        false, &dst), -1);
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
  x.owner_privileges = true;
  CHECK_INT (set_owner (&x, "/dev/null", AT_FDCWD, "/dev/null", -1, &src,
                        false, &dst), -1);
  fflush (stderr);
  CHECK_STR (read_file ("err"),
             "cp: clearing permissions for '/dev/null': Operation not permitted\n");
}

TEST (set_owner_symlink_by_name_uses_lchown)
{
  struct cp_options x;
  cp_options_default (&x);
  CHECK (symlink ("nowhere", "dl") == 0);
  struct stat src = fake_src (getuid (), getgid (), 0777);
  capture (stderr, "err");
  /* lchownat: a dangling symlink destination still succeeds */
  CHECK_INT (set_owner (&x, "dl", AT_FDCWD, "dl", -1, &src, true, NULL), 1);
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
  CHECK (!exists ("nowhere"));
}

/* ======================= set_author ======================= */

TEST (set_author_is_noop_on_linux)
{
  write_file ("f", "data", 0640);
  struct stat before = lst ("f");
  int fd = open ("f", O_RDONLY);
  pause_for_ctime ();
  capture (stderr, "err");
  capture (stdout, "out");
  errno = EXDEV;
  struct stat src = fake_src (0, 0, 0777);
  set_author ("f", fd, &src);
  set_author ("f", -1, &src);
  set_author ("missing", -1, &src);
  CHECK_ERRNO (EXDEV);
  struct stat after = lst ("f");
  CHECK (same_ctime (&before, &after));
  CHECK_INT (after.st_mode, before.st_mode);
  CHECK_INT (after.st_uid, before.st_uid);
  CHECK_INT (after.st_gid, before.st_gid);
  CHECK_STR (read_file ("f"), "data");
  CHECK (!exists ("missing"));
  CHECK_INT (lseek (fd, 0, SEEK_CUR), 0);
  close (fd);
  fflush (NULL);
  CHECK_STR (read_file ("err"), "");
  CHECK_STR (read_file ("out"), "");
}
