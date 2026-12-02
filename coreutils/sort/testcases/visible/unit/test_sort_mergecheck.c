/* sort.c output and -c/-C: write_line (plain, -z, --debug, write errors,
   EPIPE with and without the default SIGPIPE disposition), write_unique
   (-u for the internal sort) and check (in order, disorder diagnostics with
   line numbers, -C, -u, -r, keys, -z, disorder across input buffers, open
   and read errors, standard input, a failing standard error).  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_merge_util.h"

SIGNATURE (write_line, void, struct line const *, FILE *, char const *);
SIGNATURE (write_unique, void, struct line const *, FILE *, char const *);
SIGNATURE (check, bool, char const *, char);

/* Every byte of PATH (which may contain NULs), its length in *LEN.  */
static char *
read_bytes (char const *path, size_t *len)
{
  FILE *f = fopen (path, "rb");
  if (!f)
    return NULL;
  char *buf = malloc (1 << 16);
  *len = fread (buf, 1, 1 << 16, f);
  fclose (f);
  return buf;
}

/* ---- write_line ---- */

TEST (write_line_plain_appends_eol_and_restores_nul)
{
  struct line l = mk_line ("abc");
  FILE *f = fopen ("o", "w");
  write_line (&l, f, "o");
  CHECK (l.text[3] == '\0');            /* the NUL delimiter is put back */
  CHECK_INT (l.length, 4);
  fclose (f);
  CHECK_FILE ("o", "abc\n");
}

TEST (write_line_zero_terminated)
{
  eolchar = '\0';
  struct line l = mk_line ("x y");
  FILE *f = fopen ("o", "w");
  write_line (&l, f, "o");
  write_line (&l, f, "o");
  fclose (f);
  size_t n;
  char *b = read_bytes ("o", &n);
  CHECK_INT (n, 8);
  CHECK (memcmp (b, "x y\0x y\0", 8) == 0);
}

TEST (write_line_empty_line)
{
  struct line l = mk_line ("");
  FILE *f = fopen ("o", "w");
  write_line (&l, f, "o");
  fclose (f);
  CHECK_FILE ("o", "\n");
}

TEST (write_line_embedded_tab_and_nul_kept_verbatim)
{
  /* Without --debug the bytes are written unchanged, including NULs.  */
  struct line l;
  char text[] = "a\tb\0c";            /* line "a<TAB>b<NUL>c" */
  l.text = text;
  l.length = 6;
  FILE *f = fopen ("o", "w");
  write_line (&l, f, "o");
  fclose (f);
  size_t n;
  char *b = read_bytes ("o", &n);
  CHECK_INT (n, 6);
  CHECK (memcmp (b, "a\tb\0c\n", 6) == 0);
}

TEST (write_line_debug_ignored_for_named_output)
{
  debug = true;
  struct line l = mk_line ("a\tb");
  FILE *f = fopen ("o", "w");
  write_line (&l, f, "o");
  fclose (f);
  CHECK_FILE ("o", "a\tb\n");
}

TEST (write_line_debug_stdout_marks_tabs_and_underlines)
{
  /* --debug on standard output: TAB becomes '>', the line ends in '\n' and
     debug_line underlines the whole line (no keys: one underline).  */
  debug = true;
  capture (stdout, "out");
  struct line l = mk_line ("a\tb");
  write_line (&l, stdout, NULL);
  fflush (stdout);
  CHECK_FILE ("out", "a>b\n___\n");
  CHECK (l.text[3] == '\0');
}

TEST (write_line_debug_ends_with_newline_even_with_z)
{
  debug = true;
  eolchar = '\0';
  capture (stdout, "out");
  struct line l = mk_line ("q");
  write_line (&l, stdout, NULL);
  fflush (stdout);
  CHECK_FILE ("out", "q\n_\n");
}

TEST (write_line_debug_with_key_underlines_key_then_line)
{
  /* With a key and neither -u nor -s, debug_line marks the key and then the
     whole line (the last-resort comparison).  */
  debug = true;
  mu_add_key (1, 1);                   /* -k2,2 */
  capture (stdout, "out");
  struct line l = mk_line ("ab cd");
  write_line (&l, stdout, NULL);
  fflush (stdout);
  CHECK_FILE ("out", "ab cd\n  ___\n_____\n");
}

