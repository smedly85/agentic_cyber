/* dirchownmod.c (gnulib): dirchownmod with its chown and chmod calls
   wrapped at compile time (this test TU only).  The wrappers record which
   variant is called (fchown/lchown/chown, fchmod/lchmod/chmod) with which
   arguments; the chown family can pretend to succeed, which reaches the
   "indeterminate set-ID bits" logic (a successful chown of a searchable
   directory may clear S_ISUID/S_ISGID, so they are re-applied) without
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

/* Call log: "fchown(-1,5);chmod(d,2755);" etc.  A descriptor is logged as
   "fd".  */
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

/* dirchownmod on a fresh directory "d" of mode DMODE (by name, existing),
   with a (pretend) owner change; return the call log.  */
static char const *
run_owned (mode_t dmode, mode_t mode, mode_t mode_bits)
{
  rmdir ("d");
  make_dir ("d", dmode);
  log_[0] = '\0';
  CHECK_INT (dirchownmod (-1, "d", KEEP, geteuid () + 1, NOGID, mode, mode_bits), 0);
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

TEST (variant_by_descriptor)
{
  make_dir ("d", 0700);
  int fd = open ("d", O_RDONLY | O_DIRECTORY);
  log_[0] = '\0';
  CHECK_INT (dirchownmod (fd, "d", 0700, 4242, NOGID, 0750, 07777), 0);
  CHECK_STR (log_, "fchown(4242,-1);fchmod(750);");
  CHECK (!fd_open (fd));
  CHECK_INT (file_mode ("d") & 07777, 0750);
}

TEST (variant_fresh_by_name)
{
  make_dir ("d", 0700);
  log_[0] = '\0';
  CHECK_INT (dirchownmod (-1, "d", 0700, NOUID, 4243, 0711, 07777), 0);
  CHECK_STR (log_, "lchown(d,-1,4243);lchmod(d,711);");
}

TEST (variant_existing_by_name)
{
  make_dir ("d", 0700);
  log_[0] = '\0';
  CHECK_INT (dirchownmod (-1, "d", KEEP, 4244, 4245, 0705, 07777), 0);
  CHECK_STR (log_, "chown(d,4244,4245);chmod(d,705);");
}

TEST (no_calls_when_nothing_changes)
{
  make_dir ("d", 0750);
  log_[0] = '\0';
  CHECK_INT (dirchownmod (-1, "d", KEEP, geteuid (), getegid (), 0750, 07777), 0);
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, NOGID, 0750, 07777), 0);
  CHECK_INT (dirchownmod (-1, "d", 0750, NOUID, NOGID, 0, 0), 0);
  CHECK_STR (log_, "");
}

TEST (failed_chown_skips_chmod)
{
  fake_chown = 0;
  need_non_root ();
  make_dir ("d", 0700);
  log_[0] = '\0';
  errno = 0;
  CHECK_INT (dirchownmod (-1, "d", KEEP, geteuid () + 1, NOGID, 0755, 07777), -1);
  CHECK_ERRNO (EPERM);
  char want[128];
  snprintf (want, sizeof want, "chown(d,%d,-1);", (int) geteuid () + 1);
  CHECK_STR (log_, want);
  fake_chown = 1;
}

TEST (indeterminate_setgid_reapplied_after_chown)
{
  /* Searchable setgid directory, mode already right: chown may have
     cleared S_ISGID, so chmod re-applies it.  */
  CHECK_STR (run_owned (02755, 02755, 07777),
             expect ("chown(d,%d,-1);chmod(d,2755);", (int) geteuid () + 1));
  /* Only S_ISGID managed; MODE without permission bits.  */
  CHECK_STR (run_owned (02755, 02000, 02000),
             expect ("chown(d,%d,-1);chmod(d,2755);", (int) geteuid () + 1));
}

TEST (indeterminate_setuid_reapplied_after_chown)
{
  CHECK_STR (run_owned (04755, 04000, 04000),
             expect ("chown(d,%d,-1);chmod(d,4755);", (int) geteuid () + 1));
}

TEST (indeterminate_any_execute_bit_counts)
{
  /* Only the group execute bit set: still searchable by someone.  */
  CHECK_STR (run_owned (02654, 02654, 07777),
             expect ("chown(d,%d,-1);chmod(d,2654);", (int) geteuid () + 1));
  CHECK_STR (run_owned (02645, 02645, 07777),
             expect ("chown(d,%d,-1);chmod(d,2645);", (int) geteuid () + 1));
}

TEST (indeterminate_not_without_execute_bits)
{
  /* No execute bit: chown leaves set-ID bits alone, no chmod needed.  */
  CHECK_STR (run_owned (02644, 02644, 07777),
             expect ("chown(d,%d,-1);", (int) geteuid () + 1));
}

TEST (indeterminate_not_without_setid_bits)
{
  CHECK_STR (run_owned (0755, 0755, 07777),
             expect ("chown(d,%d,-1);", (int) geteuid () + 1));
  /* The sticky bit is not affected by chown.  */
  CHECK_STR (run_owned (01755, 01755, 07777),
             expect ("chown(d,%d,-1);", (int) geteuid () + 1));
}

TEST (indeterminate_bits_outside_mode_bits_ignored)
{
  /* The user does not manage S_ISGID: its pre-chown value is fine.  */
  CHECK_STR (run_owned (02755, 0755, 0777),
             expect ("chown(d,%d,-1);", (int) geteuid () + 1));
  /* S_ISUID managed, but only S_ISGID is set: nothing indeterminate.  */
  CHECK_STR (run_owned (02755, 0, 04000),
             expect ("chown(d,%d,-1);", (int) geteuid () + 1));
}

TEST (no_indeterminate_without_chown)
{
  /* No chown requested: the set-ID bits are trusted.  */
  make_dir ("d", 02755);
  log_[0] = '\0';
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, NOGID, 02755, 07777), 0);
  CHECK_STR (log_, "");
}
