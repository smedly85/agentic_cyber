/* Hidden dual of visible/unit/test_mkdir_helpers.c: announce_mkdir,
   make_ancestor and process_dir called directly with hand-built struct
   mkdir_options (stub SELinux build), with different names, umasks, modes
   and errors.  */
#define main mkdir_main
#include "mkdir.c"
#undef main
#include "unit.h"
#include "test_main_util.h"

SIGNATURE (announce_mkdir, void, char const *, void *);
SIGNATURE (make_ancestor, int, char const *, char const *, void *);
SIGNATURE (process_dir, int, char *, struct savewd *, void *);

static int dummy_handle;
#define DUMMY_HANDLE ((struct selabel_handle *) &dummy_handle)

/* Capture this process's stdout/stderr into files outside the working
   directory (some tests change it).  */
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
  dup2 (saved_out, 1);
  dup2 (saved_err, 2);
  unlink (cap_out);
  unlink (cap_err);
}

static char *
cwd_now (void)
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
  o.mode = 0700;
  start_capture ();
  announce_mkdir ("x/y", &o);
  announce_mkdir ("../z", &o);
  announce_mkdir ("/", &o);
  end_capture ();
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
}

TEST (announce_with_verbose_format)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = verbose_fmt;
  start_capture ();
  announce_mkdir ("top", &o);
  announce_mkdir ("p/q//", &o);
  announce_mkdir ("/srv/abs", &o);
  announce_mkdir ("./rel", &o);
  end_capture ();
  CHECK_STR (mk_out, "mkdir: created directory 'top'\n"
             "mkdir: created directory 'p/q//'\n"
             "mkdir: created directory '/srv/abs'\n"
             "mkdir: created directory './rel'\n");
  CHECK_STR (mk_err, "");
}

TEST (announce_quotes_for_the_shell)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = verbose_fmt;
  start_capture ();
  announce_mkdir ("x  y", &o);
  announce_mkdir ("don't", &o);
  announce_mkdir ("a\tb", &o);
  announce_mkdir ("*glob", &o);
  announce_mkdir ("semi;colon", &o);
  announce_mkdir ("two''q", &o);
  announce_mkdir ("\x02", &o);
  announce_mkdir ("back`tick", &o);
  announce_mkdir ("\"", &o);
  announce_mkdir ("--", &o);
  end_capture ();
  CHECK_STR (mk_out,
             "mkdir: created directory 'x  y'\n"
             "mkdir: created directory \"don't\"\n"
             "mkdir: created directory 'a'$'\\t''b'\n"
             "mkdir: created directory '*glob'\n"
             "mkdir: created directory 'semi;colon'\n"
             "mkdir: created directory \"two''q\"\n"
             "mkdir: created directory ''$'\\002'\n"
             "mkdir: created directory 'back`tick'\n"
             "mkdir: created directory '\"'\n"
             "mkdir: created directory '--'\n");
}

TEST (announce_uses_given_format_and_program_name)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = "new dir -> %s!";
  set_program_name ("/opt/x/mkd");
  start_capture ();
  announce_mkdir ("q", &o);
  announce_mkdir ("r s", &o);
  end_capture ();
  CHECK_STR (mk_out, "/opt/x/mkd: new dir -> 'q'!\n/opt/x/mkd: new dir -> 'r s'!\n");
  set_program_name ("mkdir");
}

TEST (announce_does_not_modify_options)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = verbose_fmt;
  o.mode = 02705;
  o.mode_bits = 07777;
  o.umask_ancestor = 0;
  o.umask_self = 077;
  struct mkdir_options copy = o;
  start_capture ();
  announce_mkdir ("dd", &o);
  announce_mkdir ("ee", &o);
  end_capture ();
  CHECK (memcmp (&o, &copy, sizeof o) == 0);
  int fd = open ("/dev/full", O_WRONLY);
  if (fd < 0)
    SKIP ("/dev/full not available");
  FILE *saved = stdout;
  stdout = fdopen (fd, "w");
  announce_mkdir ("ff", &o);
  CHECK (fflush (stdout) != 0);
  CHECK (ferror (stdout));
  stdout = saved;
}

