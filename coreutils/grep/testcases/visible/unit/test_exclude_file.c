/* lib/exclude.c reading pattern lists (grep's --exclude-from): add_exclude_fp (),
   call_addfn () and add_exclude_file (), including read errors and a failing
   fclose () (interposed by a macro defined before exclude.c is included, so
   only exclude.c's own call is affected).  */
#include <config.h>
#include <errno.h>
#include <stdio.h>

static int fclose_errno;
static int fclose_clobber;     /* nonzero: fclose succeeds but sets errno so */
static int
opt_fclose (FILE *fp)
{
  int r = fclose (fp);
  if (fclose_errno)
    {
      errno = fclose_errno;
      return EOF;
    }
  if (fclose_clobber)
    errno = fclose_clobber;
  return r;
}
#define fclose opt_fclose

#include "exclude.c"
#include "unit.h"

SIGNATURE (add_exclude_fp, int, void (*)(struct exclude *, const char *, int, void *),
           struct exclude *, FILE *, int, char, void *);
SIGNATURE (call_addfn, void, struct exclude *, const char *, int, void *);
SIGNATURE (add_exclude_file, int, void (*)(struct exclude *, const char *, int),
           struct exclude *, const char *, int, char);

/* A recording add function: each pattern and its options.  */
static char got[64][32];
static int got_opts[64];
static int ngot;
static void *got_data;
static struct exclude *got_ex;

static void
record4 (struct exclude *ex, char const *pattern, int options, void *data)
{
  snprintf (got[ngot], sizeof got[ngot], "%s", pattern);
  got_opts[ngot++] = options;
  got_data = data;
  got_ex = ex;
}

static void
record3 (struct exclude *ex, char const *pattern, int options)
{
  record4 (ex, pattern, options, nullptr);
}

static int
read_list (char const *contents, size_t len, char line_end, int options)
{
  write_data ("list", contents, len, 0644);
  FILE *fp = fopen ("list", "r");
  struct exclude *ex = new_exclude ();
  ngot = 0;
  int marker;
  errno = EBADMSG;
  int r = add_exclude_fp (record4, ex, fp, options, line_end, &marker);
  if (ngot)
    {
      CHECK (got_data == &marker);
      CHECK (got_ex == ex);
    }
  /* The buffer is registered with EX so free_exclude releases it.  */
  CHECK (ex->patbuf != nullptr);
  if (r == 0)
    CHECK_INT (errno, 0);
  fclose (fp);
  free_exclude (ex);
  return r;
}
#define LIST(s, le, o) read_list (s, sizeof s - 1, le, o)

static void
expect (int n, ...)
{
  va_list ap;
  va_start (ap, n);
  CHECK_INT (ngot, n);
  for (int i = 0; i < n; i++)
    CHECK_STR (got[i], va_arg (ap, char const *));
  va_end (ap);
}

/* ---- add_exclude_fp ---- */

TEST (fp_newline_separated)
{
  CHECK_INT (LIST ("a\nb\n", '\n', 7), 0);
  expect (2, "a", "b");
  CHECK_INT (got_opts[0], 7);
  CHECK_INT (got_opts[1], 7);
}

TEST (fp_missing_final_terminator)
{
  CHECK_INT (LIST ("a\nb", '\n', 0), 0);
  expect (2, "a", "b");
  CHECK_INT (LIST ("only", '\n', 0), 0);
  expect (1, "only");
}

TEST (fp_empty_input)
{
  CHECK_INT (LIST ("", '\n', 0), 0);
  expect (0);
  CHECK_INT (LIST ("", '\0', 0), 0);
  expect (0);
  /* With a non-space terminator, empty input is still no pattern at all
     (not one empty pattern).  */
  CHECK_INT (LIST ("", ':', 0), 0);
  expect (0);
  CHECK_INT (LIST ("", 'x', 0), 0);
  expect (0);
}

/* '\n' is a space character: trailing white space is trimmed and blank
   lines are skipped (which is what grep's --exclude-from gets).  */
