/* Hidden duals of visible/contract/test_mkancesdirs_split.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

CONTRACT_TEST (anc_no_ancestor_names, "mkancesdirs", "-p")
{
  char const *names[] = { "only", "only//", "./.", "..//", "///", "a-b_c.d/", "../.", "/." };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    if (mkancesdirs (names[i]) != 0)
      UNIT_FAIL ("mkancesdirs (\"%s\") failed: %s", names[i], strerror (errno));
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (anc_repeated_and_trailing_slashes, "mkancesdirs", "-p")
{
  CHECK_INT (mkancesdirs ("t1//t2//t3//"), 0);
  CHECK (IS_DIR ("t1/t2") && !exists ("t1/t2/t3"));
  CHECK_INT (mkancesdirs ("t1////t4/t5"), 0);
  CHECK (IS_DIR ("t1/t4") && !exists ("t1/t4/t5"));
  CHECK_INT (count_entries ("t1"), 2);
  CHECK_INT (count_entries ("t1/t2"), 0);
}

CONTRACT_TEST (anc_dot_and_dotdot, "mkancesdirs", "-p")
{
  CHECK_INT (mkancesdirs ("././e1/././e2/x"), 0);
  CHECK (IS_DIR ("e1/e2") && !exists ("e1/e2/x"));
  CHECK_INT (mkancesdirs ("f1/f2/f3/../../../f4/f5"), 0);
  CHECK (IS_DIR ("f1/f2/f3") && IS_DIR ("f4") && !exists ("f4/f5"));
  CHECK_INT (mkancesdirs ("g1/../g1/../g2/../g3/"), 0);
  CHECK (IS_DIR ("g1") && IS_DIR ("g2") && !exists ("g3"));
  CHECK_INT (count_entries ("."), 5);
}

CONTRACT_TEST (anc_leading_dotdot, "mkancesdirs", "-p")
{
  make_dir ("w1", 0755);
  make_dir ("w1/w2", 0755);
  CHECK (chdir ("w1/w2") == 0);
  remember_cwd ();
  CHECK_INT (mkancesdirs ("../../out/x"), 0);
  CHECK (IS_DIR ("../../out") && !exists ("../../out/x"));
  CHECK_INT (mkancesdirs ("../w3/y/z"), 0);
  CHECK (IS_DIR ("../w3/y") && !exists ("../w3/y/z"));
  CHECK (cwd_is (test_dir));
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (anc_dotlike_names_are_made, "mkancesdirs", "-p")
{
  CHECK_INT (mkancesdirs ("..../.../.q/q./last"), 0);
  CHECK (IS_DIR ("..../.../.q/q."));
  CHECK (!exists ("..../.../.q/q./last"));
  CHECK_INT (mkancesdirs ("-/-n/."), 0);
  CHECK (IS_DIR ("-/-n"));
  CHECK_INT (count_entries ("-/-n"), 0);
}

CONTRACT_TEST (anc_absolute_name, "mkancesdirs", "-p")
{
  remember_cwd ();
  char path[4200];
  snprintf (path, sizeof path, "%s///z1/./z2/z3/z4", test_dir);
  CHECK_INT (mkancesdirs (path), 0);
  CHECK (IS_DIR ("z1/z2/z3") && !exists ("z1/z2/z3/z4"));
  snprintf (path, sizeof path, "%s/z1/../z5", test_dir);
  CHECK_INT (mkancesdirs (path), 0);
  CHECK (!exists ("z5"));
  CHECK (cwd_is (test_dir));
  CHECK_INT (count_entries ("."), 1);
}

CONTRACT_TEST (anc_mode_umask_variants, "mkancesdirs", "-p")
{
  umask (0777);
  CHECK_INT (mkancesdirs ("v0/b/x"), 0);
  CHECK_MODE (PERM ("v0"), 0300);
  CHECK_MODE (PERM ("v0/b"), 0300);
  umask (0055);
  CHECK_INT (mkancesdirs ("v1/b/x"), 0);
  CHECK_MODE (PERM ("v1"), 0722);
  CHECK_MODE (PERM ("v1/b"), 0722);
  umask (0400);
  CHECK_INT (mkancesdirs ("v2/b/x"), 0);
  CHECK_MODE (PERM ("v2"), 0377);
  umask (0002);
  CHECK_INT (mkancesdirs ("v3/b/x"), 0);
  CHECK_MODE (PERM ("v3"), 0775);
  CHECK_MODE (PERM ("v3/b"), 0775);
  CHECK_MODE (cur_umask (), 0002);
}

CONTRACT_TEST (anc_existing_ancestors_untouched, "mkancesdirs", "-p")
{
  umask (077);
  make_dir ("p", 0755);
  make_dir ("p/q", 0700);
  make_dir ("p/q/r", 0777);
  CHECK (chmod ("p/q", 0500) == 0);
  CHECK_INT (mkancesdirs ("p/q/r/s/t"), 0);
  CHECK_MODE (PERM ("p"), 0755);
  CHECK_MODE (PERM ("p/q"), 0500);
  CHECK_MODE (PERM ("p/q/r"), 0777);
  CHECK_MODE (PERM ("p/q/r/s"), 0700);
  make_dir ("xo", 0100);
  CHECK_INT (mkancesdirs ("xo/./"), 0);
  CHECK_MODE (PERM ("xo"), 0100);
}

CONTRACT_TEST (anc_final_component_ignored, "mkancesdirs", "-p")
{
  make_dir ("end", 0711);
  CHECK (mkfifo ("end/pipe", 0600) == 0);
  write_file ("end/text", "abc", 0444);
  CHECK (symlink ("end", "end/loop") == 0);
  make_dir ("end/zero", 0);
  char longname[400];
  memset (longname, 'r', 300);
  longname[300] = '\0';
  char path[500];
  snprintf (path, sizeof path, "end//%s/", longname);
  char const *names[] = { "end/pipe", "end/text/", "end/loop", "end/zero", "end/fresh/", path };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    if (mkancesdirs (names[i]) != 0)
      UNIT_FAIL ("mkancesdirs (\"%.40s\") failed: %s", names[i], strerror (errno));
  CHECK_MODE (PERM ("end/zero"), 0);
  CHECK_MODE (PERM ("end/text"), 0444);
  CHECK (S_ISFIFO (file_mode ("end/pipe")));
  CHECK_INT (count_entries ("end"), 4);
}

CONTRACT_TEST (anc_symlink_chain, "mkancesdirs", "-p")
{
  make_dir ("base", 0755);
  make_dir ("base/in", 0755);
  CHECK (symlink ("base/in", "j1") == 0);
  CHECK (symlink ("j1/", "j2") == 0);
  CHECK (symlink ("j2", "j3") == 0);
  CHECK (symlink ("../..", "base/in/root") == 0);
  CHECK_INT (mkancesdirs ("j3/m1/m2/m3/tail"), 0);
  CHECK (IS_DIR ("base/in/m1/m2/m3") && !exists ("base/in/m1/m2/m3/tail"));
  CHECK_INT (mkancesdirs ("j1/root/alt/tail"), 0);
  CHECK (IS_DIR ("alt") && !exists ("alt/tail"));
  CHECK (S_ISLNK (file_mode ("j1")) && S_ISLNK (file_mode ("j3")));
}

CONTRACT_TEST (anc_deep_name, "mkancesdirs", "-p")
{
  char path[4096];
  size_t len = 0;
  for (int i = 0; i < 120; i++)
    len += snprintf (path + len, sizeof path - len, "%sdir%03d", i ? "//" : "", i);
  CHECK_INT (mkancesdirs (path), 0);
  CHECK (!exists (path));
  path[len - 8] = '\0';
  CHECK (IS_DIR (path));
}

CONTRACT_TEST (anc_non_utf8, "mkancesdirs", "-p")
{
  CHECK_INT (mkancesdirs ("\xfe\xff\xfe/\xc0\xaf/\xed\xa0\x80/end"), 0);
  CHECK (IS_DIR ("\xfe\xff\xfe/\xc0\xaf/\xed\xa0\x80"));
  CHECK (!exists ("\xfe\xff\xfe/\xc0\xaf/\xed\xa0\x80/end"));
}

CONTRACT_TEST (anc_state_unchanged_and_silent, "mkancesdirs", "-p")
{
  umask (0341);
  remember_cwd ();
  char buf[] = "./b1/b2//b3/../b4/b5/";
  int rc;
  RUN_CAPTURED (rc, mkancesdirs (buf) == 0 ? 11 : 12);
  CHECK_INT (rc, 11);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_INT (mkancesdirs (buf), 0);
  CHECK_STR (buf, "./b1/b2//b3/../b4/b5/");
  CHECK (cwd_is (test_dir));
  CHECK_MODE (cur_umask (), 0341);
  CHECK_MODE (PERM ("b1/b2/b4"), 0736);
  CHECK (IS_DIR ("b1/b2/b3") && !exists ("b1/b2/b4/b5"));
}

CONTRACT_TEST (anc_unreadable_cwd, "mkancesdirs", "-p")
{
  remember_cwd ();
  CHECK (chmod (".", 0100) == 0);
  CHECK_INT (mkancesdirs ("ignored-leaf"), 0);
  CHECK (chmod (".", 0300) == 0);
  CHECK_INT (mkancesdirs ("k1/k2/k3/k4"), 0);
  CHECK (cwd_is (test_dir));
  CHECK (chmod (".", 0700) == 0);
  CHECK (IS_DIR ("k1/k2/k3") && !exists ("k1/k2/k3/k4"));
}
