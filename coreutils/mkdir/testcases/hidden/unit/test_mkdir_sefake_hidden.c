/* Hidden dual of visible/unit/test_mkdir_sefake.c: mkdir.c with SELinux/SMACK
   enabled via the same recording fakes (see the visible file for how the
   fakes are spliced in), with different operands, contexts, labels and
   errno values.  mkdir's source is not modified.  */
#include <config.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include "attribute.h"
#include <selinux/selinux.h>
#include <selinux/label.h>
#include "selinux.h"

/* ---- fakes ---- */
static struct
{
  bool smack;                   /* is_smack_enabled () */
  int selinux;                  /* is_selinux_enabled () */
  bool open_fails;              /* selabel_open returns NULL ... */
  int open_errno;               /* ... with this errno */
  int setfs_ret, setfs_errno;   /* setfscreatecon */
  int smack_errno;              /* errno left by is_smack_enabled */
  int dc_ret, dc_errno;         /* defaultcon */
  bool rc_ret;                  /* restorecon */
  int rc_errno;
} fk = { .rc_ret = true };

static int fk_handle_storage;
#define FK_HANDLE ((struct selabel_handle *) &fk_handle_storage)

/* Every fake call appends a line to this file (absolute path, so it works
   in forked children and after mkdir changes directory).  */
static char fk_log[64];

static void
fk_note (char const *fmt, ...)
{
  int saved = errno;
  char line[512];
  va_list ap;
  va_start (ap, fmt);
  int n = vsnprintf (line, sizeof line, fmt, ap);
  va_end (ap);
  int fd = open (fk_log, O_WRONLY | O_CREAT | O_APPEND, 0600);
  if (fd >= 0)
    {
      if (write (fd, line, n) != n) { /* ignore */ }
      close (fd);
    }
  errno = saved;
}

static bool
fake_is_smack_enabled (void)
{
  fk_note ("is_smack_enabled\n");
  errno = fk.smack_errno;
  return fk.smack;
}

static int
fake_is_selinux_enabled (void)
{
  fk_note ("is_selinux_enabled\n");
  return fk.selinux;
}

static struct selabel_handle *
fake_selabel_open (int backend, void *opts, unsigned nopts)
{
  fk_note ("selabel_open %d %s %u\n", backend, opts ? "opts" : "NULL", nopts);
  if (fk.open_fails)
    {
      errno = fk.open_errno;
      return NULL;
    }
  return FK_HANDLE;
}

static int
fake_setfscreatecon (char const *con)
{
  fk_note ("setfscreatecon %s\n", con ? con : "(null)");
  if (fk.setfs_ret < 0)
    errno = fk.setfs_errno;
  return fk.setfs_ret;
}

static int
fake_defaultcon (struct selabel_handle *h, char const *path, mode_t mode)
{
  struct stat st;
  fk_note ("defaultcon %s %s %o exists=%d\n", h == FK_HANDLE ? "H" : "?", path,
           (unsigned) mode, lstat (path, &st) == 0);
  if (fk.dc_ret < 0)
    errno = fk.dc_errno;
  return fk.dc_ret;
}

static bool
fake_restorecon (struct selabel_handle *h, char const *path, bool recurse)
{
  struct stat st;
  fk_note ("restorecon %s %s %d exists=%d\n", h == FK_HANDLE ? "H" : "?", path,
           recurse, lstat (path, &st) == 0);
  if (!fk.rc_ret)
    errno = fk.rc_errno;
  return fk.rc_ret;
}

#undef is_selinux_enabled
#define is_selinux_enabled() fake_is_selinux_enabled ()
#define is_smack_enabled(...) FK_ISE_ ## __VA_ARGS__
#define FK_ISE_void stub_is_smack_enabled (void)
#define FK_ISE_ fake_is_smack_enabled ()
#define selabel_open fake_selabel_open
#define setfscreatecon fake_setfscreatecon
#define defaultcon fake_defaultcon
#define restorecon fake_restorecon

#define main mkdir_main
#include "mkdir.c"
#undef main
#include "unit.h"
#include "test_main_util.h"

SIGNATURE (make_ancestor, int, char const *, char const *, void *);
SIGNATURE (process_dir, int, char *, struct savewd *, void *);
SIGNATURE (mkdir_main, int, int, char **);

#define TRY "Try 'mkdir --help' for more information.\n"

static void
fk_reset (void)
{
  snprintf (fk_log, sizeof fk_log, "/tmp/mkfakeh-%d.log", (int) getpid ());
  unlink (fk_log);
}

/* The calls logged since the last fk_reset/fk_calls (malloc'd).  */
static char *
fk_calls (void)
{
  char *s = read_file (fk_log);
  unlink (fk_log);
  return s ? s : strdup ("");
}

