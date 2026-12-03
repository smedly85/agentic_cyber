/* Hidden duals of visible/contract/test_main_cli.c: the same behaviour with
   other names, modes and umasks.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"

#define TRY "Try 'mkdir --help' for more information.\n"

CONTRACT_TEST (main_creates_operands_in_order, "main", "")
{
  mk_umask = 077;
  CHECK_INT (MK ("north", "north/east", "south"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("north") && IS_DIR ("north/east") && IS_DIR ("south"));
  CHECK_MODE (PERM ("north"), 0700);
  CHECK_MODE (PERM ("south"), 0700);
  CHECK_INT (count_entries ("."), 2);
  CHECK_INT (count_entries ("north"), 1);
}

CONTRACT_TEST (main_failures_continue_exit_1, "main", "")
{
  make_dir ("taken", 0750);
  write_file ("notes.txt", "y", 0600);
  CHECK_INT (MK ("notes.txt/sub", "fresh", "gone/deeper/x", "taken"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'notes.txt/sub': Not a directory\n"
             "mkdir: cannot create directory 'gone/deeper/x': No such file or directory\n"
             "mkdir: cannot create directory 'taken': File exists\n");
  CHECK (IS_DIR ("fresh"));
  CHECK (!exists ("gone"));
  CHECK_MODE (PERM ("taken"), 0750);
}

CONTRACT_TEST (main_missing_operand, "main", "")
{
  CHECK_INT (MK ("--"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (MK0 (), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (main_unknown_option_creates_nothing, "main", "")
{
  CHECK_INT (MK ("--frobnicate", "kept-out"), 1);
  CHECK_STR (mk_out, "");
  CHECK_CONTAINS (mk_err, "mkdir: ");
  CHECK_CONTAINS (mk_err, TRY);
  CHECK_INT (MK ("w1", "w2", "-J"), 1);
  CHECK_CONTAINS (mk_err, TRY);
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (main_dash_operands, "main", "")
{
  CHECK_INT (MK ("--", "-k", "-n", "---"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("-k") && IS_DIR ("-n") && IS_DIR ("---"));
  CHECK_INT (MK ("next", "-"), 0);
  CHECK (IS_DIR ("next") && IS_DIR ("-"));
}

CONTRACT_TEST (main_umask_decides_default_mode, "main", "")
{
  mk_umask = 002;
  CHECK_INT (MK ("g2"), 0);
  CHECK_MODE (PERM ("g2"), 0775);
  mk_umask = 077;
  CHECK_INT (MK ("g77"), 0);
  CHECK_MODE (PERM ("g77"), 0700);
}
