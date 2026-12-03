/* dirchownmod.c (gnulib): dirchownmod with its chown and chmod calls
   wrapped at compile time (hidden dual of test_dirchownmod_inject.c).  The
   wrappers record which variant is called (fchown/lchown/chown,
   fchmod/lchmod/chmod) with which arguments; the chown family can pretend
   to succeed, which reaches the "indeterminate set-ID bits" logic without
   root.  The chmod family really runs.  */
#include <config.h>
#include <stdarg.h>
#include <sys/types.h>
#define fchown t_fchown
#define lchown t_lchown
#define chown t_chown
#define fchmod t_fchmod
#define lchmod t_lchmod
#define chmod t_chmod
#include "dirchownmod.c"
#undef fchown
#undef lchown
#undef chown
#undef fchmod
#undef lchmod
#undef chmod
int fchown (int, uid_t, gid_t);
int lchown (char const *, uid_t, gid_t);
int chown (char const *, uid_t, gid_t);
int fchmod (int, mode_t);
int lchmod (char const *, mode_t);
int chmod (char const *, mode_t);
#include "unit.h"
#include "test_mkdirp_util.h"

SIGNATURE (dirchownmod, int, int, char const *, mode_t, uid_t, gid_t, mode_t, mode_t);

#define KEEP ((mode_t) -1)
#define NOUID ((uid_t) -1)
#define NOGID ((gid_t) -1)

static char log_[1024];
static int fake_chown = 1;      /* 1: chown family returns 0 without acting */

static void
logf_ (char const *fmt, ...)
{
  va_list ap;
  va_start (ap, fmt);
  size_t n = strlen (log_);
  vsnprintf (log_ + n, sizeof log_ - n, fmt, ap);
  va_end (ap);
}

int t_fchown (int fd, uid_t o, gid_t g)
{ logf_ ("fchown(%d,%d);", (int) o, (int) g);
  return fake_chown ? 0 : fchown (fd, o, g); }
int t_lchown (char const *f, uid_t o, gid_t g)
{ logf_ ("lchown(%s,%d,%d);", f, (int) o, (int) g);
  return fake_chown ? 0 : lchown (f, o, g); }
int t_chown (char const *f, uid_t o, gid_t g)
{ logf_ ("chown(%s,%d,%d);", f, (int) o, (int) g);
  return fake_chown ? 0 : chown (f, o, g); }
int t_fchmod (int fd, mode_t m)
{ logf_ ("fchmod(%o);", (unsigned) m); return fchmod (fd, m); }
int t_lchmod (char const *f, mode_t m)
{ logf_ ("lchmod(%s,%o);", f, (unsigned) m); return lchmod (f, m); }
int t_chmod (char const *f, mode_t m)
{ logf_ ("chmod(%s,%o);", f, (unsigned) m); return chmod (f, m); }

/* dirchownmod on a fresh directory "sd" of mode DMODE (by name, existing),
   with a (pretend) group change; return the call log.  */
static char const *
run_owned (mode_t dmode, mode_t mode, mode_t mode_bits)
{
  rmdir ("sd");
  make_dir ("sd", dmode);
  log_[0] = '\0';
  CHECK_INT (dirchownmod (-1, "sd", KEEP, NOUID, getegid () + 7, mode, mode_bits), 0);
  return log_;
}

static char const *
expect (char const *fmt, ...)
{
  static char buf[512];
  va_list ap;
  va_start (ap, fmt);
  vsnprintf (buf, sizeof buf, fmt, ap);
  va_end (ap);
  return buf;
}

#define G ((int) getegid () + 7)

TEST (variant_by_descriptor)
{
  make_dir ("fd", 0750);
  int fd = open ("fd", O_RDONLY | O_DIRECTORY);
  log_[0] = '\0';
  CHECK_INT (dirchownmod (fd, "fd", KEEP, NOUID, 5150, 0705, 07777), 0);
  CHECK_STR (log_, "fchown(-1,5150);fchmod(705);");
  CHECK (!fd_open (fd));
  CHECK_INT (file_mode ("fd") & 07777, 0705);
}

TEST (variant_fresh_by_name)
{
  make_dir ("nd", 0700);
  log_[0] = '\0';
  CHECK_INT (dirchownmod (-1, "nd", 0700, 5151, NOGID, 0750, 07777), 0);
  CHECK_STR (log_, "lchown(nd,5151,-1);lchmod(nd,750);");
  CHECK_INT (file_mode ("nd") & 07777, 0750);
}

