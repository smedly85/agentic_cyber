/* copy.c SELinux helpers with the libselinux calls replaced by recording
   fakes: set_process_security_ctx, set_file_security_ctx,
   restore_default_fscreatecon_or_die.

   This cp is built without libselinux: gnulib's <selinux/selinux.h> and
   cp's "selinux.h" define inline stubs that always fail with ENOTSUP, so
   test_copy_helpers_security.c can only reach the "unsupported" paths.
   Both headers are include-guarded, so including them here first and then
   renaming the calls with macros makes copy.c's call sites use the fakes
   below.  That reaches the success branches and the non-ENOTSUP
   diagnostics.  cp's source is not modified.  */
#include <config.h>
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include "attribute.h"
#include <selinux/selinux.h>
#include "selinux.h"

/* ---- fakes ---- */
static struct
{
  /* configured results */
  int lget_ret, lget_errno;
  int setfs_raw_ret, setfs_raw_errno;
  int setfs_ret, setfs_errno;
  bool restorecon_ret;
  int restorecon_errno;
  int defaultcon_ret, defaultcon_errno;
  /* recorded calls */
  int lget_calls, setfs_raw_calls, freecon_calls, setfs_calls;
  int restorecon_calls, defaultcon_calls;
  char lget_file[256];
  char *lget_con;                       /* what lgetfilecon_raw handed out */
  char setfs_raw_arg[256];
  char const *setfs_arg;
  char *freecon_arg;
  struct selabel_handle *rc_handle, *dc_handle;
  char rc_path[256], dc_path[256];
  bool rc_recurse;
  mode_t dc_mode;
} fk;

static int
fake_lgetfilecon_raw (char const *file, char **con)
{
  fk.lget_calls++;
  strncpy (fk.lget_file, file, sizeof fk.lget_file - 1);
  if (fk.lget_ret < 0)
    {
      errno = fk.lget_errno;
      return -1;
    }
  *con = fk.lget_con = strdup ("u:r:src_t:s0");
  return fk.lget_ret;
}

static int
fake_setfscreatecon_raw (char const *con)
{
  fk.setfs_raw_calls++;
  strncpy (fk.setfs_raw_arg, con ? con : "(null)", sizeof fk.setfs_raw_arg - 1);
  if (fk.setfs_raw_ret < 0)
    errno = fk.setfs_raw_errno;
  return fk.setfs_raw_ret;
}

static int
fake_setfscreatecon (char const *con)
{
  fk.setfs_calls++;
  fk.setfs_arg = con;
  if (fk.setfs_ret != 0)
    errno = fk.setfs_errno;
  return fk.setfs_ret;
}

static void
fake_freecon (char *con)
{
  fk.freecon_calls++;
  fk.freecon_arg = con;
}

static bool
fake_restorecon (struct selabel_handle *h, char const *path, bool recurse)
{
  fk.restorecon_calls++;
  fk.rc_handle = h;
  strncpy (fk.rc_path, path, sizeof fk.rc_path - 1);
  fk.rc_recurse = recurse;
  if (!fk.restorecon_ret)
    errno = fk.restorecon_errno;
  return fk.restorecon_ret;
}

static int
fake_defaultcon (struct selabel_handle *h, char const *path, mode_t mode)
{
  fk.defaultcon_calls++;
  fk.dc_handle = h;
  strncpy (fk.dc_path, path, sizeof fk.dc_path - 1);
  fk.dc_mode = mode;
  if (fk.defaultcon_ret < 0)
    errno = fk.defaultcon_errno;
  return fk.defaultcon_ret;
}

#define lgetfilecon_raw fake_lgetfilecon_raw
#define setfscreatecon_raw fake_setfscreatecon_raw
#define setfscreatecon fake_setfscreatecon
#define freecon fake_freecon
#define restorecon fake_restorecon
#define defaultcon fake_defaultcon

#include "copy.c"
#include "unit.h"

SIGNATURE (set_process_security_ctx, bool, char const *, char const *, mode_t,
           bool, const struct cp_options *);
SIGNATURE (set_file_security_ctx, bool, char const *, bool,
           const struct cp_options *);
SIGNATURE (restore_default_fscreatecon_or_die, void, void);

static int handle_storage;
#define HANDLE ((struct selabel_handle *) &handle_storage)

static char *
err_text (void)
{
  fflush (stderr);
  return read_file ("err");
}

/* cp --preserve=context style options: SOME_ERRORS unless overridden. */
static struct cp_options
preserve_opts (void)
{
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_security_context = true;
  x.data_copy_required = true;
  return x;
}

/* ============ set_process_security_ctx: --preserve=context ============ */

