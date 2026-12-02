/* mv.c with SELinux enabled, via recording fakes: the selinux_enabled
   branches of cp_option_init (preserve_security_context) and of mv_main's
   -Z/--context (selabel_open, its failure warning).

   This mv is built without libselinux: gnulib's <selinux/selinux.h> and
   <selinux/label.h> provide stubs (is_selinux_enabled () is the constant 0,
   selabel_open fails with ENOTSUP), so test_mv_flags.c only reaches the
   disabled path.  Both headers are include-guarded, so including them here
   first and then renaming the calls with macros makes mv.c's call sites use
   the fakes below, as mkdir's test_mkdir_sefake.c does.  copy.o is the real
   one, built against the stubs, so what it does with the handle (restorecon,
   defaultcon) is the stub behaviour.  mv's source is not modified.  */
#include <config.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <selinux/selinux.h>
#include <selinux/label.h>

/* ---- fakes ---- */
static struct
{
  int selinux;                  /* is_selinux_enabled () */
  bool open_fails;              /* selabel_open returns NULL ... */
  int open_errno;               /* ... with this errno */
  bool log_copy;                /* log each copy () call's SELinux options */
} fk;

static int fk_handle_storage;
#define FK_HANDLE ((struct selabel_handle *) &fk_handle_storage)

/* Every fake call appends a line to this file (absolute path, so it works
   in forked children).  */
static char fk_log[64];

static void
fk_note (char const *fmt, ...)
{
  int saved = errno;
  char line[256];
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

static int
fake_is_selinux_enabled (void)
{
  fk_note ("is_selinux_enabled\n");
  return fk.selinux;
}

static struct selabel_handle *
fake_selabel_open (int backend, struct selinux_opt *opts, unsigned nopts)
{
  fk_note ("selabel_open %d %s %u\n", backend, opts ? "opts" : "NULL", nopts);
  if (fk.open_fails)
    {
      errno = fk.open_errno;
      return NULL;
    }
  return FK_HANDLE;
}

#undef is_selinux_enabled
#define is_selinux_enabled() fake_is_selinux_enabled ()
#define selabel_open fake_selabel_open
/* copy () is renamed as well, so the options main hands to the copy layer
   (SELinux, last_file) can be logged (fk.log_copy); the fake calls the
   real copy.  */
#define copy fake_copy

#define main mv_main
#include "mv.c"
#undef main
#undef copy
#include "unit.h"
#include "test_mv_util.h"

/* the real one (copy.o) */
extern bool copy (char const *, char const *, int, char const *, int,
                  const struct cp_options *, bool *, bool *);

bool
fake_copy (char const *src_name, char const *dst_name, int dst_dirfd,
           char const *dst_relname, int nonexistent_dst,
           const struct cp_options *options, bool *copy_into_self,
           bool *rename_succeeded)
{
  if (fk.log_copy)
    fk_note ("copy %s preserve=%d set=%s last=%d\n", src_name,
             (int) options->preserve_security_context,
             (options->set_security_context == FK_HANDLE ? "handle"
              : options->set_security_context ? "other" : "NULL"),
             (int) options->last_file);
  return copy (src_name, dst_name, dst_dirfd, dst_relname, nonexistent_dst,
               options, copy_into_self, rename_succeeded);
}

SIGNATURE (cp_option_init, void, struct cp_options *);
SIGNATURE (mv_main, int, int, char **);

static void
fk_reset (void)
{
  snprintf (fk_log, sizeof fk_log, "/tmp/mvfake-%d.log", (int) getpid ());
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

/* ---------- cp_option_init ---------- */

TEST (sefake_cp_option_init_preserves_context_when_enabled)
{
  fk_reset ();
  fk.selinux = 1;
  struct cp_options x;
  memset (&x, 0xA5, sizeof x);
  cp_option_init (&x);
  CHECK_INT (x.preserve_security_context, true);
  CHECK (x.set_security_context == NULL);
  CHECK_INT (x.require_preserve_context, false);
  CHECK_CALLS ("is_selinux_enabled\n");
  /* is_selinux_enabled () < 0 (an error) counts as disabled */
  fk.selinux = -1;
  cp_option_init (&x);
  CHECK_INT (x.preserve_security_context, false);
  fk.selinux = 0;
  cp_option_init (&x);
  CHECK_INT (x.preserve_security_context, false);
  /* the other fields do not depend on it */
  CHECK_INT (x.move_mode, true);
  CHECK_INT (x.preserve_xattr, true);
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n");
}

/* ---------- main: -Z / --context ---------- */

TEST (sefake_main_queries_selinux_once_each)
{
  fk_reset ();
  fk.selinux = 1;
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("b", "A");
  /* main's own query, then cp_option_init's; no handle without -Z */
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n");
}

TEST (sefake_Z_opens_label_handle)
{
  fk_reset ();
  fk.selinux = 1;
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("-Z", "-v", "a", "b"), 0);
  CHECK_STR (mv_out, "renamed 'a' -> 'b'\n");
  CHECK_FILE ("b", "A");
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n"
               "selabel_open 0 NULL 0\n");
  /* copy.c then relabels the renamed file through the (stub) restorecon;
     ENOTSUP is ignorable, so nothing is reported */
  CHECK_STR (mv_err, "");
  /* each -Z opens another handle */
  CHECK_INT (MV ("--context", "-Z", "b", "c"), 0);
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n"
               "selabel_open 0 NULL 0\nselabel_open 0 NULL 0\n");
  CHECK_FILE ("c", "A");
}

