/* sort.c sort(): one buffer for all input (several files concatenated into
   it, missing final newlines), the output opened only after the input is
   read (so -o may name an input), a single line, empty input, -u, -z,
   buffer passes spilled to temporary files and merged (with and without
   --compress-program, with --parallel's merge tree), real subthreads on a
   large input, and its errors (missing or unreadable input, a directory,
   an unwritable temporary directory, a failing output).  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_merge_util.h"

SIGNATURE (sort, void, char *const *, size_t, char const *, size_t);

static void
stdout_to (char const *path)
{
  fflush (stdout);
  int fd = open (path, O_WRONLY | O_CREAT, 0644);
  dup2 (fd, STDOUT_FILENO);
  close (fd);
}

/* sort FILES into "out" with NTHREADS threads; temporaries go in "t".  */
static void
sort_into_out (char const *const *files, size_t n, size_t nthreads)
{
  if (!exists ("t"))
    make_dir ("t", 0700);
  add_temp_dir ("t");
  stdout_to ("out");
  sort ((char *const *) files, n, "out", nthreads);
  fflush (stdout);
}

TEST (sort_single_file_in_memory)
{
  write_file ("in", "c\na\nb\n", 0644);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 1);
  CHECK_FILE ("out", "a\nb\nc\n");
  CHECK_INT (count_temps ("t"), 0);
  CHECK (temphead == NULL);             /* never needed a temporary */
}

TEST (sort_several_files_share_one_buffer)
{
  write_file ("a", "m\nz\n", 0644);
  write_file ("b", "a", 0644);          /* no final newline: one is supplied */
  write_file ("c", "q\nb\n", 0644);
  char const *f[] = { "a", "b", "c" };
  sort_into_out (f, 3, 1);
  CHECK_FILE ("out", "a\nb\nm\nq\nz\n");
  CHECK (temphead == NULL);
}

TEST (sort_single_line)
{
  write_file ("in", "only", 0644);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 1);
  CHECK_FILE ("out", "only\n");
}

TEST (sort_single_line_with_threads)
{
  write_file ("in", "x\n", 0644);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 4);
  CHECK_FILE ("out", "x\n");
}

TEST (sort_empty_input_truncates_output)
{
  write_file ("in", "", 0644);
  write_file ("out", "stale\n", 0644);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 1);
  CHECK_FILE ("out", "");
}

TEST (sort_empty_then_nonempty)
{
  write_file ("e", "", 0644);
  write_file ("in", "2\n1\n", 0644);
  char const *f[] = { "e", "in", "e" };
  sort_into_out (f, 3, 1);
  CHECK_FILE ("out", "1\n2\n");
}

TEST (sort_output_names_its_input)
{
  /* sort -o in in: the whole input is read before the output is opened
     and truncated.  */
  write_file ("in", "3\n1\n2\n", 0644);
  char const *f[] = { "in" };
  make_dir ("t", 0700);
  add_temp_dir ("t");
  stdout_to ("in");
  sort ((char *const *) f, 1, "in", 1);
  fflush (stdout);
  CHECK_FILE ("in", "1\n2\n3\n");
}

TEST (sort_standard_input)
{
  set_stdin ("b\na\n");
  char const *f[] = { "-" };
  sort_into_out (f, 1, 1);
  CHECK_FILE ("out", "a\nb\n");
  CHECK (have_read_stdin);
}

TEST (sort_to_standard_output)
{
  write_file ("in", "b\na\n", 0644);
  add_temp_dir (".");
  capture (stdout, "out");
  char *f[] = { (char *) "in" };
  sort (f, 1, NULL, 1);
  fflush (stdout);
  CHECK_FILE ("out", "a\nb\n");
}

TEST (sort_unique)
{
  unique = true;
  write_file ("in", "b\na\nb\na\nc\n", 0644);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 1);
  CHECK_FILE ("out", "a\nb\nc\n");
}

TEST (sort_unique_with_merge_tree)
{
  unique = true;
  write_file ("in", "b\na\nb\na\nc\nc\n", 0644);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 2);
  CHECK_FILE ("out", "a\nb\nc\n");
}

TEST (sort_zero_terminated)
{
  eolchar = '\0';
  int fd = open ("in", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK_INT (write (fd, "b\0a\nz\0a", 7), 7);
  close (fd);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 1);
  FILE *r = fopen ("out", "r");
  char buf[16];
  size_t k = fread (buf, 1, sizeof buf, r);
  CHECK_INT (k, 8);
  CHECK (memcmp (buf, "a\0a\nz\0b\0", 8) == 0);
}

TEST (sort_thread_counts_layout)
{
  /* bytes per line grows with log2 of the thread count; the result does
     not change.  */
  char *want = gen_random_file ("in", 500, 6, 3);
  char const *f[] = { "in" };
  for (size_t th = 1; th <= 9; th++)
    {
      sort_into_out (f, 1, th);
      CHECK_FILE ("out", want);
    }
}

