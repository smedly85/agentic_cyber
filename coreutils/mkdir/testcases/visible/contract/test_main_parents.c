/* Contract "main" (mkdir_main) with -p / --parents (checkpoint 001): every
   spelling and position, the modes of ancestors and operands under many
   umasks, existing directories left alone, the ancestor named in a
   diagnostic, permission and injected errors, relative operands, and option
   errors before any operand is created.  Adapted from
   visible/unit/test_mkdir_main.c and test_mkdir-p_create.c, asserting only
   what main.md and process_dir_parents.md promise.  */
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
  mk_umask = 022;
  make_dir ("have", 0700);
  CHECK_INT (MK ("-p", "x/y/z", "x/y", "have", "x//w/./v/"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("x/y/z") && IS_DIR ("x/w/v"));
  CHECK_MODE (PERM ("x"), 0755);
  CHECK_MODE (PERM ("have"), 0700);
  /* an existing non-directory still fails; a failing ancestor is named
     instead of the whole operand */
  write_file ("file", "", 0600);
  CHECK_INT (MK ("--parents", "file", "file/sub"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'file': File exists\n"
             "mkdir: cannot create directory 'file': Not a directory\n");
}

CONTRACT_TEST (main_parents_spellings, "main", "-p")
{
  mk_umask = 022;
  CHECK_INT (MK ("-p", "a/b"), 0);
  CHECK_INT (MK ("--parents", "c/d"), 0);
  CHECK_INT (MK ("-pp", "e/f"), 0);
  CHECK_INT (MK ("g/h", "-p"), 0);
  CHECK_INT (MK ("i/j", "--parents", "k/l", "-p"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("a/b") && IS_DIR ("c/d") && IS_DIR ("e/f") && IS_DIR ("g/h")
         && IS_DIR ("i/j") && IS_DIR ("k/l"));
  CHECK (!exists ("-p") && !exists ("--parents"));
  CHECK_INT (count_entries ("."), 6);
}

CONTRACT_TEST (main_parents_ancestor_modes, "main", "-p")
{
  static mode_t const um[] = { 0, 022, 077, 0200, 0300, 0500, 0777, 0027 };
  for (size_t i = 0; i < sizeof um / sizeof *um; i++)
    {
      char path[32], anc[32];
      snprintf (anc, sizeof anc, "t%zu", i);
      snprintf (path, sizeof path, "t%zu/mid/end", i);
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
  mk_umask = 0;
  make_dir ("d", 0700);
  make_dir ("d/e", 0751);
  CHECK (symlink ("d", "ld") == 0);
  remember_cwd ();
  char abs[4200];
  snprintf (abs, sizeof abs, "%s/d/e", test_dir);
  CHECK_INT (MK ("-p", "d", "d/", "d/e", "ld", "ld/e/", ".", "..", "/", abs), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("d"), 0700);
  CHECK_MODE (PERM ("d/e"), 0751);
  CHECK (S_ISLNK (file_mode ("ld")));
  /* existing ancestors of new directories are left alone too */
  CHECK_INT (MK ("-p", "ld/e/new", "d/x/y"), 0);
  CHECK_MODE (PERM ("d"), 0700);
  CHECK_MODE (PERM ("d/e"), 0751);
  CHECK (IS_DIR ("d/e/new") && IS_DIR ("d/x/y"));
  /* repeating the same command is idempotent */
  CHECK_INT (MK ("-p", "d/x/y", "d/x/y"), 0);
  CHECK_STR (mk_err, "");
}

CONTRACT_TEST (main_parents_errors, "main", "-p")
{
  write_file ("f", "", 0644);
  CHECK (symlink ("nowhere", "dang") == 0);
  make_dir ("ok", 0755);
  CHECK_INT (MK ("-p", "f", "f/x/y", "dang", "dang/x", "ok/f2/../f2/z", ""), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'f': File exists\n"
             "mkdir: cannot create directory 'f': Not a directory\n"
             "mkdir: cannot create directory 'dang': File exists\n"
             "mkdir: cannot create directory 'dang': File exists\n"
             "mkdir: cannot create directory '': No such file or directory\n");
  CHECK (IS_DIR ("ok/f2/z"));
  CHECK (!exists ("nowhere"));
}

CONTRACT_TEST (main_parents_permission_denied_keeps_partial_tree, "main", "-p")
{
  if (geteuid () == 0)
    SKIP ("root bypasses directory permissions");
  mk_umask = 022;
  make_dir ("ro", 0555);
  make_dir ("nox", 0700);
  make_dir ("nox/in", 0700);
  chmod ("nox", 0600);
  CHECK_INT (MK ("-p", "ro/x/y", "nox/in/z", "fine/one"), 1);
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'ro/x': Permission denied\n"
             "mkdir: cannot create directory 'nox': Permission denied\n");
  CHECK (IS_DIR ("fine/one"));
  chmod ("nox", 0700);
  CHECK_INT (MK ("-p", "a/b/lock"), 0);
  chmod ("a/b/lock", 0555);
  CHECK_INT (MK ("-p", "a/b/lock/c/d", "a/k"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'a/b/lock/c': Permission denied\n");
  CHECK (IS_DIR ("a/k"));
  chmod ("a/b/lock", 0755);
  CHECK_INT (count_entries ("a/b/lock"), 0);
}

CONTRACT_TEST (main_parents_relative_operands_from_start_dir, "main", "-p")
{
  mk_umask = 022;
  remember_cwd ();
  char abs[4200];
  snprintf (abs, sizeof abs, "%s/abs1/abs2", test_dir);
  CHECK_INT (MK ("-p", "a/b/c", "x/y", abs, "a/b/z", "q", "../", "a//b/./c/../w/"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("a/b/c") && IS_DIR ("x/y") && IS_DIR ("abs1/abs2") && IS_DIR ("a/b/z")
         && IS_DIR ("q") && IS_DIR ("a/b/w"));
  CHECK_INT (count_entries ("."), 4);
  CHECK_INT (count_entries ("a/b"), 3);
  CHECK_INT (count_entries ("a/b/c"), 0);
}

CONTRACT_TEST (main_parents_option_errors, "main", "-p")
{
  CHECK_INT (MK ("-p"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (MK ("--parents", "--"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  /* --parents takes no argument */
  CHECK_INT (MK ("--parents=yes", "d/e"), 1);
  CHECK_STR (mk_out, "");
  CHECK (strncmp (mk_err, "mkdir: ", 7) == 0);
  CHECK (ends_with (mk_err, TRY));
  /* an unknown option among -p ones: nothing at all is created */
  CHECK_INT (MK ("-p", "d/e", "-px"), 1);
  CHECK (ends_with (mk_err, TRY));
  CHECK_INT (count_entries ("."), 0);
  /* after "--", -p is an operand */
  CHECK_INT (MK ("--", "-p"), 0);
  CHECK (IS_DIR ("-p"));
}

CONTRACT_TEST (main_parents_injected_ancestor_error, "main", "-p")
{
  contract_fault_mkdir ("mid", EROFS, 0);
  CHECK_INT (MK ("-p", "top/mid/low", "other/x"), 1);
  contract_fault_clear ();
  CHECK_STR (mk_err, "mkdir: cannot create directory 'top/mid': Read-only file system\n");
  CHECK (IS_DIR ("top") && !exists ("top/mid") && IS_DIR ("other/x"));
}

CONTRACT_TEST (main_parents_one_operand_outcomes, "main", "-p")
{
  mk_umask = 022;
  CHECK_INT (MK ("-p", "a/b/c"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("a"), 0755);
  CHECK_MODE (PERM ("a/b"), 0755);
  CHECK_MODE (PERM ("a/b/c"), 0755);
  /* an existing directory operand: success, untouched */
  chmod ("a/b", 0700);
  CHECK_INT (MK ("-p", "a/b"), 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("a/b"), 0700);
  /* an existing non-directory operand: failure */
  write_file ("a/f", "", 0600);
  CHECK_INT (MK ("-p", "a/f"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'a/f': File exists\n");
  /* a failing ancestor: the diagnostic names the operand up to it */
  CHECK_INT (MK ("-p", "a/f/g/h"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory 'a/f': Not a directory\n");
  CHECK (!exists ("a/f/g"));
  CHECK_STR (mk_out, "");
}

CONTRACT_TEST (main_parents_owner_bits_forced_on_ancestors, "main", "-p")
{
  /* ancestors: (0777 & ~umask) | 0300; the operand: 0777 & ~umask */
  mk_umask = 0700;
  CHECK_INT (MK ("-p", "u/v/w"), 0);
  CHECK_STR (mk_err, "");
  CHECK_MODE (PERM ("u"), 0377);
  CHECK_MODE (PERM ("u/v"), 0377);
  CHECK_MODE (PERM ("u/v/w"), 0077);
}
