/* Smoke test for mv.c: the signature of every function in the translation unit
   (mv.c's own and the system.h help helpers it inlines) and one trivial test.  */
#define main mv_main
#include "mv.c"
#undef main
#include "unit.h"

SIGNATURE (rm_option_init, void, struct rm_options *);
SIGNATURE (cp_option_init, void, struct cp_options *);
SIGNATURE (do_move, bool, char const *, char const *, int, char const *, const struct cp_options *);
SIGNATURE (usage, void, int);
SIGNATURE (mv_main, int, int, char **);
/* system.h helpers emitted in mv.o.  */
SIGNATURE (oputs_, void, char const *, char const *);
SIGNATURE (emit_mandatory_arg_note, void, void);
SIGNATURE (emit_update_parameters_note, void, void);
SIGNATURE (emit_backup_suffix_note, void, void);
SIGNATURE (emit_ancillary_info, void, char const *);

TEST (smoke_mv_renames_file)
{
  write_file ("a", "data", 0644);
  char *argv[] = { (char *) "mv", (char *) "a", (char *) "b", NULL };
  CHECK_INT (mv_main (3, argv), EXIT_SUCCESS);
  CHECK (!exists ("a"));
  CHECK_STR (read_file ("b"), "data");
}
