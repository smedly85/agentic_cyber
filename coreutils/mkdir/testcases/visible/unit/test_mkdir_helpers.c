/* mkdir.c: announce_mkdir, make_ancestor and process_dir called directly with
   hand-built struct mkdir_options (the stub SELinux build: defaultcon and
   restorecon fail with ENOTSUP, which is ignorable).  */
#define main mkdir_main
#include "mkdir.c"
#undef main
#include "unit.h"
#include "test_main_util.h"

SIGNATURE (announce_mkdir, void, char const *, void *);
SIGNATURE (make_ancestor, int, char const *, char const *, void *);
SIGNATURE (process_dir, int, char *, struct savewd *, void *);

/* An opaque non-null selabel handle (only its non-nullness is used).  */
static int dummy_handle;
#define DUMMY_HANDLE ((struct selabel_handle *) &dummy_handle)

/* Capture stdout and stderr of the test process itself into files (kept
   outside the working directory, which some tests change).  */
static char cap_out[64], cap_err[64];
static int saved_out = -1, saved_err = -1;
static void
start_capture (void)
{
  setlocale (LC_ALL, "C");
  if (saved_out < 0)
    {
      saved_out = dup (1);
      saved_err = dup (2);
    }
  mk_paths (cap_out, cap_err, sizeof cap_out);
  capture (stdout, cap_out);
  capture (stderr, cap_err);
}
/* Stop capturing: mk_out/mk_err get the text, and stdout/stderr are the
   runner's again.  */
static void
end_capture (void)
{
  fflush (stdout);
  fflush (stderr);
  free (mk_out);
  free (mk_err);
  mk_out = read_file (cap_out);
  mk_err = read_file (cap_err);
  if (!mk_out) mk_out = strdup ("");
  if (!mk_err) mk_err = strdup ("");
  /* back to the original streams (saved by the first start_capture) */
  dup2 (saved_out, 1);
  dup2 (saved_err, 2);
  unlink (cap_out);
  unlink (cap_err);
}

static char *
cwd_tail (void)
{
  static char buf[4096];
  if (!getcwd (buf, sizeof buf))
    return NULL;
  return buf;
}

/* ---------- announce_mkdir ---------- */

TEST (announce_without_format_prints_nothing)
{
  struct mkdir_options o = default_options ();
  start_capture ();
  announce_mkdir ("d", &o);
  announce_mkdir ("", &o);
  end_capture ();
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
}

TEST (announce_with_verbose_format)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = verbose_fmt;
  start_capture ();
  announce_mkdir ("d", &o);
  announce_mkdir ("a/b/", &o);
  announce_mkdir ("/abs/x", &o);
  end_capture ();
  CHECK_STR (mk_out, "mkdir: created directory 'd'\n"
             "mkdir: created directory 'a/b/'\n"
             "mkdir: created directory '/abs/x'\n");
  CHECK_STR (mk_err, "");
}

TEST (announce_quotes_for_the_shell)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = verbose_fmt;
  start_capture ();
  announce_mkdir ("a b", &o);
  announce_mkdir ("c'd", &o);
  announce_mkdir ("e\nf", &o);
  announce_mkdir ("", &o);
  announce_mkdir ("-x", &o);
  announce_mkdir ("~home", &o);
  announce_mkdir ("x\"y", &o);
  announce_mkdir ("'", &o);
  announce_mkdir ("\x01", &o);
  end_capture ();
  CHECK_STR (mk_out,
             "mkdir: created directory 'a b'\n"
             "mkdir: created directory \"c'd\"\n"
             "mkdir: created directory 'e'$'\\n''f'\n"
             "mkdir: created directory ''\n"
             "mkdir: created directory '-x'\n"
             "mkdir: created directory '~home'\n"
             "mkdir: created directory 'x\"y'\n"
             "mkdir: created directory \"'\"\n"
             "mkdir: created directory ''$'\\001'\n");
}

