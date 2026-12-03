/* Hidden duals of visible/contract/test_process_dir_parents.c: the same
   behaviour with other names, umasks, errnos and expected answers.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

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

CONTRACT_TEST (process_dir_parents_creates_chain, "process_dir_parents", "-p")
{
  umask (007);
  int rc;
  PDP (rc, "usr/local/share/doc/pkg");
  EXPECT_OK (rc);
  CHECK (IS_DIR ("usr/local/share/doc/pkg"));
  CHECK_INT (count_entries ("."), 1);
  CHECK_INT (count_entries ("usr/local"), 1);
  CHECK_INT (count_entries ("usr/local/share/doc/pkg"), 0);
  CHECK_MODE (PERM ("usr"), 0770);
  CHECK_MODE (PERM ("usr/local/share"), 0770);
  CHECK_MODE (PERM ("usr/local/share/doc/pkg"), 0770);
  PDP (rc, "var");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("var"), 0770);
}

CONTRACT_TEST (process_dir_parents_ancestor_mode_per_umask, "process_dir_parents", "-p")
{
  static mode_t const um[] = { 07, 055, 0222, 0400, 0333, 0177, 0600, 0644, 0111 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      char path[40], anc1[40], anc2[40];
      snprintf (anc1, sizeof anc1, "case%zu", i);
      snprintf (anc2, sizeof anc2, "case%zu/inner", i);
      snprintf (path, sizeof path, "case%zu/inner/target", i);
      umask (um[i]);
      int rc;
      PDP (rc, path);
      EXPECT_OK (rc);
      CHECK_MODE (cur_umask (), um[i]);
      umask (022);
      CHECK_MODE (PERM (anc1), (0777 & ~um[i]) | 0300);
      CHECK_MODE (PERM (anc2), (0777 & ~um[i]) | 0300);
      CHECK_MODE (PERM (path), 0777 & ~um[i]);
      chmod (path, 0700);
    }
}

CONTRACT_TEST (process_dir_parents_unreadable_ancestors, "process_dir_parents", "-p")
{
  if (geteuid () == 0)
    SKIP ("root ignores the missing read permission");
  /* umask 0477: ancestors 0300, final 0300 */
  umask (0477);
  int rc;
  PDP (rc, "hid/den/most");
  EXPECT_OK (rc);
  umask (022);
  CHECK_MODE (PERM ("hid"), 0300);
  CHECK_MODE (PERM ("hid/den"), 0300);
  CHECK_MODE (PERM ("hid/den/most"), 0300);
}

CONTRACT_TEST (process_dir_parents_ancestors_get_setgid_from_parent, "process_dir_parents", "-p")
{
  umask (077);
  make_dir ("team", 0700);
  if (chmod ("team", 02700) != 0 || !(file_mode ("team") & S_ISGID))
    SKIP ("cannot set the set-group-ID bit here");
  int rc;
  PDP (rc, "team/x/y/z");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("team/x"), 02700);
  CHECK_MODE (PERM ("team/x/y"), 02700);
  CHECK_MODE (PERM ("team/x/y/z"), 02700);
}

CONTRACT_TEST (process_dir_parents_deep_and_long, "process_dir_parents", "-p")
{
  umask (027);
  /* 20 components of 170 bytes */
  char path[4096] = "";
  for (int i = 0; i < 20; i++)
    {
      char comp[171];
      memset (comp, 'k' + i % 10, 170);
      comp[170] = '\0';
      if (i)
        strcat (path, "/");
      strcat (path, comp);
    }
  int rc;
  PDP (rc, path);
  EXPECT_OK (rc);
  CHECK (IS_DIR (path));
  CHECK_MODE (PERM (path), 0750);
  /* 450 levels of two bytes */
  char many[1500] = "";
  for (int i = 0; i < 450; i++)
    strcat (many, i ? "/xy" : "xy");
  PDP (rc, many);
  EXPECT_OK (rc);
  CHECK (IS_DIR (many));
  CHECK_MODE (PERM ("xy/xy/xy"), 0750);
}

