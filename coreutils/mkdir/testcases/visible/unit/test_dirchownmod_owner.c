/* dirchownmod.c (gnulib): dirchownmod's ownership handling -- no chown
   when OWNER/GROUP are -1 or already right, fchown / lchown / chown by the
   same rules as chmod, a failed chown skipping the chmod, and setuid/setgid
   bits made "indeterminate" by a chown being re-applied.  Real ownership
   changes need root (or a supplementary group) and SKIP otherwise.  */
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
  return geteuid () == 12345 ? 12346 : 12345;
}

static gid_t
other_gid (void)
{
  return getegid () == 12345 ? 12346 : 12345;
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
  make_dir ("d", 0700);
  CHECK_INT (dirchownmod (-1, "d", KEEP, geteuid (), getegid (), 0750, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 0750);
  CHECK_INT (st_of ("d").st_uid, geteuid ());
  CHECK_INT (st_of ("d").st_gid, getegid ());
  CHECK_INT (dirchownmod (-1, "d", 0700, geteuid (), NOGID, 0700, 07777), 0);
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, getegid (), 0711, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 0711);
}

TEST (owner_chown_failure_skips_chmod_by_name)
{
  need_non_root ();
  make_dir ("d", 0700);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "d", KEEP, other_uid (), NOGID, 0755, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (file_mode ("d") & 07777, 0700);
  CHECK_INT (st_of ("d").st_uid, geteuid ());
}

TEST (owner_lchown_failure_fresh)
{
  need_non_root ();
  make_dir ("d", 0700);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "d", 0700, other_uid (), NOGID, 0755, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (file_mode ("d") & 07777, 0700);
}

TEST (owner_fchown_failure_closes_fd)
{
  need_non_root ();
  make_dir ("d", 0700);
  int fd = open ("d", O_RDONLY | O_DIRECTORY);
  errno = 0;
  CHECK_INT (dirchownmod (fd, "d", 0700, other_uid (), NOGID, 0755, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK (!fd_open (fd));
  CHECK_INT (file_mode ("d") & 07777, 0700);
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
  make_dir ("d", 0700);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, g, 0700, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (st_of ("d").st_gid, getegid ());
}

TEST (owner_group_change_to_supplementary_group)
{
  /* An unprivileged user may chgrp to a group it belongs to.  */
  gid_t groups[256];
  int n = getgroups (256, groups);
  gid_t g = NOGID;
  for (int i = 0; i < n; i++)
    if (groups[i] != getegid ())
      g = groups[i];
  if (g == NOGID)
    SKIP ("no supplementary group to change to");
  make_dir ("d", 0700);
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, g, 02750, 07777), 0);
  CHECK_INT (st_of ("d").st_gid, g);
  CHECK_INT (file_mode ("d") & 07777, 02750);
}

TEST (owner_root_chown_by_name)
{
  need_root ();
  make_dir ("d", 0700);
  CHECK_INT (dirchownmod (-1, "d", KEEP, other_uid (), other_gid (), 0750, 07777), 0);
  CHECK_INT (st_of ("d").st_uid, other_uid ());
  CHECK_INT (st_of ("d").st_gid, other_gid ());
  CHECK_INT (file_mode ("d") & 07777, 0750);
}

TEST (owner_root_chown_by_descriptor)
{
  need_root ();
  make_dir ("d", 0700);
  int fd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK_INT (dirchownmod (fd, "elsewhere", 0700, other_uid (), NOGID, 0700, 07777), 0);
  CHECK_INT (st_of ("d").st_uid, other_uid ());
  CHECK_INT (st_of ("d").st_gid, getegid ());
  CHECK (!fd_open (fd));
}

TEST (owner_root_fresh_symlink_chowns_link_only)
{
  /* MKDIR_MODE != -1: lchown changes the symlink, not its target.  */
  need_root ();
  make_dir ("d", 0700);
  CHECK (symlink ("d", "l") == 0);
  CHECK_INT (dirchownmod (-1, "l", 0700, other_uid (), NOGID, 0700, 07777), 0);
  CHECK_INT (st_of ("l").st_uid, other_uid ());
  CHECK_INT (st_of ("d").st_uid, 0);
}

TEST (owner_root_existing_symlink_chowns_target)
{
  need_root ();
  make_dir ("d", 0700);
  CHECK (symlink ("d", "l") == 0);
  CHECK_INT (dirchownmod (-1, "l", KEEP, other_uid (), NOGID, 0700, 07777), 0);
  CHECK_INT (st_of ("d").st_uid, other_uid ());
  CHECK_INT (st_of ("l").st_uid, 0);
}

TEST (owner_root_indeterminate_setid_bits_reapplied)
{
  /* A chown of a searchable directory may clear setuid/setgid; those bits
     are then re-applied by chmod even though the mode looked right.  */
  need_root ();
  make_dir ("d", 06755);
  CHECK_INT (dirchownmod (-1, "d", KEEP, other_uid (), other_gid (), 06755, 07777), 0);
  CHECK_INT (file_mode ("d") & 07777, 06755);
  CHECK_INT (st_of ("d").st_uid, other_uid ());
}

TEST (owner_zero_is_a_real_owner)
{
  /* uid 0 / gid 0 are ids like any other (only -1 means "keep"): asking a
     non-root user's directory to become root's is attempted and denied.  */
  need_non_root ();
  make_dir ("d", 0700);
  errno = 0;
  CHECK_INT (dirchownmod (-1, "d", KEEP, 0, NOGID, 0700, 07777), -1);
  CHECK_ERRNO (EPERM);
  gid_t groups[256];
  int n = getgroups (256, groups);
  bool member = getegid () == 0;
  for (int i = 0; i < n; i++)
    member |= groups[i] == 0;
  if (member)
    SKIP ("this user belongs to group 0");
  errno = 0;
  CHECK_INT (dirchownmod (-1, "d", KEEP, NOUID, 0, 0700, 07777), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (st_of ("d").st_gid, getegid ());
}

/* A symlink "l" -> "/" whose own group is ours but whose target's is not,
   so a chgrp to our group succeeds on the link and fails on the target.  */
static mode_t
link_to_root (void)
{
  need_non_root ();
  struct stat st;
  if (stat ("/", &st) != 0 || st.st_uid == geteuid () || st.st_gid == getegid ())
    SKIP ("/ is owned by this user or group");
  CHECK (symlink ("/", "l") == 0);
  return st.st_mode & 07777;
}

TEST (owner_fresh_name_uses_lchown)
{
  /* MKDIR_MODE != -1: the name is chowned without following symlinks
     (lchown on the link we own succeeds); stat followed it, so the mode
     seen is the target's and needs no chmod.  */
  mode_t m = link_to_root ();
  CHECK_INT (dirchownmod (-1, "l", 0700, NOUID, getegid (), m, 07777), 0);
  CHECK_INT (st_of ("l").st_gid, getegid ());
}

TEST (owner_existing_name_uses_chown)
{
  /* MKDIR_MODE == -1: chown follows the symlink to "/" and is denied.  */
  mode_t m = link_to_root ();
  errno = 0;
  CHECK_INT (dirchownmod (-1, "l", KEEP, NOUID, getegid (), m, 07777), -1);
  CHECK_ERRNO (EPERM);
}
