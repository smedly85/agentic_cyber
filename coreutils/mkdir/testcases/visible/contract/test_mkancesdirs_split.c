/* Contract "mkancesdirs": which prefixes of PATH are ancestors (slashes, ".",
   "..", names that only look like dots, absolute names), the mode of new
   ancestors under various umasks, existing ancestors and the final component
   left alone, symlinks followed, PATH/umask/working directory unchanged,
   silence.  Adapted from visible/unit/test_mkancesdirs_split.c and
   test_mkancesdirs_smoke.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

/* No ancestor: success, nothing made.  */
CONTRACT_TEST (anc_no_ancestor_names, "mkancesdirs", "-p")
{
  char const *names[] = { "solo", "solo/", "solo///", ".", "./", "..", "../", "/", "//" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    if (mkancesdirs (names[i]) != 0)
      UNIT_FAIL ("mkancesdirs (\"%s\") failed: %s", names[i], strerror (errno));
  CHECK_INT (count_entries ("."), 0);
}

/* Repeated slashes count as one; a trailing slash does not make the last
   name an ancestor.  */
CONTRACT_TEST (anc_repeated_and_trailing_slashes, "mkancesdirs", "-p")
{
  CHECK_INT (mkancesdirs ("r1///r2////"), 0);
  CHECK (IS_DIR ("r1") && !exists ("r1/r2"));
  CHECK_INT (mkancesdirs ("r1//r3///r4"), 0);
  CHECK (IS_DIR ("r1/r3") && !exists ("r1/r3/r4"));
  CHECK_INT (count_entries ("r1"), 1);
}

/* "." components are skipped; ".." refers to the parent of what precedes it
   and is not created.  */
CONTRACT_TEST (anc_dot_and_dotdot, "mkancesdirs", "-p")
{
  CHECK_INT (mkancesdirs ("./d1/./d2/./last"), 0);
  CHECK (IS_DIR ("d1/d2") && !exists ("d1/d2/last"));
  CHECK_INT (mkancesdirs ("a/b/../../c/d/e"), 0);
  CHECK (IS_DIR ("a/b") && IS_DIR ("c/d") && !exists ("c/d/e"));
  CHECK_INT (mkancesdirs ("n1/../n2/end"), 0);
  CHECK (IS_DIR ("n1") && IS_DIR ("n2") && !exists ("n2/end"));
  CHECK_INT (count_entries ("."), 5);
}

/* A leading ".." starts from the parent of the working directory.  */
CONTRACT_TEST (anc_leading_dotdot, "mkancesdirs", "-p")
{
  make_dir ("inner", 0755);
  CHECK (chdir ("inner") == 0);
  remember_cwd ();
  CHECK_INT (mkancesdirs ("../sib1/sib2/leaf"), 0);
  CHECK (IS_DIR ("../sib1/sib2") && !exists ("../sib1/sib2/leaf"));
  CHECK (cwd_is (test_dir));
  CHECK_INT (count_entries ("."), 0);
}

/* Names that only look like dots are ordinary names.  */
CONTRACT_TEST (anc_dotlike_names_are_made, "mkancesdirs", "-p")
{
  CHECK_INT (mkancesdirs (".../.a/..b/a./z"), 0);
  CHECK (IS_DIR (".../.a/..b/a."));
  CHECK (!exists (".../.a/..b/a./z"));
  CHECK_INT (mkancesdirs ("-x/--/y"), 0);
  CHECK (IS_DIR ("-x/--") && !exists ("-x/--/y"));
}

/* An absolute PATH starts from the root.  */
CONTRACT_TEST (anc_absolute_name, "mkancesdirs", "-p")
{
  remember_cwd ();
  char path[4200];
  snprintf (path, sizeof path, "%s/ab1/ab2/ab3", test_dir);
  CHECK_INT (mkancesdirs (path), 0);
  CHECK (IS_DIR ("ab1/ab2") && !exists ("ab1/ab2/ab3"));
  snprintf (path, sizeof path, "%s//ab1///ab4/", test_dir);
  CHECK_INT (mkancesdirs (path), 0);
  CHECK (!exists ("ab1/ab4"));
  CHECK (cwd_is (test_dir));
}

/* New ancestors: (0777 & ~umask) | 0300.  */
CONTRACT_TEST (anc_mode_umask_variants, "mkancesdirs", "-p")
{
  umask (0);
  CHECK_INT (mkancesdirs ("m0/a/x"), 0);
  CHECK_MODE (PERM ("m0"), 0777);
  CHECK_MODE (PERM ("m0/a"), 0777);
  umask (0222);
  CHECK_INT (mkancesdirs ("m1/a/x"), 0);
  CHECK_MODE (PERM ("m1"), 0755);
  CHECK_MODE (PERM ("m1/a"), 0755);
  umask (0700);
  CHECK_INT (mkancesdirs ("m2/a/x"), 0);
  CHECK_MODE (PERM ("m2"), 0377);
  CHECK_MODE (PERM ("m2/a"), 0377);
  umask (027);
  CHECK_INT (mkancesdirs ("m3/a/x"), 0);
  CHECK_MODE (PERM ("m3"), 0750);
  CHECK_MODE (cur_umask (), 027);
}

/* Existing ancestors are used as they are, never changed, even unreadable
   ones that can still be searched and written.  */
CONTRACT_TEST (anc_existing_ancestors_untouched, "mkancesdirs", "-p")
{
  umask (022);
  make_dir ("e", 0700);
  make_dir ("e/f", 0711);
  CHECK_INT (mkancesdirs ("e/f/g/h"), 0);
  CHECK_MODE (PERM ("e"), 0700);
  CHECK_MODE (PERM ("e/f"), 0711);
  CHECK_MODE (PERM ("e/f/g"), 0755);
  make_dir ("wx", 0300);
  CHECK_INT (mkancesdirs ("wx/i/j"), 0);
  CHECK_MODE (PERM ("wx"), 0300);
  CHECK (chmod ("wx", 0700) == 0);
  CHECK (IS_DIR ("wx/i") && !exists ("wx/i/j"));
}

/* The last component is not created, checked or changed, whatever it is. */
CONTRACT_TEST (anc_final_component_ignored, "mkancesdirs", "-p")
{
  make_dir ("fin", 0755);
  write_file ("fin/file", "data", 0600);
  CHECK (symlink ("missing", "fin/dangling") == 0);
  make_dir ("fin/dir", 0500);
  char longname[300];
  memset (longname, 'q', 260);
  longname[260] = '\0';
  char path[400];
  snprintf (path, sizeof path, "fin/%s", longname);
  char const *names[] = { "fin/file", "fin/dangling", "fin/dir", "fin/new", path };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    if (mkancesdirs (names[i]) != 0)
      UNIT_FAIL ("mkancesdirs (\"%.40s\") failed: %s", names[i], strerror (errno));
  CHECK_MODE (PERM ("fin/dir"), 0500);
  CHECK_MODE (PERM ("fin/file"), 0600);
  CHECK (S_ISLNK (file_mode ("fin/dangling")));
  CHECK_INT (count_entries ("fin"), 3);
}

/* Symlinked ancestors are followed (also chains, and links to ".." ).  */
CONTRACT_TEST (anc_symlink_chain, "mkancesdirs", "-p")
{
  make_dir ("t", 0755);
  CHECK (symlink ("t", "s1") == 0);
  CHECK (symlink ("s1", "s2") == 0);
  CHECK (symlink ("..", "t/up") == 0);
  CHECK_INT (mkancesdirs ("s2/k1/k2/last"), 0);
  CHECK (IS_DIR ("t/k1/k2") && !exists ("t/k1/k2/last"));
  CHECK_INT (mkancesdirs ("s1/up/top/last"), 0);
  CHECK (IS_DIR ("top") && !exists ("top/last"));
  CHECK (S_ISLNK (file_mode ("s1")) && S_ISLNK (file_mode ("s2")));
}

/* Deep names below PATH_MAX.  */
CONTRACT_TEST (anc_deep_name, "mkancesdirs", "-p")
{
  char path[4096];
  size_t len = 0;
  for (int i = 0; i < 200; i++)
    len += snprintf (path + len, sizeof path - len, "%sp%c", i ? "/" : "", 'a' + i % 26);
  CHECK_INT (mkancesdirs (path), 0);
  CHECK (!exists (path));
  path[len - 3] = '\0';
  CHECK (IS_DIR (path));
}

/* Byte strings.  */
CONTRACT_TEST (anc_non_utf8, "mkancesdirs", "-p")
{
  CHECK_INT (mkancesdirs ("\xc3\x28/\xa0\xa1/x"), 0);
  CHECK (IS_DIR ("\xc3\x28/\xa0\xa1") && !exists ("\xc3\x28/\xa0\xa1/x"));
}

/* PATH, umask and working directory unchanged; nothing written.  */
CONTRACT_TEST (anc_state_unchanged_and_silent, "mkancesdirs", "-p")
{
  umask (0013);
  remember_cwd ();
  char buf[] = "c1//c2/./c3/c4";
  int rc;
  RUN_CAPTURED (rc, mkancesdirs (buf) == 0 ? 7 : 8);
  CHECK_INT (rc, 7);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_INT (mkancesdirs (buf), 0);
  CHECK_STR (buf, "c1//c2/./c3/c4");
  CHECK (cwd_is (test_dir));
  CHECK_MODE (cur_umask (), 0013);
  CHECK_MODE (PERM ("c1/c2/c3"), 0764);
}

/* Works in a working directory this user cannot read.  */
CONTRACT_TEST (anc_unreadable_cwd, "mkancesdirs", "-p")
{
  remember_cwd ();
  CHECK (chmod (".", 0300) == 0);
  CHECK_INT (mkancesdirs ("h1/h2/h3"), 0);
  CHECK (cwd_is (test_dir));
  CHECK (chmod (".", 0700) == 0);
  CHECK (IS_DIR ("h1/h2") && !exists ("h1/h2/h3"));
}