TEST (announce_uses_given_format_and_program_name)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = "made %s, ok";
  set_program_name ("/usr/bin/gmkdir");
  start_capture ();
  announce_mkdir ("d", &o);
  end_capture ();
  CHECK_STR (mk_out, "/usr/bin/gmkdir: made 'd', ok\n");
  set_program_name ("mkdir");
}

TEST (announce_does_not_modify_options)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = verbose_fmt;
  o.mode = 0712;
  struct mkdir_options copy = o;
  start_capture ();
  announce_mkdir ("d", &o);
  end_capture ();
  CHECK (memcmp (&o, &copy, sizeof o) == 0);
  /* and it writes to stdout even when stdout is full: errors stay in the
     stream for close_stdout */
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  FILE *saved = stdout;
  stdout = fdopen (fd, "w");
  announce_mkdir ("d", &o);
  CHECK (fflush (stdout) != 0);
  CHECK (ferror (stdout));
  stdout = saved;
}

/* ---------- make_ancestor ---------- */

TEST (make_ancestor_creates_component_returns_0)
{
  umask (0);
  struct mkdir_options o = default_options ();
  o.umask_ancestor = 022;
  o.umask_self = 077;
  umask (o.umask_self);
  errno = 0;
  CHECK_INT (make_ancestor ("x/y/a", "a", &o), 0);
  CHECK (IS_DIR ("a"));
  CHECK (!exists ("x"));
  /* created with S_IRWXUGO under umask_ancestor; umask back to umask_self */
  CHECK_INT (PERM ("a"), 0755);
  CHECK_INT (cur_umask (), 077);
}

TEST (make_ancestor_returns_1_when_not_readable)
{
  struct mkdir_options o = default_options ();
  o.umask_ancestor = 0400;
  o.umask_self = 0400;
  umask (0400);
  CHECK_INT (make_ancestor ("a", "a", &o), 1);
  CHECK_INT (PERM ("a"), 0377);
  o.umask_ancestor = 0477;
  o.umask_self = 022;
  umask (022);
  CHECK_INT (make_ancestor ("b", "b", &o), 1);
  CHECK_INT (PERM ("b"), 0300);
  CHECK_INT (cur_umask (), 022);
  chmod ("a", 0700);
  chmod ("b", 0700);
}

TEST (make_ancestor_same_umasks_leave_process_umask_alone)
{
  /* when umask_ancestor == umask_self, umask () is not called: the process
     umask (whatever it is) applies */
  struct mkdir_options o = default_options ();
  o.umask_ancestor = o.umask_self = 022;
  umask (0);
  CHECK_INT (make_ancestor ("a", "a", &o), 0);
  CHECK_INT (PERM ("a"), 0777);
  CHECK_INT (cur_umask (), 0);
  umask (070);
  CHECK_INT (make_ancestor ("b", "b", &o), 0);
  CHECK_INT (PERM ("b"), 0707);
  CHECK_INT (cur_umask (), 070);
}

TEST (make_ancestor_announces_full_dir)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = verbose_fmt;
  start_capture ();
  CHECK_INT (make_ancestor ("top/mid/c", "c", &o), 0);
  CHECK_INT (make_ancestor ("c", "c", &o), -1);
  end_capture ();
  CHECK_STR (mk_out, "mkdir: created directory 'top/mid/c'\n");
  CHECK_STR (mk_err, "");
}

TEST (make_ancestor_failure_sets_errno)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = verbose_fmt;
  make_dir ("e", 0755);
  write_file ("f", "", 0644);
  start_capture ();
  errno = 0;
  CHECK_INT (make_ancestor ("e", "e", &o), -1);
  CHECK_ERRNO (EEXIST);
  errno = 0;
  CHECK_INT (make_ancestor ("f", "f", &o), -1);
  CHECK_ERRNO (EEXIST);
  errno = 0;
  CHECK_INT (make_ancestor ("n/x", "n/x", &o), -1);
  CHECK_ERRNO (ENOENT);
  errno = 0;
  CHECK_INT (make_ancestor ("f/x", "f/x", &o), -1);
  CHECK_ERRNO (ENOTDIR);
  errno = 0;
  CHECK_INT (make_ancestor ("", "", &o), -1);
  CHECK_ERRNO (ENOENT);
  end_capture ();
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
}

