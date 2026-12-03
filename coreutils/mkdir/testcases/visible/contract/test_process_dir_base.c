/* Contract "process_dir" (checkpoint 000): creation under many umasks,
   set-group-ID inheritance, every existing-entry and ancestor failure, path
   forms, byte-string names, errnos of a failing directory creation at the
   libc boundary, the one diagnostic line, and the process state left on
   return.  Adapted from visible/unit/test_mkdir_helpers.c and
   test_mkdir_main.c, asserting only what process_dir.md promises.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

/* process_dir (DIR) in a child, output captured.  */
#define PD0(rc, dir) RUN_CAPTURED (rc, process_dir (dir))

static int
lines (char const *s)
{
  int n = 0;
  for (; *s; s++)
    n += *s == '\n';
  return n;
}

/* Expect exactly "mkdir: cannot create directory 'DIR': ERR\n", rc 1, no
   stdout.  */
static void
expect_fail (int rc, char const *dir, char const *err, int line)
{
  char want[8192];
  snprintf (want, sizeof want, "mkdir: cannot create directory '%s': %s\n", dir, err);
  if (rc != 1)
    unit_fail (__FILE__, line, "process_dir (\"%s\") returned %d, expected 1", dir, rc);
  if (strcmp (mk_out, "") != 0)
    unit_fail (__FILE__, line, "stdout not empty: \"%s\"", mk_out);
  if (strcmp (mk_err, want) != 0)
    unit_fail (__FILE__, line, "stderr \"%s\", expected \"%s\"", mk_err, want);
}
#define EXPECT_FAIL(rc, dir, err) expect_fail (rc, dir, err, __LINE__)

static void
expect_ok (int rc, int line)
{
  if (rc != 0)
    unit_fail (__FILE__, line, "returned %d, expected 0 (stderr \"%s\")", rc, mk_err);
  if (strcmp (mk_out, "") != 0 || strcmp (mk_err, "") != 0)
    unit_fail (__FILE__, line, "output on success: stdout \"%s\" stderr \"%s\"", mk_out, mk_err);
}
#define EXPECT_OK(rc) expect_ok (rc, __LINE__)

/* ---------- creation and the umask ---------- */

CONTRACT_TEST (process_dir_default_mode_per_umask, "process_dir", "")
{
  static mode_t const um[] = { 0, 02, 022, 027, 077, 0222, 0705, 0750, 0777 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      char name[16];
      snprintf (name, sizeof name, "u%03o", (unsigned) um[i]);
      umask (um[i]);
      int rc;
      PD0 (rc, name);
      EXPECT_OK (rc);
      CHECK (IS_DIR (name));
      CHECK_MODE (PERM (name), 0777 & ~um[i]);
      CHECK_MODE (cur_umask (), um[i]);
    }
  umask (022);
  CHECK_INT (count_entries ("."), 9);
}

CONTRACT_TEST (process_dir_new_directory_is_empty_and_alone, "process_dir", "")
{
  umask (022);
  make_dir ("box", 0755);
  write_file ("box/keep", "k", 0644);
  int rc;
  PD0 (rc, "box/inner");
  EXPECT_OK (rc);
  CHECK_INT (count_entries ("box"), 2);
  CHECK_INT (count_entries ("box/inner"), 0);
  CHECK_INT (count_entries ("."), 1);
  CHECK_MODE (PERM ("box/inner"), 0755);
  CHECK_MODE (PERM ("box"), 0755);
}

