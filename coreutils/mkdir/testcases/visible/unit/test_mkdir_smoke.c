/* mkdir.c smoke test: signatures of every function, and one trivial run.
   system.h helpers used by usage() are asserted here too.  */
#define main mkdir_main
#include "mkdir.c"
#undef main
#include "unit.h"

SIGNATURE (usage, void, int);
SIGNATURE (announce_mkdir, void, char const *, void *);
SIGNATURE (make_ancestor, int, char const *, char const *, void *);
SIGNATURE (process_dir, int, char *, struct savewd *, void *);
SIGNATURE (mkdir_main, int, int, char **);
SIGNATURE (oputs_, void, char const *, char const *);
SIGNATURE (emit_mandatory_arg_note, void, void);
SIGNATURE (emit_ancillary_info, void, char const *);

TEST (smoke_main_creates_directory)
{
  umask (022);
  char *argv[] = { (char *) "mkdir", (char *) "d", NULL };
  CHECK_INT (mkdir_main (2, argv), EXIT_SUCCESS);
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_INT (file_mode ("d") & 07777, 0755);
}