CONTRACT_TEST (process_dir_parents_existing_directory_untouched, "process_dir_parents", "-p")
{
  umask (022);
  make_dir ("lib", 0500);
  make_dir ("etc", 0700);
  make_dir ("etc/conf", 0711);
  CHECK (symlink ("etc/conf", "cf") == 0);
  CHECK (symlink ("cf", "cf2") == 0);
  remember_cwd ();
  char abs[4200];
  snprintf (abs, sizeof abs, "%s/etc/conf/", test_dir);
  static char const *const same[] = { "lib", "lib/.", "etc//conf", "./etc/conf/", "cf", "cf2", "cf2/", "etc/conf/..", "/", "//", "../.." };
  for (size_t i = 0; i < sizeof same / sizeof *same; i++)
    {
      int rc;
      RUN_CAPTURED (rc, process_dir_parents (same[i]));
      EXPECT_OK (rc);
    }
  int rc;
  RUN_CAPTURED (rc, process_dir_parents (abs));
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("lib"), 0500);
  CHECK_MODE (PERM ("etc"), 0700);
  CHECK_MODE (PERM ("etc/conf"), 0711);
  CHECK (S_ISLNK (file_mode ("cf2")));
  CHECK_INT (count_entries ("."), 4);
  CHECK_INT (count_entries ("etc/conf"), 0);
}

CONTRACT_TEST (process_dir_parents_existing_non_directory, "process_dir_parents", "-p")
{
  make_dir ("out", 0755);
  write_file ("out/report.pdf", "%PDF", 0444);
  CHECK (symlink ("out/missing.pdf", "latest") == 0);
  CHECK (symlink ("out/report.pdf", "current") == 0);
  CHECK (mkfifo ("out/pipe", 0644) == 0);
  static char const *const names[] = { "out/report.pdf", "latest", "out/pipe", "current", "out//report.pdf" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      int rc;
      PDP (rc, names[i]);
      EXPECT_FAIL (rc, names[i], "File exists");
    }
  CHECK (!exists ("out/missing.pdf"));
  char *c = read_file ("out/report.pdf");
  CHECK_STR (c, "%PDF");
  free (c);
  CHECK_MODE (PERM ("out/report.pdf"), 0444);
  CHECK_INT (count_entries ("out"), 2);
}

CONTRACT_TEST (process_dir_parents_existing_ancestors_used_as_is, "process_dir_parents", "-p")
{
  umask (0);
  make_dir ("srv", 0511);
  chmod ("srv", 0711);
  make_dir ("srv/www", 0300);
  make_dir ("data", 0750);
  CHECK (symlink ("data", "d1") == 0);
  CHECK (symlink ("d1", "d2") == 0);
  int rc;
  PDP (rc, "srv/www/site/assets");
  EXPECT_OK (rc);
  PDP (rc, "d2/cache/tmp");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("srv"), 0711);
  CHECK_MODE (PERM ("srv/www"), 0300);
  CHECK_MODE (PERM ("data"), 0750);
  CHECK (S_ISLNK (file_mode ("d1")) && S_ISLNK (file_mode ("d2")));
  CHECK (IS_DIR ("data/cache/tmp"));
  CHECK_MODE (PERM ("srv/www/site"), 0777);
  CHECK_MODE (PERM ("data/cache"), 0777);
}

CONTRACT_TEST (process_dir_parents_file_ancestor_named, "process_dir_parents", "-p")
{
  make_dir ("w", 0755);
  make_dir ("w/x", 0755);
  write_file ("w/x/lock", "pid", 0600);
  int rc;
  PDP (rc, "w/x/lock/sub");
  EXPECT_FAIL (rc, "w/x/lock", "Not a directory");
  PDP (rc, "./w/x/lock/a/b");
  EXPECT_FAIL (rc, "./w/x/lock", "Not a directory");
  PDP (rc, "w///x/lock///q");
  EXPECT_FAIL (rc, "w///x/lock", "Not a directory");
  write_file ("top-file", "", 0600);
  PDP (rc, "top-file/k");
  EXPECT_FAIL (rc, "top-file", "Not a directory");
  PDP (rc, "fresh/a/../../w/x/lock/z");
  CHECK_INT (rc, 1);
  CHECK (IS_DIR ("fresh/a"));
  CHECK_INT (count_entries ("w/x"), 1);
}

