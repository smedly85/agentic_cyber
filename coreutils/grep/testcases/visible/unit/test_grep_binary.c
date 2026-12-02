/* grep.c binary-file detection: buf_has_encoding_errors, buf_has_nulls,
   file_must_have_nulls (holes after the first read), usable_st_size, and
   how grep () applies them: --binary-files=binary/text/without-match, the
   "binary file matches" message, NUL zapping, -c/-m/-v with binary data,
   encoding errors in a UTF-8 locale and -z.  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_output_util.h"

SIGNATURE (buf_has_encoding_errors, bool, char *, idx_t);
SIGNATURE (buf_has_nulls, bool, char *, idx_t);
SIGNATURE (file_must_have_nulls, bool, idx_t, int, const struct stat *);
SIGNATURE (usable_st_size, bool, const struct stat *);
SIGNATURE (grep, intmax_t, int, const struct stat *, bool *);

/* ---- buf_has_encoding_errors ---- */

/* Copy LIT into a buffer with uword_size bytes of slack and test it.  */
static bool
enc_errors (char const *data, idx_t len, char *after)
{
  char *buf = xmalloc (len + uword_size);
  memcpy (buf, data, len);
  memset (buf + len, 'Z', uword_size);
  bool r = buf_has_encoding_errors (buf, len);
  *after = buf[len];
  return r;
}
#define ENC(lit, after) enc_errors (lit, sizeof (lit) - 1, after)

TEST (encoding_errors_never_in_a_unibyte_locale)
{
  out_locale ("C");
  char after = 'Z';
  CHECK (!ENC ("\377\200abc\300", &after));
  /* With a zero mask the function returns before touching the slack.  */
  CHECK_INT (after, 'Z');
}

TEST (encoding_errors_in_utf8)
{
  out_locale ("C.UTF-8");
  char after;
  CHECK (!ENC ("", &after));
  CHECK_INT ((unsigned char) after, 0xff);   /* the sentinel it writes */
  CHECK (!ENC ("plain ascii text\n", &after));
  CHECK (!ENC ("caf\303\251 \342\202\254 \360\237\230\200\n", &after));
  CHECK (ENC ("\377", &after));
  CHECK (ENC ("ab\200cd", &after));
  CHECK (ENC ("ok \303(", &after));          /* bad continuation byte */
  CHECK (ENC ("trunc \303", &after));        /* incomplete at the end */
  CHECK (ENC ("\355\240\200", &after));      /* surrogate */
  CHECK (ENC ("\300\200", &after));          /* overlong */
  /* A long clean prefix crossing several aligned words, then an error.  */
  CHECK (!ENC ("0123456789abcdef0123456789abcdef\303\251", &after));
  CHECK (ENC ("0123456789abcdef0123456789abcdef\377", &after));
}

/* ---- buf_has_nulls ---- */

TEST (buf_has_nulls_cases)
{
  char a[8] = "abcXXXX";
  CHECK (!buf_has_nulls (a, 3));
  CHECK_INT (a[3], 0);                      /* it writes the sentinel */
  char b[8] = { 'a', 0, 'b', 'X' };
  CHECK (buf_has_nulls (b, 3));
  char c[4] = { 0, 'x' };
  CHECK (buf_has_nulls (c, 1));
  char d[2] = { 'q', 'q' };
  CHECK (!buf_has_nulls (d, 0));
  char e[4] = { 'a', 'b', 0, 'X' };
  CHECK (buf_has_nulls (e, 3));
}

/* ---- usable_st_size ---- */

TEST (usable_st_size_regular_files_only)
{
  struct stat st = { 0 };
  st.st_mode = S_IFREG | 0644;
  CHECK (usable_st_size (&st));
  st.st_mode = S_IFDIR | 0755;
  CHECK (!usable_st_size (&st));
  st.st_mode = S_IFIFO;
  CHECK (!usable_st_size (&st));
  st.st_mode = S_IFCHR;
  CHECK (!usable_st_size (&st));
  st.st_mode = S_IFLNK;
  CHECK (!usable_st_size (&st));
  st.st_mode = S_IFSOCK;
  CHECK (!usable_st_size (&st));
}

