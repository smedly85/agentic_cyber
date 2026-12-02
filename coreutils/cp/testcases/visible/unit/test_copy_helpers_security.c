/* copy.c SELinux helpers: set_process_security_ctx, set_file_security_ctx,
   restore_default_fscreatecon_or_die.  This cp is built without libselinux
   (gnulib stubs): every context operation fails with ENOTSUP, so these tests
   pin down the diagnostics and return values each option combination gives.  */
#include "copy.c"
#include "unit.h"

SIGNATURE (set_process_security_ctx, bool, char const *, char const *, mode_t,
           bool, const struct cp_options *);
SIGNATURE (set_file_security_ctx, bool, char const *, bool,
           const struct cp_options *);
SIGNATURE (restore_default_fscreatecon_or_die, void, void);

/* A non-null handle; the stubbed defaultcon/restorecon never dereference it. */
static int fake_handle_storage;
#define FAKE_HANDLE ((struct selabel_handle *) &fake_handle_storage)

static char *
err_text (void)
{
  fflush (stderr);
  return read_file ("err");
}

/* ============ set_process_security_ctx: --preserve=context ============ */

TEST (set_process_ctx_preserve_required_fails_loudly)
{
  write_file ("src", "", 0644);
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_security_context = true;
  x.require_preserve_context = true;      /* cp --preserve=context */
  x.data_copy_required = true;
  capture (stderr, "err");
  CHECK (!set_process_security_ctx ("src", "dst", 0644, true, &x));
  CHECK_ERRNO (ENOTSUP);
  CHECK_STR (err_text (),
             "cp: failed to get security context of 'src': Operation not supported\n");
  CHECK (!exists ("dst"));
}

TEST (set_process_ctx_preserve_attributes_only_reports_but_succeeds)
{
  write_file ("src file", "", 0644);
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_security_context = true;
  x.require_preserve_context = false;
  x.data_copy_required = false;           /* all_errors via --attributes-only */
  x.reduce_diagnostics = true;            /* ignored when all_errors */
  capture (stderr, "err");
  CHECK (set_process_security_ctx ("src file", "dst", 0644, false, &x));
  CHECK_STR (err_text (),
             "cp: failed to get security context of 'src file': "
             "Operation not supported\n");
}

TEST (set_process_ctx_preserve_some_errors_hides_enotsup)
{
  write_file ("src", "", 0644);
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_security_context = true;     /* cp --preserve=all (some_errors) */
  x.data_copy_required = true;
  x.reduce_diagnostics = false;
  capture (stderr, "err");
  CHECK (set_process_security_ctx ("src", "dst", 0644, true, &x));
  CHECK_ERRNO (ENOTSUP);
  CHECK_STR (err_text (), "");
}

TEST (set_process_ctx_preserve_reduced_diagnostics_silent)
{
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_security_context = true;     /* cp -a */
  x.data_copy_required = true;
  x.reduce_diagnostics = true;
  capture (stderr, "err");
  /* even a missing source: lgetfilecon_raw is the ENOTSUP stub */
  CHECK (set_process_security_ctx ("missing", "dst", 0, false, &x));
  CHECK_STR (err_text (), "");
}

TEST (set_process_ctx_preserve_required_missing_source)
{
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_security_context = true;
  x.require_preserve_context = true;
  x.data_copy_required = false;
  x.set_security_context = FAKE_HANDLE;   /* ignored: preserve wins */
  capture (stderr, "err");
  CHECK (!set_process_security_ctx ("missing", "dst", 0600, true, &x));
  CHECK_STR (err_text (),
             "cp: failed to get security context of 'missing': "
             "Operation not supported\n");
}

/* ============ set_process_security_ctx: -Z ============ */

TEST (set_process_ctx_set_context_new_dst_ignores_enotsup)
{
  struct cp_options x;
  cp_options_default (&x);
  x.set_security_context = FAKE_HANDLE;
  x.require_preserve_context = true;      /* irrelevant for -Z */
  capture (stderr, "err");
  errno = 0;
  CHECK (set_process_security_ctx ("src", "dst", 0644, true, &x));
  CHECK_ERRNO (ENOTSUP);                  /* defaultcon was attempted */
  CHECK_STR (err_text (), "");
  CHECK (!exists ("dst"));
}