CONTRACT_TEST (process_dir_parents_dangling_and_looping_ancestors, "process_dir_parents", "-p")
{
  make_dir ("p", 0755);
  CHECK (symlink ("../nowhere", "p/broken") == 0);
  CHECK (symlink ("cyc2", "cyc1") == 0);
  CHECK (symlink ("cyc1", "cyc2") == 0);
  int rc;
  PDP (rc, "p/broken/a");
  EXPECT_FAIL (rc, "p/broken", "File exists");
  CHECK (!exists ("nowhere"));
  PDP (rc, "cyc2/m/n");
  EXPECT_FAIL (rc, "cyc2", "Too many levels of symbolic links");
  PDP (rc, "cyc1");
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK (strncmp (mk_err, "mkdir: ", 7) == 0);
  CHECK_CONTAINS (mk_err, "'cyc1'");
  CHECK (strchr (mk_err, '\n') == mk_err + strlen (mk_err) - 1);
}

CONTRACT_TEST (process_dir_parents_permission_denied, "process_dir_parents", "-p")
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  umask (002);
  make_dir ("sealed", 0700);
  make_dir ("sealed/old", 0700);
  chmod ("sealed", 0500);
  make_dir ("blind", 0700);
  chmod ("blind", 0300 & 0200);
  int rc;
  PDP (rc, "sealed/old/../new/x");
  EXPECT_FAIL (rc, "sealed/old/../new", "Permission denied");
  PDP (rc, "sealed/old/fine");
  EXPECT_OK (rc);
  PDP (rc, "blind/x");
  EXPECT_FAIL (rc, "blind", "Permission denied");
  CHECK_INT (count_entries ("sealed"), 1);
  PDP (rc, "g1/g2/g3");
  EXPECT_OK (rc);
  chmod ("g1/g2", 0500);
  PDP (rc, "g1/g2/g3/h1/h2");
  EXPECT_OK (rc);
  PDP (rc, "g1/g2/k1/k2");
  EXPECT_FAIL (rc, "g1/g2/k1", "Permission denied");
  chmod ("g1/g2", 0755);
  CHECK_INT (count_entries ("g1/g2"), 1);
  chmod ("blind", 0700);
}

CONTRACT_TEST (process_dir_parents_long_component, "process_dir_parents", "-p")
{
  char longc[260];
  memset (longc, 'n', 256);
  longc[256] = '\0';
  char path[400], cut[400];
  int rc;
  snprintf (path, sizeof path, "./%s/y/z", longc);
  snprintf (cut, sizeof cut, "./%s", longc);
  PDP (rc, path);
  EXPECT_FAIL (rc, cut, "File name too long");
  snprintf (path, sizeof path, "a/b/%s/c", longc);
  snprintf (cut, sizeof cut, "a/b/%s", longc);
  PDP (rc, path);
  EXPECT_FAIL (rc, cut, "File name too long");
  CHECK (IS_DIR ("a/b"));
  snprintf (path, sizeof path, "a/%s/", longc);
  PDP (rc, path);
  EXPECT_FAIL (rc, path, "File name too long");
  CHECK_INT (count_entries ("a"), 1);
}

CONTRACT_TEST (process_dir_parents_empty_name, "process_dir_parents", "-p")
{
  umask (0);
  int rc;
  PDP (rc, "");
  EXPECT_FAIL (rc, "", "No such file or directory");
  PDP (rc, "after");
  EXPECT_OK (rc);
  CHECK_INT (count_entries ("."), 1);
}