/* ---- file_must_have_nulls ---- */

/* NAME: DATA (dense), then a hole up to SIZE.  */
static int
make_sparse (char const *name, char const *data, off_t size, struct stat *st)
{
  int fd = open (name, O_RDWR | O_CREAT | O_TRUNC, 0644);
  CHECK (write (fd, data, strlen (data)) == (ssize_t) strlen (data));
  CHECK (ftruncate (fd, size) == 0);
  fstat (fd, st);
  off_t h = lseek (fd, 0, SEEK_HOLE);
  if (h < 0 || h >= size)
    SKIP ("file system reports no holes");
  lseek (fd, 0, SEEK_SET);
  return fd;
}

TEST (file_must_have_nulls_sees_a_hole_after_the_read_part)
{
  out_setup ("x");
  struct stat st;
  int fd = make_sparse ("f", "abc\n", 1024 * 1024, &st);
  seek_failed = false;
  CHECK (file_must_have_nulls (4, fd, &st));
  /* A non-stdin descriptor: SIZE is taken as the offset, and the probe
     leaves the descriptor there.  */
  CHECK_INT (lseek (fd, 0, SEEK_CUR), 4);
}

TEST (file_must_have_nulls_false_for_a_dense_file_or_everything_read)
{
  out_setup ("x");
  write_file ("f", "abc\ndef\n", 0644);
  int fd = open ("f", O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  seek_failed = false;
  CHECK (!file_must_have_nulls (4, fd, &st));     /* data up to EOF */
  CHECK (!file_must_have_nulls (8, fd, &st));     /* size == st_size */
  struct stat sp;
  int fd2 = make_sparse ("s", "abc\n", 1024 * 1024, &sp);
  CHECK (!file_must_have_nulls (1024 * 1024, fd2, &sp));
}

TEST (file_must_have_nulls_false_when_seek_failed_or_not_regular)
{
  out_setup ("x");
  struct stat st;
  int fd = make_sparse ("f", "abc\n", 1024 * 1024, &st);
  seek_failed = true;
  CHECK (!file_must_have_nulls (4, fd, &st));
  seek_failed = false;
  struct stat fifo = st;
  fifo.st_mode = S_IFIFO | 0600;
  CHECK (!file_must_have_nulls (4, fd, &fifo));
}

TEST (file_must_have_nulls_on_stdin_uses_the_current_offset)
{
  out_setup ("x");
  struct stat st;
  int fd = make_sparse ("f", "abc\n", 1024 * 1024, &st);
  dup2 (fd, STDIN_FILENO);
  lseek (STDIN_FILENO, 2, SEEK_SET);
  seek_failed = false;
  CHECK (file_must_have_nulls (4, STDIN_FILENO, &st));
  /* It restores stdin's offset after probing for the hole.  */
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 2);
  /* Positioned in the trailing hole: the hole starts right there.  */
  lseek (STDIN_FILENO, 8192, SEEK_SET);
  CHECK (file_must_have_nulls (4, STDIN_FILENO, &st));
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 8192);
}

TEST (file_must_have_nulls_stdin_offset_unavailable)
{
  out_setup ("x");
  struct stat st = { .st_mode = S_IFREG | 0644, .st_size = 1000 };
  close (STDIN_FILENO);
  seek_failed = false;
  CHECK (!file_must_have_nulls (4, STDIN_FILENO, &st));
}

TEST (file_must_have_nulls_no_hole_found_past_eof)
{
  out_setup ("x");
  write_file ("f", "abc\n", 0644);
  int fd = open ("f", O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  st.st_size = 1000;       /* claims more than is there: SEEK_HOLE fails */
  seek_failed = false;
  CHECK (!file_must_have_nulls (100, fd, &st));
}

/* ---- grep () on binary data ---- */

TEST (grep_binary_match_suppresses_output_and_says_so)
{
  out_setup ("b");
  out_capture ("o");
  err_capture ("e");
  bool eof;
  CHECK_INT (GREP_STR ("f", "x\nb\0b\nb\n", &eof), 1);
  fflush (stderr);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "grep: f: binary file matches\n");
  /* Stopped at the first match: done_on_match and out_quiet restored.  */
  CHECK (!done_on_match);
  CHECK (!out_quiet);
}

