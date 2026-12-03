/* Contract "process_dir_parents" (-p): ancestor creation and modes
   under many umasks, existing entries, every ancestor failure and the
   truncated name its diagnostic carries, path forms, libc-level mkdir faults,
   and the process state left on return.  Adapted from
   visible/unit/test_mkdir_helpers.c, test_mkdir_main.c (main_parents_*),
   test_mkdir_mode.c (parents_*), test_mkdir-p_existing.c and
   test_mkancesdirs_*.c, asserting only what process_dir_parents.md promises.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

/* process_dir_parents (DIR) in a child, output captured.  */
#define PDP(rc, dir) RUN_CAPTURED (rc, process_dir_parents ((dir)))

static void
expect_fail (int rc, char const *name, char const *err, int line)
{
  char want[8192];
  snprintf (want, sizeof want, "mkdir: cannot create directory '%s': %s\n", name, err);
  if (rc != 1)
    unit_fail (__FILE__, line, "returned %d, expected 1 (stderr \"%s\")", rc, mk_err);
  if (strcmp (mk_out, "") != 0)
    unit_fail (__FILE__, line, "stdout not empty: \"%s\"", mk_out);
  if (strcmp (mk_err, want) != 0)
    unit_fail (__FILE__, line, "stderr \"%s\", expected \"%s\"", mk_err, want);
}
#define EXPECT_FAIL(rc, name, err) expect_fail (rc, name, err, __LINE__)

static void
expect_ok (int rc, int line)
{
  if (rc != 0)
    unit_fail (__FILE__, line, "returned %d, expected 0 (stderr \"%s\")", rc, mk_err);
  if (strcmp (mk_out, "") != 0 || strcmp (mk_err, "") != 0)
    unit_fail (__FILE__, line, "output on success: stdout \"%s\" stderr \"%s\"", mk_out, mk_err);
}
#define EXPECT_OK(rc) expect_ok (rc, __LINE__)

/* ---------- creation and modes ---------- */

CONTRACT_TEST (process_dir_parents_creates_chain, "process_dir_parents", "-p")
{
  umask (022);
  int rc;
  PDP (rc, "one/two/three/four");
  EXPECT_OK (rc);
  CHECK (IS_DIR ("one/two/three/four"));
  CHECK_INT (count_entries ("."), 1);
  CHECK_INT (count_entries ("one"), 1);
  CHECK_INT (count_entries ("one/two/three/four"), 0);
  CHECK_MODE (PERM ("one"), 0755);
  CHECK_MODE (PERM ("one/two/three"), 0755);
  CHECK_MODE (PERM ("one/two/three/four"), 0755);
  /* a single component works as without -p */
  PDP (rc, "solo");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("solo"), 0755);
}

CONTRACT_TEST (process_dir_parents_ancestor_mode_per_umask, "process_dir_parents", "-p")
{
  /* ancestors (0777 & ~umask) | 0300, final 0777 & ~umask */
  static mode_t const um[] = { 0, 022, 027, 077, 0200, 0100, 0300, 0700, 0777, 0752 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      char path[32], anc1[32], anc2[32];
      snprintf (anc1, sizeof anc1, "m%zu", i);
      snprintf (anc2, sizeof anc2, "m%zu/k", i);
      snprintf (path, sizeof path, "m%zu/k/leaf", i);
      umask (um[i]);
      int rc;
      PDP (rc, path);
      EXPECT_OK (rc);
      CHECK_MODE (cur_umask (), um[i]);
      umask (022);
      CHECK_MODE (PERM (anc1), (0777 & ~um[i]) | 0300);
      CHECK_MODE (PERM (anc2), (0777 & ~um[i]) | 0300);
      CHECK_MODE (PERM (path), 0777 & ~um[i]);
    }
}

CONTRACT_TEST (process_dir_parents_unreadable_ancestors, "process_dir_parents", "-p")
{
  if (geteuid () == 0)
    SKIP ("root ignores the missing read permission");
  /* umask 0400: ancestors 0377 cannot be listed, but are still entered */
  umask (0400);
  int rc;
  PDP (rc, "x/y/z");
  EXPECT_OK (rc);
  umask (022);
  CHECK_MODE (PERM ("x"), 0377);
  CHECK_MODE (PERM ("x/y"), 0377);
  CHECK_MODE (PERM ("x/y/z"), 0377);
}