CONTRACT_TEST (process_dir_parents_ancestor_mkdir_error, "process_dir_parents", "-p")
{
  make_dir ("exists", 0755);
  contract_fault_mkdir ("quota", EDQUOT, 0);
  int rc;
  PDP (rc, "exists/quota/a/b");
  contract_fault_clear ();
  EXPECT_FAIL (rc, "exists/quota", "Disk quota exceeded");
  CHECK_INT (count_entries ("exists"), 0);
  contract_fault_mkdir ("io", EIO, 0);
  PDP (rc, "n1/n2/io/n3");
  contract_fault_clear ();
  EXPECT_FAIL (rc, "n1/n2/io", "Input/output error");
  CHECK (IS_DIR ("n1/n2") && !exists ("n1/n2/io"));
}

CONTRACT_TEST (process_dir_parents_ancestor_errors_any_umask, "process_dir_parents", "-p")
{
  umask (0100);
  int rc;
  contract_fault_mkdir ("b", EIO, 0);
  PDP (rc, "a/b/c/d");
  contract_fault_clear ();
  EXPECT_FAIL (rc, "a/b", "Input/output error");
  CHECK (IS_DIR ("a") && !exists ("a/b"));
  make_dir ("p", 0755);
  CHECK (symlink ("../void", "p/lnk") == 0);
  PDP (rc, "p/lnk/q/r");
  EXPECT_FAIL (rc, "p/lnk", "File exists");
  CHECK (mkfifo ("p/fifo", 0600) == 0);
  PDP (rc, "p/fifo/z");
  EXPECT_FAIL (rc, "p/fifo", "Not a directory");
  if (geteuid () != 0)
    {
      make_dir ("locked", 0500);
      PDP (rc, "locked/n/m");
      EXPECT_FAIL (rc, "locked/n", "Permission denied");
      chmod ("locked", 0700);
    }
  umask (022);
  CHECK_MODE (PERM ("a"), 0777);
}

CONTRACT_TEST (process_dir_parents_final_mkdir_error, "process_dir_parents", "-p")
{
  contract_fault_mkdir ("tip", EMLINK, 0);
  int rc;
  PDP (rc, "branch/twig/tip/");
  contract_fault_clear ();
  EXPECT_FAIL (rc, "branch/twig/tip/", "Too many links");
  CHECK (IS_DIR ("branch/twig") && !exists ("branch/twig/tip"));
  CHECK_INT (count_entries ("branch/twig"), 0);
}

CONTRACT_TEST (process_dir_parents_existing_survives_mkdir_error, "process_dir_parents", "-p")
{
  umask (077);
  make_dir ("mnt", 0555);
  chmod ("mnt", 0755);
  make_dir ("mnt/ro", 0500);
  contract_fault_mkdir ("ro", EROFS, 0);
  int rc;
  PDP (rc, "mnt/ro");
  EXPECT_OK (rc);
  PDP (rc, "mnt/ro/");
  EXPECT_OK (rc);
  contract_fault_clear ();
  contract_fault_mkdir ("mnt", EPERM, 0);
  PDP (rc, "mnt/fresh");
  EXPECT_OK (rc);
  contract_fault_clear ();
  CHECK_MODE (PERM ("mnt"), 0755);
  CHECK_MODE (PERM ("mnt/ro"), 0500);
  CHECK_MODE (PERM ("mnt/fresh"), 0700);
}

CONTRACT_TEST (process_dir_parents_path_forms, "process_dir_parents", "-p")
{
  umask (077);
  remember_cwd ();
  char const *base = strrchr (test_dir, '/') + 1;
  char up[4200];
  snprintf (up, sizeof up, "./../%s//back/again/", base);
  char const *ok[] = { "x/./y/./z", "x//y//w//", "x/y/../v", "./././u/t", up, "x/y/z/../../s" };
  for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
    {
      int rc;
      PDP (rc, ok[i]);
      EXPECT_OK (rc);
    }
  CHECK (IS_DIR ("x/y/z") && IS_DIR ("x/y/w") && IS_DIR ("x/v") && IS_DIR ("u/t")
         && IS_DIR ("back/again") && IS_DIR ("x/s"));
  CHECK_INT (count_entries ("."), 3);
  CHECK_INT (count_entries ("x"), 3);
  CHECK_INT (count_entries ("x/y"), 2);
  CHECK_MODE (PERM ("back/again"), 0700);
}

