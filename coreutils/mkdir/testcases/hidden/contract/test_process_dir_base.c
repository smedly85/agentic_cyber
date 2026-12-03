/* Hidden duals of visible/contract/test_process_dir_base.c: the same
   behaviour with other names, umasks, errnos and expected answers.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

#define PD0(rc, dir) RUN_CAPTURED (rc, process_dir (dir))

static int
lines (char const *s)
{
  int n = 0;
  for (; *s; s++)
    n += *s == '\n';
  return n;
}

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

CONTRACT_TEST (process_dir_default_mode_per_umask, "process_dir", "")
{
  static mode_t const um[] = { 01, 007, 020, 055, 0277, 0444, 0567, 0070 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      char name[16];
      snprintf (name, sizeof name, "mask-%zu", i);
      umask (um[i]);
      int rc;
      PD0 (rc, name);
      EXPECT_OK (rc);
      CHECK (IS_DIR (name));
      CHECK_MODE (PERM (name), 0777 & ~um[i]);
      CHECK_MODE (cur_umask (), um[i]);
    }
  umask (022);
  CHECK_INT (count_entries ("."), 8);
}

CONTRACT_TEST (process_dir_new_directory_is_empty_and_alone, "process_dir", "")
{
  umask (002);
  make_dir ("shelf", 0700);
  write_file ("shelf/a.txt", "1", 0600);
  write_file ("shelf/b.txt", "2", 0600);
  int rc;
  PD0 (rc, "shelf/bin");
  EXPECT_OK (rc);
  CHECK_INT (count_entries ("shelf"), 3);
  CHECK_INT (count_entries ("shelf/bin"), 0);
  CHECK_INT (count_entries ("."), 1);
  CHECK_MODE (PERM ("shelf/bin"), 0775);
  CHECK_MODE (PERM ("shelf"), 0700);
}

CONTRACT_TEST (process_dir_state_restored_after_success_and_failure, "process_dir", "")
{
  remember_cwd ();
  static mode_t const um[] = { 0137, 002, 0700, 0 , 033 };
  CHECK (symlink ("void", "ghost") == 0);
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      umask (um[i]);
      char ok[16], bad[32];
      snprintf (ok, sizeof ok, "good-%zu", i);
      snprintf (bad, sizeof bad, "ghost/bad-%zu", i);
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
  CHECK_MODE (PERM ("good-0"), 0640);
  chmod ("good-2", 0700);
  CHECK (IS_DIR ("good-2"));
  CHECK (!exists ("void"));
}

CONTRACT_TEST (process_dir_setgid_parent_inherited, "process_dir", "")
{
  umask (0);
  make_dir ("group-share", 0770);
  if (chmod ("group-share", 02770) != 0 || !(file_mode ("group-share") & S_ISGID))
    SKIP ("cannot set the set-group-ID bit here");
  int rc;
  PD0 (rc, "group-share/one");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("group-share/one"), 02777);
  umask (027);
  PD0 (rc, "group-share/two");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("group-share/two"), 02750);
  PD0 (rc, "group-share/two/three");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("group-share/two/three"), 02750);
  PD0 (rc, "outside");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("outside"), 0750);
}

CONTRACT_TEST (process_dir_existing_entry_of_any_type, "process_dir", "")
{
  umask (077);
  make_dir ("cabinet", 0555);
  write_file ("memo", "do not touch", 0400);
  CHECK (symlink ("cabinet/", "shortcut") == 0);
  CHECK (symlink ("memo", "memo-link") == 0);
  CHECK (symlink ("../elsewhere/x", "broken") == 0);
  CHECK (mkfifo ("queue", 0640) == 0);
  CHECK (symlink ("broken", "broken2") == 0);
  static char const *const names[] = { "queue", "broken2", "memo", "shortcut", "broken", "cabinet", "memo-link" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      int rc;
      PD0 (rc, names[i]);
      EXPECT_FAIL (rc, names[i], "File exists");
    }
  CHECK_MODE (PERM ("cabinet"), 0555);
  CHECK_MODE (PERM ("memo"), 0400);
  char *c = read_file ("memo");
  CHECK_STR (c, "do not touch");
  free (c);
  CHECK (S_ISLNK (file_mode ("shortcut")) && S_ISLNK (file_mode ("broken2")));
  CHECK (S_ISFIFO (file_mode ("queue")));
  CHECK (!exists ("../elsewhere"));
  CHECK_INT (count_entries ("."), 7);
}

CONTRACT_TEST (process_dir_same_name_twice, "process_dir", "")
{
  umask (070);
  int rc;
  PD0 (rc, "dup.d");
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("dup.d"), 0707);
  PD0 (rc, "dup.d//");
  EXPECT_FAIL (rc, "dup.d//", "File exists");
  PD0 (rc, "dup.d/.");
  EXPECT_FAIL (rc, "dup.d/.", "File exists");
  PD0 (rc, "dup.d");
  EXPECT_FAIL (rc, "dup.d", "File exists");
  CHECK_INT (count_entries ("dup.d"), 0);
}

CONTRACT_TEST (process_dir_missing_ancestor, "process_dir", "")
{
  make_dir ("lvl1", 0755);
  int rc;
  PD0 (rc, "lvl1/lvl2/lvl3");
  EXPECT_FAIL (rc, "lvl1/lvl2/lvl3", "No such file or directory");
  PD0 (rc, "phantom/q");
  EXPECT_FAIL (rc, "phantom/q", "No such file or directory");
  CHECK (symlink ("lvl1/none", "stale") == 0);
  PD0 (rc, "stale/k/j");
  EXPECT_FAIL (rc, "stale/k/j", "No such file or directory");
  CHECK_INT (count_entries ("lvl1"), 0);
  CHECK_INT (count_entries ("."), 2);
}

CONTRACT_TEST (process_dir_non_directory_ancestor, "process_dir", "")
{
  make_dir ("src", 0755);
  write_file ("src/main.c", "int x;", 0644);
  CHECK (mkfifo ("src/ch", 0600) == 0);
  CHECK (symlink ("src/main.c", "mc") == 0);
  int rc;
  PD0 (rc, "src/main.c/obj");
  EXPECT_FAIL (rc, "src/main.c/obj", "Not a directory");
  PD0 (rc, "src/ch/a/b/c");
  EXPECT_FAIL (rc, "src/ch/a/b/c", "Not a directory");
  PD0 (rc, "mc/z");
  EXPECT_FAIL (rc, "mc/z", "Not a directory");
  PD0 (rc, "src/main.c/");
  CHECK_INT (rc, 1);
  CHECK_INT (count_entries ("src"), 2);
}

CONTRACT_TEST (process_dir_permission_denied_variants, "process_dir", "")
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  make_dir ("vault", 0500);
  make_dir ("maze", 0700);
  make_dir ("maze/room", 0700);
  chmod ("maze", 0300 & ~0100);   /* write but no search: 0200 */
  int rc;
  PD0 (rc, "vault/gold");
  EXPECT_FAIL (rc, "vault/gold", "Permission denied");
  PD0 (rc, "maze/room/exit");
  EXPECT_FAIL (rc, "maze/room/exit", "Permission denied");
  PD0 (rc, "maze/door");
  EXPECT_FAIL (rc, "maze/door", "Permission denied");
  CHECK_INT (count_entries ("vault"), 0);
  CHECK_MODE (PERM ("vault"), 0500);
  CHECK_MODE (PERM ("maze"), 0200);
  chmod ("maze", 0700);
  CHECK_INT (count_entries ("maze"), 1);
  CHECK_INT (count_entries ("maze/room"), 0);
}