TEST (grep_binary_without_a_match_is_silent)
{
  out_setup ("q");
  out_capture ("o");
  err_capture ("e");
  bool eof = false;
  CHECK_INT (GREP_STR ("f", "x\nb\0b\n", &eof), 0);
  CHECK (eof);
  fflush (stderr);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "");
}

TEST (grep_binary_nuls_split_lines_for_counting)
{
  out_setup ("a");
  count_matches = out_quiet = true;
  out_capture ("o");
  err_capture ("e");
  CHECK_INT (GREP_STR ("f", "a\0a\n", NULL), 2);
  fflush (stderr);
  CHECK_FILE ("e", "");                     /* -c: no message */
  CHECK_FILE ("o", "");
}

TEST (grep_binary_with_max_count_counts_up_to_the_limit)
{
  out_setup ("b");
  max_count = 2;
  out_capture ("o");
  err_capture ("e");
  CHECK_INT (GREP_STR ("f", "b\0b\nb\nb\n", NULL), 2);
  fflush (stderr);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "grep: f: binary file matches\n");
}

TEST (grep_binary_files_text_prints_nuls)
{
  out_setup ("b");
  binary_files = TEXT_BINARY_FILES;
  out_line = true;
  out_capture ("o");
  err_capture ("e");
  CHECK_INT (GREP_STR ("f", "x\nb\0b\n", NULL), 1);
  fflush (stderr);
  CHECK_FILE ("o", "2:b\0b\n");
  CHECK_FILE ("e", "");
}

TEST (grep_binary_files_without_match_skips_the_file)
{
  out_setup ("b");
  binary_files = WITHOUT_MATCH_BINARY_FILES;
  out_capture ("o");
  err_capture ("e");
  bool eof = false;
  CHECK_INT (GREP_STR ("f", "b\nb\0b\n", &eof), 0);
  CHECK (!eof);
  fflush (stderr);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "");
}

TEST (grep_binary_invert_match)
{
  out_setup ("x");
  out_invert = true;
  out_capture ("o");
  err_capture ("e");
  /* After zapping, "b\0b" is two non-matching lines, selected by one
     prtext call before done_on_match stops the scan.  */
  CHECK_INT (GREP_STR ("f", "x\nb\0b\nx\n", NULL), 2);
  fflush (stderr);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "grep: f: binary file matches\n");
}

TEST (grep_binary_quiet_caller_gets_no_message)
{
  out_setup ("b");
  out_quiet = done_on_match = true;     /* as for -q / -l */
  out_capture ("o");
  err_capture ("e");
  CHECK_INT (GREP_STR ("f", "b\0\n", NULL), 1);
  fflush (stderr);
  CHECK_FILE ("e", "");
}

/* Text lines first, NULs only in a later buffer: the earlier matches are
   printed as text, and the message appears only if a match follows the
   NUL.  */
static void
write_late_nul (char const *name, char const *after)
{
  FILE *f = fopen (name, "w");
  fputs ("hit first\n", f);
  for (int i = 0; i < 20000; i++)
    fputs ("filler\n", f);
  fputc ('\0', f);
  fputs ("\n", f);
  fputs (after, f);
  fclose (f);
}

