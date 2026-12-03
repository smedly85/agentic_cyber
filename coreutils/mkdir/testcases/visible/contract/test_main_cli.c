/* Contract "main" (mkdir_main), checkpoint 000: operands in order, failures
   that do not stop later operands, the missing operand, an unsupported
   option before any operand is created, "--" and "-" as operands, and the
   umask deciding the mode.  Adapted from visible/unit/test_mkdir_main.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"

#define TRY "Try 'mkdir --help' for more information.\n"

CONTRACT_TEST (main_creates_operands_in_order, "main", "")
{
  mk_umask = 022;
  CHECK_INT (MK ("alpha", "beta", "alpha/gamma"), 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("alpha") && IS_DIR ("beta") && IS_DIR ("alpha/gamma"));
  CHECK_MODE (PERM ("alpha"), 0755);
  CHECK_MODE (PERM ("alpha/gamma"), 0755);
  CHECK_INT (count_entries ("."), 2);
  CHECK_INT (count_entries ("alpha/gamma"), 0);
}

CONTRACT_TEST (main_failures_continue_exit_1, "main", "")
{
  make_dir ("exists", 0700);
  write_file ("plain", "x", 0644);
  CHECK_INT (MK ("one", "exists", "none/x", "plain/y", "two"), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err,
             "mkdir: cannot create directory 'exists': File exists\n"
             "mkdir: cannot create directory 'none/x': No such file or directory\n"
             "mkdir: cannot create directory 'plain/y': Not a directory\n");
  CHECK (IS_DIR ("one") && IS_DIR ("two"));
  CHECK (!exists ("none"));
  CHECK_MODE (PERM ("exists"), 0700);
}

CONTRACT_TEST (main_missing_operand, "main", "")
{
  CHECK_INT (MK0 (), 1);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (MK ("--"), 1);
  CHECK_STR (mk_err, "mkdir: missing operand\n" TRY);
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (main_unknown_option_creates_nothing, "main", "")
{
  /* options are parsed before any operand is created, also after operands */
  CHECK_INT (MK ("first", "-k", "second"), 1);
  CHECK_STR (mk_out, "");
  CHECK_CONTAINS (mk_err, "mkdir: ");
  CHECK_CONTAINS (mk_err, TRY);
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (main_dash_operands, "main", "")
{
  CHECK_INT (MK ("--", "-dir", "--", "-"), 0);
  CHECK_STR (mk_err, "");
  CHECK (IS_DIR ("-dir") && IS_DIR ("--") && IS_DIR ("-"));
  /* a lone "-" is an operand without "--" too */
  CHECK_INT (MK ("-", "later"), 1);
  CHECK_STR (mk_err, "mkdir: cannot create directory '-': File exists\n");
  CHECK (IS_DIR ("later"));
}

CONTRACT_TEST (main_umask_decides_default_mode, "main", "")
{
  mk_umask = 027;
  CHECK_INT (MK ("d27"), 0);
  CHECK_MODE (PERM ("d27"), 0750);
  mk_umask = 0;
  CHECK_INT (MK ("d0"), 0);
  CHECK_MODE (PERM ("d0"), 0777);
}