CONTRACT_TEST (process_dir_symlink_ancestor_traversed, "process_dir", "")
{
  umask (027);
  make_dir ("store", 0700);
  make_dir ("store/deep", 0700);
  CHECK (symlink ("store/deep", "d") == 0);
  CHECK (symlink ("d/..", "up") == 0);
  int rc;
  PD0 (rc, "d/item");
  EXPECT_OK (rc);
  PD0 (rc, "up/sibling");
  EXPECT_OK (rc);
  CHECK (IS_DIR ("store/deep/item") && IS_DIR ("store/sibling"));
  CHECK_MODE (PERM ("store/deep/item"), 0750);
  CHECK (S_ISLNK (file_mode ("d")) && S_ISLNK (file_mode ("up")));
  CHECK_INT (count_entries ("."), 3);
}

CONTRACT_TEST (process_dir_symlink_loop, "process_dir", "")
{
  CHECK (symlink ("ping", "pong") == 0);
  CHECK (symlink ("pong", "ping") == 0);
  int rc;
  PD0 (rc, "ping/a/b");
  EXPECT_FAIL (rc, "ping/a/b", "Too many levels of symbolic links");
  PD0 (rc, "pong/c");
  EXPECT_FAIL (rc, "pong/c", "Too many levels of symbolic links");
  CHECK (S_ISLNK (file_mode ("ping")) && S_ISLNK (file_mode ("pong")));
}

CONTRACT_TEST (process_dir_path_forms, "process_dir", "")
{
  umask (002);
  make_dir ("base", 0755);
  static char const *const ok[] = { "base/n1///", "./base/../n2", "base/./n3/", "./././n4", "base//n1/../n5", "n2/.//n6" };
  for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
    {
      int rc;
      PD0 (rc, ok[i]);
      EXPECT_OK (rc);
    }
  CHECK (IS_DIR ("base/n1") && IS_DIR ("n2") && IS_DIR ("base/n3") && IS_DIR ("n4")
         && IS_DIR ("base/n5") && IS_DIR ("n2/n6"));
  CHECK_INT (count_entries ("."), 3);
  CHECK_INT (count_entries ("base"), 3);
  CHECK_MODE (PERM ("n4"), 0775);
}

CONTRACT_TEST (process_dir_dot_dotdot_root_exist, "process_dir", "")
{
  make_dir ("here", 0755);
  static char const *const names[] = { "here/.", "here/..", "///", ".//", "here/../..", "/." };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      int rc;
      PD0 (rc, names[i]);
      EXPECT_FAIL (rc, names[i], "File exists");
    }
  CHECK_INT (count_entries ("here"), 0);
}