#define CHECK_CALLS(want)                                                  \
  do { char *c_ = fk_calls (); CHECK_STR (c_, want); free (c_); } while (0)

/* Make sure the macros took effect.  */
static_assert (__builtin_types_compatible_p (__typeof__ (&fake_defaultcon),
                                             int (*) (struct selabel_handle *,
                                                      char const *, mode_t)),
               "defaultcon fake");

/* ---------- SMACK enabled ---------- */

TEST (smack_Z_without_argument_does_nothing)
{
  fk_reset ();
  fk.smack = true;
  CHECK_INT (MK ("-Z", "sa"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("sa"));
  CHECK_CALLS ("is_smack_enabled\n");
  CHECK_INT (MK ("-p", "--context", "sb/sc", "sd"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("sb/sc") && IS_DIR ("sd"));
  CHECK_CALLS ("is_smack_enabled\n");
}

TEST (smack_context_argument_label_failure_is_fatal)
{
  fk_reset ();
  fk.smack = true;
  fk.smack_errno = EACCES;
  CHECK_INT (MK ("-v", "--context=Sys::Lbl2", "-p", "p/q/r"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: failed to set default file creation context "
             "to 'Sys::Lbl2': Permission denied\n");
  CHECK (!exists ("p"));
  CHECK_CALLS ("is_smack_enabled\nis_smack_enabled\n");
  fk.smack_errno = EIO;
  CHECK_INT (MK ("--context=lab'el", "y"), 1);
  CHECK_STR (mk_err, "mkdir: failed to set default file creation context "
             "to 'lab\\'el': Input/output error\n");
  CHECK (!exists ("y"));
}

TEST (smack_last_context_wins)
{
  fk_reset ();
  fk.smack = true;
  fk.smack_errno = EPERM;
  CHECK_INT (MK ("--context=one", "--context=two", "--context=three", "e"), 1);
  CHECK_STR (mk_err, "mkdir: failed to set default file creation context "
             "to 'three': Operation not permitted\n");
  CHECK_CALLS ("is_smack_enabled\nis_smack_enabled\nis_smack_enabled\n"
               "is_smack_enabled\n");
  CHECK (!exists ("e"));
  /* --context without an argument stores its null argument too */
  CHECK_INT (MK ("--context=x", "--context", "g"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("g"));
  CHECK_CALLS ("is_smack_enabled\nis_smack_enabled\n");
}

TEST (smack_label_not_set_without_operands)
{
  fk_reset ();
  fk.smack = true;
  fk.smack_errno = EACCES;
  CHECK_INT (MK ("-p", "--context=lbl9"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_CALLS ("is_smack_enabled\n");
}

TEST (smack_label_set_before_mode_is_checked)
{
  fk_reset ();
  fk.smack = true;
  fk.smack_errno = EROFS;
  CHECK_INT (MK ("--mode=zzz", "--context=L", "d"), 1);
  CHECK_STR (mk_err, "mkdir: failed to set default file creation context "
             "to 'L': Read-only file system\n");
  CHECK (!exists ("d"));
}

/* ---------- SELinux enabled ---------- */

TEST (selinux_Z_opens_handle_and_sets_default_context)
{
  fk_reset ();
  fk.selinux = 1;
  CHECK_INT (MK ("-Z", "sd"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("sd"));
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "defaultcon H sd 40000 exists=0\n");
  CHECK_INT (MK ("--context", "se//"), 0);
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "defaultcon H se// 40000 exists=0\n");
  CHECK (IS_DIR ("se"));
}

TEST (selinux_Z_each_operand)
{
  fk_reset ();
  fk.selinux = 1;
  CHECK_INT (MK ("-Z", "b", "c", "c", "b"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'c': File exists\n"
             "mkdir: cannot create directory 'b': File exists\n");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "defaultcon H b 40000 exists=0\n"
               "defaultcon H c 40000 exists=0\n"
               "defaultcon H c 40000 exists=1\n"
               "defaultcon H b 40000 exists=1\n");
}

TEST (selinux_Z_twice_opens_twice)
{
  fk_reset ();
  fk.selinux = 1;
  CHECK_INT (MK ("--context", "-Z", "-Z", "k"), 0);
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "defaultcon H k 40000 exists=0\n");
}

TEST (selinux_Z_parents_defaultcon_per_ancestor_then_restorecon)
{
  fk_reset ();
  fk.selinux = 1;
  CHECK_INT (MK ("-pvZ", "w/x/y/z"), 0);
  CHECK_STR (mk_err, "");
  CHECK_STR (mk_out, "mkdir: created directory 'w'\n"
             "mkdir: created directory 'w/x'\n"
             "mkdir: created directory 'w/x/y'\n"
             "mkdir: created directory 'w/x/y/z'\n");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "defaultcon H w 40000 exists=0\n"
               "defaultcon H x 40000 exists=0\n"
               "defaultcon H y 40000 exists=0\n"
               "restorecon H z 0 exists=1\n");
  CHECK (IS_DIR ("w/x/y/z"));
}

TEST (selinux_Z_parents_existing_directory_is_relabeled)
{
  fk_reset ();
  fk.selinux = 1;
  make_dir ("ee", 0700);
  CHECK_INT (MK ("-pZ", "ee", "ee/y/z/"), 0);
  CHECK_STR (mk_err, "");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "restorecon H ee 0 exists=1\n"
               "defaultcon H ee 40000 exists=1\n"
               "defaultcon H y 40000 exists=0\n"
               "restorecon H z/ 0 exists=1\n");
}

TEST (selinux_Z_parents_failure_skips_restorecon)
{
  fk_reset ();
  fk.selinux = 1;
  write_file ("ff", "x", 0600);
  CHECK_INT (MK ("-pZ", "ff", "ff/x/y"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'ff': File exists\n"
             "mkdir: cannot create directory 'ff': Not a directory\n");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "defaultcon H ff 40000 exists=1\n");
}

TEST (selinux_handle_open_failure_warns_and_continues)
{
  fk_reset ();
  fk.selinux = 1;
  fk.open_fails = true;
  fk.open_errno = EACCES;
  CHECK_INT (MK ("-p", "-Z", "d/e/f"), 0);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context: Permission denied\n");
  CHECK (IS_DIR ("d/e/f"));
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n");
  fk.open_errno = EIO;
  CHECK_INT (MK ("--context", "x"), 0);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context: Input/output error\n");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n");
}

TEST (selinux_context_argument_sets_fscreatecon)
{
  fk_reset ();
  fk.selinux = 1;
  CHECK_INT (MK ("--context=system_u:object_r:var_t:s0", "dv"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("dv"));
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\n"
               "is_smack_enabled\nsetfscreatecon system_u:object_r:var_t:s0\n");
  /* the last --context=CTX is the one set */
  CHECK_INT (MK ("--context=a1", "--context=b2", "ev"), 0);
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\n"
               "is_smack_enabled\nis_selinux_enabled\n"
               "is_smack_enabled\nsetfscreatecon b2\n");
}

