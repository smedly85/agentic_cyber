/* mv.c: rm_option_init and cp_option_init, including the fatal
   "failed to get attributes of '/'" path of rm_option_init.

   get_root_dev_ino (gnulib root-dev-ino, prebuilt in libcoreutils.a) does
   lstat ("/"), which cannot fail for an unprivileged process, so it is
   renamed with a macro before mv.c is included: mv.c's calls (and the
   header's declaration) then use fake_get_root_dev_ino below, which calls
   the real function unless a test asks it to fail.  mv's source is not
   modified.  */
#define get_root_dev_ino fake_get_root_dev_ino
#define main mv_main
#include "mv.c"
#undef main
#include "unit.h"
#include "test_mv_util.h"
#include <pty.h>

SIGNATURE (rm_option_init, void, struct rm_options *);
SIGNATURE (cp_option_init, void, struct cp_options *);
SIGNATURE (do_move, bool, char const *, char const *, int, char const *,
           const struct cp_options *);
SIGNATURE (mv_main, int, int, char **);

/* ---- the get_root_dev_ino fake ---- */
#undef get_root_dev_ino
extern struct dev_ino *get_root_dev_ino (struct dev_ino *);

static int root_fail_errno;     /* nonzero: fail with this errno */
static int root_calls;          /* calls in this process */
static struct dev_ino *root_last_arg;

struct dev_ino *
fake_get_root_dev_ino (struct dev_ino *buf)
{
  root_calls++;
  root_last_arg = buf;
  if (root_fail_errno)
    {
      errno = root_fail_errno;
      return NULL;
    }
  return get_root_dev_ino (buf);
}

/* ---------- rm_option_init ---------- */

static void
rm_garbage (struct rm_options *x)
{
  memset (x, 0xA5, sizeof *x);
  rm_option_init (x);
}

TEST (rm_option_init_sets_every_field)
{
  struct rm_options x;
  rm_garbage (&x);
  CHECK_INT (x.ignore_missing_files, false);
  CHECK_INT (x.remove_empty_directories, true);
  CHECK_INT (x.recursive, true);
  CHECK_INT (x.one_file_system, false);
  CHECK_INT (x.interactive, RMI_NEVER);
  CHECK_INT (x.stdin_tty, false);
  CHECK_INT (x.verbose, false);
  CHECK_INT (x.require_restore_cwd, true);
  CHECK_INT (x.preserve_all_root, false);
  /* root_dev_ino: the device and inode of "/" */
  struct stat st;
  CHECK (stat ("/", &st) == 0);
  CHECK (x.root_dev_ino != NULL);
  CHECK_INT (x.root_dev_ino->st_ino, st.st_ino);
  CHECK_INT (x.root_dev_ino->st_dev, st.st_dev);
  CHECK_INT (root_calls, 1);
}

TEST (rm_option_init_uses_one_static_buffer)
{
  /* the dev_ino lives in a function-static buffer: every call returns the
     same pointer, and it is not on the caller's stack */
  struct rm_options a, b;
  rm_garbage (&a);
  rm_garbage (&b);
  CHECK (a.root_dev_ino == b.root_dev_ino);
  CHECK (root_last_arg == a.root_dev_ino);
  CHECK ((char *) a.root_dev_ino < (char *) &a
         || (char *) a.root_dev_ino >= (char *) (&a + 1));
  CHECK_INT (root_calls, 2);
}

TEST (rm_option_init_stdin_tty_is_never_set)
{
  /* unlike cp_option_init, rm's stdin_tty stays false even on a terminal:
     mv never prompts for the removal half of a move */
  int m, s;
  if (openpty (&m, &s, NULL, NULL, NULL) != 0)
    SKIP ("no pseudo-terminal: %s", strerror (errno));
  CHECK (dup2 (s, STDIN_FILENO) == STDIN_FILENO);
  CHECK (isatty (STDIN_FILENO));
  struct rm_options x;
  rm_garbage (&x);
  CHECK_INT (x.stdin_tty, false);
  CHECK_INT (x.interactive, RMI_NEVER);
}

TEST (rm_option_init_root_failure_is_fatal)
{
  root_fail_errno = EACCES;
  struct rm_options x;
  int rc;
  RUN_CAPTURED (rc, (rm_option_init (&x), 42));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (mv_out, "");
  CHECK_STR (mv_err, "mv: failed to get attributes of '/': Permission denied\n");
  root_fail_errno = ELOOP;
  RUN_CAPTURED (rc, (rm_option_init (&x), 42));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (mv_err, "mv: failed to get attributes of '/': "
             "Too many levels of symbolic links\n");
  CHECK_EXITS (EXIT_FAILURE, (capture (stderr, "e"), rm_option_init (&x)));
}