/* ---------- make_ancestor ---------- */

TEST (make_ancestor_creates_component_returns_0)
{
  struct mkdir_options o = default_options ();
  o.umask_ancestor = 027;
  o.umask_self = 007;
  umask (o.umask_self);
  errno = 0;
  CHECK_INT (make_ancestor ("m/n/leaf", "leaf", &o), 0);
  CHECK (IS_DIR ("leaf"));
  CHECK (!exists ("m"));
  CHECK_INT (PERM ("leaf"), 0750);
  CHECK_INT (cur_umask (), 007);
}

TEST (make_ancestor_returns_1_when_not_readable)
{
  struct mkdir_options o = default_options ();
  o.umask_ancestor = 0444;
  o.umask_self = 0444;
  umask (0444);
  CHECK_INT (make_ancestor ("x", "x", &o), 1);
  CHECK_INT (PERM ("x"), 0333);
  o.umask_ancestor = 0577;
  o.umask_self = 077;
  umask (077);
  CHECK_INT (make_ancestor ("y", "y", &o), 1);
  CHECK_INT (PERM ("y"), 0200);
  CHECK_INT (cur_umask (), 077);
  chmod ("x", 0700);
  chmod ("y", 0700);
}

TEST (make_ancestor_same_umasks_leave_process_umask_alone)
{
  struct mkdir_options o = default_options ();
  o.umask_ancestor = o.umask_self = 077;
  umask (002);
  CHECK_INT (make_ancestor ("p", "p", &o), 0);
  CHECK_INT (PERM ("p"), 0775);
  CHECK_INT (cur_umask (), 002);
  umask (0750);
  CHECK_INT (make_ancestor ("q", "q", &o), 0);
  CHECK_INT (PERM ("q"), 0027);
  CHECK_INT (cur_umask (), 0750);
  chmod ("q", 0700);
}

TEST (make_ancestor_announces_full_dir)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = verbose_fmt;
  start_capture ();
  CHECK_INT (make_ancestor ("one/two/three/c4", "c4", &o), 0);
  CHECK_INT (make_ancestor ("again/c4", "c4", &o), -1);
  CHECK_INT (make_ancestor ("c5", "c5", &o), 0);
  end_capture ();
  CHECK_STR (mk_out, "mkdir: created directory 'one/two/three/c4'\n"
             "mkdir: created directory 'c5'\n");
  CHECK_STR (mk_err, "");
}

TEST (make_ancestor_failure_sets_errno)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = verbose_fmt;
  make_dir ("ed", 0700);
  write_file ("fl", "zz", 0600);
  start_capture ();
  errno = 0;
  CHECK_INT (make_ancestor ("ed", "ed", &o), -1);
  CHECK_ERRNO (EEXIST);
  errno = 0;
  CHECK_INT (make_ancestor ("ed/", "ed/", &o), -1);
  CHECK_ERRNO (EEXIST);
  errno = 0;
  CHECK_INT (make_ancestor ("fl", "fl", &o), -1);
  CHECK_ERRNO (EEXIST);
  errno = 0;
  CHECK_INT (make_ancestor ("gone/y", "gone/y", &o), -1);
  CHECK_ERRNO (ENOENT);
  errno = 0;
  CHECK_INT (make_ancestor ("fl/y", "fl/y", &o), -1);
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
  o.umask_ancestor = 007;
  o.umask_self = 077;
  umask (077);
  make_dir ("rdo", 0500);
  errno = 0;
  CHECK_INT (make_ancestor ("rdo/k", "rdo/k", &o), -1);
  CHECK_ERRNO (EACCES);
  CHECK_INT (cur_umask (), 077);
  write_file ("reg", "", 0600);
  errno = 0;
  CHECK_INT (make_ancestor ("reg", "reg", &o), -1);
  CHECK_ERRNO (EEXIST);
  CHECK_INT (cur_umask (), 077);
  errno = 0;
  CHECK_INT (make_ancestor ("reg/z", "reg/z", &o), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_INT (cur_umask (), 077);
}