TEST (sefake_preserve_success_sets_and_frees_context)
{
  struct cp_options x = preserve_opts ();
  x.require_preserve_context = true;
  x.set_security_context = HANDLE;      /* ignored: preserve wins */
  capture (stderr, "err");
  errno = EXDEV;
  CHECK (set_process_security_ctx ("the src", "dst", 0644, true, &x));
  CHECK_INT (fk.lget_calls, 1);
  CHECK_STR (fk.lget_file, "the src");
  CHECK_INT (fk.setfs_raw_calls, 1);
  CHECK_STR (fk.setfs_raw_arg, "u:r:src_t:s0");
  CHECK_INT (fk.freecon_calls, 1);
  CHECK (fk.freecon_arg == fk.lget_con);
  CHECK_INT (fk.defaultcon_calls, 0);
  CHECK_INT (fk.restorecon_calls, 0);
  CHECK_STR (err_text (), "");
}

TEST (sefake_preserve_setfscreatecon_fails_required)
{
  struct cp_options x = preserve_opts ();
  x.require_preserve_context = true;    /* all_errors, and fatal */
  fk.setfs_raw_ret = -1;
  fk.setfs_raw_errno = EINVAL;
  capture (stderr, "err");
  CHECK (!set_process_security_ctx ("src", "dst", 0644, true, &x));
  CHECK_ERRNO (EINVAL);
  CHECK_INT (fk.freecon_calls, 1);      /* freed on the early return too */
  CHECK (fk.freecon_arg == fk.lget_con);
  CHECK_STR (err_text (),
             "cp: failed to set default file creation context to "
             "'u:r:src_t:s0': Invalid argument\n");
}

TEST (sefake_preserve_setfscreatecon_fails_all_errors_not_required)
{
  struct cp_options x = preserve_opts ();
  x.data_copy_required = false;         /* all_errors (--attributes-only) */
  x.reduce_diagnostics = true;          /* ignored with all_errors */
  fk.setfs_raw_ret = -1;
  fk.setfs_raw_errno = ENOTSUP;         /* reported even when unsupported */
  capture (stderr, "err");
  CHECK (set_process_security_ctx ("src", "dst", 0644, true, &x));
  CHECK_INT (fk.freecon_calls, 1);
  CHECK_STR (err_text (),
             "cp: failed to set default file creation context to "
             "'u:r:src_t:s0': Operation not supported\n");
}

TEST (sefake_preserve_setfscreatecon_fails_some_errors)
{
  struct cp_options x = preserve_opts ();  /* some_errors */
  fk.setfs_raw_ret = -1;
  capture (stderr, "err");
  fk.setfs_raw_errno = ENOTSUP;         /* unsupported: silent */
  CHECK (set_process_security_ctx ("src", "dst", 0644, true, &x));
  fk.setfs_raw_errno = ENODATA;         /* also counted as unsupported */
  CHECK (set_process_security_ctx ("src", "dst", 0644, true, &x));
  fk.setfs_raw_errno = EACCES;          /* a real error: reported */
  CHECK (set_process_security_ctx ("src", "dst", 0644, true, &x));
  x.reduce_diagnostics = true;          /* cp -a: silent */
  CHECK (set_process_security_ctx ("src", "dst", 0644, true, &x));
  CHECK_INT (fk.freecon_calls, 4);
  CHECK_INT (fk.setfs_raw_calls, 4);
  CHECK_STR (err_text (),
             "cp: failed to set default file creation context to "
             "'u:r:src_t:s0': Permission denied\n");
}

TEST (sefake_preserve_getfilecon_fails_some_errors)
{
  struct cp_options x = preserve_opts ();  /* some_errors */
  fk.lget_ret = -1;
  capture (stderr, "err");
  fk.lget_errno = ENODATA;              /* no context: silent */
  CHECK (set_process_security_ctx ("src", "dst", 0644, true, &x));
  fk.lget_errno = EACCES;
  CHECK (set_process_security_ctx ("s r c", "dst", 0644, true, &x));
  CHECK_ERRNO (EACCES);
  x.reduce_diagnostics = true;          /* silent */
  CHECK (set_process_security_ctx ("src", "dst", 0644, true, &x));
  CHECK_INT (fk.setfs_raw_calls, 0);
  CHECK_INT (fk.freecon_calls, 0);      /* nothing to free */
  CHECK_STR (err_text (),
             "cp: failed to get security context of 's r c': "
             "Permission denied\n");
}

TEST (sefake_preserve_getfilecon_fails_required)
{
  struct cp_options x = preserve_opts ();
  x.require_preserve_context = true;
  fk.lget_ret = -1;
  fk.lget_errno = EIO;
  capture (stderr, "err");
  CHECK (!set_process_security_ctx ("src", "dst", 0644, true, &x));
  CHECK_INT (fk.setfs_raw_calls, 0);
  CHECK_STR (err_text (),
             "cp: failed to get security context of 'src': "
             "Input/output error\n");
}

/* ============ set_process_security_ctx: -Z ============ */