CONTRACT_TEST (process_dir_parents_ancestors_get_setgid_from_parent, "process_dir_parents", "-p")
{
  umask (022);
  make_dir ("sg", 0755);
  if (chmod ("sg", 02755) != 0 || !(file_mode ("sg") & S_ISGID))
    SKIP ("cannot set the set-group-ID bit here");
  int rc;
  PDP (rc, "sg/a/b");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("sg/a"), 02755);
  CHECK_MODE (PERM ("sg/a/b"), 02755);
}

CONTRACT_TEST (process_dir_parents_deep_and_long, "process_dir_parents", "-p")
{
  umask (022);
  /* 40 components of 80 bytes: a 3239-byte relative name */
  char path[4096] = "";
  for (int i = 0; i < 40; i++)
    {
      char comp[81];
      memset (comp, 'A' + i % 26, 80);
      comp[80] = '\0';
      if (i)
        strcat (path, "/");
      strcat (path, comp);
    }
  int rc;
  PDP (rc, path);
  EXPECT_OK (rc);
  CHECK (IS_DIR (path));
  CHECK_MODE (PERM (path), 0755);
  /* 300 one-byte levels */
  char many[700] = "";
  for (int i = 0; i < 300; i++)
    strcat (many, i ? "/d" : "d");
  PDP (rc, many);
  EXPECT_OK (rc);
  CHECK (IS_DIR (many));
}

/* ---------- existing entries ---------- */

CONTRACT_TEST (process_dir_parents_existing_directory_untouched, "process_dir_parents", "-p")
{
  umask (0);
  make_dir ("keep", 0705);
  make_dir ("keep/in", 0750);
  CHECK (symlink ("keep", "lk") == 0);
  remember_cwd ();
  char abs[4200];
  snprintf (abs, sizeof abs, "%s/keep", test_dir);
  static char const *const same[] = { "keep", "keep/", "keep//", "./keep", "keep/in", "lk", "lk/", "lk/in", ".", "..", "/", "keep/.." };
  for (size_t i = 0; i < sizeof same / sizeof *same; i++)
    {
      int rc;
      RUN_CAPTURED (rc, process_dir_parents (same[i]));
      EXPECT_OK (rc);
    }
  int rc;
  RUN_CAPTURED (rc, process_dir_parents (abs));
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("keep"), 0705);
  CHECK_MODE (PERM ("keep/in"), 0750);
  CHECK (S_ISLNK (file_mode ("lk")));
  CHECK_INT (count_entries ("."), 2);
  CHECK_INT (count_entries ("keep"), 1);
}

CONTRACT_TEST (process_dir_parents_existing_non_directory, "process_dir_parents", "-p")
{
  write_file ("file", "data", 0600);
  CHECK (symlink ("nowhere", "dangling") == 0);
  CHECK (symlink ("file", "tofile") == 0);
  CHECK (mkfifo ("fifo", 0600) == 0);
  make_dir ("d", 0755);
  write_file ("d/inner", "", 0600);
  static char const *const names[] = { "file", "dangling", "tofile", "fifo", "d/inner" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      int rc;
      PDP (rc, names[i]);
      EXPECT_FAIL (rc, names[i], "File exists");
    }
  CHECK (!exists ("nowhere"));
  char *c = read_file ("file");
  CHECK_STR (c, "data");
  free (c);
  CHECK_MODE (PERM ("file"), 0600);
}

CONTRACT_TEST (process_dir_parents_existing_ancestors_used_as_is, "process_dir_parents", "-p")
{
  umask (022);
  make_dir ("a", 0700);
  make_dir ("a/b", 0751);
  make_dir ("real", 0710);
  CHECK (symlink ("real", "link") == 0);
  int rc;
  PDP (rc, "a/b/c/d");
  EXPECT_OK (rc);
  PDP (rc, "link/new/newer");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("a"), 0700);
  CHECK_MODE (PERM ("a/b"), 0751);
  CHECK_MODE (PERM ("real"), 0710);
  CHECK (S_ISLNK (file_mode ("link")));
  CHECK (IS_DIR ("real/new/newer"));
  CHECK_MODE (PERM ("a/b/c"), 0755);
  CHECK_MODE (PERM ("real/new"), 0755);
}

