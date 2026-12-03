/* Hidden duals of visible/contract/test_main_parents.c: the same behaviour
   with other names, umasks and expected answers.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

#define TRY "Try 'mkdir --help' for more information.\n"

static bool
ends_with (char const *s, char const *suffix)
{
  size_t a = strlen (s), b = strlen (suffix);
  return a >= b && strcmp (s + a - b, suffix) == 0;
}

CONTRACT_TEST (main_parents, "main", "-p")
{
  mk_umask = 027;
  make_dir ("present", 0711);
  CHECK_INT (MK ("--parents", "r1/r2", "present", "r1/./r3//r4/", "r1/r2"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("r1/r2") && IS_DIR ("r1/r3/r4"));
  CHECK_MODE (PERM ("r1"), 0750);
  CHECK_MODE (PERM ("present"), 0711);
  write_file ("blob", "", 0600);
  CHECK_INT (MK ("-p", "blob/in/deep", "blob"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'blob': Not a directory\n"
             "mkdir: cannot create directory 'blob': File exists\n");
}

CONTRACT_TEST (main_parents_spellings, "main", "-p")
{
  mk_umask = 077;
  CHECK_INT (MK ("--parents", "n1/n2/n3"), 0);
  CHECK_INT (MK ("-p", "-p", "o1/o2"), 0);
  CHECK_INT (MK ("q1/q2", "--parents"), 0);
  CHECK_INT (MK ("-ppp", "r1/r2", "s1/s2/s3"), 0);
  CHECK_INT (MK ("t1/t2", "-p", "u1/u2", "--parents"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("n1/n2/n3") && IS_DIR ("o1/o2") && IS_DIR ("q1/q2") && IS_DIR ("r1/r2")
         && IS_DIR ("s1/s2/s3") && IS_DIR ("t1/t2") && IS_DIR ("u1/u2"));
  CHECK_MODE (PERM ("n1"), 0700);
  CHECK_INT (count_entries ("."), 7);
}

CONTRACT_TEST (main_parents_ancestor_modes, "main", "-p")
{
  static mode_t const um[] = { 07, 055, 0100, 0400, 0222, 0750, 0333, 0644 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      char path[40], anc[40];
      snprintf (anc, sizeof anc, "lvl%zu/a", i);
      snprintf (path, sizeof path, "lvl%zu/a/b/c", i);
      mk_umask = um[i];
      CHECK_INT (MK ("-p", path), 0);
      CHECK_STR (mk_err, "");
      CHECK_MODE (PERM (anc), (0777 & ~um[i]) | 0300);
      CHECK_MODE (PERM (path), 0777 & ~um[i]);
      chmod (path, 0700);
    }
}

CONTRACT_TEST (main_parents_existing_succeeds_unchanged, "main", "-p")
{
  mk_umask = 077;
  make_dir ("proj", 0755);
  make_dir ("proj/src", 0775);
  CHECK (symlink ("proj/src", "s") == 0);
  remember_cwd ();
  char abs[4200];
  snprintf (abs, sizeof abs, "%s//proj/", test_dir);
  CHECK_INT (MK ("-p", "proj/src/", "s", "s/.", abs, "proj/..", "./proj", "//"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("proj"), 0755);
  CHECK_MODE (PERM ("proj/src"), 0775);
  CHECK (S_ISLNK (file_mode ("s")));
  CHECK_INT (MK ("-p", "s/lib/x", "proj/test"), 0);
  CHECK_MODE (PERM ("proj/src"), 0775);
  CHECK_MODE (PERM ("proj/src/lib"), 0700);
  CHECK_MODE (PERM ("proj/test"), 0700);
  CHECK_INT (MK ("-p", "s/lib/x", "proj/test", "s/lib"), 0);
  CHECK_STR (mk_err, "");
}

CONTRACT_TEST (main_parents_errors, "main", "-p")
{
  make_dir ("d", 0755);
  write_file ("d/lockfile", "", 0644);
  CHECK (symlink ("../void", "d/hole") == 0);
  CHECK_INT (MK ("-p", "d/hole/a", "", "d/lockfile/a/b", "fine/x", "d/lockfile", "d/hole"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'd/hole': File exists\n"
             "mkdir: cannot create directory '': No such file or directory\n"
             "mkdir: cannot create directory 'd/lockfile': Not a directory\n"
             "mkdir: cannot create directory 'd/lockfile': File exists\n"
             "mkdir: cannot create directory 'd/hole': File exists\n");
  CHECK (IS_DIR ("fine/x"));
  CHECK (!exists ("void"));
}

CONTRACT_TEST (main_parents_permission_denied_keeps_partial_tree, "main", "-p")
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  mk_umask = 077;
  make_dir ("locked", 0700);
  make_dir ("locked/in", 0700);
  chmod ("locked", 0500);
  make_dir ("unsearchable", 0200);
  CHECK_INT (MK ("-p", "unsearchable/q", "locked/in/ok", "locked/new/x", "good"), 1);
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'unsearchable': Permission denied\n"
             "mkdir: cannot create directory 'locked/new': Permission denied\n");
  CHECK (IS_DIR ("good") && IS_DIR ("locked/in/ok"));
  chmod ("unsearchable", 0700);
  chmod ("locked", 0700);
  CHECK_INT (MK ("-p", "x/y/z/stop"), 0);
  chmod ("x/y/z/stop", 0500);
  CHECK_INT (MK ("-p", "x/y/other", "x/y/z/stop/m/n/o"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'x/y/z/stop/m': Permission denied\n");
  CHECK (IS_DIR ("x/y/other"));
  chmod ("x/y/z/stop", 0700);
  CHECK_INT (count_entries ("x/y/z/stop"), 0);
}

CONTRACT_TEST (main_parents_relative_operands_from_start_dir, "main", "-p")
{
  mk_umask = 027;
  remember_cwd ();
  char abs[4200];
  snprintf (abs, sizeof abs, "%s/far/away/", test_dir);
  CHECK_INT (MK ("-p", "m/n/o", abs, "m/n/p", "far/near", "m/./n/../q", "r", "."), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("m/n/o") && IS_DIR ("far/away") && IS_DIR ("m/n/p") && IS_DIR ("far/near")
         && IS_DIR ("m/q") && IS_DIR ("r"));
  CHECK_INT (count_entries ("."), 3);
  CHECK_INT (count_entries ("m"), 2);
  CHECK_INT (count_entries ("m/n"), 2);
  CHECK_MODE (PERM ("m/q"), 0750);
}

CONTRACT_TEST (main_parents_option_errors, "main", "-p")
{
  CHECK_INT (MK ("--parents"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (MK ("-p", "-p", "--"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (MK ("x/y", "--parents=1"), 1);
  CHECK_STR (mk_out, "");
  CHECK (strncmp (mk_err, "mkdir: ", 7) == 0);
  CHECK (ends_with (mk_err, TRY));
  CHECK_INT (MK ("-Wp", "x/y"), 1);
  CHECK (ends_with (mk_err, TRY));
  CHECK_INT (count_entries ("."), 0);
  CHECK_INT (MK ("--", "--parents", "-p"), 0);
  CHECK (IS_DIR ("--parents") && IS_DIR ("-p"));
}

CONTRACT_TEST (main_parents_injected_ancestor_error, "main", "-p")
{
  contract_fault_mkdir ("first", EDQUOT, 0);
  CHECK_INT (MK ("-p", "ok/1", "first/second/third", "ok/2"), 1);
  contract_fault_clear ();
  CHECK_STR (mk_err, "mkdir: cannot create directory 'first': Disk quota exceeded\n");
  CHECK (!exists ("first") && IS_DIR ("ok/1") && IS_DIR ("ok/2"));
}

CONTRACT_TEST (main_parents_one_operand_outcomes, "main", "-p")
{
  mk_umask = 077;
  CHECK_INT (MK ("--parents", "l1//l2/./l3/"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("l1"), 0700);
  CHECK_MODE (PERM ("l1/l2"), 0700);
  CHECK_MODE (PERM ("l1/l2/l3"), 0700);
  chmod ("l1", 0750);
  CHECK_INT (MK ("--parents", "l1"), 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("l1"), 0750);
  write_file ("l1/l2/item", "", 0600);
  CHECK_INT (MK ("--parents", "l1/l2/item/more"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'l1/l2/item': Not a directory\n");
  CHECK_INT (MK ("--parents", "l1/l2/item"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'l1/l2/item': File exists\n");
  CHECK (!exists ("l1/l2/item/more"));
  CHECK_STR (mk_out, "");
}

CONTRACT_TEST (main_parents_owner_bits_forced_on_ancestors, "main", "-p")
{
  mk_umask = 0222;
  CHECK_INT (MK ("--parents", "c1/c2/c3"), 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("c1"), 0755);
  CHECK_MODE (PERM ("c1/c2"), 0755);
  CHECK_MODE (PERM ("c1/c2/c3"), 0555);
}
