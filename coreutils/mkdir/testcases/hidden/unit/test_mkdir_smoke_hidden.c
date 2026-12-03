/* Hidden dual of visible/unit/test_mkdir_smoke.c: signatures of every mkdir.c
   function, and one trivial run (different name and umask).  */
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
  umask (027);
  char *argv[] = { (char *) "mkdir", (char *) "smk.dir", NULL };
  CHECK_INT (mkdir_main (2, argv), EXIT_SUCCESS);
  CHECK (S_ISDIR (file_mode ("smk.dir")));
  CHECK_INT (file_mode ("smk.dir") & 07777, 0750);
}