TEST (write_line_debug_empty_line_no_match)
{
  debug = true;
  capture (stdout, "out");
  struct line l = mk_line ("");
  write_line (&l, stdout, NULL);
  fflush (stdout);
  CHECK_FILE ("out", "\n^ no match for key\n");
}

TEST (write_line_write_error_named_output_dies)
{
  FILE *f = fopen ("/dev/full", "w");
  setvbuf (f, NULL, _IONBF, 0);
  struct line l = mk_line ("abc");
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), write_line (&l, f, "o")));
  CHECK_FILE ("err", "sort: write failed: o: No space left on device\n");
}

TEST (write_line_write_error_stdout_dies)
{
  freopen ("/dev/full", "w", stdout);
  setvbuf (stdout, NULL, _IONBF, 0);
  struct line l = mk_line ("abc");
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), write_line (&l, stdout, NULL)));
  CHECK_FILE ("err",
              "sort: write failed: 'standard output': No space left on device\n");
}

TEST (write_line_debug_write_error_dies)
{
  /* The --debug path writes byte by byte with fputc; its failure is fatal.  */
  debug = true;
  freopen ("/dev/full", "w", stdout);
  setvbuf (stdout, NULL, _IONBF, 0);
  struct line l = mk_line ("abc");
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), write_line (&l, stdout, NULL)));
  CHECK_FILE ("err",
              "sort: write failed: 'standard output': No space left on device\n");
}

/* Standard output is a pipe whose reader is gone; SIGPIPE is ignored so the
   write fails with EPIPE (as in sort, which ignores SIGPIPE while running).  */
static void
stdout_to_broken_pipe (void)
{
  int p[2];
  if (pipe (p) != 0)
    UNIT_FAIL ("pipe");
  close (p[0]);
  dup2 (p[1], STDOUT_FILENO);
  close (p[1]);
  setvbuf (stdout, NULL, _IONBF, 0);
  signal (SIGPIPE, SIG_IGN);
}

static void
epipe_write_stdout (void)
{
  stdout_to_broken_pipe ();
  struct line l = mk_line ("abc");
  write_line (&l, stdout, NULL);
}

TEST (write_line_epipe_with_default_sigpipe_raises_sigpipe)
{
  /* sort_die mimics the default SIGPIPE action: the temp files are removed
     (cleanup) and the process is killed by SIGPIPE.  */
  default_SIGPIPE = true;
  add_temp_dir (".");
  FILE *tf;
  create_temp (&tf);
  fclose (tf);
  CHECK_INT (count_temps ("."), 1);
  int w = run_status (epipe_write_stdout);
  CHECK (WIFSIGNALED (w));
  CHECK_INT (WTERMSIG (w), SIGPIPE);
  CHECK_INT (count_temps ("."), 0);
}

TEST (write_line_epipe_without_default_sigpipe_dies)
{
  default_SIGPIPE = false;
  capture (stderr, "err");
  int w = run_status (epipe_write_stdout);
  CHECK (WIFEXITED (w));
  CHECK_INT (WEXITSTATUS (w), SORT_FAILURE);
  CHECK_FILE ("err", "sort: write failed: 'standard output': Broken pipe\n");
}

static void
epipe_write_named (void)
{
  stdout_to_broken_pipe ();
  struct line l = mk_line ("abc");
  write_line (&l, stdout, "o");
}

TEST (write_line_epipe_named_output_is_an_error)
{
  /* The SIGPIPE mimicry applies only to standard output (FILE null).  */
  default_SIGPIPE = true;
  capture (stderr, "err");
  int w = run_status (epipe_write_named);
  CHECK (WIFEXITED (w));
  CHECK_INT (WEXITSTATUS (w), SORT_FAILURE);
  CHECK_FILE ("err", "sort: write failed: o: Broken pipe\n");
}

/* ---- write_unique ---- */

