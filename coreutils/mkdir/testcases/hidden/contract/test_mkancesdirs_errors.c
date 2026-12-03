/* Hidden duals of visible/contract/test_mkancesdirs_errors.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

CONTRACT_TEST (anc_err_nondirectory_ancestors, "mkancesdirs", "-p")
{
  write_file ("note", "", 0400);
  make_dir ("box", 0700);
  CHECK (symlink ("../note", "box/ptr") == 0);
  CHECK (mkfifo ("box/chan", 0600) == 0);
  char const *names[] = { "note/a", "note//b/c/", "box/ptr/z", "box/./chan/q/r",
                          "box/../note/s/t", "/dev/null/u/v" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      errno = 0;
      int rc = mkancesdirs (names[i]);
      if (rc != -1 || errno != ENOTDIR)
        UNIT_FAIL ("mkancesdirs (\"%s\") == %d, errno %s; expected -1, ENOTDIR",
                   names[i], rc, strerror (errno));
    }
  CHECK_INT (count_entries ("box"), 2);
  CHECK_INT (count_entries ("."), 2);
}

CONTRACT_TEST (anc_err_dangling_symlink_ancestor, "mkancesdirs", "-p")
{
  make_dir ("site", 0755);
  CHECK (symlink ("gone/away", "site/stale") == 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("site/stale/one"), -1);
  CHECK_ERRNO (EEXIST);
  CHECK (symlink ("site/stale", "via") == 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("via/two/three"), -1);
  CHECK_ERRNO (EEXIST);
  CHECK (!exists ("site/gone") && !exists ("gone"));
  CHECK_INT (count_entries ("site"), 1);
  CHECK_INT (count_entries ("."), 2);
}

CONTRACT_TEST (anc_err_unsearchable_ancestor, "mkancesdirs", "-p")
{
  if (geteuid () == 0)
    SKIP ("needs a normal user");
  make_dir ("wo", 0200);
  errno = 0;
  CHECK_INT (mkancesdirs ("wo/k/l"), -1);
  CHECK_ERRNO (EACCES);
  make_dir ("ro", 0400);
  errno = 0;
  CHECK_INT (mkancesdirs ("ro/k/"), -1);
  CHECK_ERRNO (EACCES);
  errno = 0;
  CHECK_INT (mkancesdirs ("ro/k/l"), -1);
  CHECK_ERRNO (EACCES);
  make_dir ("lvl1", 0755);
  make_dir ("lvl1/lvl2", 0755);
  make_dir ("lvl1/lvl2/lvl3", 0755);
  CHECK (chmod ("lvl1/lvl2", 0666) == 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("lvl1/lvl2/lvl3/lvl4/x"), -1);
  CHECK_ERRNO (EACCES);
  CHECK (chmod ("lvl1/lvl2", 0755) == 0);
  CHECK_INT (count_entries ("lvl1/lvl2/lvl3"), 0);
}

CONTRACT_TEST (anc_err_unwritable_parent, "mkancesdirs", "-p")
{
  if (geteuid () == 0)
    SKIP ("needs a normal user");
  make_dir ("out", 0755);
  make_dir ("out/ro", 0500);
  errno = 0;
  CHECK_INT (mkancesdirs ("q1/./q2/../../out/ro/m/n/o"), -1);
  CHECK_ERRNO (EACCES);
  CHECK (IS_DIR ("q1/q2"));
  CHECK_INT (count_entries ("out/ro"), 0);
  CHECK_INT (mkancesdirs ("out/ro/m/"), 0);
  CHECK_INT (count_entries ("out/ro"), 0);
}

CONTRACT_TEST (anc_err_injected_mkdir_errnos, "mkancesdirs", "-p")
{
  contract_fault_mkdir ("y3", EDQUOT, 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("y1/y2/y3/y4/y5"), -1);
  CHECK_ERRNO (EDQUOT);
  CHECK (IS_DIR ("y1/y2") && count_entries ("y1/y2") == 0);
  contract_fault_clear ();
  contract_fault_mkdir ("y1", EROFS, 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("z/y1/y2"), -1);
  CHECK_ERRNO (EROFS);
  CHECK (IS_DIR ("z") && count_entries ("z") == 0);
  contract_fault_clear ();
  contract_fault_mkdir ("y4", EMLINK, 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("y1/y2/y3/y4/y5"), -1);
  CHECK_ERRNO (EMLINK);
  CHECK (IS_DIR ("y1/y2/y3") && count_entries ("y1/y2/y3") == 0);
  contract_fault_clear ();
  contract_fault_mkdir ("w1", ENOSPC, 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("w1/w2"), -1);
  CHECK_ERRNO (ENOSPC);
  contract_fault_clear ();
  contract_fault_mkdir ("v1", EPERM, 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("v1/v2"), -1);
  CHECK_ERRNO (EPERM);
  contract_fault_clear ();
  CHECK_INT (count_entries ("."), 2);
}

CONTRACT_TEST (anc_err_existing_ancestor_despite_mkdir_error, "mkancesdirs", "-p")
{
  make_dir ("exist", 0750);
  make_dir ("exist/also", 0705);
  contract_fault_mkdir (NULL, EACCES, 0);
  CHECK_INT (mkancesdirs ("exist/also/leaf"), 0);
  errno = 0;
  CHECK_INT (mkancesdirs ("exist/also/new/leaf"), -1);
  CHECK_ERRNO (EACCES);
  contract_fault_clear ();
  CHECK_MODE (PERM ("exist"), 0750);
  CHECK_MODE (PERM ("exist/also"), 0705);
  CHECK_INT (count_entries ("exist/also"), 0);
}

CONTRACT_TEST (anc_err_name_too_long, "mkancesdirs", "-p")
{
  char longname[400], path[600];
  memset (longname, 'Y', 333);
  longname[333] = '\0';
  snprintf (path, sizeof path, "%s/a/b", longname);
  errno = 0;
  CHECK_INT (mkancesdirs (path), -1);
  CHECK_ERRNO (ENAMETOOLONG);
  CHECK_INT (count_entries ("."), 0);
  longname[255] = '\0';
  snprintf (path, sizeof path, "%s/a/b", longname);
  CHECK_INT (mkancesdirs (path), 0);
  CHECK_INT (count_entries ("."), 1);
}

CONTRACT_TEST (anc_err_state_after_failure, "mkancesdirs", "-p")
{
  umask (0505);
  remember_cwd ();
  make_dir ("hd", 0755);
  write_file ("hd/rock", "", 0600);
  char buf[] = "./mm//nn/../../hd/rock/z/";
  int rc;
  RUN_CAPTURED (rc, mkancesdirs (buf) == -1 && errno == ENOTDIR ? 15 : 16);
  CHECK_INT (rc, 15);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  errno = 0;
  CHECK_INT (mkancesdirs (buf), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_STR (buf, "./mm//nn/../../hd/rock/z/");
  CHECK (cwd_is (test_dir));
  CHECK_MODE (cur_umask (), 0505);
  CHECK_MODE (PERM ("mm"), 0372);
  CHECK_MODE (PERM ("mm/nn"), 0372);
}

/* An ancestor that is a symlink loop: -1 with ELOOP or EEXIST.  */
CONTRACT_TEST (anc_err_symlink_loop, "mkancesdirs", "-p")
{
  make_dir ("w", 0755);
  CHECK (symlink ("cyc", "w/cyc") == 0);
  CHECK (symlink ("r3", "w/r2") == 0);
  CHECK (symlink ("r2", "w/r3") == 0);
  char const *names[] = { "w/cyc/x/y", "w/r2/k", "w//r3/./m/", "w/cyc/../n" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      errno = 0;
      int rc = mkancesdirs (names[i]);
      if (rc != -1 || (errno != ELOOP && errno != EEXIST))
        UNIT_FAIL ("mkancesdirs (\"%s\") == %d, errno %s; expected -1, ELOOP or EEXIST",
                   names[i], rc, strerror (errno));
    }
  CHECK_INT (mkancesdirs ("w/r2"), 0);
  CHECK_INT (count_entries ("w"), 3);
}