TEST (sort_spills_to_temporaries_and_merges)
{
  /* A small -S: each buffer is sorted into a temporary, then merged.  */
  sort_size = 4096;
  char *want = gen_random_file ("in", 3000, 8, 4);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 1);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);     /* all removed by the merge */
  CHECK (temphead == NULL);
}

TEST (sort_spills_with_merge_tree)
{
  sort_size = 4096;
  char *want = gen_random_file ("in", 2000, 8, 5);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 4);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
}

TEST (sort_spills_many_files_batch_size)
{
  /* More temporaries than --batch-size: merge passes through more
     temporaries.  */
  sort_size = 2048;
  nmerge = 2;
  char *want = gen_random_file ("in", 1500, 8, 6);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 1);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
}

TEST (sort_spills_across_several_inputs)
{
  /* The first file fills the buffer: its last pass goes to a temporary
     (more input follows), and so does every later file.  */
  sort_size = 4096;
  gen_random_file ("a", 800, 8, 7);
  gen_random_file ("b", 5, 8, 8);
  gen_random_file ("c", 900, 8, 9);
  char *all = malloc (20000), *p = all;
  char const *names[] = { "a", "b", "c" };
  for (int i = 0; i < 3; i++)
    {
      char *s = read_file (names[i]);
      p = stpcpy (p, s);
      free (s);
    }
  write_file ("abc", all, 0644);
  char const *one[] = { "abc" };
  sort_into_out (one, 1, 1);
  char *want = read_file ("out");
  sort_into_out (names, 3, 1);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
}

TEST (sort_spill_unique_across_temporaries)
{
  /* -u with temporaries: duplicates in different passes are removed by the
     final merge.  */
  unique = true;
  sort_size = 2048;
  FILE *f = fopen ("in", "w");
  for (int i = 0; i < 2000; i++)
    fprintf (f, "%03d\n", (i * 37) % 100);
  fclose (f);
  char const *fl[] = { "in" };
  sort_into_out (fl, 1, 1);
  char want[400], *w = want;
  for (int i = 0; i < 100; i++)
    w += sprintf (w, "%03d\n", i);
  CHECK_FILE ("out", want);
}

TEST (sort_spill_compressed)
{
  if (access ("/usr/bin/gzip", X_OK) != 0 && access ("/bin/gzip", X_OK) != 0)
    SKIP ("gzip not installed");
  setenv ("PATH", "/usr/bin:/bin", 1);
  compress_program = "gzip";
  sort_size = 4096;
  char *want = gen_random_file ("in", 1500, 8, 10);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 1);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
  CHECK_INT (nprocs, 0);                /* every child reaped (reap_all) */
}

TEST (sort_large_input_real_threads)
{
  /* Enough lines for sortlines to start subthreads.  */
  char *want = gen_random_file ("in", SUBTHREAD_LINES_HEURISTIC + 5000, 7, 11);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 2);
  CHECK_FILE ("out", want);
  CHECK (temphead == NULL);
}

TEST (sort_pipe_input_unknown_size)
{
  /* Standard input that is a pipe has no usable size; with -S the buffer
     is the -S size.  */
  sort_size = 8192;
  int p[2];
  CHECK (pipe (p) == 0);
  char *want = gen_random_file ("src", 1000, 5, 12);
  char *src = read_file ("src");
  if (fork () == 0)
    {
      close (p[0]);
      size_t len = strlen (src);
      if (write (p[1], src, len) != (ssize_t) len)
        _exit (1);
      _exit (0);
    }
  close (p[1]);
  dup2 (p[0], STDIN_FILENO);
  close (p[0]);
  char const *f[] = { "-" };
  sort_into_out (f, 1, 1);
  CHECK_FILE ("out", want);
}

TEST (sort_missing_first_input_dies)
{
  write_file ("a", "1\n", 0644);
  char const *f[] = { "missing", "a" };
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), sort_into_out (f, 2, 1)));
  CHECK_FILE ("err", "sort: open failed: missing: No such file or directory\n");
}

TEST (sort_missing_later_input_dies_sizing_buffer)
{
  /* The buffer is sized from every remaining input (sort_buffer_size), so a
     later missing file is reported by stat before anything is read.  */
  write_file ("a", "1\n", 0644);
  char const *f[] = { "a", "missing" };
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), sort_into_out (f, 2, 1)));
  CHECK_FILE ("err", "sort: stat failed: missing: No such file or directory\n");
  CHECK_FILE ("out", "");
}

TEST (sort_unreadable_later_input_dies_when_opened)
{
  /* stat succeeds for every input; the open of a later one fails only when
     sort gets to it, after the earlier input was read.  */
  if (geteuid () == 0)
    SKIP ("root can read a mode-000 file");
  write_file ("a", "1\n", 0644);
  write_file ("b", "2\n", 0000);
  char const *f[] = { "a", "b" };
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), sort_into_out (f, 2, 1)));
  CHECK_FILE ("err", "sort: open failed: b: Permission denied\n");
  CHECK_FILE ("out", "");               /* the output was never written */
}

