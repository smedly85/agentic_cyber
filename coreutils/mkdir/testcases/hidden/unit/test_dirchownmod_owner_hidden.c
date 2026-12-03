/* dirchownmod.c (gnulib): dirchownmod's ownership handling (hidden dual of
   test_dirchownmod_owner.c) -- no chown when OWNER/GROUP are -1 or already
   right, fchown / lchown / chown by the same rules as chmod, a failed
   chown skipping the chmod, and set-ID bits made "indeterminate" by a
   chown being re-applied.  Real ownership changes need root (or a
   supplementary group) and SKIP otherwise.  */
#include "dirchownmod.c"
#include "unit.h"
#include "test_mkdirp_util.h"

#include <grp.h>

SIGNATURE (dirchownmod, int, int, char const *, mode_t, uid_t, gid_t, mode_t, mode_t);

#define KEEP ((mode_t) -1)
#define NOUID ((uid_t) -1)
#define NOGID ((gid_t) -1)

static uid_t
other_uid (void)
{
  return geteuid () == 23456 ? 23457 : 23456;
}

static gid_t
other_gid (void)
{
  return getegid () == 34567 ? 34568 : 34567;
}

static void
need_root (void)
{
  if (geteuid () != 0)
    SKIP ("changing a file's owner needs root");
}

static struct stat
st_of (char const *path)
{
  struct stat st;
  if (lstat (path, &st) != 0)
    UNIT_FAIL ("lstat %s: %s", path, strerror (errno));
  return st;
}

TEST (owner_same_ids_no_chown)
{
  make_dir ("od", 0711);
  CHECK_INT (dirchownmod (-1, "od", 0711, geteuid (), getegid (), 0705, 07777), 0);
  CHECK_INT (file_mode ("od") & 07777, 0705);
  CHECK_INT (st_of ("od").st_uid, geteuid ());
  CHECK_INT (st_of ("od").st_gid, getegid ());
  CHECK_INT (dirchownmod (-1, "od", KEEP, NOUID, getegid (), 0705, 07777), 0);
  CHECK_INT (dirchownmod (-1, "od", KEEP, geteuid (), NOGID, 0750, 07777), 0);
  CHECK_INT (file_mode ("od") & 07777, 0750);
}

TEST (owner_chown_failure_skips_chmod_by_name)
{
  need_non_root ();
  make_dir ("od", 0711);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "od", KEEP, other_uid (), getegid (), 0700, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (file_mode ("od") & 07777, 0711);
  CHECK_INT (st_of ("od").st_uid, geteuid ());
}

TEST (owner_lchown_failure_fresh)
{
  need_non_root ();
  make_dir ("od", 0750);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "od", 0750, other_uid (), NOGID, 0700, 0777), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (file_mode ("od") & 07777, 0750);
}