CONTRACT_TEST (process_dir_state_restored_after_success_and_failure, "process_dir", "")
{
  remember_cwd ();
  static mode_t const um[] = { 0, 022, 077, 0777 };
  write_file ("blocker", "", 0600);
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      umask (um[i]);
      char ok[16], bad[32];
      snprintf (ok, sizeof ok, "ok%zu", i);
      snprintf (bad, sizeof bad, "blocker/no%zu", i);
      char copy_ok[16], copy_bad[32];
      strcpy (copy_ok, ok);
      strcpy (copy_bad, bad);
      CHECK_INT (process_dir (ok), 0);
      CHECK_MODE (cur_umask (), um[i]);
      CHECK (cwd_is (test_dir));
      CHECK_STR (ok, copy_ok);
      int saved = dup (2);
      capture (stderr, "/dev/null");
      int r = process_dir (bad);
      fflush (stderr);
      dup2 (saved, 2);
      close (saved);
      CHECK_INT (r, 1);
      CHECK_MODE (cur_umask (), um[i]);
      CHECK (cwd_is (test_dir));
      CHECK_STR (bad, copy_bad);
    }
  umask (022);
  for (int i = 0; i < 4; i++)
    {
      char ok[16];
      snprintf (ok, sizeof ok, "ok%d", i);
      chmod (ok, 0700);
      CHECK (IS_DIR (ok));
    }
}

CONTRACT_TEST (process_dir_setgid_parent_inherited, "process_dir", "")
{
  umask (022);
  make_dir ("sg", 0755);
  if (chmod ("sg", 02755) != 0 || !(file_mode ("sg") & S_ISGID))
    SKIP ("cannot set the set-group-ID bit here");
  int rc;
  PD0 (rc, "sg/child");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("sg/child"), 02755);
  umask (077);
  PD0 (rc, "sg/private");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("sg/private"), 02700);
  /* a parent without the bit gives none */
  PD0 (rc, "plain");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("plain"), 0700);
}

/* ---------- existing entries ---------- */

CONTRACT_TEST (process_dir_existing_entry_of_any_type, "process_dir", "")
{
  umask (022);
  make_dir ("dir", 0711);
  write_file ("file", "payload", 0640);
  CHECK (symlink ("dir", "todir") == 0);
  CHECK (symlink ("file", "tofile") == 0);
  CHECK (symlink ("absent", "dangling") == 0);
  CHECK (mkfifo ("fifo", 0600) == 0);
  static char const *const names[] = { "dir", "file", "todir", "tofile", "dangling", "fifo" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      int rc;
      PD0 (rc, names[i]);
      EXPECT_FAIL (rc, names[i], "File exists");
    }
  CHECK_MODE (PERM ("dir"), 0711);
  CHECK_MODE (PERM ("file"), 0640);
  char *c = read_file ("file");
  CHECK_STR (c, "payload");
  free (c);
  CHECK (S_ISLNK (file_mode ("todir")) && S_ISLNK (file_mode ("dangling")));
  CHECK (S_ISFIFO (file_mode ("fifo")));
  CHECK (!exists ("absent"));
  CHECK_INT (count_entries ("dir"), 0);
  CHECK_INT (count_entries ("."), 6);
}

CONTRACT_TEST (process_dir_same_name_twice, "process_dir", "")
{
  umask (022);
  int rc;
  PD0 (rc, "twice");
  EXPECT_OK (rc);
  PD0 (rc, "twice");
  EXPECT_FAIL (rc, "twice", "File exists");
  PD0 (rc, "twice/");
  EXPECT_FAIL (rc, "twice/", "File exists");
  PD0 (rc, "./twice");
  EXPECT_FAIL (rc, "./twice", "File exists");
  CHECK_INT (count_entries ("twice"), 0);
}

/* ---------- ancestors ---------- */

CONTRACT_TEST (process_dir_missing_ancestor, "process_dir", "")
{
  int rc;
  PD0 (rc, "nothere/x");
  EXPECT_FAIL (rc, "nothere/x", "No such file or directory");
  PD0 (rc, "nothere/x/y/z");
  EXPECT_FAIL (rc, "nothere/x/y/z", "No such file or directory");
  CHECK (symlink ("gone", "dang") == 0);
  PD0 (rc, "dang/x");
  EXPECT_FAIL (rc, "dang/x", "No such file or directory");
  CHECK (!exists ("nothere") && !exists ("gone"));
  CHECK_INT (count_entries ("."), 1);
}