/* ---------- ancestor failures: the name is cut after the ancestor ---------- */

CONTRACT_TEST (process_dir_parents_file_ancestor_named, "process_dir_parents", "-p")
{
  make_dir ("top", 0755);
  write_file ("top/plain", "", 0644);
  int rc;
  PDP (rc, "top/plain/x");
  EXPECT_FAIL (rc, "top/plain", "Not a directory");
  PDP (rc, "top/plain/x/y/z");
  EXPECT_FAIL (rc, "top/plain", "Not a directory");
  PDP (rc, "top//plain//x//y");
  EXPECT_FAIL (rc, "top//plain", "Not a directory");
  CHECK (mkfifo ("pipe", 0600) == 0);
  PDP (rc, "pipe/x/y");
  EXPECT_FAIL (rc, "pipe", "Not a directory");
  /* ancestors before the failing one stay created */
  PDP (rc, "new1/new2/../../top/plain/q/r");
  CHECK_INT (rc, 1);
  CHECK (IS_DIR ("new1/new2"));
  CHECK_INT (count_entries ("top"), 1);
}

CONTRACT_TEST (process_dir_parents_dangling_and_looping_ancestors, "process_dir_parents", "-p")
{
  CHECK (symlink ("absent", "dang") == 0);
  CHECK (symlink ("loop", "loop") == 0);
  int rc;
  PDP (rc, "dang/x/y");
  EXPECT_FAIL (rc, "dang", "File exists");
  CHECK (!exists ("absent"));
  PDP (rc, "loop/x");
  EXPECT_FAIL (rc, "loop", "Too many levels of symbolic links");
  /* the final component itself: an existing entry that is not a directory;
     one diagnostic line, whose wording is unspecified here */
  PDP (rc, "loop");
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK (strncmp (mk_err, "mkdir: ", 7) == 0);
  CHECK_CONTAINS (mk_err, "'loop'");
  CHECK (strchr (mk_err, '\n') == mk_err + strlen (mk_err) - 1);
}

CONTRACT_TEST (process_dir_parents_permission_denied, "process_dir_parents", "-p")
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  umask (022);
  make_dir ("ro", 0555);
  make_dir ("nox", 0700);
  make_dir ("nox/in", 0700);
  chmod ("nox", 0600);
  int rc;
  PDP (rc, "ro/x/y");
  EXPECT_FAIL (rc, "ro/x", "Permission denied");
  PDP (rc, "ro/x");
  EXPECT_FAIL (rc, "ro/x", "Permission denied");
  PDP (rc, "nox/a/b");
  EXPECT_FAIL (rc, "nox", "Permission denied");
  CHECK_INT (count_entries ("ro"), 0);
  /* the part made before the denial is kept */
  PDP (rc, "fresh/sub");
  EXPECT_OK (rc);
  chmod ("fresh/sub", 0555);
  PDP (rc, "fresh/sub/x/y/z");
  EXPECT_FAIL (rc, "fresh/sub/x", "Permission denied");
  chmod ("fresh/sub", 0755);
  CHECK_INT (count_entries ("fresh/sub"), 0);
  chmod ("nox", 0700);
}

CONTRACT_TEST (process_dir_parents_long_component, "process_dir_parents", "-p")
{
  char longc[300];
  memset (longc, 'L', 299);
  longc[299] = '\0';
  char path[400];
  int rc;
  snprintf (path, sizeof path, "%s/x", longc);
  PDP (rc, path);
  EXPECT_FAIL (rc, longc, "File name too long");
  snprintf (path, sizeof path, "pre/%s/x", longc);
  PDP (rc, path);
  char cut[400];
  snprintf (cut, sizeof cut, "pre/%s", longc);
  EXPECT_FAIL (rc, cut, "File name too long");
  CHECK (IS_DIR ("pre"));
  snprintf (path, sizeof path, "pre/%s", longc);
  PDP (rc, path);
  EXPECT_FAIL (rc, path, "File name too long");
}

CONTRACT_TEST (process_dir_parents_empty_name, "process_dir_parents", "-p")
{
  int rc;
  PDP (rc, "");
  EXPECT_FAIL (rc, "", "No such file or directory");
  CHECK_INT (count_entries ("."), 0);
}