TEST (set_process_ctx_set_context_existing_dst_skips_defaultcon)
{
  struct cp_options x;
  cp_options_default (&x);
  x.set_security_context = FAKE_HANDLE;
  capture (stderr, "err");
  errno = EXDEV;
  CHECK (set_process_security_ctx ("src", "dst", 0644, false, &x));
  CHECK_ERRNO (EXDEV);                    /* nothing called */
  CHECK_STR (err_text (), "");
}

TEST (set_process_ctx_no_context_options_is_noop)
{
  struct cp_options x;
  cp_options_default (&x);
  x.require_preserve_context = true;
  x.data_copy_required = false;
  capture (stderr, "err");
  capture (stdout, "out");
  errno = EXDEV;
  CHECK (set_process_security_ctx ("src", "dst", 0644, true, &x));
  CHECK (set_process_security_ctx ("src", "dst", 0644, false, &x));
  CHECK_ERRNO (EXDEV);
  CHECK_STR (err_text (), "");
  fflush (stdout);
  CHECK_STR (read_file ("out"), "");
}

TEST (set_process_ctx_does_not_modify_options)
{
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_security_context = true;
  x.data_copy_required = true;
  struct cp_options before = x;
  capture (stderr, "err");
  set_process_security_ctx ("a", "b", 0, true, &x);
  CHECK (memcmp (&before, &x, sizeof x) == 0);
}

/* ============ set_file_security_ctx ============ */

TEST (set_file_ctx_all_errors_reports)
{
  write_file ("dst", "x", 0644);
  struct cp_options x;
  cp_options_default (&x);
  x.data_copy_required = false;           /* all_errors */
  capture (stderr, "err");
  CHECK (!set_file_security_ctx ("dst", false, &x));
  CHECK_ERRNO (ENOTSUP);
  x.data_copy_required = true;
  x.require_preserve_context = true;      /* all_errors again */
  x.reduce_diagnostics = true;
  CHECK (!set_file_security_ctx ("a b", true, &x));
  CHECK_STR (err_text (),
             "cp: failed to set the security context of 'dst': "
             "Operation not supported\n"
             "cp: failed to set the security context of 'a b': "
             "Operation not supported\n");
  CHECK_STR (read_file ("dst"), "x");
  CHECK_INT (file_mode ("dst") & 07777, 0644);
}

TEST (set_file_ctx_some_errors_hides_enotsup)
{
  struct cp_options x;
  cp_options_default (&x);
  x.data_copy_required = true;
  x.reduce_diagnostics = false;
  x.set_security_context = FAKE_HANDLE;
  capture (stderr, "err");
  CHECK (!set_file_security_ctx ("dst", false, &x));
  CHECK (!set_file_security_ctx ("dst", true, &x));
  CHECK_ERRNO (ENOTSUP);
  CHECK_STR (err_text (), "");
}

TEST (set_file_ctx_reduced_diagnostics_silent)
{
  make_dir ("tree", 0755);
  struct cp_options x;
  cp_options_default (&x);
  x.data_copy_required = true;
  x.reduce_diagnostics = true;
  capture (stderr, "err");
  CHECK (!set_file_security_ctx ("tree", true, &x));
  CHECK_STR (err_text (), "");
  CHECK_INT (file_mode ("tree") & 07777, 0755);
}

/* ============ restore_default_fscreatecon_or_die ============ */

TEST (restore_default_fscreatecon_dies_without_selinux)
{
  capture (stderr, "err");
  CHECK_EXITS (EXIT_FAILURE, restore_default_fscreatecon_or_die ());
  CHECK_STR (err_text (),
             "cp: failed to restore the default file creation context: "
             "Operation not supported\n");
}

TEST (restore_default_fscreatecon_dies_every_time)
{
  capture (stderr, "err");
  CHECK_EXITS (EXIT_FAILURE, restore_default_fscreatecon_or_die ());
  CHECK_EXITS (EXIT_FAILURE, (errno = 0, restore_default_fscreatecon_or_die ()));
  CHECK_STR (err_text (),
             "cp: failed to restore the default file creation context: "
             "Operation not supported\n"
             "cp: failed to restore the default file creation context: "
             "Operation not supported\n");
}
