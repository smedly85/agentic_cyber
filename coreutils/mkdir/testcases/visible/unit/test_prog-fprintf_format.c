/* prog-fprintf.c: prog_fprintf writes "<program_name>: <formatted>\n".  */
#include "prog-fprintf.c"
#include "unit.h"

SIGNATURE (prog_fprintf, void, FILE *, char const *, ...);

/* Run prog_fprintf-using code on a fresh file stream and return the text.  */
static FILE *
open_out (void)
{
  FILE *f = fopen ("out", "w+");
  if (!f)
    UNIT_FAIL ("fopen: %s", strerror (errno));
  return f;
}
static char *
close_out (FILE *f)
{
  if (fclose (f) != 0)
    UNIT_FAIL ("fclose: %s", strerror (errno));
  return read_file ("out");
}

TEST (prog_fprintf_prefix_and_newline)
{
  FILE *f = open_out ();
  prog_fprintf (f, "hello");
  char *s = close_out (f);
  CHECK_STR (s, "mkdir: hello\n");
  free (s);
}

TEST (prog_fprintf_formats_arguments)
{
  FILE *f = open_out ();
  prog_fprintf (f, "%s=%d %c %x %5.2f %%", "x", -7, 'q', 255u, 3.14159);
  prog_fprintf (f, "created directory %s", "'d'");
  prog_fprintf (f, "%3$s %1$s %2$s", "a", "b", "c");
  prog_fprintf (f, "%-4s|%04d|%ld|%zu", "ab", 42, 1234567890123L, (size_t) 9);
  char *s = close_out (f);
  CHECK_STR (s, "mkdir: x=-7 q ff  3.14 %\n"
             "mkdir: created directory 'd'\n"
             "mkdir: c a b\n"
             "mkdir: ab  |0042|1234567890123|9\n");
  free (s);
}

TEST (prog_fprintf_empty_format)
{
  FILE *f = open_out ();
  prog_fprintf (f, "");
  prog_fprintf (f, "%s", "");
  char *s = close_out (f);
  CHECK_STR (s, "mkdir: \nmkdir: \n");
  free (s);
}

TEST (prog_fprintf_embedded_newlines_not_prefixed)
{
  FILE *f = open_out ();
  prog_fprintf (f, "a\nb\n");
  char *s = close_out (f);
  /* the prefix is written once, the trailing newline is always added */
  CHECK_STR (s, "mkdir: a\nb\n\n");
  free (s);
}

TEST (prog_fprintf_uses_current_program_name)
{
  FILE *f = open_out ();
  set_program_name ("/usr/local/bin/gmkdir");
  prog_fprintf (f, "x");
  set_program_name ("tool");
  prog_fprintf (f, "y");
  /* libtool's "lt-" prefix in .libs is stripped by set_program_name */
  set_program_name ("/build/.libs/lt-mkdir");
  prog_fprintf (f, "z");
  set_program_name ("");
  prog_fprintf (f, "w");
  char *s = close_out (f);
  CHECK_STR (s, "/usr/local/bin/gmkdir: x\ntool: y\nmkdir: z\n: w\n");
  free (s);
}

TEST (prog_fprintf_program_name_is_not_a_format)
{
  FILE *f = open_out ();
  set_program_name ("%s%n%d");
  prog_fprintf (f, "%d", 5);
  char *s = close_out (f);
  CHECK_STR (s, "%s%n%d: 5\n");
  free (s);
}

TEST (prog_fprintf_long_output)
{
  char big[10000];
  memset (big, 'x', sizeof big - 1);
  big[sizeof big - 1] = '\0';
  FILE *f = open_out ();
  prog_fprintf (f, "%s|%s", big, big);
  char *s = close_out (f);
  CHECK_INT (strlen (s), 7 + 2 * (sizeof big - 1) + 1 + 1);
  CHECK (strncmp (s, "mkdir: xxx", 10) == 0);
  CHECK (s[7 + sizeof big - 1] == '|');
  CHECK_STR (s + strlen (s) - 2, "x\n");
  free (s);
}

TEST (prog_fprintf_binary_bytes_written_verbatim)
{
  FILE *f = open_out ();
  prog_fprintf (f, "%s", "\xff\x01\t\xc3\xa9");
  char *s = close_out (f);
  CHECK_STR (s, "mkdir: \xff\x01\t\xc3\xa9\n");
  free (s);
}

TEST (prog_fprintf_to_stdout_and_stderr)
{
  capture (stdout, "o");
  capture (stderr, "e");
  prog_fprintf (stdout, "to %s", "out");
  prog_fprintf (stderr, "to %s", "err");
  fflush (stdout);
  fflush (stderr);
  char *o = read_file ("o"), *e = read_file ("e");
  CHECK_STR (o, "mkdir: to out\n");
  CHECK_STR (e, "mkdir: to err\n");
  free (o);
  free (e);
}

TEST (prog_fprintf_unbuffered_stream_order)
{
  FILE *f = open_out ();
  setvbuf (f, NULL, _IONBF, 0);
  fputs ("A", f);
  prog_fprintf (f, "B");
  fputs ("C", f);
  char *s = close_out (f);
  CHECK_STR (s, "Amkdir: B\nC");
  free (s);
}

TEST (prog_fprintf_write_error_sets_stream_error)
{
  FILE *f = fopen ("/dev/full", "w");
  if (!f)
    SKIP ("/dev/full not available");
  setvbuf (f, NULL, _IONBF, 0);
  errno = 0;
  prog_fprintf (f, "x");      /* returns nothing; the error stays in F */
  CHECK (ferror (f));
  CHECK_ERRNO (ENOSPC);
  fclose (f);
  /* a buffered stream reports at flush time */
  f = fopen ("/dev/full", "w");
  prog_fprintf (f, "y");
  CHECK (!ferror (f));
  CHECK (fflush (f) == EOF);
  CHECK (ferror (f));
  fclose (f);
}

TEST (prog_fprintf_read_only_stream)
{
  write_file ("ro", "", 0644);
  FILE *f = fopen ("ro", "r");
  CHECK (f);
  prog_fprintf (f, "x");
  CHECK (ferror (f));
  fclose (f);
  char *s = read_file ("ro");
  CHECK_STR (s, "");
  free (s);
}

TEST (prog_fprintf_appends_at_stream_position)
{
  write_file ("out", "head:", 0644);
  FILE *f = fopen ("out", "a");
  CHECK (f);
  prog_fprintf (f, "%d", 1);
  prog_fprintf (f, "%d", 2);
  char *s = close_out (f);
  CHECK_STR (s, "head:mkdir: 1\nmkdir: 2\n");
  free (s);
}