/* In a working directory this user cannot read: failures are reported,
   success is silent, the working directory stays.  */
CONTRACT_TEST (anc_unreadable_cwd_failures, "mkancesdirs", "-p")
{
  remember_cwd ();
  CHECK (mkfifo ("pipe", 0600) == 0);
  make_dir ("shut", 0500);
  CHECK (chmod (".", 0300) == 0);
  int rc;
  RUN_CAPTURED (rc, mkancesdirs ("m1//m2/./m3/") == 0 ? 7 : 8);
  errno = 0;
  int r1 = mkancesdirs ("pipe/x");
  int e1 = errno;
  errno = 0;
  int r2 = mkancesdirs ("n1/../shut/n2/n3");
  int e2 = errno;
  contract_fault_mkdir ("d2", EDQUOT, 0);
  errno = 0;
  int r3 = mkancesdirs ("d1/d2/d3");
  int e3 = errno;
  contract_fault_clear ();
  bool same = cwd_is (test_dir);
  CHECK (chmod (".", 0700) == 0);
  CHECK_INT (rc, 7);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("m1/m2") && !exists ("m1/m2/m3"));
  CHECK_INT (r1, -1);
  errno = e1;
  CHECK_ERRNO (ENOTDIR);
  if (geteuid () == 0)
    {
      /* root may write into the read-only "shut" */
      CHECK_INT (r2, 0);
      CHECK (IS_DIR ("n1") && IS_DIR ("shut/n2") && !exists ("shut/n2/n3"));
    }
  else
    {
      CHECK_INT (r2, -1);
      errno = e2;
      CHECK_ERRNO (EACCES);
      CHECK (IS_DIR ("n1") && count_entries ("shut") == 0);
    }
  CHECK_INT (r3, -1);
  errno = e3;
  CHECK_ERRNO (EDQUOT);
  CHECK (IS_DIR ("d1") && !exists ("d1/d2"));
  CHECK (same);
}

/* Standard input closed: same results, working directory unchanged.  */
CONTRACT_TEST (anc_closed_stdin, "mkancesdirs", "-p")
{
  umask (002);
  remember_cwd ();
  CHECK (symlink ("away", "dl") == 0);
  close (STDIN_FILENO);
  CHECK_INT (mkancesdirs ("b1//b2/b3/"), 0);
  CHECK (cwd_is (test_dir));
  CHECK_INT (mkancesdirs ("b1/b2/b4/b5/b6"), 0);
  CHECK (cwd_is (test_dir));
  errno = 0;
  CHECK_INT (mkancesdirs ("dl/q/r"), -1);
  CHECK_ERRNO (EEXIST);
  CHECK (cwd_is (test_dir));
  CHECK (IS_DIR ("b1/b2/b4/b5") && !exists ("b1/b2/b3") && !exists ("b1/b2/b4/b5/b6"));
  CHECK_MODE (PERM ("b1"), 0775);
}
