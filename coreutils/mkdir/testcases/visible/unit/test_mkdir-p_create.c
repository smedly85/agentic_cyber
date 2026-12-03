/* mkdir-p.c (gnulib): make_dir_parents creating a new directory -- the
   mode it is first created with (umask, the owner / special-bit safety
   masks), when the mode is fixed up afterwards (MODE_BITS vs umask,
   ownership, special bits), the ANNOUNCE callback, ancestors made through
   MAKE_ANCESTOR, the working directory left behind, and the paths where
   the new directory cannot be opened (EACCES -> chdir or by-name chmod,
   and the forking fallback).  */
#include "mkdir-p.c"
#include "unit.h"
#define MKDIRP_TEST_MDP
#include "test_mkdirp_util.h"

SIGNATURE (make_dir_parents, bool, char *, struct savewd *,
           int (*) (char const *, char const *, void *), void *, mode_t,
           void (*) (char const *, void *), mode_t, uid_t, gid_t, bool);

TEST (create_default_mode_obeys_umask)
{
  base_init ();
  umask (022);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0777, 0, NOUID, NOGID, true));
  CHECK_INT (perm ("d"), 0755);
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_INT (nann, 1);
  CHECK_STR (ann[0], "d");
  CHECK_INT (ann_mode[0], 0755);
  /* Nothing to fix up: no open, no chdir, the wd was never used.  */
  CHECK_INT (wd.state, INITIAL_STATE);
  CHECK (cwd_is (BASE));
  CHECK (!fd_open (3));
}

TEST (create_preserve_flag_ignored_for_new_dir)
{
  /* PRESERVE_EXISTING only matters for an existing DIR: a new one gets the
     same treatment either way.  */
  umask (022);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0777, 0, NOUID, NOGID, false));
  CHECK_INT (perm ("d"), 0755);
  CHECK_INT (nann, 1);
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (create_mode_bits_override_umask)
{
  base_init ();
  umask (077);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0777, 0777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0700);        /* created under the umask */
  CHECK_INT (perm ("d"), 0777);         /* then chmodded */
  /* Fixed up through a descriptor, without chdir.  */
  CHECK_INT (wd.state, INITIAL_STATE);
  CHECK (cwd_is (BASE));
  CHECK (!fd_open (3));
}

TEST (create_explicit_mode_below_umask)
{
  umask (022);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0700, 0777, NOUID, NOGID, true));
  CHECK_INT (perm ("d"), 0700);
  CHECK (mdp ("e", &wd, false, 0751, 0777, NOUID, NOGID, true));
  CHECK_INT (perm ("e"), 0751);
}

TEST (create_mode_zero_needs_no_fixup)
{
  /* MODE & MODE_BITS has no permission bit: the umask cannot have hurt.  */
  umask (022);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0, 0777, NOUID, NOGID, true));
  CHECK_INT (perm ("d"), 0);
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (create_partial_mode_bits)
{
  /* Only the group-write bit is managed (as for mkdir -m g+w, whose MODE is
     the umasked default plus that bit): it survives the umask.  */
  umask (027);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0770, 0020, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0750);
  CHECK_INT (perm ("d"), 0770);
}

TEST (create_mode_bits_outside_mask_still_applied)
{
  /* The fix-up chmod uses MODE | (old & ~MODE_BITS): bits of MODE outside
     MODE_BITS are applied too, so the umasked 0750 becomes 0777.  */
  umask (027);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0777, 0070, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0750);
  CHECK_INT (perm ("d"), 0777);
}

TEST (create_setgid_created_without_group_other_write)
{
  /* Special bits will be set afterwards, so the directory is first made
     without group/other write permission.  */
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 02777, 07777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0755);
  CHECK_INT (perm ("d"), 02777);
}

TEST (create_setuid)
{
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 04777, 07777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0755);
  CHECK_INT (perm ("d"), 04777);
}

TEST (create_setid_bits_only_in_mode_bits)
{
  /* MODE_BITS asks to manage (clear) setgid: also a "special" request.  */
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0777, 02777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0755);
  CHECK_INT (perm ("d"), 0777);
}