TEST (owner_fchown_failure_closes_fd)
{
  need_non_root ();
  make_dir ("od", 0750);
  int fd = open ("od", O_RDONLY | O_DIRECTORY);
  errno = 0;
  CHECK_INT (dirchownmod (fd, "elsewhere", KEEP, other_uid (), NOGID, 0711, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK (!fd_open (fd));
  CHECK_INT (file_mode ("od") & 07777, 0750);
}

TEST (owner_group_change_to_foreign_group_fails)
{
  need_non_root ();
  gid_t g = other_gid ();
  gid_t groups[256];
  int n = getgroups (256, groups);
  for (int i = 0; i < n; i++)
    if (groups[i] == g)
      SKIP ("this user is a member of gid %d", (int) g);
  make_dir ("od", 0750);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "od", 0750, NOUID, g, 0700, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (st_of ("od").st_gid, getegid ());
  CHECK_INT (file_mode ("od") & 07777, 0750);
}

TEST (owner_group_change_to_supplementary_group)
{
  gid_t groups[256];
  int n = getgroups (256, groups);
  gid_t g = NOGID;
  for (int i = n - 1; i >= 0; i--)
    if (groups[i] != getegid ())
      g = groups[i];
  if (g == NOGID)
    SKIP ("no supplementary group to change to");
  make_dir ("od", 0750);
  CHECK_INT (dirchownmod (-1, "od", 0750, NOUID, g, 02770, 07777), 0);
  CHECK_INT (st_of ("od").st_gid, g);
  CHECK_INT (file_mode ("od") & 07777, 02770);
}

TEST (owner_root_chown_by_name)
{
  need_root ();
  make_dir ("od", 0711);
  CHECK_INT (dirchownmod (-1, "od", KEEP, other_uid (), other_gid (), 0705, 07777), 0);
  CHECK_INT (st_of ("od").st_uid, other_uid ());
  CHECK_INT (st_of ("od").st_gid, other_gid ());
  CHECK_INT (file_mode ("od") & 07777, 0705);
}

TEST (owner_root_chown_by_descriptor)
{
  need_root ();
  make_dir ("od", 0711);
  int fd = open ("od", O_RDONLY | O_DIRECTORY);
  CHECK_INT (dirchownmod (fd, "elsewhere", KEEP, NOUID, other_gid (), 0711, 07777), 0);
  CHECK_INT (st_of ("od").st_uid, geteuid ());
  CHECK_INT (st_of ("od").st_gid, other_gid ());
  CHECK (!fd_open (fd));
}

TEST (owner_root_fresh_symlink_chowns_link_only)
{
  need_root ();
  make_dir ("real", 0711);
  CHECK (symlink ("real", "sym") == 0);
  CHECK_INT (dirchownmod (-1, "sym", 0711, NOUID, other_gid (), 0711, 07777), 0);
  CHECK_INT (st_of ("sym").st_gid, other_gid ());
  CHECK_INT (st_of ("real").st_gid, getegid ());
}

TEST (owner_root_existing_symlink_chowns_target)
{
  need_root ();
  make_dir ("real", 0711);
  CHECK (symlink ("real", "sym") == 0);
  CHECK_INT (dirchownmod (-1, "sym", KEEP, NOUID, other_gid (), 0711, 07777), 0);
  CHECK_INT (st_of ("real").st_gid, other_gid ());
  CHECK_INT (st_of ("sym").st_gid, getegid ());
}

TEST (owner_root_indeterminate_setid_bits_reapplied)
{
  need_root ();
  make_dir ("od", 02711);
  CHECK_INT (dirchownmod (-1, "od", KEEP, other_uid (), NOGID, 02711, 07777), 0);
  CHECK_INT (file_mode ("od") & 07777, 02711);
  CHECK_INT (st_of ("od").st_uid, other_uid ());
}

TEST (owner_zero_is_a_real_owner)
{
  need_non_root ();
  make_dir ("od", 0750);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "od", 0750, 0, NOGID, 0750, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (st_of ("od").st_uid, geteuid ());
  gid_t groups[256];
  int n = getgroups (256, groups);
  bool member = getegid () == 0;
  for (int i = 0; i < n; i++)
    member |= groups[i] == 0;
  if (member)
    SKIP ("this user belongs to group 0");
  errno = 0;
  CHECK_INT (dirchownmod (-1, "od", 0750, NOUID, 0, 0750, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (st_of ("od").st_gid, getegid ());
}

/* A symlink "rl" to a directory whose owner and group are not ours (so a
   chgrp to our group succeeds on the link and fails on the target).  */
static mode_t
link_to_foreign (void)
{
  need_non_root ();
  static char const *const cand[] = { "/usr", "/etc", "/" };
  for (size_t i = 0; i < sizeof cand / sizeof *cand; i++)
    {
      struct stat st;
      if (stat (cand[i], &st) == 0 && S_ISDIR (st.st_mode)
          && st.st_uid != geteuid () && st.st_gid != getegid ())
        {
          CHECK (symlink (cand[i], "rl") == 0);
          return st.st_mode & 07777;
        }
    }
  SKIP ("no directory owned by another user and group");
}

TEST (owner_fresh_name_uses_lchown)
{
  mode_t m = link_to_foreign ();
  CHECK_INT (dirchownmod (-1, "rl", 0755, geteuid (), getegid (), m, 0777), 0);
  CHECK_INT (st_of ("rl").st_gid, getegid ());
  CHECK (S_ISLNK (file_mode ("rl")));
}

TEST (owner_existing_name_uses_chown)
{
  mode_t m = link_to_foreign ();
  errno = 0;
  CHECK_INT (dirchownmod (-1, "rl", KEEP, NOUID, getegid (), m, 0777), -1);
  CHECK_ERRNO (EPERM);
}
