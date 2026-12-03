/* Contract "mkancesdirs": failures -- -1 with the errno of the first
   ancestor that could not be made or used (ENOTDIR, EEXIST for a dangling
   symlink, EACCES, the errno of a failed creation), ancestors made before
   the failure stay, nothing written, PATH/umask/working directory unchanged.
   Adapted from visible/unit/test_mkancesdirs_errors.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

/* An existing ancestor that is not a directory: ENOTDIR.  */
CONTRACT_TEST (anc_err_nondirectory_ancestors, "mkancesdirs", "-p")
{
  make_dir ("d", 0755);
  write_file ("d/f", "z", 0644);
  CHECK (symlink ("f", "d/lf") == 0);
  CHECK (mkfifo ("d/ff", 0600) == 0);
  char const *names[] = { "d/f/x", "d/f/x/y", "d/lf/x/y", "d/ff/x", "./d//f/./x/", "d/f/../x/y" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      errno = 0;
      int rc = mkancesdirs (names[i]);
      if (rc != -1 || errno != ENOTDIR)
        UNIT_FAIL ("mkancesdirs (\"%s\") == %d, errno %s; expected -1, ENOTDIR",
                   names[i], rc, strerror (errno));
    }
  CHECK_INT (count_entries ("d"), 3);
  CHECK_INT (count_entries ("."), 1);
}

/* A dangling symlink ancestor: EEXIST, its target is not created.  */
CONTRACT_TEST (anc_err_dangling_symlink_ancestor, "mkancesdirs", "-p")
{
  CHECK (symlink ("phantom", "dang") == 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("dang/x/y"), -1);
  CHECK_ERRNO (EEXIST);
  /* deeper, behind a symlink to a directory */
  make_dir ("real", 0755);
  CHECK (symlink ("real", "pre") == 0);
  CHECK (symlink ("../phantom2", "real/dang2") == 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("pre/dang2/z"), -1);
  CHECK_ERRNO (EEXIST);
  CHECK (!exists ("phantom") && !exists ("phantom2"));
  CHECK_INT (count_entries ("real"), 1);
}

/* An existing ancestor that cannot be searched: EACCES.  */
CONTRACT_TEST (anc_err_unsearchable_ancestor, "mkancesdirs", "-p")
{
  if (geteuid () == 0)
    SKIP ("needs a normal user");
  make_dir ("rw", 0600);
  errno = 0;
  CHECK_INT (mkancesdirs ("rw/x/y"), -1);
  CHECK_ERRNO (EACCES);
  /* nothing to create, but the ancestor still has to be searched */
  errno = 0;
  CHECK_INT (mkancesdirs ("rw/leaf"), -1);
  CHECK_ERRNO (EACCES);
  make_dir ("none", 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("none/a/b/c"), -1);
  CHECK_ERRNO (EACCES);
  make_dir ("outer", 0755);
  make_dir ("outer/mid", 0755);
  CHECK (chmod ("outer", 0644) == 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("outer/mid/x"), -1);
  CHECK_ERRNO (EACCES);
  CHECK (chmod ("outer", 0755) == 0);
  CHECK_INT (count_entries ("outer/mid"), 0);
}

/* A missing ancestor in an unwritable directory: EACCES; ancestors made
   before stay.  */
CONTRACT_TEST (anc_err_unwritable_parent, "mkancesdirs", "-p")
{
  if (geteuid () == 0)
    SKIP ("needs a normal user");
  make_dir ("lock", 0555);
  errno = 0;
  CHECK_INT (mkancesdirs ("new1/new2/../../lock/x/y"), -1);
  CHECK_ERRNO (EACCES);
  CHECK (IS_DIR ("new1/new2"));
  CHECK_INT (count_entries ("lock"), 0);
  /* only the final component would go there: fine */
  CHECK_INT (mkancesdirs ("lock/x"), 0);
}

/* mkdir of a missing ancestor fails: that errno; ancestors made before stay,
   nothing after.  */
CONTRACT_TEST (anc_err_injected_mkdir_errnos, "mkancesdirs", "-p")
{
  contract_fault_mkdir ("i2", ENOSPC, 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("i1/i2/i3/i4"), -1);
  CHECK_ERRNO (ENOSPC);
  CHECK (IS_DIR ("i1") && count_entries ("i1") == 0);
  contract_fault_clear ();
  contract_fault_mkdir ("i3", EDQUOT, 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("i1/i2/i3/i4"), -1);
  CHECK_ERRNO (EDQUOT);
  CHECK (IS_DIR ("i1/i2") && count_entries ("i1/i2") == 0);
  contract_fault_clear ();
  contract_fault_mkdir ("j1", EPERM, 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("j1/j2"), -1);
  CHECK_ERRNO (EPERM);
  contract_fault_clear ();
  contract_fault_mkdir ("k1", EMLINK, 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("i1/i2/k1/k2"), -1);
  CHECK_ERRNO (EMLINK);
  contract_fault_clear ();
  CHECK_INT (count_entries ("."), 1);
  CHECK_INT (count_entries ("i1/i2"), 0);
}

