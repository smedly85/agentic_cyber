/* mkdir.c with SELinux/SMACK enabled, via recording fakes: the -Z/--context
   branches of mkdir_main, the defaultcon/restorecon calls and diagnostics in
   make_ancestor and process_dir.

   This mkdir is built without libselinux and without smack: gnulib's
   <selinux/selinux.h> and <selinux/label.h>, coreutils' "selinux.h" and
   "smack.h" provide stubs (is_selinux_enabled() is the constant 0), so
   test_mkdir_main.c and test_mkdir_helpers.c only reach the disabled paths.
   <selinux/selinux.h>, <selinux/label.h> and "selinux.h" are include-guarded,
   so including them here first and then renaming the calls with macros makes
   mkdir.c's call sites use the fakes below.  lib/smack.h has no include
   guard, so it is left to mkdir.c, and only is_smack_enabled is renamed, with
   a pasting macro that maps the definition "is_smack_enabled (void)" to an
   unused name and the calls "is_smack_enabled ()" to the fake.  The smack
   stub smack_set_label_for_self stays real: it returns -1 without setting
   errno, so mkdir reports the errno the fake is_smack_enabled leaves.
   mkdir's source is not modified.  */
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
  snprintf (fk_log, sizeof fk_log, "/tmp/mkfake-%d.log", (int) getpid ());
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
  CHECK_INT (MK ("-Z", "d"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("d"));
  /* SELinux is not consulted, no label is set, no defaultcon */
  CHECK_CALLS ("is_smack_enabled\n");
  CHECK_INT (MK ("--context", "e"), 0);
  CHECK_STR (mk_err, "");
  CHECK_CALLS ("is_smack_enabled\n");
}

/* --context=CTX with SMACK: smack_set_label_for_self (CTX).  The no-smack
   stub always fails, so this build can only show the failure path.  */
TEST (smack_context_argument_label_failure_is_fatal)
{
  fk_reset ();
  fk.smack = true;
  fk.smack_errno = EPERM;
  CHECK_INT (MK ("-p", "-v", "--context=User::Lbl", "a/b"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: failed to set default file creation context "
             "to 'User::Lbl': Operation not permitted\n");
  CHECK (!exists ("a"));
  /* SELinux is never consulted, and setfscreatecon is not used */
  CHECK_CALLS ("is_smack_enabled\nis_smack_enabled\n");
  /* the label is quoted with quote () */
  fk.smack_errno = EINVAL;
  CHECK_INT (MK ("--context=it's", "x"), 1);
  CHECK_STR (mk_err, "mkdir: failed to set default file creation context "
             "to 'it\\'s': Invalid argument\n");
  CHECK (!exists ("x"));
}

TEST (smack_last_context_wins)
{
  fk_reset ();
  fk.smack = true;
  fk.smack_errno = EACCES;
  CHECK_INT (MK ("--context=a", "--context=b", "e"), 1);
  CHECK_STR (mk_err, "mkdir: failed to set default file creation context "
             "to 'b': Permission denied\n");
  CHECK_CALLS ("is_smack_enabled\nis_smack_enabled\nis_smack_enabled\n");
  CHECK (!exists ("e"));
  /* with SMACK, -Z stores its (null) argument too ("scontext = optarg"), so
     a later -Z cancels an earlier --context=CTX: no label is set at all */
  CHECK_INT (MK ("--context=a", "-Z", "f"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("f"));
  CHECK_CALLS ("is_smack_enabled\nis_smack_enabled\n");
}

TEST (smack_label_not_set_without_operands)
{
  fk_reset ();
  fk.smack = true;
  fk.smack_errno = EPERM;
  CHECK_INT (MK ("--context=lbl"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_CALLS ("is_smack_enabled\n");
}

TEST (smack_label_set_before_mode_is_checked)
{
  fk_reset ();
  fk.smack = true;
  fk.smack_errno = EPERM;
  CHECK_INT (MK ("--context=lbl", "-m", "bad", "d"), 1);
  CHECK_STR (mk_err, "mkdir: failed to set default file creation context "
             "to 'lbl': Operation not permitted\n");
}

/* ---------- SELinux enabled ---------- */

TEST (selinux_Z_opens_handle_and_sets_default_context)
{
  fk_reset ();
  fk.selinux = 1;
  CHECK_INT (MK ("-Z", "d"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("d"));
  /* the context is set before d exists; no restorecon without -p */
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "defaultcon H d 40000 exists=0\n");
  /* --context without an argument is the same as -Z */
  CHECK_INT (MK ("--context", "e/"), 0);
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "defaultcon H e/ 40000 exists=0\n");
}

TEST (selinux_Z_each_operand)
{
  fk_reset ();
  fk.selinux = 1;
  CHECK_INT (MK ("-Z", "a", "b", "a"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'a': File exists\n");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "defaultcon H a 40000 exists=0\n"
               "defaultcon H b 40000 exists=0\n"
               "defaultcon H a 40000 exists=1\n");
}

TEST (selinux_Z_twice_opens_twice)
{
  fk_reset ();
  fk.selinux = 1;
  CHECK_INT (MK ("-Z", "-Z", "d"), 0);
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "defaultcon H d 40000 exists=0\n");
}

TEST (selinux_Z_parents_defaultcon_per_ancestor_then_restorecon)
{
  fk_reset ();
  fk.selinux = 1;
  CHECK_INT (MK ("-pvZ", "a/b/c"), 0);
  CHECK_STR (mk_err, "");
  CHECK_STR (mk_out, "mkdir: created directory 'a'\n"
             "mkdir: created directory 'a/b'\n"
             "mkdir: created directory 'a/b/c'\n");
  /* ancestors: defaultcon on the component (cwd is its parent) before it is
     made; the final component: restorecon on its last component after */
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "defaultcon H a 40000 exists=0\n"
               "defaultcon H b 40000 exists=0\n"
               "restorecon H c 0 exists=1\n");
  CHECK (IS_DIR ("a/b/c"));
}

TEST (selinux_Z_parents_existing_directory_is_relabeled)
{
  fk_reset ();
  fk.selinux = 1;
  make_dir ("e", 0755);
  CHECK_INT (MK ("-pZ", "e", "e/x/"), 0);
  CHECK_STR (mk_err, "");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "restorecon H e 0 exists=1\n"
               "defaultcon H e 40000 exists=1\n"
               "restorecon H x/ 0 exists=1\n");
}

TEST (selinux_Z_parents_failure_skips_restorecon)
{
  fk_reset ();
  fk.selinux = 1;
  write_file ("f", "", 0644);
  CHECK_INT (MK ("-pZ", "f/x", "f"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'f': Not a directory\n"
             "mkdir: cannot create directory 'f': File exists\n");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "defaultcon H f 40000 exists=1\n");
}

TEST (selinux_handle_open_failure_warns_and_continues)
{
  fk_reset ();
  fk.selinux = 1;
  fk.open_fails = true;
  fk.open_errno = ENOENT;
  CHECK_INT (MK ("-Z", "-p", "d/e"), 0);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context: No such file or directory\n");
  CHECK (IS_DIR ("d/e"));
  /* no handle: no defaultcon/restorecon */
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n");
  fk.open_errno = EACCES;
  CHECK_INT (MK ("--context", "x"), 0);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context: Permission denied\n");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n");
}