TEST (sefake_set_context_calls_defaultcon_for_new_dst)
{
  struct cp_options x;
  cp_options_default (&x);
  x.set_security_context = HANDLE;
  capture (stderr, "err");
  CHECK (set_process_security_ctx ("src", "d/new", 0750, true, &x));
  CHECK_INT (fk.defaultcon_calls, 1);
  CHECK (fk.dc_handle == HANDLE);
  CHECK_STR (fk.dc_path, "d/new");      /* the destination, not the source */
  CHECK_INT (fk.dc_mode, 0750);
  CHECK_INT (fk.lget_calls, 0);
  /* not a new destination: defaultcon is not called */
  CHECK (set_process_security_ctx ("src", "d/new", 0750, false, &x));
  CHECK_INT (fk.defaultcon_calls, 1);
  CHECK_STR (err_text (), "");
}

TEST (sefake_set_context_defaultcon_error_reported_but_succeeds)
{
  struct cp_options x;
  cp_options_default (&x);
  x.set_security_context = HANDLE;
  x.require_preserve_context = true;    /* irrelevant for -Z */
  fk.defaultcon_ret = -1;
  capture (stderr, "err");
  fk.defaultcon_errno = ENODATA;        /* ignorable */
  CHECK (set_process_security_ctx ("src", "dst", 0, true, &x));
  fk.defaultcon_errno = ENOTSUP;        /* ignorable */
  CHECK (set_process_security_ctx ("src", "dst", 0, true, &x));
  fk.defaultcon_errno = EACCES;
  CHECK (set_process_security_ctx ("src", "a dst", 0, true, &x));
  CHECK_INT (fk.defaultcon_calls, 3);
  CHECK_STR (err_text (),
             "cp: failed to set default file creation context for 'a dst': "
             "Permission denied\n");
}

/* ============ set_file_security_ctx ============ */

TEST (sefake_set_file_ctx_success_passes_arguments)
{
  struct cp_options x;
  cp_options_default (&x);
  x.set_security_context = HANDLE;
  fk.restorecon_ret = true;
  capture (stderr, "err");
  CHECK (set_file_security_ctx ("some/dst", true, &x));
  CHECK_INT (fk.restorecon_calls, 1);
  CHECK (fk.rc_handle == HANDLE);
  CHECK_STR (fk.rc_path, "some/dst");
  CHECK (fk.rc_recurse);
  x.set_security_context = NULL;        /* restore to the process default */
  CHECK (set_file_security_ctx ("other", false, &x));
  CHECK (fk.rc_handle == NULL);
  CHECK_STR (fk.rc_path, "other");
  CHECK (!fk.rc_recurse);
  CHECK_STR (err_text (), "");
}

TEST (sefake_set_file_ctx_failure_diagnostics)
{
  struct cp_options x;
  cp_options_default (&x);
  x.data_copy_required = true;          /* some_errors */
  fk.restorecon_ret = false;
  capture (stderr, "err");
  fk.restorecon_errno = ENOTSUP;        /* unsupported: silent */
  CHECK (!set_file_security_ctx ("a", false, &x));
  fk.restorecon_errno = ENODATA;
  CHECK (!set_file_security_ctx ("b", false, &x));
  fk.restorecon_errno = EACCES;         /* reported */
  CHECK (!set_file_security_ctx ("c", false, &x));
  x.reduce_diagnostics = true;          /* silent */
  CHECK (!set_file_security_ctx ("d", false, &x));
  x.require_preserve_context = true;    /* all_errors: even ENOTSUP */
  fk.restorecon_errno = ENOTSUP;
  CHECK (!set_file_security_ctx ("e", false, &x));
  CHECK_INT (fk.restorecon_calls, 5);
  CHECK_STR (err_text (),
             "cp: failed to set the security context of 'c': "
             "Permission denied\n"
             "cp: failed to set the security context of 'e': "
             "Operation not supported\n");
}

/* ============ restore_default_fscreatecon_or_die ============ */

TEST (sefake_restore_default_fscreatecon_success_returns)
{
  capture (stderr, "err");
  capture (stdout, "out");
  errno = EXDEV;
  restore_default_fscreatecon_or_die ();
  CHECK_INT (fk.setfs_calls, 1);
  CHECK (fk.setfs_arg == NULL);
  CHECK_ERRNO (EXDEV);
  fflush (stdout);
  CHECK_STR (err_text (), "");
  CHECK_STR (read_file ("out"), "");
}

TEST (sefake_restore_default_fscreatecon_failure_exits)
{
  fk.setfs_ret = -1;
  fk.setfs_errno = EACCES;
  capture (stderr, "err");
  CHECK_EXITS (EXIT_FAILURE, restore_default_fscreatecon_or_die ());
  CHECK_STR (err_text (),
             "cp: failed to restore the default file creation context: "
             "Permission denied\n");
}