TEST (make_ancestor_failure_preserves_errno_across_umask_restore)
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  struct mkdir_options o = default_options ();
  o.umask_ancestor = 0;
  o.umask_self = 027;
  umask (027);
  make_dir ("ro", 0555);
  errno = 0;
  CHECK_INT (make_ancestor ("ro/a", "ro/a", &o), -1);
  CHECK_ERRNO (EACCES);
  CHECK_INT (cur_umask (), 027);
  make_dir ("e", 0700);
  errno = 0;
  CHECK_INT (make_ancestor ("e", "e", &o), -1);
  CHECK_ERRNO (EEXIST);
  CHECK_INT (cur_umask (), 027);
}

TEST (make_ancestor_ignores_unsupported_context)
{
  /* stub defaultcon fails with ENOTSUP, which is ignorable: no diagnostic */
  struct mkdir_options o = default_options ();
  o.set_security_context = DUMMY_HANDLE;
  start_capture ();
  CHECK_INT (make_ancestor ("a", "a", &o), 0);
  end_capture ();
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("a"));
}

TEST (make_ancestor_with_dangling_symlink)
{
  struct mkdir_options o = default_options ();
  CHECK (symlink ("target", "l") == 0);
  errno = 0;
  CHECK_INT (make_ancestor ("l", "l", &o), -1);
  CHECK_ERRNO (EEXIST);
  CHECK (!exists ("target"));
}

/* ---------- process_dir ---------- */