TEST (selinux_context_and_Z_together)
{
  fk_reset ();
  fk.selinux = 1;
  CHECK_INT (MK ("-Z", "--context=ctx2", "dz"), 0);
  CHECK_STR (mk_err, "");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "is_smack_enabled\nis_selinux_enabled\n"
               "is_smack_enabled\nsetfscreatecon ctx2\n"
               "defaultcon H dz 40000 exists=0\n");
}

TEST (selinux_fscreatecon_failure_is_fatal)
{
  fk_reset ();
  fk.selinux = 1;
  fk.setfs_ret = -1;
  fk.setfs_errno = EPERM;
  CHECK_INT (MK ("-pv", "--context=x y", "d/e"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: failed to set default file creation context to "
             "'x y': Operation not permitted\n");
  CHECK (!exists ("d"));
}

TEST (selinux_query_error_counts_as_disabled)
{
  fk_reset ();
  fk.selinux = -1;
  CHECK_INT (MK ("--context", "dq"), 0);
  CHECK_STR (mk_err, "");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\n");
  CHECK_INT (MK ("--context=q", "eq"), 0);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\n");
  fk.selinux = 0;
  CHECK_INT (MK ("-Z", "--context=r", "fq"), 0);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\n"
               "is_smack_enabled\nis_selinux_enabled\n");
  CHECK (IS_DIR ("dq") && IS_DIR ("eq") && IS_DIR ("fq"));
}

TEST (smack_takes_precedence_over_selinux)
{
  fk_reset ();
  fk.smack = true;
  fk.selinux = 1;
  fk.smack_errno = EACCES;
  CHECK_INT (MK ("--context", "--context=lbl2", "d"), 1);
  CHECK_STR (mk_err, "mkdir: failed to set default file creation context "
             "to 'lbl2': Permission denied\n");
  CHECK_CALLS ("is_smack_enabled\nis_smack_enabled\nis_smack_enabled\n");
  CHECK (!exists ("d"));
}

/* ---------- defaultcon / restorecon diagnostics ---------- */