/* ---------- mkdir errnos at the libc boundary ---------- */

CONTRACT_TEST (process_dir_parents_ancestor_mkdir_error, "process_dir_parents", "-p")
{
  contract_fault_mkdir ("mid", EROFS, 0);
  int rc;
  PDP (rc, "top/mid/low");
  contract_fault_clear ();
  EXPECT_FAIL (rc, "top/mid", "Read-only file system");
  CHECK (IS_DIR ("top") && !exists ("top/mid"));
  contract_fault_mkdir ("first", ENOSPC, 0);
  PDP (rc, "first/second");
  contract_fault_clear ();
  EXPECT_FAIL (rc, "first", "No space left on device");
  CHECK (!exists ("first"));
}

/* The ancestor diagnostic does not depend on the umask: here ancestors are
   created under a different umask than DIR itself.  */
CONTRACT_TEST (process_dir_parents_ancestor_errors_any_umask, "process_dir_parents", "-p")
{
  umask (0200);
  int rc;
  contract_fault_mkdir ("mid", EROFS, 0);
  PDP (rc, "top/mid/low");
  contract_fault_clear ();
  EXPECT_FAIL (rc, "top/mid", "Read-only file system");
  CHECK (IS_DIR ("top") && !exists ("top/mid"));
  CHECK (symlink ("absent", "dang") == 0);
  PDP (rc, "dang/x/y");
  EXPECT_FAIL (rc, "dang", "File exists");
  write_file ("f", "", 0600);
  PDP (rc, "f/x");
  EXPECT_FAIL (rc, "f", "Not a directory");
  if (geteuid () != 0)
    {
      make_dir ("ro", 0555);
      PDP (rc, "ro/x/y");
      EXPECT_FAIL (rc, "ro/x", "Permission denied");
    }
  umask (022);
  CHECK_MODE (PERM ("top"), 0777);
}

CONTRACT_TEST (process_dir_parents_final_mkdir_error, "process_dir_parents", "-p")
{
  contract_fault_mkdir ("leaf", EDQUOT, 0);
  int rc;
  PDP (rc, "stem/leaf");
  contract_fault_clear ();
  EXPECT_FAIL (rc, "stem/leaf", "Disk quota exceeded");
  CHECK (IS_DIR ("stem") && !exists ("stem/leaf"));
}

CONTRACT_TEST (process_dir_parents_existing_survives_mkdir_error, "process_dir_parents", "-p")
{
  /* an existing directory is accepted whatever mkdir would say about it */
  umask (022);
  make_dir ("have", 0711);
  make_dir ("have/sub", 0700);
  contract_fault_mkdir ("have", EROFS, 0);
  int rc;
  PDP (rc, "have");
  EXPECT_OK (rc);
  PDP (rc, "have/new");
  EXPECT_OK (rc);
  contract_fault_clear ();
  contract_fault_mkdir ("sub", EACCES, 0);
  PDP (rc, "have/sub");
  EXPECT_OK (rc);
  contract_fault_clear ();
  CHECK_MODE (PERM ("have"), 0711);
  CHECK_MODE (PERM ("have/sub"), 0700);
  CHECK (IS_DIR ("have/new"));
}

/* ---------- path forms ---------- */

CONTRACT_TEST (process_dir_parents_path_forms, "process_dir_parents", "-p")
{
  umask (022);
  remember_cwd ();
  char const *base = strrchr (test_dir, '/') + 1;
  char up[4200];
  snprintf (up, sizeof up, "../%s/up1/up2", base);
  char const *ok[] = { "a//b/./c/", "a/b/../d", "./e/./f", "g///h//", "a/b/c/../../i", up };
  for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
    {
      int rc;
      PDP (rc, ok[i]);
      EXPECT_OK (rc);
    }
  CHECK (IS_DIR ("a/b/c") && IS_DIR ("a/d") && IS_DIR ("e/f") && IS_DIR ("g/h")
         && IS_DIR ("a/i") && IS_DIR ("up1/up2"));
  CHECK_INT (count_entries ("."), 4);
  CHECK_INT (count_entries ("a"), 3);
  CHECK_MODE (PERM ("g/h"), 0755);
}