CONTRACT_TEST (process_dir_non_directory_ancestor, "process_dir", "")
{
  write_file ("f", "", 0644);
  CHECK (mkfifo ("p", 0600) == 0);
  CHECK (symlink ("f", "lf") == 0);
  int rc;
  PD0 (rc, "f/x");
  EXPECT_FAIL (rc, "f/x", "Not a directory");
  PD0 (rc, "f/x/y");
  EXPECT_FAIL (rc, "f/x/y", "Not a directory");
  PD0 (rc, "p/x");
  EXPECT_FAIL (rc, "p/x", "Not a directory");
  PD0 (rc, "lf/x");
  EXPECT_FAIL (rc, "lf/x", "Not a directory");
  CHECK (S_ISREG (file_mode ("f")) && S_ISFIFO (file_mode ("p")));
}

CONTRACT_TEST (process_dir_permission_denied_variants, "process_dir", "")
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  make_dir ("nowrite", 0555);
  make_dir ("nosearch", 0700);
  make_dir ("nosearch/sub", 0700);
  chmod ("nosearch", 0600);
  int rc;
  PD0 (rc, "nowrite/x");
  EXPECT_FAIL (rc, "nowrite/x", "Permission denied");
  PD0 (rc, "nosearch/x");
  EXPECT_FAIL (rc, "nosearch/x", "Permission denied");
  PD0 (rc, "nosearch/sub/x");
  EXPECT_FAIL (rc, "nosearch/sub/x", "Permission denied");
  CHECK_INT (count_entries ("nowrite"), 0);
  CHECK_MODE (PERM ("nowrite"), 0555);
  CHECK_MODE (PERM ("nosearch"), 0600);
  chmod ("nosearch", 0700);
  CHECK_INT (count_entries ("nosearch"), 1);
}

CONTRACT_TEST (process_dir_symlink_ancestor_traversed, "process_dir", "")
{
  umask (022);
  make_dir ("real", 0755);
  CHECK (symlink ("real", "via") == 0);
  CHECK (symlink ("via", "via2") == 0);
  int rc;
  PD0 (rc, "via/one");
  EXPECT_OK (rc);
  PD0 (rc, "via2/two/");
  EXPECT_OK (rc);
  CHECK (IS_DIR ("real/one") && IS_DIR ("real/two"));
  CHECK (S_ISLNK (file_mode ("via")) && S_ISLNK (file_mode ("via2")));
  CHECK_INT (count_entries ("."), 3);
}

CONTRACT_TEST (process_dir_symlink_loop, "process_dir", "")
{
  CHECK (symlink ("loop", "loop") == 0);
  int rc;
  PD0 (rc, "loop/x");
  EXPECT_FAIL (rc, "loop/x", "Too many levels of symbolic links");
  CHECK (S_ISLNK (file_mode ("loop")));
}

/* ---------- path forms ---------- */

CONTRACT_TEST (process_dir_path_forms, "process_dir", "")
{
  umask (022);
  static char const *const ok[] = { "t1/", "t2//", "./t3", ".//t4/", "t1/../t5", "t2/./t6", "t1//t7" };
  for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
    {
      int rc;
      PD0 (rc, ok[i]);
      EXPECT_OK (rc);
    }
  CHECK (IS_DIR ("t1") && IS_DIR ("t2") && IS_DIR ("t3") && IS_DIR ("t4")
         && IS_DIR ("t5") && IS_DIR ("t2/t6") && IS_DIR ("t1/t7"));
  CHECK_INT (count_entries ("."), 5);
  CHECK_MODE (PERM ("t5"), 0755);
}

CONTRACT_TEST (process_dir_dot_dotdot_root_exist, "process_dir", "")
{
  static char const *const names[] = { ".", "..", "/", "./", "../.", "//" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      int rc;
      PD0 (rc, names[i]);
      EXPECT_FAIL (rc, names[i], "File exists");
    }
}

CONTRACT_TEST (process_dir_empty_name, "process_dir", "")
{
  int rc;
  PD0 (rc, "");
  EXPECT_FAIL (rc, "", "No such file or directory");
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (process_dir_absolute_name, "process_dir", "")
{
  umask (027);
  remember_cwd ();
  char abs[4200];
  snprintf (abs, sizeof abs, "%s/absolute", test_dir);
  int rc;
  PD0 (rc, abs);
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("absolute"), 0750);
  PD0 (rc, abs);
  EXPECT_FAIL (rc, abs, "File exists");
  snprintf (abs, sizeof abs, "%s/nope/absolute", test_dir);
  PD0 (rc, abs);
  EXPECT_FAIL (rc, abs, "No such file or directory");
}