TEST (fp_space_terminator_trims)
{
  CHECK_INT (LIST ("a  \n\n \t\n b\t\nc", '\n', 0), 0);
  expect (3, "a", " b", "c");
  CHECK_INT (LIST ("\n\n\n", '\n', 0), 0);
  expect (0);
  CHECK_INT (LIST ("x y  z ", ' ', 0), 0);
  expect (3, "x", "y", "z");
}

/* A terminator that is not a space keeps empty patterns and spaces.  */
TEST (fp_non_space_terminator_keeps_everything)
{
  static char const in[] = "a \0\0 b\0";
  CHECK_INT (read_list (in, sizeof in - 1, '\0', 0), 0);
  expect (3, "a ", "", " b");
  CHECK_INT (LIST ("a::b:", ':', 0), 0);
  expect (3, "a", "", "b");
  CHECK_INT (LIST (":", ':', 0), 0);
  expect (1, "");
}

TEST (fp_long_input)
{
  /* Many getc () rounds of buffer growth.  */
  FILE *fp = fopen ("big", "w");
  for (int i = 0; i < 5000; i++)
    fprintf (fp, "pattern-%04d\n", i);
  fclose (fp);
  fp = fopen ("big", "r");
  struct exclude *ex = new_exclude ();
  CHECK_INT (add_exclude_fp (call_addfn, ex, fp, EXCLUDE_WILDCARDS | EXCLUDE_ANCHORED,
                             '\n', &(void (*) (struct exclude *, char const *, int))
                             { add_exclude }), 0);
  fclose (fp);
  CHECK (excluded_file_name (ex, "pattern-4999"));
  CHECK (excluded_file_name (ex, "pattern-0000"));
  CHECK (!excluded_file_name (ex, "pattern-5000"));
  free_exclude (ex);
}

TEST (fp_read_error)
{
  make_dir ("d", 0755);
  FILE *fp = fopen ("d", "r");
  if (!fp)
    SKIP ("cannot fopen a directory: %s", strerror (errno));
  struct exclude *ex = new_exclude ();
  ngot = 0;
  errno = 0;
  CHECK_INT (add_exclude_fp (record4, ex, fp, 0, '\n', nullptr), -1);
  CHECK_ERRNO (EISDIR);
  CHECK_INT (ngot, 0);
  fclose (fp);
  free_exclude (ex);
}

/* A stream that delivers "a\nb" and then fails with EIO.  */
static ssize_t
cookie_read (void *c, char *buf, size_t size)
{
  int *calls = c;
  if ((*calls)++ == 0 && 3 <= size)
    {
      memcpy (buf, "a\nb", 3);
      return 3;
    }
  errno = EIO;
  return -1;
}

TEST (fp_read_error_after_data)
{
  int calls = 0;
  FILE *fp = fopencookie (&calls, "r", (cookie_io_functions_t) { .read = cookie_read });
  CHECK (fp != nullptr);
  struct exclude *ex = new_exclude ();
  ngot = 0;
  errno = 0;
  /* The patterns read before the error are still added.  */
  CHECK_INT (add_exclude_fp (record4, ex, fp, 0, '\n', nullptr), -1);
  CHECK_ERRNO (EIO);
  expect (2, "a", "b");
  fclose (fp);
  free_exclude (ex);
}

/* ---- call_addfn ---- */

TEST (call_addfn_forwards)
{
  void (*fn) (struct exclude *, char const *, int) = record3;
  struct exclude *ex = new_exclude ();
  ngot = 0;
  call_addfn (ex, "pat", 42, &fn);
  expect (1, "pat");
  CHECK_INT (got_opts[0], 42);
  CHECK (got_ex == ex);
  free_exclude (ex);
}

/* ---- add_exclude_file ---- */

TEST (file_reads_named_file)
{
  write_file ("list", "*.c\nname\n", 0644);
  struct exclude *ex = new_exclude ();
  ngot = 0;
  CHECK_INT (add_exclude_file (record3, ex, "list", 5, '\n'), 0);
  expect (2, "*.c", "name");
  CHECK_INT (got_opts[1], 5);
  free_exclude (ex);
}