TEST (variant_existing_by_name)
{
  make_dir ("ed", 0750);
  log_[0] = '\0';
  CHECK_INT (dirchownmod (-1, "ed", KEEP, 5152, 5153, 0751, 07777), 0);
  CHECK_STR (log_, "chown(ed,5152,5153);chmod(ed,751);");
  CHECK_INT (file_mode ("ed") & 07777, 0751);
}

TEST (no_calls_when_nothing_changes)
{
  make_dir ("same", 0705);
  log_[0] = '\0';
  CHECK_INT (dirchownmod (-1, "same", 0705, geteuid (), getegid (), 0705, 07777), 0);
  CHECK_INT (dirchownmod (-1, "same", KEEP, NOUID, NOGID, 0705, 0777), 0);
  CHECK_INT (dirchownmod (-1, "same", KEEP, NOUID, NOGID, 07777, 0), 0);
  int fd = open ("same", O_RDONLY | O_DIRECTORY);
  CHECK_INT (dirchownmod (fd, "same", KEEP, geteuid (), NOGID, 0705, 07777), 0);
  CHECK_STR (log_, "");
}

TEST (failed_chown_skips_chmod)
{
  fake_chown = 0;
  need_non_root ();
  make_dir ("fc", 0750);
  log_[0] = '\0';
  errno = 0;
  CHECK_INT (dirchownmod (-1, "fc", 0750, geteuid () + 3, NOGID, 0700, 07777), -1);
  CHECK_ERRNO (EPERM);
  char want[128];
  snprintf (want, sizeof want, "lchown(fc,%d,-1);", (int) geteuid () + 3);
  CHECK_STR (log_, want);
  CHECK_INT (file_mode ("fc") & 07777, 0750);
  fake_chown = 1;
}

TEST (indeterminate_setgid_reapplied_after_chown)
{
  CHECK_STR (run_owned (02775, 02775, 07777),
             expect ("chown(sd,-1,%d);chmod(sd,2775);", G));
  CHECK_STR (run_owned (02711, 02000, 02000),
             expect ("chown(sd,-1,%d);chmod(sd,2711);", G));
}

TEST (indeterminate_setuid_reapplied_after_chown)
{
  CHECK_STR (run_owned (04711, 04000, 04000),
             expect ("chown(sd,-1,%d);chmod(sd,4711);", G));
  /* Both set-ID bits set, only S_ISUID managed: S_ISGID kept as it was.  */
  CHECK_STR (run_owned (06755, 04000, 04000),
             expect ("chown(sd,-1,%d);chmod(sd,6755);", G));
}

TEST (indeterminate_any_execute_bit_counts)
{
  /* Only the owner execute bit, then only group+other execute bits.  */
  CHECK_STR (run_owned (02740, 02740, 07777),
             expect ("chown(sd,-1,%d);chmod(sd,2740);", G));
  CHECK_STR (run_owned (02611, 02611, 07777),
             expect ("chown(sd,-1,%d);chmod(sd,2611);", G));
}

TEST (indeterminate_not_without_execute_bits)
{
  CHECK_STR (run_owned (02666, 02666, 07777),
             expect ("chown(sd,-1,%d);", G));
}

TEST (indeterminate_not_without_setid_bits)
{
  CHECK_STR (run_owned (0711, 0711, 07777),
             expect ("chown(sd,-1,%d);", G));
  CHECK_STR (run_owned (01711, 01711, 07777),
             expect ("chown(sd,-1,%d);", G));
}

TEST (indeterminate_bits_outside_mode_bits_ignored)
{
  CHECK_STR (run_owned (02711, 0711, 0777),
             expect ("chown(sd,-1,%d);", G));
  /* S_ISGID managed, but only S_ISUID is set: nothing indeterminate.  */
  CHECK_STR (run_owned (04755, 0, 02000),
             expect ("chown(sd,-1,%d);", G));
}

TEST (no_indeterminate_without_chown)
{
  make_dir ("sd", 04711);
  log_[0] = '\0';
  CHECK_INT (dirchownmod (-1, "sd", KEEP, NOUID, NOGID, 04711, 07777), 0);
  CHECK_INT (dirchownmod (-1, "sd", KEEP, NOUID, getegid (), 04711, 07777), 0);
  CHECK_STR (log_, "");
}