TEST (create_sticky_restricts_initial_mode)
{
  /* S_ISVTX in MODE (even outside MODE_BITS) makes the directory start
     without group/other write; a full MODE_BITS fixes it up afterwards.  */
  umask (0);
  struct savewd wd;
  CHECK (mdp ("e", &wd, false, 01777, 07777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 01755);
  CHECK_INT (perm ("e"), 01777);
}

TEST_XFAIL (create_sticky_only_mode_bits_keeps_group_other_write,
            "lib/mkdir-p.c:122-128 drops S_IWGRP|S_IWOTH from the mkdir mode "
            "whenever MODE has S_ISVTX, but the fix-up (dirchownmod.c:121) only "
            "chmods bits in MODE_BITS, so with MODE_BITS = S_ISVTX (mkdir -m +t) "
            "the dropped write bits never come back: 'umask 0; mkdir -m +t d' "
            "gives 1755, while -m g+s gives 2777 and -m 1777 gives 1777")
{
  /* What mkdir -m +t passes: mode_adjust (0777, "+t") = 01777 with
     MODE_BITS = S_ISVTX, and umask 0 (umask & ~MODE).  The doc: set DIR's
     mode to MODE except for bits outside MODE_BITS, which keep what mkdir
     (MODE) under the umask gave: 01777 here.  */
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 01777, S_ISVTX, NOUID, NOGID, true));
  CHECK_INT (perm ("d"), 01777);
}

TEST (create_with_owner_starts_private)
{
  /* Any OWNER/GROUP request makes the directory owner-only at first, then
     MODE is applied (chown to the same ids is skipped).  */
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0777, 0777, geteuid (), NOGID, true));
  CHECK_INT (ann_mode[0], 0700);
  CHECK_INT (perm ("d"), 0777);
  CHECK (mdp ("e", &wd, false, 0755, 0777, NOUID, getegid (), true));
  CHECK_INT (ann_mode[0], 0700);
  CHECK_INT (perm ("e"), 0755);
}

TEST (create_with_owner_and_no_mode_bits_stays_private)
{
  /* MODE_BITS 0 says "keep whatever mode": the private creation mode.  */
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0777, 0, geteuid (), getegid (), true));
  CHECK_INT (perm ("d"), 0700);
}

TEST (create_owner_change_denied)
{
  base_init ();
  need_non_root ();
  umask (022);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("d", &wd, false, 0777, 0777, geteuid () + 1, NOGID, true));
  CHECK_STR (err_text (),
             "mkdir: cannot change owner and permissions of 'd': "
             "Operation not permitted\n");
  /* Made and announced before the chown failed; left private.  */
  CHECK_INT (nann, 1);
  CHECK_INT (perm ("d"), 0700);
}

TEST (create_group_change_denied)
{
  base_init ();
  need_non_root ();
  umask (022);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("d", &wd, true, 0755, 0777, NOUID, getegid () + 1, false));
  CHECK_STR (err_text (),
             "mkdir: cannot change owner and permissions of 'd': "
             "Operation not permitted\n");
  CHECK_INT (perm ("d"), 0700);
}

