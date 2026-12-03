/* Hidden duals of visible/contract/test_make_dir_parents_errors.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

static int
count_lines (char const *s)
{
  int n = 0;
  for (; *s; s++)
    n += *s == '\n';
  return n;
}

CONTRACT_TEST (mdp_err_existing_nondirectories, "make_dir_parents", "-p")
{
  make_dir ("hold", 0755);
  write_file ("hold/reg", "contents\n", 0400);
  CHECK (symlink ("reg", "hold/sym") == 0);
  CHECK (symlink ("../absent", "hold/broken") == 0);
  CHECK (mkfifo ("hold/fifo", 0640) == 0);
  CHECK (symlink ("broken", "hold/to-broken") == 0);
  char const *names[] = { "hold/reg//", "hold/sym", "hold/sym/", "hold/broken",
                          "hold/fifo/", "hold/to-broken", "./hold/./reg" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    for (int round = 0; round < 2; round++)
      {
        errno = 0;
        int rc = make_dir_parents (names[i]);
        if (rc != -1 || errno != EEXIST)
          UNIT_FAIL ("make_dir_parents (\"%s\", round %d) == %d, errno %s; expected -1, EEXIST",
                     names[i], round, rc, strerror (errno));
      }
  CHECK_STR (read_file ("hold/reg"), "contents\n");
  CHECK_MODE (PERM ("hold/reg"), 0400);
  CHECK (S_ISLNK (file_mode ("hold/broken")) && !exists ("absent"));
  CHECK (S_ISFIFO (file_mode ("hold/fifo")));
  CHECK_INT (count_entries ("hold"), 5);
  CHECK_INT (count_entries ("."), 1);
}

CONTRACT_TEST (mdp_err_ancestor_not_directory, "make_dir_parents", "-p")
{
  write_file ("leaf", "", 0600);
  make_dir ("tree", 0700);
  CHECK (symlink ("../leaf", "tree/lnk") == 0);
  CHECK (mkfifo ("tree/pipe", 0600) == 0);
  char const *names[] = { "leaf/a", "leaf//a/b", "tree/lnk/c/d/e", "tree/pipe/z",
                          "tree/../leaf/./q/", "/dev/null/sub" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      errno = 0;
      int rc = make_dir_parents (names[i]);
      if (rc != -1 || errno != ENOTDIR)
        UNIT_FAIL ("make_dir_parents (\"%s\") == %d, errno %s; expected -1, ENOTDIR",
                   names[i], rc, strerror (errno));
    }
  CHECK_INT (count_entries ("tree"), 2);
  CHECK_INT (count_entries ("."), 2);
}

CONTRACT_TEST (mdp_err_dangling_ancestor, "make_dir_parents", "-p")
{
  make_dir ("zone", 0755);
  CHECK (symlink ("../spirit/x", "zone/void") == 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("zone/void/k"), -1);
  CHECK (errno != 0);
  CHECK (!exists ("spirit"));
  CHECK_INT (count_entries ("zone"), 1);
  CHECK_INT (count_entries ("."), 1);
}

CONTRACT_TEST (mdp_err_unwritable_parent, "make_dir_parents", "-p")
{
  if (geteuid () == 0)
    SKIP ("needs a normal user");
  make_dir ("frozen", 0500);
  errno = 0;
  CHECK_INT (make_dir_parents ("frozen/kid"), -1);
  CHECK_ERRNO (EACCES);
  errno = 0;
  CHECK_INT (make_dir_parents ("./frozen//p/q"), -1);
  CHECK_ERRNO (EACCES);
  CHECK_INT (count_entries ("frozen"), 0);
  make_dir ("open", 0755);
  make_dir ("open/shut", 0555);
  errno = 0;
  CHECK_INT (make_dir_parents ("new-a/new-b/../../open/shut/c"), -1);
  CHECK_ERRNO (EACCES);
  CHECK (IS_DIR ("new-a/new-b"));
  CHECK_INT (count_entries ("open/shut"), 0);
}

CONTRACT_TEST (mdp_err_unsearchable_ancestor, "make_dir_parents", "-p")
{
  if (geteuid () == 0)
    SKIP ("needs a normal user");
  make_dir ("hid", 0755);
  make_dir ("hid/mid", 0755);
  make_dir ("hid/mid/old", 0755);
  CHECK (chmod ("hid/mid", 0666) == 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("hid/mid/a/b/c"), -1);
  CHECK_ERRNO (EACCES);
  errno = 0;
  CHECK_INT (make_dir_parents ("hid/mid/b"), -1);
  CHECK_ERRNO (EACCES);
  errno = 0;
  CHECK_INT (make_dir_parents ("hid/mid/old/"), -1);
  CHECK_ERRNO (EACCES);
  make_dir ("rd", 0400);
  errno = 0;
  CHECK_INT (make_dir_parents ("rd/x"), -1);
  CHECK_ERRNO (EACCES);
  CHECK (chmod ("hid/mid", 0755) == 0);
  CHECK_INT (count_entries ("hid/mid"), 1);
}

CONTRACT_TEST (mdp_err_injected_mkdir_errnos, "make_dir_parents", "-p")
{
  contract_fault_mkdir ("p1", EDQUOT, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("p1/p2/p3/p4"), -1);
  CHECK_ERRNO (EDQUOT);
  CHECK_INT (count_entries ("."), 0);
  contract_fault_clear ();
  contract_fault_mkdir ("p3", EROFS, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("p1/p2/p3/p4"), -1);
  CHECK_ERRNO (EROFS);
  CHECK (IS_DIR ("p1/p2") && count_entries ("p1/p2") == 0);
  contract_fault_clear ();
  contract_fault_mkdir ("p4", EPERM, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("p1/p2/p3/p4"), -1);
  CHECK_ERRNO (EPERM);
  CHECK (IS_DIR ("p1/p2/p3") && count_entries ("p1/p2/p3") == 0);
  contract_fault_clear ();
  contract_fault_mkdir ("p5", EMLINK, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("p1/p5"), -1);
  CHECK_ERRNO (EMLINK);
  contract_fault_clear ();
  contract_fault_mkdir ("p6", EPERM, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("p1/p6/p7"), -1);
  CHECK_ERRNO (EPERM);
  contract_fault_clear ();
  CHECK_INT (count_entries ("p1"), 1);
}

CONTRACT_TEST (mdp_err_name_too_long, "make_dir_parents", "-p")
{
  char longname[400], path[600];
  memset (longname, 'Z', 300);
  longname[300] = '\0';
  snprintf (path, sizeof path, "a1/b1/%s", longname);
  errno = 0;
  CHECK_INT (make_dir_parents (path), -1);
  CHECK_ERRNO (ENAMETOOLONG);
  CHECK (IS_DIR ("a1/b1") && count_entries ("a1/b1") == 0);
  snprintf (path, sizeof path, "%s/x/y", longname);
  errno = 0;
  CHECK_INT (make_dir_parents (path), -1);
  CHECK_ERRNO (ENAMETOOLONG);
  longname[255] = '\0';
  snprintf (path, sizeof path, "a1/%s/b2", longname);
  CHECK_INT (make_dir_parents (path), 0);
  CHECK (IS_DIR (path));
  CHECK_INT (count_entries ("."), 1);
}

CONTRACT_TEST (mdp_err_empty_name, "make_dir_parents", "-p")
{
  errno = 0;
  CHECK_INT (make_dir_parents (""), -1);
  CHECK_ERRNO (ENOENT);
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (mdp_err_state_after_failure, "make_dir_parents", "-p")
{
  umask (0057);
  remember_cwd ();
  make_dir ("w", 0755);
  write_file ("w/stone", "s", 0600);
  char path[] = "./a//b/./../../w/stone/c";
  int rc;
  RUN_CAPTURED (rc, make_dir_parents (path) == -1
                    && errno == ENOTDIR ? 13 : 14);
  CHECK_INT (rc, 13);
  CHECK_STR (mk_out, "");
  CHECK (count_lines (mk_err) <= 1);
  errno = 0;
  CHECK_INT (make_dir_parents (path), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_STR (path, "./a//b/./../../w/stone/c");
  CHECK (cwd_is (test_dir));
  CHECK_MODE (cur_umask (), 0057);
  CHECK (IS_DIR ("a/b"));
  CHECK_MODE (PERM ("a"), 0720);
  CHECK_MODE (PERM ("a/b"), 0720);
}

/* PATH is a symlink loop: -1 with EEXIST or ELOOP, also when
   called again; an ancestor that is a symlink loop: -1 with ELOOP or
   EEXIST.  Nothing is created.  */