CONTRACT_TEST (process_dir_parents_absolute_name, "process_dir_parents", "-p")
{
  umask (077);
  remember_cwd ();
  char abs[4200];
  snprintf (abs, sizeof abs, "%s/r/s/t", test_dir);
  int rc;
  PDP (rc, abs);
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("r"), 0700);
  CHECK_MODE (PERM ("r/s/t"), 0700);
  PDP (rc, abs);
  EXPECT_OK (rc);
}

/* ---------- state on return ---------- */

CONTRACT_TEST (process_dir_parents_state_restored, "process_dir_parents", "-p")
{
  remember_cwd ();
  write_file ("wall", "", 0600);
  static mode_t const um[] = { 022, 0, 0277, 077 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      umask (um[i]);
      char ok[32], bad[32], ok0[32], bad0[32];
      snprintf (ok, sizeof ok, "p%zu/q/r", i);
      snprintf (bad, sizeof bad, "wall/p%zu/q", i);
      strcpy (ok0, ok);
      strcpy (bad0, bad);
      CHECK_INT (process_dir_parents (ok), 0);
      CHECK_MODE (cur_umask (), um[i]);
      CHECK (cwd_is (test_dir));
      CHECK_STR (ok, ok0);
      int saved = dup (2);
      capture (stderr, "/dev/null");
      int r = process_dir_parents (bad);
      fflush (stderr);
      dup2 (saved, 2);
      close (saved);
      CHECK_INT (r, 1);
      CHECK_MODE (cur_umask (), um[i]);
      CHECK (cwd_is (test_dir));
      CHECK_STR (bad, bad0);
    }
  umask (022);
  /* relative names still resolve from the same place afterwards */
  CHECK (IS_DIR ("p0/q/r") && IS_DIR ("p3/q/r"));
  chmod ("p2/q/r", 0700);
  CHECK (IS_DIR ("p2/q/r"));
}

/* ---------- unreadable working directory ---------- */

/* The result of one PDP run, kept while the working directory is
   unreadable and checked after it is readable again.  */
struct pdp_run
{
  int rc;
  char *out, *err;
};

static struct pdp_run
pdp_keep (int rc)
{
  struct pdp_run r = { rc, strdup (mk_out), strdup (mk_err) };
  return r;
}

/* Make R the "last run" that EXPECT_OK and EXPECT_FAIL look at.  */
static int
pdp_use (struct pdp_run r)
{
  free (mk_out);
  free (mk_err);
  mk_out = r.out;
  mk_err = r.err;
  return r.rc;
}

/* The working directory has search and write permission but cannot be
   read: the same results and diagnostics, and it is still the working
   directory on return.  */
CONTRACT_TEST (process_dir_parents_unreadable_cwd, "process_dir_parents", "-p")
{
  umask (022);
  remember_cwd ();
  write_file ("rock", "", 0600);
  CHECK (chmod (".", 0300) == 0);
  int rc;
  PDP (rc, "u1/u2/u3");
  struct pdp_run made = pdp_keep (rc);
  PDP (rc, "rock/a/b");
  struct pdp_run file_anc = pdp_keep (rc);
  contract_fault_mkdir ("t2", EROFS, 0);
  PDP (rc, "t1/t2/t3");
  struct pdp_run ro_anc = pdp_keep (rc);
  contract_fault_clear ();
  PDP (rc, "u1/u2/u3");
  struct pdp_run again = pdp_keep (rc);
  int direct = process_dir_parents ("u1/v2/v3");
  bool same = cwd_is (test_dir);
  CHECK (chmod (".", 0700) == 0);
  EXPECT_OK (pdp_use (made));
  EXPECT_FAIL (pdp_use (file_anc), "rock", "Not a directory");
  EXPECT_FAIL (pdp_use (ro_anc), "t1/t2", "Read-only file system");
  EXPECT_OK (pdp_use (again));
  CHECK_INT (direct, 0);
  CHECK (same);
  CHECK (IS_DIR ("u1/u2/u3") && IS_DIR ("u1/v2/v3"));
  CHECK (IS_DIR ("t1") && !exists ("t1/t2"));
  CHECK_MODE (PERM ("u1/u2"), 0755);
  CHECK_MODE (PERM ("u1/u2/u3"), 0755);
}