TEST (grep_binary_detected_in_a_later_buffer)
{
  out_setup ("hit");
  write_late_nul ("f", "hit again\n");
  out_capture ("o");
  err_capture ("e");
  int fd = open ("f", O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  filename = "f";
  bool eof;
  CHECK_INT (grep (fd, &st, &eof), 2);
  fflush (stdout);
  fflush (stderr);
  CHECK_FILE ("o", "hit first\n");
  CHECK_FILE ("e", "grep: f: binary file matches\n");
}

TEST (grep_binary_detected_late_with_no_later_match_is_silent)
{
  out_setup ("hit");
  write_late_nul ("f", "nothing\n");
  out_capture ("o");
  err_capture ("e");
  int fd = open ("f", O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  filename = "f";
  bool eof;
  CHECK_INT (grep (fd, &st, &eof), 1);
  CHECK (eof);
  fflush (stdout);
  fflush (stderr);
  CHECK_FILE ("o", "hit first\n");
  CHECK_FILE ("e", "");
}

TEST (grep_binary_hole_after_first_buffer_makes_file_binary)
{
  out_setup ("dense");
  /* First good_readsize bytes are dense text with no NUL; then a hole.  */
  int fd = open ("f", O_RDWR | O_CREAT | O_TRUNC, 0644);
  FILE *f = fdopen (dup (fd), "w");
  fputs ("dense\n", f);
  fill_stream (f, 'y', good_readsize - 7);
  fputc ('\n', f);
  fclose (f);
  CHECK (ftruncate (fd, 4 * good_readsize) == 0);
  off_t h = lseek (fd, good_readsize, SEEK_HOLE);
  if (h != good_readsize)
    SKIP ("no hole at %td (SEEK_HOLE = %jd)", good_readsize, (intmax_t) h);
  lseek (fd, 0, SEEK_SET);
  struct stat st;
  fstat (fd, &st);
  filename = "f";
  out_capture ("o");
  err_capture ("e");
  bool eof;
  CHECK_INT (grep (fd, &st, &eof), 1);
  fflush (stdout);
  fflush (stderr);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "grep: f: binary file matches\n");
}

TEST (grep_null_data_mode_never_treats_nuls_as_binary)
{
  out_setup ("x");
  eolbyte = '\0';
  out_compile (0, "b");
  out_capture ("o");
  err_capture ("e");
  CHECK_INT (GREP_STR ("f", "a\0b\0c", NULL), 1);
  fflush (stderr);
  CHECK_FILE ("o", "b\0");
  CHECK_FILE ("e", "");
}

TEST (grep_null_data_skips_nul_runs_when_empty_lines_cannot_match)
{
  out_setup ("x");
  eolbyte = '\0';
  out_compile (0, "b");
  CHECK (skip_empty_lines);
  out_line = true;
  out_capture ("o");
  FILE *f = fopen ("f", "w");
  fill_stream (f, 0, 3 * good_readsize);
  fputs ("b", f);
  fclose (f);
  int fd = open ("f", O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  bool eof;
  CHECK_INT (grep (fd, &st, &eof), 1);
  fflush (stdout);
  /* Each skipped NUL still counts as a (null-terminated) line.  */
  char want[64];
  int n = snprintf (want, sizeof want, "%td:b", 3 * good_readsize + 1);
  want[n++] = '\0';
  CHECK_FILE_MEM ("o", want, n);
}

TEST (grep_encoding_error_lines_are_suppressed_in_utf8)
{
  out_locale ("C.UTF-8");
  out_defaults ();
  out_buffers ();
  out_compile (0, "ok");
  out_capture ("o");
  err_capture ("e");
  CHECK_INT (GREP_STR ("u", "ok\n\377 ok\nok2\n", NULL), 3);
  fflush (stderr);
  CHECK_FILE ("o", "ok\nok2\n");
  CHECK_FILE ("e", "grep: u: binary file matches\n");
  CHECK (encoding_error_output);
}

TEST (grep_encoding_errors_printed_with_binary_files_text)
{
  out_locale ("C.UTF-8");
  out_defaults ();
  out_buffers ();
  binary_files = TEXT_BINARY_FILES;
  out_compile (0, "ok");
  out_capture ("o");
  err_capture ("e");
  CHECK_INT (GREP_STR ("u", "ok\n\377 ok\n", NULL), 2);
  fflush (stderr);
  CHECK_FILE ("o", "ok\n\377 ok\n");
  CHECK_FILE ("e", "");
}

TEST (grep_only_matching_checks_only_the_match_for_encoding_errors)
{
  out_locale ("C.UTF-8");
  out_defaults ();
  out_buffers ();
  only_matching = true;
  out_compile (0, "ok");
  out_capture ("o");
  err_capture ("e");
  CHECK_INT (GREP_STR ("u", "\377 ok\n", NULL), 1);
  fflush (stderr);
  CHECK_FILE ("o", "ok\n");
  CHECK_FILE ("e", "");
}

TEST (grep_only_matching_suppresses_a_match_with_an_encoding_error)
{
  out_locale ("C.UTF-8");
  out_defaults ();
  out_buffers ();
  only_matching = true;
  out_compile (0, "a\377");
  out_capture ("o");
  err_capture ("e");
  CHECK_INT (GREP_STR ("u", "a\377b\nab\n", NULL), 1);
  fflush (stderr);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "grep: u: binary file matches\n");
}

/* ---- added by the independent review of this area ---- */

/* Without -z, NUL bytes are part of lines: a read that is all zeros must
   not be dropped (skip_nuls is only for -z, where those bytes are empty
   lines).  Dropping it would join "a" and "b" into "ab".  */
TEST (grep_all_zero_read_inside_a_line_is_kept_without_z)
{
  out_setup ("x");
  idx_t g = good_readsize;
  size_t n = 2 * g + 2;
  char *d = xmalloc (n);
  memset (d, 'x', g - 1);
  d[g - 1] = 'a';
  memset (d + g, 0, g);
  memcpy (d + 2 * g, "b\n", 2);
  write_data ("zc", d, n, 0644);
  CHECK_INT (RUN ("-c", "ab", "zc"), 1);
  CHECK_FILE ("o", "0\n");
  CHECK_INT (RUN ("ab", "zc"), 1);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "");
}