TEST (create_with_ancestors)
{
  base_init ();
  umask (022);
  struct savewd wd;
  CHECK (mdp ("a/b/c", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_INT (nanc, 2);
  CHECK_INT (nann, 1);                  /* only DIR itself is announced */
  CHECK_STR (ann[0], "a/b/c");          /* with the full, restored name */
  CHECK_INT (ann_mode[0], 0755);
  /* The working directory is left in DIR's parent.  */
  CHECK (cwd_is (in_base ("a/b")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK_INT (savewd_restore (&wd, 0), 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("a"), 0755);
  CHECK_INT (perm ("a/b"), 0755);
  CHECK_INT (perm ("a/b/c"), 0755);
}

TEST (create_with_ancestors_and_mode)
{
  base_init ();
  umask (077);
  struct savewd wd;
  CHECK (mdp ("a/b", &wd, true, 0751, 0777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0700);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("a"), 0700);         /* ancestors: MAKE_ANCESTOR's business */
  CHECK_INT (perm ("a/b"), 0751);
}

TEST (create_trailing_slash_and_dots)
{
  base_init ();
  umask (022);
  struct savewd wd;
  CHECK (mdp ("x/y/", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (ann[0], "x/y/");
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK (S_ISDIR (file_mode ("x/y")));
  CHECK (mdp ("./p/../q", &wd, true, 0777, 0, NOUID, NOGID, true));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK (S_ISDIR (file_mode ("p")));
  CHECK (S_ISDIR (file_mode ("q")));
}

TEST (create_absolute_name)
{
  base_init ();
  umask (022);
  struct savewd wd;
  CHECK (mdp (in_base ("abs"), &wd, false, 0777, 0777, NOUID, NOGID, true));
  CHECK_INT (perm ("abs"), 0777);
  CHECK (mdp (in_base ("n/m"), &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (ann[0], in_base ("n/m"));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK (S_ISDIR (file_mode ("n/m")));
}

TEST (create_unreadable_new_dir_fixed_after_chdir)
{
  /* Mode 0333 (no read): the new directory cannot be opened, so it is
     entered with chdir and fixed up as "."; the working directory is left
     inside it.  */
  base_init ();
  need_non_root ();
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0333, 0777, NOUID, NOGID, true));
  CHECK (cwd_is (in_base ("d")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK_INT (savewd_restore (&wd, 0), 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("d"), 0333);
}

TEST (create_unreadable_unsearchable_new_dir_fixed_by_name)
{
  /* Mode 0222: neither open nor chdir works (EACCES); the directory is
     fixed up by name, without following symlinks (lchmod).  */
  base_init ();
  need_non_root ();
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 04222, 07777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0200);        /* 04222 & ~(S_IWGRP | S_IWOTH) */
  CHECK (cwd_is (BASE));
  CHECK_INT (perm ("d"), 04222);
}

TEST (create_unreadable_with_ancestors)
{
  base_init ();
  need_non_root ();
  umask (0);
  struct savewd wd;
  CHECK (mdp ("a/d", &wd, true, 0222, 0777, NOUID, NOGID, true));
  CHECK (cwd_is (in_base ("a")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("a/d"), 0222);
}

TEST (create_unreadable_new_dir_in_unreadable_cwd_forks)
{
  /* "." cannot be saved either: entering the new directory forks.  The
     parent returns true at once; the child finishes the job.  */
  base_init ();
  umask (0);
  unreadable_cwd ();
  struct savewd wd;
  pid_t me = getpid ();
  bool r = mdp ("d", &wd, false, 0333, 0777, NOUID, NOGID, true);
  if (getpid () != me)
    {
      bool ok = r && cwd_is (in_base ("d")) && wd.state == FORKING_STATE
                && wd.val.child == 0 && perm (in_base ("d")) == 0333;
      UNIT_EXIT (ok ? 21 : 1);
    }
  CHECK (r);
  CHECK (cwd_is (BASE));
  CHECK_INT (nann, 1);                  /* announced before the fork */
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK_INT (savewd_restore (&wd, 0), 21);
}

TEST (create_stale_errno_does_not_leak_into_result)
{
  /* With MAKE_ANCESTOR and a one-component DIR, mkancesdirs returns 0
     without touching errno; an unrelated errno left by the caller (here
     ENOENT, which would make make_dir_parents skip straight to the error
     report) must not be mistaken for a failure.  */
  base_init ();
  umask (022);
  struct savewd wd;
  err_begin ();
  errno = ENOENT;
  CHECK (mdp ("d", &wd, true, 0777, 0, NOUID, NOGID, true));
  errno = ENOTDIR;
  CHECK (mdp ("e", &wd, true, 0700, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), "");
  CHECK_INT (perm ("d"), 0755);
  CHECK_INT (perm ("e"), 0700);
  CHECK_INT (nanc, 0);
}

TEST (create_setuid_only_mode_bits)
{
  /* MODE_BITS = S_ISUID alone (mkdir -m u+s under umask 0): no permission
     bit is managed, but the special bit makes the directory start without
     group/other write and then be chmodded to MODE.  */
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 04777, S_ISUID, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0755);
  CHECK_INT (perm ("d"), 04777);
  /* Same for S_ISGID alone.  */
  CHECK (mdp ("e", &wd, false, 02777, S_ISGID, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0755);
  CHECK_INT (perm ("e"), 02777);
}

TEST (create_no_mode_bits_unreadable_dir_is_not_entered)
{
  /* MODE has permission bits but MODE_BITS does not (the umask is fine):
     the new directory is left as made; nothing opens or enters it, even
     though it is unreadable (opening would fail and chdir would enter it). */
  base_init ();
  need_non_root ();
  umask (0);
  struct savewd wd;
  CHECK (mdp ("d", &wd, false, 0333, 0, NOUID, NOGID, true));
  CHECK_INT (perm ("d"), 0333);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, INITIAL_STATE);
  /* A special bit in MODE (S_ISVTX) does force the fix-up: the dir is
     entered with chdir; GNU stays 01311 (the XFAIL
     create_sticky_only_mode_bits_keeps_group_other_write: MODE_BITS 0), any
     other tree must give 01333.  */
  CHECK (mdp ("e", &wd, false, 01333, 0, NOUID, NOGID, true));
  CHECK (cwd_is (in_base ("e")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK_INT (savewd_restore (&wd, 0), 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("e"), GNU_BUG (01311, 01333));
}

TEST (create_owner_request_without_mode_bits_still_chowns)
{
  /* An OWNER request always means a fix-up, even with MODE_BITS 0: the
     (denied) chown is reported.  */
  base_init ();
  need_non_root ();
  umask (022);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("d", &wd, false, 0777, 0, geteuid () + 1, NOGID, true));
  CHECK_STR (err_text (),
             diag ("cannot change owner and permissions of %s", "d", EPERM));
  CHECK_INT (perm ("d"), 0700);
}

/* ANNOUNCE that swaps the new directory for a symlink to "other", as a
   racing process could between mkdir and the fix-up.  */
static void
announce_swap (char const *dir, void *options)
{
  (void) options;
  nann++;
  snprintf (ann[0], sizeof ann[0], "%s", dir);
  /* With MAKE_ANCESTOR the working directory is DIR's parent.  */
  char const *s = strrchr (dir, '/');
  char const *name = s ? s + 1 : dir;
  if (rename (name, "moved") != 0 || symlink ("other", name) != 0)
    UNIT_FAIL ("swap: %s", strerror (errno));
}

TEST (create_fixup_does_not_follow_swapped_symlink)
{
  /* The just-made directory is opened with O_NOFOLLOW: a symlink planted
     in its place is refused (ENOTDIR) instead of chmodding its target.  */
  base_init ();
  umask (022);
  make_dir ("other", 0700);
  err_begin ();
  struct savewd wd;
  savewd_init (&wd);
  char d[] = "d";
  nann = 0;
  CHECK (!make_dir_parents (d, &wd, NULL, NULL, 0777, announce_swap, 0777,
                            NOUID, NOGID, true));
  CHECK_INT (nann, 1);
  CHECK_STR (err_text (), diag ("cannot create directory %s", "d", ENOTDIR));
  CHECK_INT (perm ("other"), 0700);
  CHECK_INT (perm ("moved"), 0755);
  CHECK (cwd_is (BASE));
  CHECK (!fd_open (3));
}

TEST (create_fixup_swapped_symlink_with_ancestors)
{
  base_init ();
  umask (022);
  make_dir ("a", 0755);
  make_dir ("a/other", 0700);
  err_begin ();
  struct savewd wd;
  savewd_init (&wd);
  char d[] = "a/d";
  nann = 0;
  CHECK (!make_dir_parents (d, &wd, make_ancestor, NULL, 0777, announce_swap,
                            0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "a/d", ENOTDIR));
  CHECK_INT (perm (in_base ("a/other")), 0700);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}