TEST (sefake_Z_handle_failure_warns_and_continues)
{
  fk_reset ();
  fk.selinux = 1;
  fk.open_fails = true;
  fk.open_errno = EACCES;
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("-Z", "a", "b"), 0);
  CHECK_STR (mv_err, "mv: warning: ignoring --context: Permission denied\n");
  CHECK_FILE ("b", "A");
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n"
               "selabel_open 0 NULL 0\n");
  /* warned once per -Z, at parse time: even when the move then fails */
  fk.open_errno = ENOENT;
  CHECK_INT (MV ("-Z", "--context", "nosuch", "c"), 1);
  CHECK_STR (mv_err, "mv: warning: ignoring --context: No such file or directory\n"
             "mv: warning: ignoring --context: No such file or directory\n"
             "mv: cannot stat 'nosuch': No such file or directory\n");
  /* and before the operand checks */
  CHECK_INT (MV ("-Z"), 1);
  CHECK_STR (mv_err, "mv: warning: ignoring --context: No such file or directory\n"
             "mv: missing file operand\n" TRY);
}

TEST (sefake_Z_disabled_skips_selabel_open)
{
  fk_reset ();
  fk.selinux = 0;
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("-Z", "a", "b"), 0);
  CHECK_STR (mv_err, "");
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n");
  /* an error from is_selinux_enabled is "disabled" too */
  fk.selinux = -1;
  CHECK_INT (MV ("-Z", "b", "c"), 0);
  CHECK_STR (mv_err, "");
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n");
}

TEST (sefake_enabled_cross_device_move)
{
  /* preserve_security_context is set: copy.c asks the (stub)
     lgetfilecon_raw, which fails with ENOTSUP, an "unsupported" error mv
     does not report */
  fk_reset ();
  fk.selinux = 1;
  shm_dir ();
  write_file (shm ("s"), "S", 0640);
  int rc = MV (shm ("s"), "d");
  bool gone = !exists (shm ("s"));
  write_file (shm ("t"), "T", 0644);
  int rc2 = MV ("-Z", shm ("t"), "e");
  shm_cleanup ();
  CHECK_INT (rc, 0);
  CHECK (gone);
  CHECK_FILE ("d", "S");
  CHECK_INT (PERM ("d"), 0640);
  CHECK_INT (rc2, 0);
  CHECK_STR (mv_err, "");
  CHECK_FILE ("e", "T");
}

/* What main hands to the copy layer: with SELinux enabled, the context is
   preserved unless -Z asks for the default context, in which case the
   label handle replaces preservation; a failed selabel_open leaves neither.
   Disabled, neither is set and -Z changes nothing.  */
TEST (sefake_Z_options_reach_copy)
{
  fk_reset ();
  fk.log_copy = true;
  fk.selinux = 1;
  write_file ("a", "A", 0644);
  CHECK_INT (MV ("a", "b"), 0);
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n"
               "copy a preserve=1 set=NULL last=1\n");
  CHECK_INT (MV ("-Z", "b", "c"), 0);
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n"
               "selabel_open 0 NULL 0\n"
               "copy b preserve=0 set=handle last=1\n");
  fk.open_fails = true;
  fk.open_errno = ENOTSUP;
  CHECK_INT (MV ("--context", "c", "d"), 0);
  CHECK_STR (mv_err, "mv: warning: ignoring --context: Operation not supported\n");
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n"
               "selabel_open 0 NULL 0\n"
               "copy c preserve=0 set=NULL last=1\n");
  fk.selinux = 0;
  CHECK_INT (MV ("-Z", "d", "e"), 0);
  CHECK_STR (mv_err, "");
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n"
               "copy d preserve=0 set=NULL last=1\n");
  CHECK_FILE ("e", "A");
}

/* x.last_file is set for the last operand only: copy () then skips the
   lstat and the dest_info record that guard later operands against
   overwriting a just-moved file.  It has no other visible effect, so it is
   checked here, on the options main hands to copy ().  */
TEST (sefake_last_file_marks_only_the_last_operand)
{
  fk_reset ();
  fk.log_copy = true;
  fk.selinux = 0;
  write_file ("a", "A", 0644);
  write_file ("b", "B", 0644);
  write_file ("c", "C", 0644);
  make_dir ("d", 0755);
  CHECK_INT (MV ("a", "b", "c", "d"), 0);
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n"
               "copy a preserve=0 set=NULL last=0\n"
               "copy b preserve=0 set=NULL last=0\n"
               "copy c preserve=0 set=NULL last=1\n");
  /* one source into a directory, -t, and a plain rename */
  CHECK_INT (MV ("d/a", "."), 0);
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n"
               "copy d/a preserve=0 set=NULL last=1\n");
  CHECK_INT (MV ("-t", ".", "d/b", "d/c"), 0);
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n"
               "copy d/b preserve=0 set=NULL last=0\n"
               "copy d/c preserve=0 set=NULL last=1\n");
  CHECK_INT (MV ("a", "z"), 0);
  CHECK_CALLS ("is_selinux_enabled\nis_selinux_enabled\n"
               "copy a preserve=0 set=NULL last=1\n");
  CHECK_FILE ("z", "A");
  CHECK_FILE ("b", "B");
  CHECK_FILE ("c", "C");
}