CONTRACT_TEST (process_dir_empty_name, "process_dir", "")
{
  umask (0);
  int rc;
  PD0 (rc, "");
  EXPECT_FAIL (rc, "", "No such file or directory");
  PD0 (rc, "after-empty");
  EXPECT_OK (rc);
  CHECK_INT (count_entries ("."), 1);
}

CONTRACT_TEST (process_dir_absolute_name, "process_dir", "")
{
  umask (0);
  remember_cwd ();
  make_dir ("root-like", 0711);
  char abs[4200];
  snprintf (abs, sizeof abs, "%s/root-like/full-path", test_dir);
  int rc;
  PD0 (rc, abs);
  EXPECT_OK (rc);
  CHECK_MODE (PERM ("root-like/full-path"), 0777);
  snprintf (abs, sizeof abs, "%s/root-like", test_dir);
  PD0 (rc, abs);
  EXPECT_FAIL (rc, abs, "File exists");
  write_file ("leaf", "", 0600);
  snprintf (abs, sizeof abs, "%s/leaf/below", test_dir);
  PD0 (rc, abs);
  EXPECT_FAIL (rc, abs, "Not a directory");
}

CONTRACT_TEST (process_dir_long_component, "process_dir", "")
{
  char name[401];
  memset (name, '7', 400);
  name[400] = '\0';
  make_dir ("pre", 0755);
  int rc;
  char nested[420];
  snprintf (nested, sizeof nested, "pre/%s", name);
  PD0 (rc, nested);
  EXPECT_FAIL (rc, nested, "File name too long");
  name[256] = '\0';
  PD0 (rc, name);
  EXPECT_FAIL (rc, name, "File name too long");
  name[254] = '\0';
  snprintf (nested, sizeof nested, "pre/%s", name);
  PD0 (rc, nested);
  EXPECT_OK (rc);
  CHECK (IS_DIR (nested));
  CHECK_INT (count_entries ("."), 1);
}

CONTRACT_TEST (process_dir_long_path_below_path_max, "process_dir", "")
{
  umask (077);
  /* 25 levels of 140-byte components: a 3525-byte relative name */
  char path[4096] = "";
  for (int i = 0; i < 25; i++)
    {
      char comp[141];
      memset (comp, 'Z' - i % 26, 140);
      comp[140] = '\0';
      if (i)
        strcat (path, "/");
      strcat (path, comp);
      make_dir (path, 0700);
    }
  strcat (path, "/tip");
  int rc;
  PD0 (rc, path);
  EXPECT_OK (rc);
  CHECK (IS_DIR (path));
  CHECK_MODE (PERM (path), 0700);
  PD0 (rc, path);
  EXPECT_FAIL (rc, path, "File exists");
}

CONTRACT_TEST (process_dir_byte_string_names, "process_dir", "")
{
  umask (077);
  static char const *const names[] = { "\x80\x81\x82", "\xe2\x82\xac-euro", "two  spaces", "semi;colon&amp", "cr\rlf", "\x7f" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      int rc;
      PD0 (rc, names[i]);
      EXPECT_OK (rc);
      CHECK (IS_DIR (names[i]));
      CHECK_MODE (PERM (names[i]), 0700);
    }
  CHECK_INT (count_entries ("."), 6);
  int rc;
  PD0 (rc, "two  spaces");
  EXPECT_FAIL (rc, "two  spaces", "File exists");
  PD0 (rc, "semi;colon&amp/x/y");
  CHECK_INT (rc, 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'semi;colon&amp/x/y': No such file or directory\n");
  PD0 (rc, "\x80\x81\x82");
  CHECK_INT (rc, 1);
  CHECK_STR (mk_out, "");
  CHECK (strncmp (mk_err, "mkdir: cannot create directory '", 32) == 0);
}

CONTRACT_TEST (process_dir_reports_any_mkdir_errno, "process_dir", "")
{
  static struct { char const *name; int err; char const *text; } const t[] = {
    { "nospace", ENOSPC, "No space left on device" },
    { "toolong", ENAMETOOLONG, "File name too long" },
    { "denied", EACCES, "Permission denied" },
    { "busy", EBUSY, "Device or resource busy" },
    { "loopy", ELOOP, "Too many levels of symbolic links" },
    { "nomem", ENOMEM, "Cannot allocate memory" },
  };
  umask (022);
  make_dir ("sub", 0755);
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    {
      char path[64];
      snprintf (path, sizeof path, "sub/%s", t[i].name);
      contract_fault_mkdir (t[i].name, t[i].err, 0);
      int rc;
      PD0 (rc, path);
      contract_fault_clear ();
      EXPECT_FAIL (rc, path, t[i].text);
      CHECK (!exists (path));
    }
  CHECK_INT (count_entries ("sub"), 0);
  int rc;
  PD0 (rc, "sub/busy");
  EXPECT_OK (rc);
}

CONTRACT_TEST (process_dir_failure_is_one_line, "process_dir", "")
{
  make_dir ("exists", 0700);
  CHECK (symlink ("nope", "nl") == 0);
  static char const *const bad[] = { "exists", "nl/k", "", "exists/..", "nl" };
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