TEST (process_dir_defaultcon_error_reported_and_ignored)
{
  fk_reset ();
  fk.selinux = 1;
  fk.dc_ret = -1;
  fk.dc_errno = EIO;
  CHECK_INT (MK ("-v", "-Z", "dd"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'dd'\n");
  CHECK_STR (mk_err, "mkdir: failed to set default creation context for 'dd': "
             "Input/output error\n");
  CHECK (IS_DIR ("dd"));
  CHECK_INT (MK ("-Z", "x'y"), 0);
  CHECK_STR (mk_err, "mkdir: failed to set default creation context for \"x'y\": "
             "Input/output error\n");
}

TEST (process_dir_defaultcon_ignorable_errors_are_silent)
{
  fk_reset ();
  fk.selinux = 1;
  fk.dc_ret = -1;
  fk.dc_errno = ENODATA;
  CHECK_INT (MK ("-Z", "g1"), 0);
  CHECK_STR (mk_err, "");
  fk.dc_errno = EOPNOTSUPP;
  CHECK_INT (MK ("-Z", "g2"), 0);
  CHECK_STR (mk_err, "");
  fk.dc_ret = 0;
  fk.dc_errno = EPERM;
  CHECK_INT (MK ("-Z", "g3"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("g1") && IS_DIR ("g2") && IS_DIR ("g3"));
}

TEST (make_ancestor_defaultcon_error_names_prefix)
{
  fk_reset ();
  fk.selinux = 1;
  fk.dc_ret = -1;
  fk.dc_errno = EACCES;
  CHECK_INT (MK ("-pZ", "p/q/r/s"), 0);
  CHECK_STR (mk_err,
             "mkdir: failed to set default creation context for 'p': "
             "Permission denied\n"
             "mkdir: failed to set default creation context for 'p/q': "
             "Permission denied\n"
             "mkdir: failed to set default creation context for 'p/q/r': "
             "Permission denied\n");
  CHECK (IS_DIR ("p/q/r/s"));
  fk.dc_errno = ENOTSUP;
  CHECK_INT (MK ("-pZ", "t/u"), 0);
  CHECK_STR (mk_err, "");
}

TEST (process_dir_restorecon_error_reported_and_ignored)
{
  fk_reset ();
  fk.selinux = 1;
  fk.rc_ret = false;
  fk.rc_errno = EACCES;
  CHECK_INT (MK ("-pZ", "x", "y/z/w"), 0);
  CHECK_STR (mk_err, "mkdir: failed to restore context for 'x': "
             "Permission denied\n"
             "mkdir: failed to restore context for 'y/z/w': "
             "Permission denied\n");
  CHECK (IS_DIR ("x") && IS_DIR ("y/z/w"));
  fk.rc_errno = ENODATA;
  CHECK_INT (MK ("-pZ", "m/n"), 0);
  CHECK_STR (mk_err, "");
  fk.rc_errno = ENOTSUP;
  CHECK_INT (MK ("-pZ", "o"), 0);
  CHECK_STR (mk_err, "");
}

/* ---------- direct calls ---------- */

TEST (make_ancestor_direct_with_handle)
{
  fk_reset ();
  struct mkdir_options o = default_options ();
  o.set_security_context = FK_HANDLE;
  fk.dc_ret = -1;
  fk.dc_errno = ENOSPC;
  int saved = dup (2);
  capture (stderr, "/tmp/mkfakeh.err");
  setlocale (LC_ALL, "C");
  errno = 0;
  int r = make_ancestor ("aa/bb/cc", "cc", &o);
  fflush (stderr);
  dup2 (saved, 2);
  CHECK_INT (r, 0);
  CHECK (IS_DIR ("cc"));
  char *e = read_file ("/tmp/mkfakeh.err");
  CHECK_STR (e, "mkdir: failed to set default creation context for 'aa/bb/cc': "
             "No space left on device\n");
  free (e);
  unlink ("/tmp/mkfakeh.err");
  CHECK_CALLS ("defaultcon H cc 40000 exists=0\n");
  o.set_security_context = NULL;
  CHECK_INT (make_ancestor ("dd", "dd", &o), 0);
  CHECK_CALLS ("");
}

TEST (process_dir_direct_restorecon_last_component)
{
  fk_reset ();
  struct mkdir_options o = default_options ();
  o.set_security_context = FK_HANDLE;
  o.make_ancestor_function = make_ancestor;
  struct savewd wd;
  savewd_init (&wd);
  char d[] = "m/n/o///";
  CHECK_INT (process_dir (d, &wd, &o), EXIT_SUCCESS);
  CHECK_CALLS ("defaultcon H m 40000 exists=0\ndefaultcon H n 40000 exists=0\n"
               "restorecon H o/// 0 exists=1\n");
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (IS_DIR ("m/n/o"));
  o.make_ancestor_function = NULL;
  char e[] = "m/k";
  CHECK_INT (process_dir (e, &wd, &o), EXIT_SUCCESS);
  CHECK_CALLS ("defaultcon H m/k 40000 exists=0\n");
  o.set_security_context = NULL;
  o.make_ancestor_function = make_ancestor;
  char f[] = "f/g/h";
  CHECK_INT (process_dir (f, &wd, &o), EXIT_SUCCESS);
  CHECK_CALLS ("");
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (IS_DIR ("f/g/h"));
}