/* An existing ancestor is used even if mkdir on it reports another error.  */
CONTRACT_TEST (anc_err_existing_ancestor_despite_mkdir_error, "mkancesdirs", "-p")
{
  make_dir ("have", 0711);
  contract_fault_mkdir ("have", EROFS, 0);
  CHECK_INT (mkancesdirs ("have/sub/z"), 0);
  contract_fault_clear ();
  CHECK (IS_DIR ("have/sub") && !exists ("have/sub/z"));
  CHECK_MODE (PERM ("have"), 0711);
}

/* An ancestor name longer than NAME_MAX: ENAMETOOLONG.  */
CONTRACT_TEST (anc_err_name_too_long, "mkancesdirs", "-p")
{
  char longname[300], path[400];
  memset (longname, 'k', 256);
  longname[256] = '\0';
  snprintf (path, sizeof path, "fine/%s/z", longname);
  errno = 0;
  CHECK_INT (mkancesdirs (path), -1);
  CHECK_ERRNO (ENAMETOOLONG);
  CHECK (IS_DIR ("fine") && count_entries ("fine") == 0);
}

/* After a failure: PATH, umask and working directory unchanged, nothing on
   stdout or stderr.  */
CONTRACT_TEST (anc_err_state_after_failure, "mkancesdirs", "-p")
{
  umask (0062);
  remember_cwd ();
  write_file ("blk", "", 0644);
  char buf[] = "nf/./nf2/../../blk/x/y";
  int rc;
  RUN_CAPTURED (rc, mkancesdirs (buf) == -1 && errno == ENOTDIR ? 9 : 10);
  CHECK_INT (rc, 9);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  errno = 0;
  CHECK_INT (mkancesdirs (buf), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_STR (buf, "nf/./nf2/../../blk/x/y");
  CHECK (cwd_is (test_dir));
  CHECK_MODE (cur_umask (), 0062);
  CHECK_MODE (PERM ("nf"), 0715);
  CHECK_MODE (PERM ("nf/nf2"), 0715);
}

/* An ancestor that is a symlink loop: -1 with ELOOP or EEXIST.  */
CONTRACT_TEST (anc_err_symlink_loop, "mkancesdirs", "-p")
{
  CHECK (symlink ("spin", "spin") == 0);
  CHECK (symlink ("q2", "q1") == 0);
  CHECK (symlink ("q1", "q2") == 0);
  char const *names[] = { "spin/x", "q1/a/b", "./q2//c/", "spin/../z/w" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      errno = 0;
      int rc = mkancesdirs (names[i]);
      if (rc != -1 || (errno != ELOOP && errno != EEXIST))
        UNIT_FAIL ("mkancesdirs (\"%s\") == %d, errno %s; expected -1, ELOOP or EEXIST",
                   names[i], rc, strerror (errno));
    }
  CHECK_INT (mkancesdirs ("spin"), 0);
  CHECK_INT (count_entries ("."), 3);
}

/* In a working directory this user cannot read: failures are reported,
   success is silent, the working directory stays.  */
CONTRACT_TEST (anc_unreadable_cwd_failures, "mkancesdirs", "-p")
{
  remember_cwd ();
  write_file ("slab", "", 0600);
  CHECK (chmod (".", 0300) == 0);
  int rc;
  RUN_CAPTURED (rc, mkancesdirs ("h1/h2/h3") == 0 ? 3 : 4);
  errno = 0;
  int r1 = mkancesdirs ("slab/x/y");
  int e1 = errno;
  errno = 0;
  int r2 = mkancesdirs ("g1/g2/../../slab/q/r");
  int e2 = errno;
  contract_fault_mkdir ("k2", ENOSPC, 0);
  errno = 0;
  int r3 = mkancesdirs ("k1/k2/k3/k4");
  int e3 = errno;
  contract_fault_clear ();
  bool same = cwd_is (test_dir);
  CHECK (chmod (".", 0700) == 0);
  CHECK_INT (rc, 3);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("h1/h2") && !exists ("h1/h2/h3"));
  CHECK_INT (r1, -1);
  errno = e1;
  CHECK_ERRNO (ENOTDIR);
  CHECK_INT (r2, -1);
  errno = e2;
  CHECK_ERRNO (ENOTDIR);
  CHECK (IS_DIR ("g1/g2"));
  CHECK_INT (r3, -1);
  errno = e3;
  CHECK_ERRNO (ENOSPC);
  CHECK (IS_DIR ("k1") && !exists ("k1/k2"));
  CHECK (same);
}

/* Standard input closed: same results, working directory unchanged.  */
CONTRACT_TEST (anc_closed_stdin, "mkancesdirs", "-p")
{
  umask (022);
  remember_cwd ();
  write_file ("flat", "", 0600);
  close (STDIN_FILENO);
  CHECK_INT (mkancesdirs ("a1/a2/a3/a4"), 0);
  CHECK (cwd_is (test_dir));
  CHECK_INT (mkancesdirs ("a1/a2/a5/a6"), 0);
  CHECK (cwd_is (test_dir));
  errno = 0;
  CHECK_INT (mkancesdirs ("flat/x/y"), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK (cwd_is (test_dir));
  CHECK (IS_DIR ("a1/a2/a3") && !exists ("a1/a2/a3/a4") && IS_DIR ("a1/a2/a5"));
  CHECK_MODE (PERM ("a1"), 0755);
}
