/* lib/colorize.c (lib/colorize-posix.c) smoke test: the signature of every function in it, and one call.  */
#include "colorize.c"
#include "unit.h"

/* lib/colorize-posix.c */
SIGNATURE (init_colorize, void, void);
SIGNATURE (print_end_colorize, void, const char *);
SIGNATURE (print_start_colorize, void, const char *, const char *);
SIGNATURE (should_colorize, int, void);

TEST (smoke_colorize_term)
{
  setenv ("TERM", "xterm", 1);
  CHECK (should_colorize ());
  setenv ("TERM", "dumb", 1);
  CHECK (!should_colorize ());
  unsetenv ("TERM");
  CHECK (!should_colorize ());
  init_colorize ();
  capture (stdout, "out");
  print_start_colorize ("\33[%sm\33[K", "01;31");
  fputs ("x", stdout);
  print_end_colorize ("\33[m\33[K");
  fflush (stdout);
  CHECK_STR (read_file ("out"), "\33[01;31m\33[Kx\33[m\33[K");
}