TEST (write_unique_without_u_writes_every_line)
{
  struct line a = mk_line ("a"), a2 = mk_line ("a"), b = mk_line ("b");
  FILE *f = fopen ("o", "w");
  write_unique (&a, f, "o");
  write_unique (&a2, f, "o");
  write_unique (&b, f, "o");
  fclose (f);
  CHECK_FILE ("o", "a\na\nb\n");
  CHECK (saved_line.text == NULL);      /* nothing is saved without -u */
}

TEST (write_unique_u_drops_equal_successors)
{
  unique = true;
  struct line a = mk_line ("a"), a2 = mk_line ("a"), b = mk_line ("b"),
    b2 = mk_line ("b"), a3 = mk_line ("a");
  FILE *f = fopen ("o", "w");
  write_unique (&a, f, "o");
  CHECK (saved_line.text == a.text);
  write_unique (&a2, f, "o");
  CHECK (saved_line.text == a.text);    /* a skipped line is not saved */
  write_unique (&b, f, "o");
  CHECK (saved_line.text == b.text);
  write_unique (&b2, f, "o");
  write_unique (&a3, f, "o");           /* only adjacent duplicates go */
  fclose (f);
  CHECK_FILE ("o", "a\nb\na\n");
}

TEST (write_unique_u_compares_keys_only)
{
  unique = true;
  mu_add_key (SIZE_MAX, 0);             /* -k1,1 */
  struct line a = mk_line ("k 2"), a2 = mk_line ("k 1"), b = mk_line ("l 0");
  FILE *f = fopen ("o", "w");
  write_unique (&a, f, "o");
  write_unique (&a2, f, "o");
  write_unique (&b, f, "o");
  fclose (f);
  CHECK_FILE ("o", "k 2\nl 0\n");
}

TEST (write_unique_reset_saved_line_writes_again)
{
  /* sort() clears saved_line.text before each buffer; write_unique then
     writes the next line even if it equals the previous one.  */
  unique = true;
  struct line a = mk_line ("a"), a2 = mk_line ("a");
  FILE *f = fopen ("o", "w");
  write_unique (&a, f, "o");
  saved_line.text = NULL;
  write_unique (&a2, f, "o");
  fclose (f);
  CHECK_FILE ("o", "a\na\n");
}

/* ---- check ---- */

TEST (check_sorted_file_true_silent)
{
  write_file ("f", "a\nb\nb\nc\n", 0644);
  capture (stderr, "err");
  CHECK (check ("f", 'c'));
  CHECK_FILE ("err", "");
  /* The input is closed again: the next descriptor is the lowest free one.  */
  int fd = open ("/dev/null", O_RDONLY);
  CHECK_INT (fd, 3);
}

TEST (check_empty_file_true)
{
  write_file ("f", "", 0644);
  CHECK (check ("f", 'c'));
}

TEST (check_single_line_without_newline_true)
{
  write_file ("f", "zzz", 0644);
  CHECK (check ("f", 'c'));
}

TEST (check_disorder_c_reports_first_disorder)
{
  write_file ("f", "b\nc\na\nd\n0\n", 0644);
  capture (stderr, "err");
  CHECK (!check ("f", 'c'));
  CHECK_FILE ("err", "sort: f:3: disorder: a\n");
}

TEST (check_disorder_capital_c_is_silent)
{
  write_file ("f", "b\na\n", 0644);
  capture (stderr, "err");
  CHECK (!check ("f", 'C'));
  CHECK_FILE ("err", "");
}

TEST (check_disorder_in_last_line_without_newline)
{
  write_file ("f", "b\nc\na", 0644);
  capture (stderr, "err");
  CHECK (!check ("f", 'c'));
  CHECK_FILE ("err", "sort: f:3: disorder: a\n");
}

TEST (check_equal_lines_ok_unless_unique)
{
  write_file ("f", "a\na\nb\n", 0644);
  CHECK (check ("f", 'c'));
  unique = true;
  capture (stderr, "err");
  CHECK (!check ("f", 'c'));
  CHECK_FILE ("err", "sort: f:2: disorder: a\n");
}