TEST (sort_unreadable_input_dies)
{
  if (geteuid () == 0)
    SKIP ("root can read a mode-000 file");
  write_file ("a", "1\n", 0000);
  char const *f[] = { "a" };
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), sort_into_out (f, 1, 1)));
  CHECK_FILE ("err", "sort: open failed: a: Permission denied\n");
}

TEST (sort_directory_input_dies)
{
  make_dir ("d", 0755);
  char const *f[] = { "d" };
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), sort_into_out (f, 1, 1)));
  CHECK_FILE ("err", "sort: read failed: d: Is a directory\n");
}

TEST (sort_unwritable_temp_dir_dies)
{
  if (geteuid () == 0)
    SKIP ("root can write a mode-555 directory");
  sort_size = 2048;
  gen_random_file ("in", 1000, 8, 13);
  make_dir ("t", 0555);
  char const *f[] = { "in" };
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), sort_into_out (f, 1, 1)));
  CHECK_FILE ("err", "sort: cannot create temporary file in 't': Permission denied\n");
}

TEST (sort_output_write_failure_dies)
{
  write_file ("in", "b\na\n", 0644);
  add_temp_dir (".");
  freopen ("/dev/full", "w", stdout);
  char *f[] = { (char *) "in" };
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), sort (f, 1, NULL, 1)));
  CHECK_FILE ("err",
              "sort: fflush failed: 'standard output': No space left on device\n");
}

TEST (sort_output_write_failure_with_threads_dies)
{
  write_file ("in", "b\na\nc\n", 0644);
  add_temp_dir (".");
  freopen ("/dev/full", "w", stdout);
  setvbuf (stdout, NULL, _IONBF, 0);
  char *f[] = { (char *) "in" };
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), sort (f, 1, NULL, 2)));
  CHECK_FILE ("err",
              "sort: write failed: 'standard output': No space left on device\n");
}

/* ---- additions from independent verification ---- */

/* The lowest free descriptor: 3 when sort left nothing open.  */
static int
lowest_fd (void)
{
  int fd = open ("/dev/null", O_RDONLY);
  close (fd);
  return fd;
}

TEST (sort_closes_input_before_writing_output)
{
  write_file ("in", "b\na\n", 0644);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 1);
  CHECK_FILE ("out", "a\nb\n");
  CHECK_INT (lowest_fd (), 3);
}

TEST (sort_closes_concatenated_inputs)
{
  write_file ("a", "c\n", 0644);
  write_file ("b", "a\n", 0644);
  write_file ("c", "b\n", 0644);
  char const *f[] = { "a", "b", "c" };
  sort_into_out (f, 3, 1);
  CHECK_FILE ("out", "a\nb\nc\n");
  CHECK_INT (lowest_fd (), 3);
}

TEST (sort_closes_inputs_when_spilling)
{
  sort_size = 4096;
  gen_random_file ("a", 600, 8, 21);
  gen_random_file ("b", 600, 8, 22);
  char const *f[] = { "a", "b" };
  sort_into_out (f, 2, 1);
  CHECK_INT (count_temps ("t"), 0);
  CHECK_INT (lowest_fd (), 3);
}

TEST (sort_debug_not_applied_to_named_output)
{
  /* With -o, --debug annotations are not written into the output file.  */
  debug = true;
  write_file ("in", "b\ta\na\n", 0644);
  char const *f[] = { "in" };
  sort_into_out (f, 1, 1);
  CHECK_FILE ("out", "a\nb\ta\n");
}

TEST (sort_named_output_write_error_names_file)
{
  /* The output is written under its own name, which a write error reports. */
  write_file ("in", "b\na\n", 0644);
  add_temp_dir (".");
  freopen ("/dev/full", "w", stdout);
  setvbuf (stdout, NULL, _IONBF, 0);
  char *f[] = { (char *) "in" };
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"), sort (f, 1, "o", 1)));
  CHECK_FILE ("err", "sort: write failed: o: No space left on device\n");
}

/* -u over buffers spilled to temporaries: N lines "m" then 300 lines "k".
   The line saved by write_unique for one buffer must not suppress lines of
   the next buffer (sort() forgets it before every buffer), even when the
   storage it pointed at now holds an equal line.  */
static size_t stale_n;
static void
stale_child (void)
{
  unique = true;
  sort_size = 2048;
  FILE *f = fopen ("in", "w");
  for (size_t i = 0; i < stale_n; i++)
    fputs ("m\n", f);
  for (int i = 0; i < 300; i++)
    fputs ("k\n", f);
  fclose (f);
  char const *fl[] = { "in" };
  sort_into_out (fl, 1, 1);
  char *got = read_file ("out");
  if (strcmp (got, "k\nm\n") != 0)
    {
      fprintf (stderr, "    N=%zu: got \"%s\"\n", stale_n, got);
      UNIT_EXIT (1);
    }
}

TEST (sort_unique_saved_line_reset_per_buffer)
{
  for (stale_n = 1; stale_n <= 120; stale_n++)
    {
      int w = run_status (stale_child);
      if (!WIFEXITED (w) || WEXITSTATUS (w) != 0)
        UNIT_FAIL ("N=%zu failed", stale_n);
    }
}