CONTRACT_TEST (mdp_err_symlink_loop, "make_dir_parents", "-p")
{
  make_dir ("box", 0755);
  CHECK (symlink ("loopy", "box/loopy") == 0);
  CHECK (symlink ("z2", "box/z1") == 0);
  CHECK (symlink ("z3", "box/z2") == 0);
  CHECK (symlink ("z1", "box/z3") == 0);
  char const *names[] = { "box/loopy/", "box/z2", "box/z3/", "box//z1/a", "box/loopy/b/c/d" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    for (int round = 0; round < 2; round++)
      {
        errno = 0;
        int rc = make_dir_parents (names[i]);
        if (rc != -1 || (errno != EEXIST && errno != ELOOP))
          UNIT_FAIL ("make_dir_parents (\"%s\", round %d) == %d, errno %s; expected -1, EEXIST or ELOOP",
                     names[i], round, rc, strerror (errno));
      }
  CHECK_INT (count_entries ("box"), 4);
  CHECK_INT (count_entries ("."), 1);
}

/* The errno a caller leaves before the call does not matter.  */
CONTRACT_TEST (mdp_incoming_errno_ignored, "make_dir_parents,mkancesdirs", "-p")
{
  int const in[] = { ENOTDIR, ENOENT, EPERM, ELOOP, ENOSPC };
  char name[64];
  umask (027);
  for (int i = 0; i < 5; i++)
    {
      snprintf (name, sizeof name, "one-%c", 'a' + i);
      errno = in[i];
      CHECK_INT (make_dir_parents (name), 0);
      CHECK_MODE (PERM (name), 0750);
      errno = in[i];
      CHECK_INT (make_dir_parents (name), 0);
      snprintf (name, sizeof name, "two-%c/x/y", 'a' + i);
      errno = in[i];
      CHECK_INT (make_dir_parents (name), 0);
      CHECK (IS_DIR (name));
      errno = in[i];
      CHECK_INT (mkancesdirs ("plain-name/"), 0);
      snprintf (name, sizeof name, "three-%c/z", 'a' + i);
      errno = in[i];
      CHECK_INT (mkancesdirs (name), 0);
    }
  CHECK_INT (count_entries ("."), 15);
}