TEST (make_ancestor_ignores_unsupported_context)
{
  struct mkdir_options o = default_options ();
  o.set_security_context = DUMMY_HANDLE;
  o.created_directory_format = verbose_fmt;
  start_capture ();
  CHECK_INT (make_ancestor ("base/anc", "anc", &o), 0);
  end_capture ();
  CHECK_STR (mk_err, "");
  CHECK_STR (mk_out, "mkdir: created directory 'base/anc'\n");
  CHECK (IS_DIR ("anc"));
}

TEST (make_ancestor_with_dangling_symlink)
{
  struct mkdir_options o = default_options ();
  CHECK (symlink ("tgt/sub", "lnk") == 0);
  errno = 0;
  CHECK_INT (make_ancestor ("lnk", "lnk", &o), -1);
  CHECK_ERRNO (EEXIST);
  CHECK (!exists ("tgt"));
}

/* ---------- process_dir ---------- */

TEST (process_dir_plain_success_and_failure)
{
  struct mkdir_options o = default_options ();
  struct savewd wd;
  savewd_init (&wd);
  umask (027);
  char d1[] = "pd";
  start_capture ();
  CHECK_INT (process_dir (d1, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (process_dir (d1, &wd, &o), EXIT_FAILURE);
  char d2[] = "nx/y/z";
  CHECK_INT (process_dir (d2, &wd, &o), EXIT_FAILURE);
  end_capture ();
  CHECK (IS_DIR ("pd"));
  CHECK_INT (PERM ("pd"), 0750);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: cannot create directory 'pd': File exists\n"
             "mkdir: cannot create directory 'nx/y/z': No such file or directory\n");
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (process_dir_uses_mode_from_options)
{
  struct mkdir_options o = default_options ();
  struct savewd wd;
  savewd_init (&wd);
  umask (0);
  o.mode = 0701;
  o.umask_self = o.umask_ancestor = 0;
  char d[] = "m1";
  CHECK_INT (process_dir (d, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (PERM ("m1"), 0701);
  o.mode = 04710;
  o.mode_bits = 07777;
  char e[] = "m2";
  CHECK_INT (process_dir (e, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (PERM ("m2"), 04710);
  umask (027);
  o.mode = 0777;
  o.mode_bits = 0;
  char f[] = "m3";
  CHECK_INT (process_dir (f, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (PERM ("m3"), 0750);
  o.mode = 0757;
  o.mode_bits = 07777;
  char g[] = "m4";
  CHECK_INT (process_dir (g, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (PERM ("m4"), 0757);
}

TEST (process_dir_verbose)
{
  struct mkdir_options o = default_options ();
  o.created_directory_format = verbose_fmt;
  struct savewd wd;
  savewd_init (&wd);
  char d[] = "vd";
  char e[] = "vd/sub";
  start_capture ();
  CHECK_INT (process_dir (d, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (process_dir (e, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (process_dir (d, &wd, &o), EXIT_FAILURE);
  end_capture ();
  CHECK_STR (mk_out, "mkdir: created directory 'vd'\n"
             "mkdir: created directory 'vd/sub'\n");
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
  char d[] = "x/y/z/w";
  start_capture ();
  CHECK_INT (process_dir (d, &wd, &o), EXIT_SUCCESS);
  end_capture ();
  CHECK_STR (d, "x/y/z/w");
  CHECK_STR (mk_out, "mkdir: created directory 'x'\n"
             "mkdir: created directory 'x/y'\n"
             "mkdir: created directory 'x/y/z'\n"
             "mkdir: created directory 'x/y/z/w'\n");
  char want[4200];
  snprintf (want, sizeof want, "%s/x/y/z", start);
  CHECK_STR (cwd_now (), want);
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK_STR (cwd_now (), start);
  savewd_finish (&wd);
  CHECK (IS_DIR ("x/y/z/w"));
}

TEST (process_dir_parents_existing)
{
  struct mkdir_options o = default_options ();
  o.make_ancestor_function = make_ancestor;
  o.created_directory_format = verbose_fmt;
  struct savewd wd;
  savewd_init (&wd);
  make_dir ("ex", 0750);
  char d[] = "ex";
  char e[] = "ex//";
  char f[] = "./ex";
  start_capture ();
  CHECK_INT (process_dir (d, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (process_dir (e, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (process_dir (f, &wd, &o), EXIT_SUCCESS);
  end_capture ();
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_INT (PERM ("ex"), 0750);
}

TEST (process_dir_parents_failure_leaves_failing_prefix)
{
  struct mkdir_options o = default_options ();
  o.make_ancestor_function = make_ancestor;
  struct savewd wd;
  savewd_init (&wd);
  make_dir ("ok", 0700);
  write_file ("ok/ff", "data", 0600);
  char d[] = "ok/ff/m/n";
  start_capture ();
  CHECK_INT (process_dir (d, &wd, &o), EXIT_FAILURE);
  end_capture ();
  CHECK_STR (mk_err, "mkdir: cannot create directory 'ok/ff': Not a directory\n");
  CHECK_STR (d, "ok/ff");
}

TEST (process_dir_absolute_ignores_savewd_error)
{
  struct mkdir_options o = default_options ();
  struct savewd wd;
  wd.state = ERROR_STATE;
  wd.val.errnum = EACCES;
  char abs[4200], cwd[4096];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (abs, sizeof abs, "%s/absd", cwd);
  char rel[] = "reld";
  char rel2[] = "./rel2";
  start_capture ();
  CHECK_INT (process_dir (rel, &wd, &o), EXIT_FAILURE);
  CHECK_INT (process_dir (abs, &wd, &o), EXIT_SUCCESS);
  CHECK_INT (process_dir (rel2, &wd, &o), EXIT_FAILURE);
  end_capture ();
  CHECK (IS_DIR ("absd"));
  CHECK (!exists ("reld") && !exists ("rel2"));
  CHECK_STR (mk_err, "mkdir: cannot create directory 'reld': Permission denied\n"
             "mkdir: cannot create directory './rel2': Permission denied\n");
}

TEST (process_dir_ignores_unsupported_context)
{
  struct mkdir_options o = default_options ();
  o.set_security_context = DUMMY_HANDLE;
  struct savewd wd;
  savewd_init (&wd);
  char d[] = "cx";
  start_capture ();
  CHECK_INT (process_dir (d, &wd, &o), EXIT_SUCCESS);
  o.make_ancestor_function = make_ancestor;
  char e[] = "cy/cz/cw";
  CHECK_INT (process_dir (e, &wd, &o), EXIT_SUCCESS);
  end_capture ();
  CHECK_STR (mk_err, "");
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (IS_DIR ("cx"));
  CHECK (IS_DIR ("cy/cz/cw"));
}

TEST (process_dir_parents_permission_denied)
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  struct mkdir_options o = default_options ();
  o.make_ancestor_function = make_ancestor;
  struct savewd wd;
  savewd_init (&wd);
  make_dir ("rx", 0500);
  char d[] = "rx/a/b/c";
  start_capture ();
  CHECK_INT (process_dir (d, &wd, &o), EXIT_FAILURE);
  end_capture ();
  CHECK_STR (mk_err, "mkdir: cannot create directory 'rx/a': Permission denied\n");
  CHECK_STR (d, "rx/a");
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK_INT (count_entries ("rx"), 0);
}
