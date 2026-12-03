/* mkdir-p.c (gnulib): make_dir_parents creating a new directory (hidden
   dual of test_mkdir-p_create.c: same behaviours, different names, modes,
   umasks and expected results) -- the creation mode (umask, owner and
   special-bit safety masks), the fix-up (MODE_BITS vs umask, ownership,
   special bits), ANNOUNCE, ancestors made through MAKE_ANCESTOR, the
   working directory left behind, and the paths where the new directory
   cannot be opened (chdir, by-name chmod, forking fallback).  */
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
  umask (027);
  struct savewd wd;
  CHECK (mdp ("fresh", &wd, false, 0777, 0, NOUID, NOGID, true));
  CHECK_INT (perm ("fresh"), 0750);
  CHECK (S_ISDIR (file_mode ("fresh")));
  CHECK_INT (nann, 1);
  CHECK_STR (ann[0], "fresh");
  CHECK_INT (ann_mode[0], 0750);
  CHECK_INT (wd.state, INITIAL_STATE);
  CHECK (cwd_is (BASE));
  CHECK (!fd_open (3));
}

TEST (create_preserve_flag_ignored_for_new_dir)
{
  umask (002);
  struct savewd wd;
  CHECK (mdp ("nd", &wd, false, 0777, 0, NOUID, NOGID, false));
  CHECK_INT (perm ("nd"), 0775);
  CHECK_INT (nann, 1);
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (create_mode_bits_override_umask)
{
  base_init ();
  umask (066);
  struct savewd wd;
  CHECK (mdp ("wide", &wd, false, 0775, 0777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0711);        /* created under the umask */
  CHECK_INT (perm ("wide"), 0775);      /* then chmodded */
  CHECK_INT (wd.state, INITIAL_STATE);
  CHECK (cwd_is (BASE));
  CHECK (!fd_open (3));
}

TEST (create_explicit_mode_below_umask)
{
  umask (002);
  struct savewd wd;
  CHECK (mdp ("p1", &wd, false, 0710, 0777, NOUID, NOGID, true));
  CHECK_INT (perm ("p1"), 0710);
  CHECK (mdp ("p2", &wd, false, 0745, 0777, NOUID, NOGID, true));
  CHECK_INT (perm ("p2"), 0745);
}

TEST (create_mode_zero_needs_no_fixup)
{
  umask (077);
  struct savewd wd;
  CHECK (mdp ("zero", &wd, false, 0, 0700, NOUID, NOGID, true));
  CHECK_INT (perm ("zero"), 0);
  CHECK_INT (wd.state, INITIAL_STATE);
}

TEST (create_partial_mode_bits)
{
  /* Only group-read is managed (mkdir -m g+r under umask 077).  */
  umask (077);
  struct savewd wd;
  CHECK (mdp ("gr", &wd, false, 0740, 0040, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0700);
  CHECK_INT (perm ("gr"), 0740);
}

TEST (create_mode_bits_outside_mask_still_applied)
{
  /* MODE | (old & ~MODE_BITS): MODE's bits outside MODE_BITS land too.  */
  umask (077);
  struct savewd wd;
  CHECK (mdp ("ox", &wd, false, 0775, 0005, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0700);
  CHECK_INT (perm ("ox"), 0775);
}

TEST (create_setgid_created_without_group_other_write)
{
  umask (0);
  struct savewd wd;
  CHECK (mdp ("sg", &wd, false, 02770, 07777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0750);
  CHECK_INT (perm ("sg"), 02770);
}

TEST (create_setuid)
{
  umask (0);
  struct savewd wd;
  CHECK (mdp ("su", &wd, false, 04711, 07777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0711);
  CHECK_INT (perm ("su"), 04711);
}

TEST (create_setid_bits_only_in_mode_bits)
{
  /* MODE_BITS manages (clears) setuid: a special request too.  */
  umask (0);
  struct savewd wd;
  CHECK (mdp ("clr", &wd, false, 0775, 04777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0755);
  CHECK_INT (perm ("clr"), 0775);
}

TEST (create_sticky_restricts_initial_mode)
{
  umask (0);
  struct savewd wd;
  CHECK (mdp ("stk", &wd, false, 01775, 07777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 01755);
  CHECK_INT (perm ("stk"), 01775);
}

TEST_XFAIL (create_sticky_only_mode_bits_keeps_group_other_write,
            "lib/mkdir-p.c:122-128 drops S_IWGRP|S_IWOTH from the mkdir mode "
            "whenever MODE has S_ISVTX, but the fix-up (dirchownmod.c:121) only "
            "chmods bits in MODE_BITS, so with MODE_BITS = S_ISVTX (mkdir -m +t) "
            "the dropped write bits never come back")
{
  /* MODE 01722 with MODE_BITS = S_ISVTX and umask 0: by the doc, bits
     outside MODE_BITS keep what mkdir (MODE) gives, so 01722.  */
  umask (0);
  struct savewd wd;
  CHECK (mdp ("t", &wd, false, 01722, S_ISVTX, NOUID, NOGID, true));
  CHECK_INT (perm ("t"), 01722);
}

TEST (create_with_owner_starts_private)
{
  umask (0);
  struct savewd wd;
  CHECK (mdp ("own", &wd, false, 0775, 0777, geteuid (), NOGID, true));
  CHECK_INT (ann_mode[0], 0700);
  CHECK_INT (perm ("own"), 0775);
  CHECK (mdp ("grp", &wd, false, 0711, 0777, NOUID, getegid (), true));
  CHECK_INT (ann_mode[0], 0700);
  CHECK_INT (perm ("grp"), 0711);
}

TEST (create_with_owner_and_no_mode_bits_stays_private)
{
  umask (022);
  struct savewd wd;
  CHECK (mdp ("priv", &wd, false, 0751, 0, geteuid (), getegid (), true));
  CHECK_INT (perm ("priv"), 0700);
}

TEST (create_owner_change_denied)
{
  base_init ();
  need_non_root ();
  umask (027);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("own", &wd, false, 0750, 0777, geteuid () + 2, NOGID, true));
  CHECK_STR (err_text (),
             "mkdir: cannot change owner and permissions of 'own': "
             "Operation not permitted\n");
  CHECK_INT (nann, 1);
  CHECK_INT (perm ("own"), 0700);
}

TEST (create_group_change_denied)
{
  base_init ();
  need_non_root ();
  gid_t g = getegid () + 2;
  gid_t groups[256];
  int n = getgroups (256, groups);
  for (int i = 0; i < n; i++)
    if (groups[i] == g)
      SKIP ("this user is a member of gid %d", (int) g);
  umask (077);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("team", &wd, true, 0770, 0777, NOUID, g, false));
  CHECK_STR (err_text (),
             "mkdir: cannot change owner and permissions of 'team': "
             "Operation not permitted\n");
  CHECK_INT (perm ("team"), 0700);
}

TEST (create_with_ancestors)
{
  base_init ();
  umask (027);
  struct savewd wd;
  CHECK (mdp ("p/q/r/s", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_INT (nanc, 3);
  CHECK_INT (nann, 1);
  CHECK_STR (ann[0], "p/q/r/s");
  CHECK_INT (ann_mode[0], 0750);
  CHECK (cwd_is (in_base ("p/q/r")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK_INT (savewd_restore (&wd, 0), 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("p"), 0750);
  CHECK_INT (perm ("p/q"), 0750);
  CHECK_INT (perm ("p/q/r"), 0750);
  CHECK_INT (perm ("p/q/r/s"), 0750);
}

TEST (create_with_ancestors_and_mode)
{
  base_init ();
  umask (027);
  struct savewd wd;
  CHECK (mdp ("k/l", &wd, true, 0705, 0777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0700);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("k"), 0750);
  CHECK_INT (perm ("k/l"), 0705);
}

TEST (create_trailing_slash_and_dots)
{
  base_init ();
  umask (022);
  struct savewd wd;
  CHECK (mdp ("m/n//", &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (ann[0], "m/n//");
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK (S_ISDIR (file_mode ("m/n")));
  CHECK (mdp ("u/./../v", &wd, true, 0777, 0, NOUID, NOGID, true));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK (S_ISDIR (file_mode ("u")));
  CHECK (S_ISDIR (file_mode ("v")));
  CHECK (!exists ("u/v"));
}

TEST (create_absolute_name)
{
  base_init ();
  umask (077);
  struct savewd wd;
  CHECK (mdp (in_base ("absdir"), &wd, false, 0770, 0777, NOUID, NOGID, true));
  CHECK_INT (perm ("absdir"), 0770);
  CHECK (mdp (in_base ("g/h/i"), &wd, true, 0777, 0, NOUID, NOGID, true));
  CHECK_STR (ann[0], in_base ("g/h/i"));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK (S_ISDIR (file_mode ("g/h/i")));
}

TEST (create_unreadable_new_dir_fixed_after_chdir)
{
  base_init ();
  need_non_root ();
  umask (022);
  struct savewd wd;
  CHECK (mdp ("wx", &wd, false, 0300, 0777, NOUID, NOGID, true));
  CHECK (cwd_is (in_base ("wx")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK_INT (savewd_restore (&wd, 0), 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("wx"), 0300);
}

TEST (create_unreadable_unsearchable_new_dir_fixed_by_name)
{
  base_init ();
  need_non_root ();
  umask (0);
  struct savewd wd;
  CHECK (mdp ("wo", &wd, false, 02202, 07777, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0200);        /* 02202 & ~(S_IWGRP | S_IWOTH) */
  CHECK (cwd_is (BASE));
  CHECK_INT (perm ("wo"), 02202);
}

TEST (create_unreadable_with_ancestors)
{
  base_init ();
  need_non_root ();
  umask (0);
  struct savewd wd;
  CHECK (mdp ("z/y", &wd, true, 0220, 0777, NOUID, NOGID, true));
  CHECK (cwd_is (in_base ("z")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("z/y"), 0220);
}

TEST (create_unreadable_new_dir_in_unreadable_cwd_forks)
{
  base_init ();
  umask (0);
  unreadable_cwd ();
  struct savewd wd;
  pid_t me = getpid ();
  bool r = mdp ("kid", &wd, false, 0331, 0777, NOUID, NOGID, true);
  if (getpid () != me)
    {
      bool ok = r && cwd_is (in_base ("kid")) && wd.state == FORKING_STATE
                && wd.val.child == 0 && perm (in_base ("kid")) == 0331;
      UNIT_EXIT (ok ? 31 : 1);
    }
  CHECK (r);
  CHECK (cwd_is (BASE));
  CHECK_INT (nann, 1);
  CHECK_INT (wd.state, FORKING_STATE);
  CHECK_INT (savewd_restore (&wd, 0), 31);
}

TEST (create_stale_errno_does_not_leak_into_result)
{
  base_init ();
  umask (027);
  struct savewd wd;
  err_begin ();
  errno = ENOTDIR;
  CHECK (mdp ("first", &wd, true, 0777, 0, NOUID, NOGID, true));
  errno = ENOENT;
  CHECK (mdp ("second", &wd, true, 0710, 0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), "");
  CHECK_INT (perm ("first"), 0750);
  CHECK_INT (perm ("second"), 0710);
  CHECK_INT (nanc, 0);
}

TEST (create_setuid_only_mode_bits)
{
  /* MODE_BITS = one set-ID bit alone: no permission bit managed, but the
     directory starts without group/other write and is chmodded to MODE.  */
  umask (0);
  struct savewd wd;
  CHECK (mdp ("g", &wd, false, 02775, S_ISGID, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0755);
  CHECK_INT (perm ("g"), 02775);
  CHECK (mdp ("u", &wd, false, 04770, S_ISUID, NOUID, NOGID, true));
  CHECK_INT (ann_mode[0], 0750);
  CHECK_INT (perm ("u"), 04770);
}

TEST (create_no_mode_bits_unreadable_dir_is_not_entered)
{
  base_init ();
  need_non_root ();
  umask (0);
  struct savewd wd;
  CHECK (mdp ("plain", &wd, false, 0300, 0, NOUID, NOGID, true));
  CHECK_INT (perm ("plain"), 0300);
  CHECK (cwd_is (BASE));
  CHECK_INT (wd.state, INITIAL_STATE);
  /* S_ISVTX in MODE forces the fix-up: entered with chdir, and the dropped
     group/other write bits stay dropped in GNU (MODE_BITS 0, a GNU bug); any
     other tree must give 01322.  */
  CHECK (mdp ("stuck", &wd, false, 01322, 0, NOUID, NOGID, true));
  CHECK (cwd_is (in_base ("stuck")));
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK_INT (savewd_restore (&wd, 0), 0);
  savewd_finish (&wd);
  CHECK_INT (perm ("stuck"), GNU_BUG (01300, 01322));
}

TEST (create_owner_request_without_mode_bits_still_chowns)
{
  base_init ();
  need_non_root ();
  umask (077);
  err_begin ();
  struct savewd wd;
  CHECK (!mdp ("who", &wd, false, 0755, 0, geteuid () + 2, NOGID, true));
  CHECK_STR (err_text (),
             diag ("cannot change owner and permissions of %s", "who", EPERM));
  CHECK_INT (perm ("who"), 0700);
}

/* ANNOUNCE that swaps the new directory for a symlink to "decoy".  */
static void
announce_swap (char const *dir, void *options)
{
  (void) options;
  nann++;
  snprintf (ann[0], sizeof ann[0], "%s", dir);
  char const *s = strrchr (dir, '/');
  char const *name = s ? s + 1 : dir;
  if (rename (name, "aside") != 0 || symlink ("decoy", name) != 0)
    UNIT_FAIL ("swap: %s", strerror (errno));
}

TEST (create_fixup_does_not_follow_swapped_symlink)
{
  base_init ();
  umask (002);
  make_dir ("decoy", 0710);
  err_begin ();
  struct savewd wd;
  savewd_init (&wd);
  char d[] = "newd";
  nann = 0;
  CHECK (!make_dir_parents (d, &wd, NULL, NULL, 0770, announce_swap, 0777,
                            NOUID, NOGID, true));
  CHECK_INT (nann, 1);
  CHECK_STR (err_text (), diag ("cannot create directory %s", "newd", ENOTDIR));
  CHECK_INT (perm ("decoy"), 0710);
  CHECK_INT (perm ("aside"), 0770);
  CHECK (cwd_is (BASE));
  CHECK (!fd_open (3));
}

TEST (create_fixup_swapped_symlink_with_ancestors)
{
  base_init ();
  umask (022);
  make_dir ("top", 0755);
  make_dir ("top/decoy", 0711);
  err_begin ();
  struct savewd wd;
  savewd_init (&wd);
  char d[] = "top/leaf";
  nann = 0;
  CHECK (!make_dir_parents (d, &wd, make_ancestor, NULL, 0775, announce_swap,
                            0777, NOUID, NOGID, false));
  CHECK_STR (err_text (), diag ("cannot create directory %s", "top/leaf", ENOTDIR));
  CHECK_INT (perm (in_base ("top/decoy")), 0711);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}