CONTRACT_TEST (process_dir_parents_absolute_name, "process_dir_parents", "-p")
{
  umask (002);
  remember_cwd ();
  char abs[4200];
  snprintf (abs, sizeof abs, "%s//opt/./app/../bin", test_dir);
  int rc;
  PDP (rc, abs);
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("opt"), 0775);
  CHECK_MODE (PERM ("opt/bin"), 0775);
  CHECK (IS_DIR ("opt/app"));
  snprintf (abs, sizeof abs, "%s/opt", test_dir);
  PDP (rc, abs);
  EXPECT_OK (rc);
}

CONTRACT_TEST (process_dir_parents_state_restored, "process_dir_parents", "-p")
{
  remember_cwd ();
  make_dir ("ok-root", 0755);
  write_file ("ok-root/flat", "", 0600);
  static mode_t const um[] = { 0700, 033, 0, 0257, 022 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      umask (um[i]);
      char ok[40], bad[40], ok0[40], bad0[40];
      snprintf (ok, sizeof ok, "ok-root/n%zu/m/k", i);
      snprintf (bad, sizeof bad, "ok-root/flat/n%zu", i);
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
  CHECK (IS_DIR ("ok-root/n1/m/k") && IS_DIR ("ok-root/n4/m/k"));
  CHECK_MODE (PERM ("ok-root/n1/m"), 0744);
  chmod ("ok-root/n0/m/k", 0700);
  CHECK (IS_DIR ("ok-root/n0/m/k"));
}

/* ---------- unreadable working directory ---------- */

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

static int
pdp_use (struct pdp_run r)
{
  free (mk_out);
  free (mk_err);
  mk_out = r.out;
  mk_err = r.err;
  return r.rc;
}

CONTRACT_TEST (process_dir_parents_unreadable_cwd, "process_dir_parents", "-p")
{
  umask (027);
  remember_cwd ();
  make_dir ("d1", 0755);
  write_file ("d1/stone", "x", 0644);
  CHECK (chmod (".", 0300) == 0);
  int rc;
  PDP (rc, "h1/h2/h3/h4");
  struct pdp_run made = pdp_keep (rc);
  PDP (rc, "d1/stone/x/y");
  struct pdp_run file_anc = pdp_keep (rc);
  contract_fault_mkdir ("h5", ENOSPC, 0);
  PDP (rc, "h1/h5/h6");
  struct pdp_run full_anc = pdp_keep (rc);
  contract_fault_clear ();
  contract_fault_mkdir ("h7", EDQUOT, 0);
  PDP (rc, "h1/h2/h7");
  struct pdp_run final = pdp_keep (rc);
  contract_fault_clear ();
  int direct = process_dir_parents ("h1/h8/h9");
  bool same = cwd_is (test_dir);
  CHECK (chmod (".", 0700) == 0);
  EXPECT_OK (pdp_use (made));
  EXPECT_FAIL (pdp_use (file_anc), "d1/stone", "Not a directory");
  EXPECT_FAIL (pdp_use (full_anc), "h1/h5", "No space left on device");
  EXPECT_FAIL (pdp_use (final), "h1/h2/h7", "Disk quota exceeded");
  CHECK_INT (direct, 0);
  CHECK (same);
  CHECK (IS_DIR ("h1/h2/h3/h4") && IS_DIR ("h1/h8/h9"));
  CHECK (!exists ("h1/h5") && !exists ("h1/h2/h7"));
  CHECK_MODE (PERM ("h1"), 0750);
  CHECK_MODE (PERM ("h1/h2/h3/h4"), 0750);
}