TEST (check_reverse)
{
  reverse = true;
  write_file ("f", "c\nb\na\n", 0644);
  CHECK (check ("f", 'c'));
  write_file ("g", "c\na\nb\n", 0644);
  capture (stderr, "err");
  CHECK (!check ("g", 'c'));
  CHECK_FILE ("err", "sort: g:3: disorder: b\n");
}

TEST (check_with_key)
{
  mu_add_key (1, 1);                    /* -k2,2 */
  write_file ("f", "z 1\na 2\nm 2\n", 0644);
  CHECK (check ("f", 'c'));
  write_file ("g", "z 1\na 2\nb 1\n", 0644);
  capture (stderr, "err");
  CHECK (!check ("g", 'c'));
  CHECK_FILE ("err", "sort: g:3: disorder: b 1\n");
}

TEST (check_with_key_unique_equal_keys_disorder)
{
  /* -u -k2,2: lines with equal keys are disordered even if they differ.  */
  unique = true;
  mu_add_key (1, 1);
  write_file ("f", "z 1\na 1\n", 0644);
  capture (stderr, "err");
  CHECK (!check ("f", 'c'));
  CHECK_FILE ("err", "sort: f:2: disorder: a 1\n");
}

TEST (check_zero_terminated_diagnostic_ends_in_nul)
{
  eolchar = '\0';
  write_file ("f", "a\nz", 0644);       /* one -z record */
  CHECK (check ("f", 'c'));
  int fd = open ("g", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK_INT (write (fd, "b\0a\0", 4), 4);
  close (fd);
  capture (stderr, "err");
  CHECK (!check ("g", 'c'));
  fflush (stderr);
  size_t n;
  char *b = read_bytes ("err", &n);
  char const want[] = "sort: g:2: disorder: a";
  CHECK_INT (n, sizeof want);
  CHECK (memcmp (b, want, sizeof want) == 0);   /* ends with the NUL */
}

TEST (check_standard_input)
{
  set_stdin ("2\n1\n");
  capture (stderr, "err");
  CHECK (!check ("-", 'c'));
  CHECK_FILE ("err", "sort: -:2: disorder: 1\n");
  CHECK (have_read_stdin);
}

TEST (check_missing_file_dies)
{
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), check ("nofile", 'c')));
  CHECK_FILE ("err", "sort: open failed: nofile: No such file or directory\n");
}

TEST (check_unreadable_file_dies)
{
  if (geteuid () == 0)
    SKIP ("root can read a mode-000 file");
  write_file ("f", "a\n", 0000);
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), check ("f", 'C')));
  CHECK_FILE ("err", "sort: open failed: f: Permission denied\n");
}

TEST (check_directory_read_failed)
{
  make_dir ("d", 0755);
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), check ("d", 'c')));
  CHECK_FILE ("err", "sort: read failed: d: Is a directory\n");
}

/* With the smallest merge buffer every buffer holds one short line, so each
   comparison is between the line saved from the previous buffer and the
   new one, and the saved copy has to grow.  */
static void
tiny_buffers (void)
{
  merge_buffer_size = MIN_MERGE_BUFFER_SIZE;
  sort_size = 0;
}

TEST (check_across_buffers_sorted)
{
  tiny_buffers ();
  write_file ("f", "a\nbb\nccccccccc\ncccccccccc\nd\n", 0644);
  CHECK (check ("f", 'c'));
}

TEST (check_across_buffers_disorder_line_number)
{
  tiny_buffers ();
  write_file ("f", "a\nbb\nccccccccc\nb\n", 0644);
  capture (stderr, "err");
  CHECK (!check ("f", 'c'));
  CHECK_FILE ("err", "sort: f:4: disorder: b\n");
}

TEST (check_across_buffers_long_file_line_number)
{
  tiny_buffers ();
  FILE *f = fopen ("f", "w");
  for (int i = 0; i < 500; i++)
    fprintf (f, "%04d\n", i);
  fprintf (f, "0123\n");
  fclose (f);
  capture (stderr, "err");
  CHECK (!check ("f", 'c'));
  CHECK_FILE ("err", "sort: f:501: disorder: 0123\n");
}

