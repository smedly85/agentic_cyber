/* mkdir-p.c (gnulib): make_dir_parents with its mkdir and dirchownmod calls
   wrapped at compile time (this test TU only), to reach outcomes that need
   a racing process or an unusual file system: mkdir failing with ENOENT /
   ENOTDIR while a directory exists, and the fix-up failing with each kind
   of errno.  The wrappers also record exactly what dirchownmod is asked to
   do (descriptor or name, the creation mode, owner, group, mode, mask).  */
#include <config.h>
#include <sys/types.h>
#define mkdir t_mkdir
#define dirchownmod t_dirchownmod
#include "mkdir-p.c"
#undef mkdir
#undef dirchownmod
int mkdir (char const *, mode_t);
int dirchownmod (int, char const *, mode_t, uid_t, gid_t, mode_t, mode_t);
#include "unit.h"
#define MKDIRP_TEST_MDP
#include "test_mkdirp_util.h"

SIGNATURE (make_dir_parents, bool, char *, struct savewd *,
           int (*) (char const *, char const *, void *), void *, mode_t,
           void (*) (char const *, void *), mode_t, uid_t, gid_t, bool);

/* mkdir wrapper: if mkdir_fail is nonzero, make the directory anyway (with
   the real mkdir) and then report failure with that errno.  */
static int mkdir_fail;
static int mkdir_calls;

int
t_mkdir (char const *name, mode_t mode)
{
  mkdir_calls++;
  int r = mkdir (name, mode);
  if (mkdir_fail)
    {
      errno = mkdir_fail;
      return -1;
    }
  return r;
}

/* dirchownmod wrapper: record the call; if dcm_fail is nonzero, fail with
   that errno (closing FD as the real one does), else call the real one.  */
static int dcm_fail;
static int dcm_calls;
static struct
{
  int fd_valid;
  char dir[256];
  mode_t mkdir_mode, mode, mode_bits;
  uid_t owner;
  gid_t group;
} dcm;

int
t_dirchownmod (int fd, char const *dir, mode_t mkdir_mode, uid_t owner,
               gid_t group, mode_t mode, mode_t mode_bits)
{
  dcm_calls++;
  dcm.fd_valid = fd_open (fd);
  snprintf (dcm.dir, sizeof dcm.dir, "%s", dir);
  dcm.mkdir_mode = mkdir_mode;
  dcm.owner = owner;
  dcm.group = group;
  dcm.mode = mode;
  dcm.mode_bits = mode_bits;
  if (dcm_fail)
    {
      if (0 <= fd)
        close (fd);
      errno = dcm_fail;
      return -1;
    }
  return dirchownmod (fd, dir, mkdir_mode, owner, group, mode, mode_bits);
}

static void
reset (void)
{
  mkdir_fail = dcm_fail = 0;
  mkdir_calls = dcm_calls = 0;
  memset (&dcm, 0, sizeof dcm);
}

/* ---- mkdir failing with ENOENT / ENOTDIR ---- */

TEST (mkdir_enoent_is_final_even_if_dir_appears)
{
  /* ENOENT / ENOTDIR from mkdir mean a missing or non-directory parent:
     reported at once, without the stat or fix-up that EEXIST gets, even if
     a directory exists by the time it could be checked.  */
  base_init ();
  int errs[] = { ENOENT, ENOTDIR };
  for (int i = 0; i < 2; i++)
    {
      reset ();
      mkdir_fail = errs[i];
      char name[16];
      snprintf (name, sizeof name, "d%d", i);
      struct savewd wd;
      err_begin ();
      CHECK (!mdp (name, &wd, true, 0777, 0, NOUID, NOGID, true));
      CHECK_STR (err_text (), diag ("cannot create directory %s", name, errs[i]));
      CHECK (S_ISDIR (file_mode (name)));
      CHECK_INT (nann, 0);
      /* !PRESERVE_EXISTING: no open, chdir or fix-up either.  */
      err_begin ();
      CHECK (!mdp (name, &wd, true, 0700, 0777, NOUID, NOGID, false));
      CHECK_STR (err_text (), diag ("cannot create directory %s", name, errs[i]));
      CHECK_INT (dcm_calls, 0);
      CHECK_INT (wd.state, INITIAL_STATE);
      CHECK_INT (perm (name), 0755);
    }
}

TEST (mkdir_other_error_existing_dir_is_ok_with_ancestors)
{
  /* Any other mkdir errno (e.g. EACCES, EROFS) is forgiven with
     PRESERVE_EXISTING and MAKE_ANCESTOR if DIR is in fact a directory.  */
  base_init ();
  int errs[] = { EACCES, EROFS, EEXIST };
  for (int i = 0; i < 3; i++)
    {
      reset ();
      mkdir_fail = errs[i];
      char name[16];
      snprintf (name, sizeof name, "d%d", i);
      struct savewd wd;
      err_begin ();
      CHECK (mdp (name, &wd, true, 0777, 0, NOUID, NOGID, true));
      CHECK_STR (err_text (), "");
      CHECK_INT (nann, 0);
      /* Without MAKE_ANCESTOR it is an error, with mkdir's errno.  */
      err_begin ();
      CHECK (!mdp (name, &wd, false, 0777, 0, NOUID, NOGID, true));
      CHECK_STR (err_text (), diag ("cannot create directory %s", name, errs[i]));
    }
}