TEST (file_with_add_exclude)
{
  write_file ("list", "*.c\nname\n", 0644);
  struct exclude *ex = new_exclude ();
  CHECK_INT (add_exclude_file (add_exclude, ex, "list",
                               EXCLUDE_WILDCARDS | EXCLUDE_ANCHORED, '\n'), 0);
  CHECK (excluded_file_name (ex, "a.c"));
  CHECK (excluded_file_name (ex, "name"));
  CHECK (!excluded_file_name (ex, "a.h"));
  free_exclude (ex);
}

TEST (file_dash_is_stdin)
{
  set_stdin ("x\ny\n");
  struct exclude *ex = new_exclude ();
  ngot = 0;
  CHECK_INT (add_exclude_file (record3, ex, "-", 0, '\n'), 0);
  expect (2, "x", "y");
  /* stdin stays open; a second read sees end of file.  */
  ngot = 0;
  CHECK_INT (add_exclude_file (record3, ex, "-", 0, '\n'), 0);
  expect (0);
  CHECK (fileno (stdin) == 0 && fcntl (0, F_GETFD) >= 0);
  free_exclude (ex);
}

TEST (file_missing)
{
  struct exclude *ex = new_exclude ();
  errno = 0;
  CHECK_INT (add_exclude_file (record3, ex, "missing", 0, '\n'), -1);
  CHECK_ERRNO (ENOENT);
  CHECK (ex->patbuf == nullptr);
  free_exclude (ex);
}

TEST (file_unreadable)
{
  if (geteuid () == 0)
    SKIP ("root can read a mode-0 file");
  write_file ("list", "a\n", 0000);
  struct exclude *ex = new_exclude ();
  CHECK_INT (add_exclude_file (record3, ex, "list", 0, '\n'), -1);
  CHECK_ERRNO (EACCES);
  free_exclude (ex);
}

TEST (file_directory_read_error)
{
  make_dir ("d", 0755);
  struct exclude *ex = new_exclude ();
  errno = 0;
  CHECK_INT (add_exclude_file (record3, ex, "d", 0, '\n'), -1);
  CHECK_ERRNO (EISDIR);
  free_exclude (ex);
}

TEST (file_close_error)
{
  write_file ("list", "a\n", 0644);
  struct exclude *ex = new_exclude ();
  ngot = 0;
  fclose_errno = EIO;
  errno = 0;
  CHECK_INT (add_exclude_file (record3, ex, "list", 0, '\n'), -1);
  CHECK_ERRNO (EIO);
  expect (1, "a");
  free_exclude (ex);
}

TEST (file_close_error_after_read_error)
{
  /* The close error wins over the read error.  */
  make_dir ("d", 0755);
  struct exclude *ex = new_exclude ();
  fclose_errno = EIO;
  CHECK_INT (add_exclude_file (record3, ex, "d", 0, '\n'), -1);
  CHECK_ERRNO (EIO);
  free_exclude (ex);
}

TEST (file_success_keeps_errno_zero)
{
  write_file ("list", "a", 0644);
  struct exclude *ex = new_exclude ();
  errno = ENOMEM;
  CHECK_INT (add_exclude_file (record3, ex, "list", 0, '\n'), 0);
  CHECK_ERRNO (0);
  free_exclude (ex);
}

/* A successful fclose () may set errno (C allows it): add_exclude_file ()
   restores the errno of the read, 0 on success, the read error otherwise.  */
TEST (file_errno_restored_after_successful_fclose)
{
  write_file ("list", "a\nb\n", 0644);
  struct exclude *ex = new_exclude ();
  fclose_clobber = EBADF;
  ngot = 0;
  CHECK_INT (add_exclude_file (record3, ex, "list", 0, '\n'), 0);
  CHECK_ERRNO (0);
  expect (2, "a", "b");
  make_dir ("d", 0755);
  CHECK_INT (add_exclude_file (record3, ex, "d", 0, '\n'), -1);
  CHECK_ERRNO (EISDIR);
  free_exclude (ex);
}
