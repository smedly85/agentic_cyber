/* Hidden dual of visible/unit/test_prog-fprintf_format.c: prog_fprintf writes
   "<program_name>: <formatted>\n" (different formats, values and names).  */
#include "prog-fprintf.c"
#include "unit.h"

SIGNATURE (prog_fprintf, void, FILE *, char const *, ...);

static FILE *
open_out (void)
{
  FILE *f = fopen ("stream.log", "w+");
  if (!f)
    UNIT_FAIL ("fopen: %s", strerror (errno));
  return f;
}
static char *
close_out (FILE *f)
{
  if (fclose (f) != 0)
    UNIT_FAIL ("fclose: %s", strerror (errno));
  return read_file ("stream.log");
}

TEST (prog_fprintf_prefix_and_newline)
{
  FILE *f = open_out ();
  prog_fprintf (f, "ready");
  prog_fprintf (f, "set");
  char *s = close_out (f);
  CHECK_STR (s, "mkdir: ready\nmkdir: set\n");
  free (s);
}

TEST (prog_fprintf_formats_arguments)
{
  FILE *f = open_out ();
  prog_fprintf (f, "%s:%u %c %X %.3e %%%%", "key", 19u, 'Z', 0xabcu, 1500.0);
  prog_fprintf (f, "cannot create directory %s", "'q/r'");
  prog_fprintf (f, "%2$d-%1$d-%3$s", 8, 9, "z");
  prog_fprintf (f, "%6s|%-3d|%+lld|%#o", "xy", 5, -987654321098LL, 8u);
  char *s = close_out (f);
  CHECK_STR (s, "mkdir: key:19 Z ABC 1.500e+03 %%\n"
             "mkdir: cannot create directory 'q/r'\n"
             "mkdir: 9-8-z\n"
             "mkdir:     xy|5  |-987654321098|010\n");
  free (s);
}

TEST (prog_fprintf_empty_format)
{
  FILE *f = open_out ();
  prog_fprintf (f, "%s%s", "", "");
  prog_fprintf (f, "");
  prog_fprintf (f, "%.0s", "hidden");
  char *s = close_out (f);
  CHECK_STR (s, "mkdir: \nmkdir: \nmkdir: \n");
  free (s);
}

TEST (prog_fprintf_embedded_newlines_not_prefixed)
{
  FILE *f = open_out ();
  prog_fprintf (f, "one\n\ntwo");
  char *s = close_out (f);
  /* one prefix, embedded newlines verbatim, one trailing newline added */
  CHECK_STR (s, "mkdir: one\n\ntwo\n");
  free (s);
}

TEST (prog_fprintf_uses_current_program_name)
{
  FILE *f = open_out ();
  set_program_name ("/opt/tools/bin/xmkdir");
  prog_fprintf (f, "p");
  set_program_name ("helper");
  prog_fprintf (f, "q");
  /* libtool's "lt-" prefix in .libs is stripped by set_program_name */
  set_program_name ("/src/obj/.libs/lt-mkd");
  prog_fprintf (f, "r");
  set_program_name ("");
  prog_fprintf (f, "s");
  char *s = close_out (f);
  CHECK_STR (s, "/opt/tools/bin/xmkdir: p\nhelper: q\nmkd: r\n: s\n");
  free (s);
}

TEST (prog_fprintf_program_name_is_not_a_format)
{
  FILE *f = open_out ();
  set_program_name ("%x%p%%");
  prog_fprintf (f, "%s", "v");
  char *s = close_out (f);
  CHECK_STR (s, "%x%p%%: v\n");
  free (s);
}

TEST (prog_fprintf_long_output)
{
  char big[7001];
  memset (big, 'k', sizeof big - 1);
  big[sizeof big - 1] = '\0';
  FILE *f = open_out ();
  prog_fprintf (f, "%s#%s#%s", big, big, big);
  char *s = close_out (f);
  CHECK_INT (strlen (s), 7 + 3 * (sizeof big - 1) + 2 + 1);
  CHECK (strncmp (s, "mkdir: kkk", 10) == 0);
  CHECK (s[7 + sizeof big - 1] == '#');
  CHECK (s[7 + 2 * (sizeof big - 1) + 1] == '#');
  CHECK_STR (s + strlen (s) - 2, "k\n");
  free (s);
}

TEST (prog_fprintf_binary_bytes_written_verbatim)
{
  FILE *f = open_out ();
  prog_fprintf (f, "%s", "\x80\x7f\r\xe2\x82\xac\x1b");
  char *s = close_out (f);
  CHECK_STR (s, "mkdir: \x80\x7f\r\xe2\x82\xac\x1b\n");
  free (s);
}

TEST (prog_fprintf_to_stdout_and_stderr)
{
  capture (stdout, "so");
  capture (stderr, "se");
  prog_fprintf (stderr, "err #%d", 2);
  prog_fprintf (stdout, "out #%d", 1);
  fflush (stdout);
  fflush (stderr);
  char *o = read_file ("so"), *e = read_file ("se");
  CHECK_STR (o, "mkdir: out #1\n");
  CHECK_STR (e, "mkdir: err #2\n");
  free (o);
  free (e);
}

TEST (prog_fprintf_unbuffered_stream_order)
{
  FILE *f = open_out ();
  setvbuf (f, NULL, _IONBF, 0);
  fputs ("<<", f);
  prog_fprintf (f, "%d", 3);
  fputs (">>", f);
  prog_fprintf (f, "end");
  char *s = close_out (f);
  CHECK_STR (s, "<<mkdir: 3\n>>mkdir: end\n");
  free (s);
}

TEST (prog_fprintf_write_error_sets_stream_error)
{
  FILE *f = fopen ("/dev/full", "w");
  if (!f)
    SKIP ("/dev/full not available");
  setvbuf (f, NULL, _IONBF, 0);
  errno = 0;
  prog_fprintf (f, "%s", "abc");
  CHECK (ferror (f));
  CHECK_ERRNO (ENOSPC);
  fclose (f);
  /* a line-buffered stream also defers the error until the newline is
     written; a fully buffered one until flush */
  f = fopen ("/dev/full", "w");
  setvbuf (f, NULL, _IOFBF, 1024);
  prog_fprintf (f, "%d", 77);
  CHECK (!ferror (f));
  CHECK (fflush (f) == EOF);
  CHECK (ferror (f));
  fclose (f);
}

TEST (prog_fprintf_read_only_stream)
{
  write_file ("readonly.txt", "keep", 0600);
  FILE *f = fopen ("readonly.txt", "r");
  CHECK (f);
  prog_fprintf (f, "%s", "zz");
  CHECK (ferror (f));
  fclose (f);
  char *s = read_file ("readonly.txt");
  CHECK_STR (s, "keep");
  free (s);
}

TEST (prog_fprintf_appends_at_stream_position)
{
  write_file ("stream.log", "pre\n", 0600);
  FILE *f = fopen ("stream.log", "a");
  CHECK (f);
  prog_fprintf (f, "%c", 'a');
  prog_fprintf (f, "%c%c", 'b', 'c');
  prog_fprintf (f, "%d", 0);
  char *s = close_out (f);
  CHECK_STR (s, "pre\nmkdir: a\nmkdir: bc\nmkdir: 0\n");
  free (s);
}