/* With -m, binary output is suppressed but the search goes on; NULs found
   again in a later buffer do not move the point where nulls were first
   seen, so the earlier match still gets the message.  */
TEST (grep_binary_message_counts_matches_since_the_first_null_only)
{
  out_setup ("x");
  FILE *f = fopen ("mb", "w");
  fputs ("\1", f);
  fputc ('\0', f);
  fputs ("\nx\n", f);
  for (int i = 0; i < 60000; i++)
    fputs ("p\n", f);
  fputc ('\0', f);
  fputs ("\n", f);
  fclose (f);
  CHECK_INT (RUN ("-m", "1000", "x", "mb"), 0);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "grep: mb: binary file matches\n");
}

/* -z: empty records can match '^$', so runs of zeros must not be skipped
   (main () computes skip_empty_lines from the pattern and the eol byte).  */
TEST (null_data_counts_every_empty_record_in_long_zero_runs)
{
  out_setup ("x");
  FILE *f = fopen ("z", "w");
  fill_stream (f, 0, 204800);
  fclose (f);
  CHECK_INT (RUN ("-z", "-c", "^$", "z"), 0);
  CHECK_FILE ("o", "204800\n");
  CHECK_INT (RUN ("-z", "-c", "-v", "^$", "z"), 1);
  CHECK_FILE ("o", "0\n");
}

TEST_XFAIL (null_data_byte_offsets_count_skipped_zero_runs,
            "grep.c:1028-1047 + 1631-1632: with -z, fillbuf skips reads "
            "that are all zeros (skip_nuls) and adds them to totalnl, but "
            "grep () computes totalcc for -b from the buffer contents only, "
            "so every skipped good_readsize chunk is missing from later byte "
            "offsets: GNU grep 3.12 prints 103394:y for a y at offset 300002")
{
  out_setup ("x");
  FILE *f = fopen ("zb", "w");
  fputs ("x", f);
  fill_stream (f, 0, 300001);
  fputs ("y", f);
  fputc ('\0', f);
  fclose (f);
  CHECK_INT (RUN ("-z", "-b", "y", "zb"), 0);
  CHECK_FILE ("o", "300002:y\0");
}