CONTRACT_TEST (process_dir_long_component, "process_dir", "")
{
  char name[301];
  memset (name, 'q', 300);
  name[300] = '\0';
  int rc;
  PD0 (rc, name);
  EXPECT_FAIL (rc, name, "File name too long");
  char nested[320];
  snprintf (nested, sizeof nested, "sub/%s", name);
  make_dir ("sub", 0755);
  PD0 (rc, nested);
  EXPECT_FAIL (rc, nested, "File name too long");
  /* 255 bytes is still a valid component */
  name[255] = '\0';
  PD0 (rc, name);
  EXPECT_OK (rc);
  CHECK (IS_DIR (name));
}

CONTRACT_TEST (process_dir_long_path_below_path_max, "process_dir", "")
{
  umask (022);
  /* 32 levels of 99-byte components: a 3200-byte relative name */
  char path[4096] = "";
  for (int i = 0; i < 32; i++)
    {
      char comp[100];
      memset (comp, 'a' + i % 26, 99);
      comp[99] = '\0';
      if (i)
        strcat (path, "/");
      strcat (path, comp);
      make_dir (path, 0755);
    }
  strcat (path, "/leaf");
  int rc;
  PD0 (rc, path);
  EXPECT_OK (rc);
  CHECK (IS_DIR (path));
  CHECK_MODE (PERM (path), 0755);
}

CONTRACT_TEST (process_dir_byte_string_names, "process_dir", "")
{
  umask (022);
  static char const *const names[] = { "\xff\xfe", "caf\xc3\xa9", "a b", "x$y*z", "new\nline", "\x01" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      int rc;
      PD0 (rc, names[i]);
      EXPECT_OK (rc);
      CHECK (IS_DIR (names[i]));
    }
  CHECK_INT (count_entries ("."), 6);
  /* printable ASCII names are quoted exactly */
  int rc;
  PD0 (rc, "a b");
  EXPECT_FAIL (rc, "a b", "File exists");
  PD0 (rc, "x$y*z");
  EXPECT_FAIL (rc, "x$y*z", "File exists");
  /* other names: only the prefix up to the quote is fixed */
  PD0 (rc, "\xff\xfe");
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK (strncmp (mk_err, "mkdir: cannot create directory '", 32) == 0);
  CHECK (lines (mk_err) >= 1);
}

/* ---------- errors from mkdir itself ---------- */

CONTRACT_TEST (process_dir_reports_any_mkdir_errno, "process_dir", "")
{
  static struct { char const *name; int err; char const *text; } const t[] = {
    { "rofs", EROFS, "Read-only file system" },
    { "quota", EDQUOT, "Disk quota exceeded" },
    { "links", EMLINK, "Too many links" },
    { "io", EIO, "Input/output error" },
    { "perm", EPERM, "Operation not permitted" },
  };
  umask (022);
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    {
      contract_fault_mkdir (t[i].name, t[i].err, 0);
      int rc;
      PD0 (rc, t[i].name);
      contract_fault_clear ();
      EXPECT_FAIL (rc, t[i].name, t[i].text);
      CHECK (!exists (t[i].name));
    }
  /* the fault is gone: the same names now work */
  int rc;
  PD0 (rc, "rofs");
  EXPECT_OK (rc);
}

CONTRACT_TEST (process_dir_failure_is_one_line, "process_dir", "")
{
  write_file ("f", "", 0644);
  static char const *const bad[] = { "f", "f/g", "none/g", "." };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    {
      int rc;
      PD0 (rc, bad[i]);
      CHECK_INT (rc, 1);
      CHECK_INT (lines (mk_err), 1);
      CHECK (strncmp (mk_err, "mkdir: ", 7) == 0);
      CHECK_STR (mk_out, "");
    }
}