/* ---- what dirchownmod is asked to do ---- */

TEST (fixup_args_new_dir)
{
  /* A new readable directory: fixed up through a descriptor, with the
     restricted creation mode, the caller's owner/group/mode/mask.  */
  base_init ();
  reset ();
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 01777, 07777, geteuid (), NOGID, true));
  CHECK_INT (dcm_calls, 1);
  CHECK (dcm.fd_valid);
  /* savewd_chdir "succeeded" without chdir (SKIP_READABLE): the name
     passed is ".", but the descriptor is what is used.  */
  CHECK_STR (dcm.dir, ".");
  CHECK_INT (dcm.mkdir_mode, 01700);    /* owner request: no group/other */
  CHECK_INT (dcm.owner, geteuid ());
  CHECK_INT (dcm.group, NOGID);
  CHECK_INT (dcm.mode, 01777);
  CHECK_INT (dcm.mode_bits, 07777);
  CHECK_INT (perm ("d"), 01777);
}

TEST (fixup_args_existing_dir)
{
  base_init ();
  reset ();
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  struct savewd wd;
  CHECK (mdp ("a/b", &wd, true, 0711, 0777, NOUID, getegid (), false));
  CHECK_INT (dcm_calls, 1);
  CHECK (dcm.fd_valid);
  CHECK_STR (dcm.dir, ".");
  CHECK_INT (dcm.mkdir_mode, (mode_t) -1);   /* not just made */
  CHECK_INT (dcm.group, getegid ());
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("a/b"), 0711);
}

TEST (fixup_args_unreadable_new_dir_after_chdir)
{
  base_init ();
  need_non_root ();
  reset ();
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0333, 0777, NOUID, NOGID, true));
  CHECK_INT (dcm_calls, 1);
  CHECK (!dcm.fd_valid);
  CHECK_STR (dcm.dir, ".");
  CHECK_INT (dcm.mkdir_mode, 0333);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (fixup_args_inaccessible_new_dir_by_name)
{
  base_init ();
  need_non_root ();
  reset ();
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0222, 0777, NOUID, NOGID, true));
  CHECK_INT (dcm_calls, 1);
  CHECK (!dcm.fd_valid);
  CHECK_STR (dcm.dir, "d");
  CHECK_INT (dcm.mkdir_mode, 0222);
}

/* ---- the fix-up failing ---- */

TEST (fixup_failure_new_dir_always_reported_as_fixup)
{
  /* The directory was just made: any fix-up failure, even ENOENT (it was
     removed meanwhile), is "cannot change permissions".  */
  base_init ();
  umask (022);
  int errs[] = { ENOENT, ENOTDIR, EPERM };
  for (int i = 0; i < 3; i++)
    {
      reset ();
      dcm_fail = errs[i];
      char name[16];
      snprintf (name, sizeof name, "d%d", i);
      struct savewd wd;
      err_begin ();
      CHECK (!mdp (name, &wd, i == 0, 0777, 0777, NOUID, NOGID, true));
      CHECK_STR (err_text (),
                 diag ("cannot change permissions of %s", name, errs[i]));
      CHECK_INT (nann, 1);
      CHECK (!fd_open (3));
    }
}

TEST (fixup_failure_existing_dir_with_ancestors)
{
  /* An existing directory with MAKE_ANCESTOR: a fix-up failure is reported
     as such, except ENOENT / ENOTDIR (DIR vanished or is no directory),
     which fall back to the original "cannot create directory" (EEXIST).  */
  base_init ();
  make_dir ("d", 0755);
  int errs[] = { ENOENT, ENOTDIR, EPERM, EROFS };
  bool fixup_msg[] = { false, false, true, true };
  for (int i = 0; i < 4; i++)
    {
      reset ();
      dcm_fail = errs[i];
      struct savewd wd;
      err_begin ();
      CHECK (!mdp ("d", &wd, true, 0700, 0777, NOUID, NOGID, false));
      CHECK_INT (dcm_calls, 1);
      CHECK_STR (err_text (),
                 fixup_msg[i]
                 ? diag ("cannot change permissions of %s", "d", errs[i])
                 : diag ("cannot create directory %s", "d", EEXIST));
    }
  /* With an owner request the message says so.  */
  reset ();
  dcm_fail = EPERM;
  struct savewd wd;
  err_begin ();
  CHECK (!mdp ("d", &wd, true, 0700, 0777, geteuid (), NOGID, false));
  CHECK_STR (err_text (),
             diag ("cannot change owner and permissions of %s", "d", EPERM));
}

TEST (fixup_failure_existing_dir_without_ancestors)
{
  /* Plain mkdir on an existing directory: whatever the fix-up errno, the
     report is the mkdir failure (EEXIST).  */
  base_init ();
  make_dir ("d", 0755);
  int errs[] = { ENOENT, EPERM };
  for (int i = 0; i < 2; i++)
    {
      reset ();
      dcm_fail = errs[i];
      struct savewd wd;
      err_begin ();
      CHECK (!mdp ("d", &wd, false, 0700, 0777, NOUID, NOGID, false));
      CHECK_STR (err_text (), diag ("cannot create directory %s", "d", EEXIST));
    }
}