TEST (rm_option_init_failure_uses_program_name)
{
  root_fail_errno = EIO;
  struct rm_options x;
  int rc;
  RUN_CAPTURED (rc, (set_program_name ("/bin/gmv"), rm_option_init (&x), 0));
  CHECK_INT (rc, EXIT_FAILURE);
  /* error () prints the base name (program_invocation_short_name) */
  CHECK_STR (mv_err, "gmv: failed to get attributes of '/': "
             "Input/output error\n");
}

/* rm_option_init runs only when a source must be removed after a copy: a
   plain rename never calls it, so a failing "/" lookup does not matter.  */
TEST (main_rename_never_calls_rm_option_init)
{
  root_fail_errno = EACCES;
  write_file ("a", "A", 0644);
  make_dir ("d", 0755);
  CHECK_INT (MV ("a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "A");
  CHECK_INT (MV ("b", "d"), 0);
  CHECK_FILE ("d/b", "A");
  CHECK_INT (MV ("-t", ".", "d/b"), 0);
  CHECK_FILE ("b", "A");
}

/* ... but a cross-device move dies after the copy, leaving both files, and
   later operands are never processed.  */
TEST (main_cross_device_root_failure_dies_after_copy)
{
  shm_dir ();
  write_file (shm ("src"), "data", 0640);
  write_file (shm ("s2"), "two", 0644);
  write_file ("keep", "K", 0644);
  make_dir ("d", 0755);
  root_fail_errno = EACCES;
  int rc1 = MV (shm ("src"), "dst");
  char *err1 = strdup (mv_err);
  bool src_left = exists (shm ("src"));
  int rc2 = MV (shm ("s2"), "keep", "d");
  bool s2_left = exists (shm ("s2"));
  shm_cleanup ();
  CHECK_INT (rc1, EXIT_FAILURE);
  CHECK_STR (err1, "mv: failed to get attributes of '/': Permission denied\n");
  CHECK_FILE ("dst", "data");
  CHECK_INT (PERM ("dst"), 0640);
  CHECK (src_left);
  CHECK_INT (rc2, EXIT_FAILURE);
  CHECK_STR (mv_err, "mv: failed to get attributes of '/': Permission denied\n");
  CHECK_FILE ("d/s2", "two");
  CHECK (s2_left);
  CHECK (exists ("keep") && !exists ("d/keep"));
}

TEST (do_move_cross_device_root_failure_exits)
{
  shm_dir ();
  write_file (shm ("s"), "data", 0640);
  struct cp_options x;
  cp_option_init (&x);
  hash_init ();
  root_fail_errno = ENOENT;
  int rc;
  RUN_CAPTURED (rc, (do_move (shm ("s"), "d", AT_FDCWD, "d", &x) ? 3 : 4));
  bool src_left = exists (shm ("s"));
  shm_cleanup ();
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_STR (mv_err, "mv: failed to get attributes of '/': "
             "No such file or directory\n");
  CHECK_STR (mv_out, "");
  /* the copy was made, the source was not removed */
  CHECK_FILE ("d", "data");
  CHECK_INT (PERM ("d"), 0640);
  CHECK (src_left);
}

/* ---------- cp_option_init ---------- */

static void
cp_garbage (struct cp_options *x)
{
  memset (x, 0xA5, sizeof *x);
  cp_option_init (x);
}

TEST (cp_option_init_sets_every_field)
{
  struct cp_options x;
  cp_garbage (&x);
  /* set by cp_option_init */
  CHECK_INT (x.copy_as_regular, false);
  CHECK_INT (x.reflink_mode, REFLINK_AUTO);
  CHECK_INT (x.dereference, DEREF_NEVER);
  CHECK_INT (x.unlink_dest_before_opening, false);
  CHECK_INT (x.unlink_dest_after_failed_open, false);
  CHECK_INT (x.hard_link, false);
  CHECK_INT (x.interactive, I_UNSPECIFIED);
  CHECK_INT (x.move_mode, true);
  CHECK_INT (x.install_mode, false);
  CHECK_INT (x.one_file_system, false);
  CHECK_INT (x.preserve_ownership, true);
  CHECK_INT (x.preserve_links, true);
  CHECK_INT (x.preserve_mode, true);
  CHECK_INT (x.preserve_timestamps, true);
  CHECK_INT (x.explicit_no_preserve_mode, false);
  CHECK_INT (x.preserve_security_context, false);   /* SELinux disabled */
  CHECK (x.set_security_context == NULL);
  CHECK_INT (x.reduce_diagnostics, false);
  CHECK_INT (x.data_copy_required, true);
  CHECK_INT (x.require_preserve, false);
  CHECK_INT (x.require_preserve_context, false);
  CHECK_INT (x.preserve_xattr, true);
  CHECK_INT (x.require_preserve_xattr, false);
  CHECK_INT (x.recursive, true);
  CHECK_INT (x.sparse_mode, SPARSE_AUTO);
  CHECK_INT (x.symbolic_link, false);
  CHECK_INT (x.set_mode, false);
  CHECK_INT (x.mode, 0);
  CHECK_INT (x.open_dangling_dest_symlink, false);
  CHECK_INT (x.update, UPDATE_ALL);
  CHECK_INT (x.verbose, false);
  CHECK (x.dest_info == NULL);
  CHECK (x.src_info == NULL);
  /* left as cp_options_default set them (zeroed, rename_errno -1) */
  CHECK_INT (x.backup_type, no_backups);
  CHECK_INT (x.no_copy, false);
  CHECK_INT (x.exchange, false);
  CHECK_INT (x.keep_directory_symlink, false);
  CHECK_INT (x.debug, false);
  CHECK_INT (x.last_file, false);
  CHECK_INT (x.rename_errno, -1);
  CHECK_INT (x.chown_privileges, geteuid () == 0);
  CHECK_INT (x.owner_privileges, geteuid () == 0);
}

TEST (cp_option_init_does_not_call_get_root_dev_ino)
{
  struct cp_options x;
  root_fail_errno = EIO;
  cp_garbage (&x);
  CHECK_INT (root_calls, 0);
  CHECK_INT (x.move_mode, true);
}

TEST (cp_option_init_stdin_tty_follows_isatty)
{
  struct cp_options x;
  /* open the terminal first, so its master is not fd 0 once stdin closes */
  int m, s;
  if (openpty (&m, &s, NULL, NULL, NULL) != 0)
    SKIP ("no pseudo-terminal: %s", strerror (errno));
  /* a regular file */
  set_stdin ("y\n");
  cp_garbage (&x);
  CHECK_INT (x.stdin_tty, false);
  /* a pipe */
  int p[2];
  CHECK (pipe (p) == 0);
  CHECK (dup2 (p[0], STDIN_FILENO) == STDIN_FILENO);
  cp_garbage (&x);
  CHECK_INT (x.stdin_tty, false);
  /* closed */
  close (STDIN_FILENO);
  cp_garbage (&x);
  CHECK_INT (x.stdin_tty, false);
  /* a pseudo-terminal */
  CHECK (dup2 (s, STDIN_FILENO) == STDIN_FILENO);
  cp_garbage (&x);
  CHECK_INT (x.stdin_tty, true);
  /* a terminal on stdout only does not count */
  CHECK (dup2 (p[0], STDIN_FILENO) == STDIN_FILENO);
  CHECK (dup2 (s, STDOUT_FILENO) == STDOUT_FILENO);
  cp_garbage (&x);
  CHECK_INT (x.stdin_tty, false);
}

TEST (cp_option_init_ignores_environment)
{
  /* POSIXLY_CORRECT, VERSION_CONTROL and SIMPLE_BACKUP_SUFFIX are read
     later (by main / xget_version), never by cp_option_init */
  setenv ("POSIXLY_CORRECT", "1", 1);
  setenv ("VERSION_CONTROL", "numbered", 1);
  setenv ("SIMPLE_BACKUP_SUFFIX", ".bak", 1);
  struct cp_options x;
  cp_garbage (&x);
  CHECK_INT (x.backup_type, no_backups);
  CHECK_INT (x.open_dangling_dest_symlink, false);
  CHECK_INT (x.update, UPDATE_ALL);
  CHECK_INT (x.interactive, I_UNSPECIFIED);
}

TEST (cp_option_init_is_valid_for_copy)
{
  /* the options it builds are accepted by copy (): a plain rename */
  struct cp_options x;
  cp_garbage (&x);
  write_file ("a", "A", 0644);
  ino_t i = ino ("a");
  hash_init ();
  bool into = true, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (!into);
  CHECK (rs);
  CHECK (!exists ("a"));
  CHECK_INT (ino ("b"), i);
}