TEST (selinux_context_argument_sets_fscreatecon)
{
  fk_reset ();
  fk.selinux = 1;
  CHECK_INT (MK ("--context=u:r:t:s0", "d"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("d"));
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\n"
               "is_smack_enabled\nsetfscreatecon u:r:t:s0\n");
  /* an empty context is passed as is */
  CHECK_INT (MK ("--context=", "e"), 0);
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\n"
               "is_smack_enabled\nsetfscreatecon \n");
}

TEST (selinux_context_and_Z_together)
{
  fk_reset ();
  fk.selinux = 1;
  CHECK_INT (MK ("--context=ctx", "-Z", "d"), 0);
  CHECK_STR (mk_err, "");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\n"
               "is_smack_enabled\nis_selinux_enabled\nselabel_open 0 NULL 0\n"
               "is_smack_enabled\nsetfscreatecon ctx\n"
               "defaultcon H d 40000 exists=0\n");
}

TEST (selinux_fscreatecon_failure_is_fatal)
{
  fk_reset ();
  fk.selinux = 1;
  fk.setfs_ret = -1;
  fk.setfs_errno = EINVAL;
  CHECK_INT (MK ("-v", "--context=bad ctx", "d"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: failed to set default file creation context to "
             "'bad ctx': Invalid argument\n");
  CHECK (!exists ("d"));
}

TEST (selinux_query_error_counts_as_disabled)
{
  fk_reset ();
  fk.selinux = -1;
  CHECK_INT (MK ("-Z", "d"), 0);
  CHECK_STR (mk_err, "");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\n");
  CHECK_INT (MK ("--context=x", "e"), 0);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\n");
  fk.selinux = 0;
  CHECK_INT (MK ("--context=x", "f"), 0);
  CHECK_STR (mk_err, "mkdir: warning: ignoring --context; it requires an "
             "SELinux/SMACK-enabled kernel\n");
  CHECK_CALLS ("is_smack_enabled\nis_selinux_enabled\n");
}

TEST (smack_takes_precedence_over_selinux)
{
  fk_reset ();
  fk.smack = true;
  fk.selinux = 1;
  fk.smack_errno = EPERM;
  CHECK_INT (MK ("-Z", "--context=lbl", "d"), 1);
  CHECK_STR (mk_err, "mkdir: failed to set default file creation context "
             "to 'lbl': Operation not permitted\n");
  /* no is_selinux_enabled, selabel_open or setfscreatecon */
  CHECK_CALLS ("is_smack_enabled\nis_smack_enabled\nis_smack_enabled\n");
}

/* ---------- defaultcon / restorecon diagnostics ---------- */

TEST (process_dir_defaultcon_error_reported_and_ignored)
{
  fk_reset ();
  fk.selinux = 1;
  fk.dc_ret = -1;
  fk.dc_errno = EACCES;
  CHECK_INT (MK ("-Z", "-v", "d"), 0);
  CHECK_STR (mk_out, "mkdir: created directory 'd'\n");
  CHECK_STR (mk_err, "mkdir: failed to set default creation context for 'd': "
             "Permission denied\n");
  CHECK (IS_DIR ("d"));
  /* quoteaf quoting */
  CHECK_INT (MK ("-Z", "a b"), 0);
  CHECK_STR (mk_err, "mkdir: failed to set default creation context for 'a b': "
             "Permission denied\n");
}

TEST (process_dir_defaultcon_ignorable_errors_are_silent)
{
  fk_reset ();
  fk.selinux = 1;
  fk.dc_ret = -1;
  fk.dc_errno = ENOTSUP;
  CHECK_INT (MK ("-Z", "d"), 0);
  CHECK_STR (mk_err, "");
  fk.dc_errno = ENODATA;
  CHECK_INT (MK ("-Z", "e"), 0);
  CHECK_STR (mk_err, "");
  /* a failing defaultcon with errno left at 0 would print a bare message;
     only the return value and errno decide */
  fk.dc_ret = 0;
  fk.dc_errno = EACCES;
  CHECK_INT (MK ("-Z", "f"), 0);
  CHECK_STR (mk_err, "");
}

TEST (make_ancestor_defaultcon_error_names_prefix)
{
  fk_reset ();
  fk.selinux = 1;
  fk.dc_ret = -1;
  fk.dc_errno = EPERM;
  CHECK_INT (MK ("-pZ", "a/b/c"), 0);
  CHECK_STR (mk_err,
             "mkdir: failed to set default creation context for 'a': "
             "Operation not permitted\n"
             "mkdir: failed to set default creation context for 'a/b': "
             "Operation not permitted\n");
  CHECK (IS_DIR ("a/b/c"));
  fk.dc_errno = ENODATA;
  CHECK_INT (MK ("-pZ", "x/y"), 0);
  CHECK_STR (mk_err, "");
}

TEST (process_dir_restorecon_error_reported_and_ignored)
{
  fk_reset ();
  fk.selinux = 1;
  fk.rc_ret = false;
  fk.rc_errno = EPERM;
  CHECK_INT (MK ("-pZ", "a/b", "c"), 0);
  CHECK_STR (mk_err, "mkdir: failed to restore context for 'a/b': "
             "Operation not permitted\n"
             "mkdir: failed to restore context for 'c': "
             "Operation not permitted\n");
  CHECK (IS_DIR ("a/b") && IS_DIR ("c"));
  fk.rc_errno = ENOTSUP;
  CHECK_INT (MK ("-pZ", "d/e"), 0);
  CHECK_STR (mk_err, "");
  fk.rc_errno = ENODATA;
  CHECK_INT (MK ("-pZ", "f"), 0);
  CHECK_STR (mk_err, "");
}

/* ---------- direct calls ---------- */

TEST (make_ancestor_direct_with_handle)
{
  fk_reset ();
  struct mkdir_options o = default_options ();
  o.set_security_context = FK_HANDLE;
  fk.dc_ret = -1;
  fk.dc_errno = EIO;
  int saved = dup (2);
  capture (stderr, "/tmp/mkfake.err");
  setlocale (LC_ALL, "C");
  errno = 0;
  int r = make_ancestor ("p/q/comp", "comp", &o);
  fflush (stderr);
  dup2 (saved, 2);
  CHECK_INT (r, 0);
  CHECK (IS_DIR ("comp"));
  char *e = read_file ("/tmp/mkfake.err");
  CHECK_STR (e, "mkdir: failed to set default creation context for 'p/q/comp': "
             "Input/output error\n");
  free (e);
  unlink ("/tmp/mkfake.err");
  CHECK_CALLS ("defaultcon H comp 40000 exists=0\n");
  /* without a handle: no defaultcon at all */
  o.set_security_context = NULL;
  CHECK_INT (make_ancestor ("c2", "c2", &o), 0);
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
  char d[] = "a/b//";
  CHECK_INT (process_dir (d, &wd, &o), EXIT_SUCCESS);
  CHECK_CALLS ("defaultcon H a 40000 exists=0\nrestorecon H b// 0 exists=1\n");
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (IS_DIR ("a/b"));
  /* without -p: defaultcon on the whole operand, no restorecon */
  o.make_ancestor_function = NULL;
  char e[] = "a/c";
  CHECK_INT (process_dir (e, &wd, &o), EXIT_SUCCESS);
  CHECK_CALLS ("defaultcon H a/c 40000 exists=0\n");
  /* no handle: neither */
  o.set_security_context = NULL;
  o.make_ancestor_function = make_ancestor;
  char f[] = "f/g";
  CHECK_INT (process_dir (f, &wd, &o), EXIT_SUCCESS);
  CHECK_CALLS ("");
}