TEST (check_across_buffers_with_key_and_unique)
{
  /* The saved line keeps its key bounds (rebased to the copy).  */
  tiny_buffers ();
  mu_add_key (1, 1);
  write_file ("f", "z 1\na 2\n", 0644);
  CHECK (check ("f", 'c'));
  write_file ("g", "z 1\na 2\nb 1\n", 0644);
  capture (stderr, "err");
  CHECK (!check ("g", 'c'));
  CHECK_FILE ("err", "sort: g:3: disorder: b 1\n");
  unique = true;
  write_file ("h", "z 1\nyy 2\nx 2\n", 0644);
  capture (stderr, "err2");
  CHECK (!check ("h", 'c'));
  CHECK_FILE ("err2", "sort: h:3: disorder: x 2\n");
}

TEST (check_stderr_write_failure_dies)
{
  write_file ("f", "b\na\n", 0644);
  CHECK_EXITS (SORT_FAILURE, (freopen ("/dev/full", "w", stderr),
                              setvbuf (stderr, NULL, _IONBF, 0),
                              check ("f", 'c')));
}

TEST (write_line_standard_error_name_in_diagnostic)
{
  /* check() writes the disorder line with write_line (..., stderr,
     "standard error"); a failure names that stream.  */
  FILE *e = fopen ("/dev/full", "w");
  setvbuf (e, NULL, _IONBF, 0);
  struct line l = mk_line ("a");
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              write_line (&l, e, _("standard error"))));
  CHECK_FILE ("err",
              "sort: write failed: 'standard error': No space left on device\n");
}

/* ---- additions from independent verification ---- */

TEST (check_debug_diagnostic_line_not_annotated)
{
  /* The disorder line goes to standard error under the name "standard
     error", so --debug's '>' for TAB and underlines (stdout only) are not
     added.  */
  debug = true;
  write_file ("f", "b\ta\na\tb\n", 0644);
  capture (stderr, "err");
  CHECK (!check ("f", 'c'));
  CHECK_FILE ("err", "sort: f:2: disorder: a\tb\n");
}

TEST (check_saved_line_compared_with_its_full_length)
{
  /* "ab" is saved from one buffer and compared with "aa" in the next: the
     whole saved line counts, so "aa" is out of order.  */
  tiny_buffers ();
  write_file ("f", "a\nab\naa\n", 0644);
  capture (stderr, "err");
  CHECK (!check ("f", 'c'));
  CHECK_FILE ("err", "sort: f:3: disorder: aa\n");
}

TEST (check_saved_line_keeps_its_terminator_hard_collation)
{
  /* In a locale with real collation, lines are compared with strcoll, which
     reads up to the NUL: the saved copy must include it.  "c" is saved
     into the storage that held "ab"; without its NUL it would read as
     "cb" and "ca" would look out of order.  */
  if (!setlocale (LC_ALL, "C.UTF-8"))
    SKIP ("no C.UTF-8 locale");
  hard_LC_COLLATE = hard_locale (LC_COLLATE);
  if (!hard_LC_COLLATE)
    SKIP ("C.UTF-8 does not use strcoll here");
  tiny_buffers ();
  write_file ("f", "ab\nc\nca\n", 0644);
  capture (stderr, "err");
  CHECK (check ("f", 'c'));
  CHECK_FILE ("err", "");
}

TEST (check_saved_copy_doubles_past_line_length)
{
  /* The saved copy starts at 2 bytes ("a"), then must hold "abcd" (5 bytes
     with its NUL): doubling stops at 8, not at 4.  (An undersized copy is
     a one-byte heap overrun, which only a sanitizer build sees.)  */
  tiny_buffers ();
  write_file ("f", "a\nabcd\nabcde\nabcdef\n", 0644);
  CHECK (check ("f", 'c'));
  write_file ("g", "a\nabcd\nabc\n", 0644);
  capture (stderr, "err");
  CHECK (!check ("g", 'c'));
  CHECK_FILE ("err", "sort: g:3: disorder: abc\n");
}