TEST (process_dir_plain_success_and_failure)
{
  struct mkdir_options o = default_options ();
  struct savewd wd;
  savewd_init (&wd);
  umask (022);
  char d1[] = "d";
  start_capture ();
  CHECK_INT (process_dir (d1, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (process_dir (d1, &wd, &o), EXIT_FAILURE);
  char d2[] = "n/x";
  CHECK_INT (process_dir (d2, &wd, &o), EXIT_FAILURE);
  end_capture ();
  CHECK (IS_DIR ("d"));
  CHECK_INT (PERM ("d"), 0755);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'd': File exists\n"
             "mkdir: cannot create directory 'n/x': No such file or directory\n");
  /* without -p the working directory is never saved or changed */
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (process_dir_uses_mode_from_options)
{
  struct mkdir_options o = default_options ();
  struct savewd wd;
  savewd_init (&wd);
  umask (0);
  o.mode = 0710;
  o.umask_self = o.umask_ancestor = 0;
  char d[] = "d";
  CHECK_INT (process_dir (d, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (PERM ("d"), 0710);
  /* mode_bits with special bits: fixed with chmod after mkdir */
  o.mode = 02751;
  o.mode_bits = 07777;
  char e[] = "e";
  CHECK_INT (process_dir (e, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (PERM ("e"), 02751);
  /* the process umask still applies when mode_bits is 0 */
  umask (077);
  o.mode = 0777;
  o.mode_bits = 0;
  char f[] = "f";
  CHECK_INT (process_dir (f, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (PERM ("f"), 0700);
  /* ... and is overridden when mode_bits covers the permission bits */
  o.mode = 0775;
  o.mode_bits = 07777;
  char g[] = "g";
  CHECK_INT (process_dir (g, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (PERM ("g"), 0775);
}

TEST (process_dir_verbose)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = verbose_fmt;
  struct savewd wd;
  savewd_init (&wd);
  char d[] = "d";
  start_capture ();
  CHECK_INT (process_dir (d, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (process_dir (d, &wd, &o), EXIT_FAILURE);
  end_capture ();
  CHECK_STR (mk_out, "mkdir: created directory 'd'\n");
}

TEST (process_dir_parents_chdirs_and_restores_operand)
{
  struct mkdir_options o = default_options ();
  o.make_ancestor_function = make_ancestor;
  o.created_directory_format = verbose_fmt;
  struct savewd wd;
  savewd_init (&wd);
  char start[4096];
  CHECK (getcwd (start, sizeof start));
  char d[] = "a/b/c";
  start_capture ();
  CHECK_INT (process_dir (d, &wd, &o), EXIT_SUCCESS);
  end_capture ();
  /* the operand is edited in place while scanning, then restored */
  CHECK_STR (d, "a/b/c");
  CHECK_STR (mk_out, "mkdir: created directory 'a'\n"
             "mkdir: created directory 'a/b'\n"
             "mkdir: created directory 'a/b/c'\n");
  /* the working directory was saved and is now a/b */
  char want[4200];
  snprintf (want, sizeof want, "%s/a/b", start);
  CHECK_STR (cwd_tail (), want);
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK_STR (cwd_tail (), start);
  savewd_finish (&wd);
  CHECK (IS_DIR ("a/b/c"));
}

TEST (process_dir_parents_existing)
{
  struct mkdir_options o = default_options ();
  o.make_ancestor_function = make_ancestor;
  o.created_directory_format = verbose_fmt;
  struct savewd wd;
  savewd_init (&wd);
  make_dir ("a", 0700);
  char d[] = "a";
  char e[] = "a/";
  start_capture ();
  CHECK_INT (process_dir (d, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (process_dir (e, &wd, &o), EXIT_SUCCESS);
  end_capture ();
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_INT (PERM ("a"), 0700);
}

TEST (process_dir_parents_failure_leaves_failing_prefix)
{
  struct mkdir_options o = default_options ();
  o.make_ancestor_function = make_ancestor;
  struct savewd wd;
  savewd_init (&wd);
  write_file ("f", "", 0644);
  char d[] = "f/x/y";
  start_capture ();
  CHECK_INT (process_dir (d, &wd, &o), EXIT_FAILURE);
  end_capture ();
  /* the diagnostic names the prefix that failed; the operand stays cut */
  CHECK_STR (mk_err, "mkdir: cannot create directory 'f': Not a directory\n");
  CHECK_STR (d, "f");
}

TEST (process_dir_absolute_ignores_savewd_error)
{
  struct mkdir_options o = default_options ();
  struct savewd wd;
  wd.state = ERROR_STATE;
  wd.val.errnum = EMFILE;
  char abs[4200], cwd[4096];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (abs, sizeof abs, "%s/abs", cwd);
  char rel[] = "rel";
  start_capture ();
  CHECK_INT (process_dir (abs, &wd, &o), EXIT_SUCCESS);
  /* a relative name needs the saved working directory: it fails */
  CHECK_INT (process_dir (rel, &wd, &o), EXIT_FAILURE);
  end_capture ();
  CHECK (IS_DIR ("abs"));
  CHECK (!exists ("rel"));
  CHECK_STR (mk_err, "mkdir: cannot create directory 'rel': Too many open files\n");
}

TEST (process_dir_ignores_unsupported_context)
{
  /* stub defaultcon (no -p) and restorecon (-p) both fail with ENOTSUP */
  struct mkdir_options o = default_options ();
  o.set_security_context = DUMMY_HANDLE;
  struct savewd wd;
  savewd_init (&wd);
  char d[] = "d";
  start_capture ();
  CHECK_INT (process_dir (d, &wd, &o), EXIT_SUCCESS);
  o.make_ancestor_function = make_ancestor;
  char e[] = "e/f";
  CHECK_INT (process_dir (e, &wd, &o), EXIT_SUCCESS);
  end_capture ();
  CHECK_STR (mk_err, "");
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (IS_DIR ("d"));
  CHECK (IS_DIR ("e/f"));
}

TEST (process_dir_parents_permission_denied)
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  struct mkdir_options o = default_options ();
  o.make_ancestor_function = make_ancestor;
  struct savewd wd;
  savewd_init (&wd);
  make_dir ("ro", 0555);
  char d[] = "ro/x/y";
  start_capture ();
  CHECK_INT (process_dir (d, &wd, &o), EXIT_FAILURE);
  end_capture ();
  CHECK_STR (mk_err, "mkdir: cannot create directory 'ro/x': Permission denied\n");
  CHECK_STR (d, "ro/x");
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK_INT (count_entries ("ro"), 0);
}
