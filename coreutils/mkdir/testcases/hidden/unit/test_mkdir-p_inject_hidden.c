/* mkdir-p.c (gnulib): make_dir_parents with its mkdir and dirchownmod calls
   wrapped at compile time (hidden dual of test_mkdir-p_inject.c): mkdir
   failing with ENOENT / ENOTDIR while a directory exists, other mkdir
   errors forgiven for an existing directory, what dirchownmod is asked to
   do, and the fix-up failing with each kind of errno.  */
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

/* mkdir wrapper: with mkdir_fail set, make the directory anyway, then
   report failure with that errno.  */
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

/* dirchownmod wrapper: record the call; with dcm_fail set, fail with that
   errno (closing FD as the real one does), else call the real one.  */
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
  base_init ();
  umask (027);
  int errs[] = { ENOTDIR, ENOENT };
  for (int i = 0; i < 2; i++)
    {
      reset ();
      mkdir_fail = errs[i];
      char name[16];
      snprintf (name, sizeof name, "q%d", i + 5);
      struct savewd wd;
      err_begin ();
      CHECK (!mdp (name, &wd, true, 0777, 0, NOUID, NOGID, true));
      CHECK_STR (err_text (), diag ("cannot create directory %s", name, errs[i]));
      CHECK (S_ISDIR (file_mode (name)));
      CHECK_INT (nann, 0);
      err_begin ();
      CHECK (!mdp (name, &wd, false, 0705, 0777, NOUID, NOGID, false));
      CHECK_STR (err_text (), diag ("cannot create directory %s", name, errs[i]));
      CHECK_INT (dcm_calls, 0);
      CHECK_INT (wd.state, INITIAL_STATE);
      CHECK_INT (perm (name), 0750);
    }
}

TEST (mkdir_other_error_existing_dir_is_ok_with_ancestors)
{
  base_init ();
  int errs[] = { ENOSPC, EPERM, EEXIST, EDQUOT };
  for (int i = 0; i < 4; i++)
    {
      reset ();
      mkdir_fail = errs[i];
      char name[16];
      snprintf (name, sizeof name, "x%c", 'a' + i);
      struct savewd wd;
      err_begin ();
      CHECK (mdp (name, &wd, true, 0700, 0, NOUID, NOGID, true));
      CHECK_STR (err_text (), "");
      CHECK_INT (nann, 0);
      err_begin ();
      CHECK (!mdp (name, &wd, false, 0700, 0, NOUID, NOGID, true));
      CHECK_STR (err_text (), diag ("cannot create directory %s", name, errs[i]));
    }
}

/* ---- what dirchownmod is asked to do ---- */

TEST (fixup_args_new_dir)
{
  base_init ();
  reset ();
  umask (0);
  struct savewd wd;
  CHECK (mdp ("nd", &wd, false, 02775, 07777, NOUID, getegid (), true));
  CHECK_INT (dcm_calls, 1);
  CHECK (dcm.fd_valid);
  CHECK_STR (dcm.dir, ".");
  CHECK_INT (dcm.mkdir_mode, 02700);    /* group request: no group/other */
  CHECK_INT (dcm.owner, NOUID);
  CHECK_INT (dcm.group, getegid ());
  CHECK_INT (dcm.mode, 02775);
  CHECK_INT (dcm.mode_bits, 07777);
  CHECK_INT (perm ("nd"), 02775);
}

TEST (fixup_args_existing_dir)
{
  base_init ();
  reset ();
  make_dir ("m", 0755);
  make_dir ("m/n", 0700);
  make_dir ("m/n/o", 0700);
  struct savewd wd;
  CHECK (mdp ("m/n/o", &wd, true, 0750, 0770, geteuid (), NOGID, false));
  CHECK_INT (dcm_calls, 1);
  CHECK (dcm.fd_valid);
  CHECK_STR (dcm.dir, ".");
  CHECK_INT (dcm.mkdir_mode, (mode_t) -1);
  CHECK_INT (dcm.owner, geteuid ());
  CHECK_INT (dcm.group, NOGID);
  CHECK_INT (dcm.mode, 0750);
  CHECK_INT (dcm.mode_bits, 0770);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("m/n/o"), 0750);
}

TEST (fixup_args_unreadable_new_dir_after_chdir)
{
  base_init ();
  need_non_root ();
  reset ();
  umask (0);
  struct savewd wd;
  CHECK (mdp ("ur", &wd, false, 0310, 0777, NOUID, NOGID, true));
  CHECK_INT (dcm_calls, 1);
  CHECK (!dcm.fd_valid);
  CHECK_STR (dcm.dir, ".");
  CHECK_INT (dcm.mkdir_mode, 0310);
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
  CHECK (mdp ("nm", &wd, false, 0202, 0777, NOUID, NOGID, true));
  CHECK_INT (dcm_calls, 1);
  CHECK (!dcm.fd_valid);
  CHECK_STR (dcm.dir, "nm");
  CHECK_INT (dcm.mkdir_mode, 0202);
}

/* ---- the fix-up failing ---- */

TEST (fixup_failure_new_dir_always_reported_as_fixup)
{
  base_init ();
  umask (027);
  int errs[] = { EROFS, ENOENT, ENOTDIR };
  for (int i = 0; i < 3; i++)
    {
      reset ();
      dcm_fail = errs[i];
      char name[16];
      snprintf (name, sizeof name, "n%d", 7 - i);
      struct savewd wd;
      err_begin ();
      CHECK (!mdp (name, &wd, i == 1, 0770, 0770, NOUID, NOGID, true));
      CHECK_STR (err_text (),
                 diag ("cannot change permissions of %s", name, errs[i]));
      CHECK_INT (nann, 1);
      CHECK (!fd_open (3));
    }
}

TEST (fixup_failure_existing_dir_with_ancestors)
{
  base_init ();
  make_dir ("ex", 0700);
  int errs[] = { ENOTDIR, EACCES, ENOENT, EIO };
  bool fixup_msg[] = { false, true, false, true };
  for (int i = 0; i < 4; i++)
    {
      reset ();
      dcm_fail = errs[i];
      struct savewd wd;
      err_begin ();
      CHECK (!mdp ("ex", &wd, true, 0750, 0777, NOUID, NOGID, false));
      CHECK_INT (dcm_calls, 1);
      CHECK_STR (err_text (),
                 fixup_msg[i]
                 ? diag ("cannot change permissions of %s", "ex", errs[i])
                 : diag ("cannot create directory %s", "ex", EEXIST));
    }
  reset ();
  dcm_fail = EROFS;
  struct savewd wd;
  err_begin ();
  CHECK (!mdp ("ex", &wd, true, 0750, 0777, NOUID, getegid (), false));
  CHECK_STR (err_text (),
             diag ("cannot change owner and permissions of %s", "ex", EROFS));
}

TEST (fixup_failure_existing_dir_without_ancestors)
{
  base_init ();
  make_dir ("ex", 0700);
  int errs[] = { EROFS, ENOTDIR, EACCES };
  for (int i = 0; i < 3; i++)
    {
      reset ();
      dcm_fail = errs[i];
      struct savewd wd;
      err_begin ();
      CHECK (!mdp ("ex", &wd, false, 0755, 0777, NOUID, NOGID, false));
      CHECK_STR (err_text (), diag ("cannot create directory %s", "ex", EEXIST));
    }
}
