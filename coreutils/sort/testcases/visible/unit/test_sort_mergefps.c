/* sort.c file merging: mergefps (order, ties, -s, -u with and without keys,
   empty inputs, temporary inputs removed when exhausted, refills with small
   buffers, read/close/flush errors, --debug, -z), mergefiles (open failures,
   running out of descriptors) and merge (direct merge into the output,
   --batch-size passes through temporary files, the short extra merge,
   inputs that are temporaries, output that is also an input, descriptor
   exhaustion while merging, compressed temporaries, missing inputs, the
   output truncated only once the merge starts).  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_merge_util.h"

SIGNATURE (mergefps, void, struct sortfile *, size_t, size_t, FILE *, char const *, FILE **);
SIGNATURE (mergefiles, size_t, struct sortfile *, size_t, size_t, FILE *, char const *);
SIGNATURE (merge, void, struct sortfile *, size_t, size_t, char const *);

/* FILES[i] = { NAMES[i], NULL }.  */
static struct sortfile *
sfiles (char const *const *names, size_t n)
{
  struct sortfile *f = calloc (n + 1, sizeof *f);
  for (size_t i = 0; i < n; i++)
    f[i].name = names[i];
  return f;
}

/* Open every file with stream_open, as open_input_files does.  */
static FILE **
open_all (struct sortfile *f, size_t n)
{
  FILE **fps = malloc ((n + 1) * sizeof *fps);
  for (size_t i = 0; i < n; i++)
    if (!(fps[i] = stream_open (f[i].name, "r")))
      UNIT_FAIL ("open %s: %s", f[i].name, strerror (errno));
  return fps;
}

/* A temporary file (in the temp dir list) holding TEXT; FILE[i] names it.  */
static void
temp_with (struct sortfile *file, char const *text)
{
  FILE *tf;
  struct tempnode *t = create_temp (&tf);
  fputs (text, tf);
  fclose (tf);
  file->name = t->name;
  file->temp = t;
}

/* The lowest free descriptor: 3 when nothing is left open.  */
static int
lowest_fd (void)
{
  int fd = open ("/dev/null", O_RDONLY);
  close (fd);
  return fd;
}

/* ---- mergefps ---- */

TEST (mergefps_interleaves_and_closes_everything)
{
  write_file ("a", "a\nc\ne\n", 0644);
  write_file ("b", "b\nd\n", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE **fps = open_all (f, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", fps);
  CHECK_FILE ("o", "a\nb\nc\nd\ne\n");
  CHECK_INT (lowest_fd (), 3);
}

TEST (mergefps_initial_order_sorted_from_first_lines)
{
  write_file ("x", "c\nf\n", 0644);
  write_file ("y", "b\ng\n", 0644);
  write_file ("z", "a\nh\n", 0644);
  char const *n[] = { "x", "y", "z" };
  struct sortfile *f = sfiles (n, 3);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 3, o, "o", open_all (f, 3));
  CHECK_FILE ("o", "a\nb\nc\nf\ng\nh\n");
}

TEST (mergefps_empty_inputs_dropped)
{
  write_file ("e1", "", 0644);
  write_file ("a", "1\n3\n", 0644);
  write_file ("e2", "", 0644);
  write_file ("b", "2\n", 0644);
  char const *n[] = { "e1", "a", "e2", "b" };
  struct sortfile *f = sfiles (n, 4);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 4, o, "o", open_all (f, 4));
  CHECK_FILE ("o", "1\n2\n3\n");
  CHECK_INT (lowest_fd (), 3);
  CHECK (exists ("e1") && exists ("e2"));   /* not temporaries: kept */
}

TEST (mergefps_all_inputs_empty)
{
  write_file ("e1", "", 0644);
  write_file ("e2", "", 0644);
  char const *n[] = { "e1", "e2" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "");
  CHECK_INT (lowest_fd (), 3);
}

TEST (mergefps_zero_files)
{
  FILE *o = fopen ("o", "w");
  mergefps (NULL, 0, 0, o, "o", malloc (1));
  CHECK_FILE ("o", "");
  CHECK_INT (lowest_fd (), 3);
}

TEST (mergefps_missing_final_newline_supplied)
{
  write_file ("a", "a\nc", 0644);
  write_file ("b", "b", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "a\nb\nc\n");
}

TEST (mergefps_equal_lines_by_file_order_when_stable)
{
  stable = true;
  mu_add_key (SIZE_MAX, 0);             /* -s -k1,1 */
  write_file ("a", "a 1\na 3\n", 0644);
  write_file ("b", "a 2\n", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "a 1\na 3\na 2\n");
}

TEST (mergefps_equal_keys_last_resort_compare)
{
  mu_add_key (SIZE_MAX, 0);             /* -k1,1 without -s */
  write_file ("a", "a 1\na 3\n", 0644);
  write_file ("b", "a 2\n", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "a 1\na 2\na 3\n");
}

TEST (mergefps_new_line_pushed_back_into_queue)
{
  /* A refilled input whose next line is larger than several others moves
     past them (binary search in ord).  */
  write_file ("a", "1\n9\n", 0644);
  write_file ("b", "2\n5\n", 0644);
  write_file ("c", "3\n6\n", 0644);
  write_file ("d", "4\n7\n", 0644);
  char const *n[] = { "a", "b", "c", "d" };
  struct sortfile *f = sfiles (n, 4);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 4, o, "o", open_all (f, 4));
  CHECK_FILE ("o", "1\n2\n3\n4\n5\n6\n7\n9\n");
}

TEST (mergefps_unique_across_files)
{
  unique = true;
  write_file ("a", "a\nb\n", 0644);
  write_file ("b", "a\nb\nc\nc\n", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "a\nb\nc\n");
}

TEST (mergefps_unique_keeps_first_of_series)
{
  unique = true;
  mu_add_key (SIZE_MAX, 0);
  write_file ("a", "x 2\n", 0644);
  write_file ("b", "x 1\ny 0\n", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "x 2\ny 0\n");
}

TEST (mergefps_unique_saved_line_grows_and_keeps_key)
{
  /* The saved copy grows by doubling for longer lines, and its key
     pointers are rebased to the copy (-k2,2).  */
  unique = true;
  mu_add_key (1, 1);
  write_file ("a", "x a\nyyyyyyyyyyyyyyyyyy b\nq c\n", 0644);
  write_file ("b", "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz a\nw b\nlonglonglonglonglonglonglonglonglonglong c\n", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "x a\nyyyyyyyyyyyyyyyyyy b\nq c\n");
}

TEST (mergefps_unique_last_line_flushed)
{
  unique = true;
  write_file ("a", "k\n", 0644);
  write_file ("b", "k\n", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "k\n");
}

TEST (mergefps_reverse)
{
  reverse = true;
  write_file ("a", "c\na\n", 0644);
  write_file ("b", "d\nb\n", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "d\nc\nb\na\n");
}

TEST (mergefps_zero_terminated)
{
  eolchar = '\0';
  int fd = open ("a", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK_INT (write (fd, "a\nx\0c\0", 6), 6);
  close (fd);
  fd = open ("b", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK_INT (write (fd, "b\0d", 3), 3);  /* last record unterminated */
  close (fd);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  FILE *r = fopen ("o", "r");
  char buf[32];
  size_t k = fread (buf, 1, sizeof buf, r);
  CHECK_INT (k, 10);
  CHECK (memcmp (buf, "a\nx\0b\0c\0d\0", 10) == 0);
}

TEST (mergefps_small_buffers_many_refills)
{
  merge_buffer_size = MIN_MERGE_BUFFER_SIZE;
  sort_size = 0;
  FILE *a = fopen ("a", "w"), *b = fopen ("b", "w");
  char want[8 * 600 + 1], *w = want;
  for (int i = 0; i < 600; i++)
    {
      fprintf (i % 3 ? a : b, "%05d\n", i);
      w += sprintf (w, "%05d\n", i);
    }
  fclose (a);
  fclose (b);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", want);
}

TEST (mergefps_temporaries_removed_when_exhausted)
{
  make_dir ("t", 0700);
  add_temp_dir ("t");
  struct sortfile f[4] = { 0 };
  temp_with (&f[0], "b\nd\n");
  temp_with (&f[1], "");                /* empty temp: removed at once */
  temp_with (&f[2], "a\n");
  write_file ("plain", "c\n", 0644);
  f[3].name = "plain";
  CHECK_INT (count_temps ("t"), 3);
  FILE *o = fopen ("o", "w");
  mergefps (f, 3, 4, o, "o", open_all (f, 4));
  CHECK_FILE ("o", "a\nb\nc\nd\n");
  CHECK_INT (count_temps ("t"), 0);
  CHECK (temphead == NULL);
  CHECK (temptail == &temphead);
  CHECK (exists ("plain"));
}

TEST (mergefps_nontemp_after_temps_not_removed)
{
  /* Only the first NTEMPS files are temporaries; the index bookkeeping
     keeps that true as files drop out.  */
  make_dir ("t", 0700);
  add_temp_dir ("t");
  struct sortfile f[3] = { 0 };
  temp_with (&f[0], "z\n");
  write_file ("p1", "a\n", 0644);
  write_file ("p2", "b\n", 0644);
  f[1].name = "p1";
  f[2].name = "p2";
  FILE *o = fopen ("o", "w");
  mergefps (f, 1, 3, o, "o", open_all (f, 3));
  CHECK_FILE ("o", "a\nb\nz\n");
  CHECK (exists ("p1") && exists ("p2"));
  CHECK_INT (count_temps ("t"), 0);
}

TEST (mergefps_debug_to_stdout)
{
  debug = true;
  write_file ("a", "b\n", 0644);
  write_file ("b", "a\n", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  capture (stdout, "out");
  mergefps (f, 0, 2, stdout, NULL, open_all (f, 2));
  CHECK_FILE ("out", "a\n_\nb\n_\n");
}

TEST (mergefps_stdout_flush_failure_dies)
{
  write_file ("a", "a\n", 0644);
  char const *n[] = { "a" };
  struct sortfile *f = sfiles (n, 1);
  FILE **fps = open_all (f, 1);
  freopen ("/dev/full", "w", stdout);
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              mergefps (f, 0, 1, stdout, NULL, fps)));
  CHECK_FILE ("err",
              "sort: fflush failed: 'standard output': No space left on device\n");
}

TEST (mergefps_output_close_failure_dies)
{
  write_file ("a", "a\n", 0644);
  char const *n[] = { "a" };
  struct sortfile *f = sfiles (n, 1);
  FILE **fps = open_all (f, 1);
  FILE *o = fopen ("/dev/full", "w");   /* buffered: fails at fclose */
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              mergefps (f, 0, 1, o, "tmpname", fps)));
  CHECK_FILE ("err", "sort: close failed: tmpname: No space left on device\n");
}

TEST (mergefps_write_failure_dies)
{
  write_file ("a", "a\n", 0644);
  char const *n[] = { "a" };
  struct sortfile *f = sfiles (n, 1);
  FILE **fps = open_all (f, 1);
  FILE *o = fopen ("/dev/full", "w");
  setvbuf (o, NULL, _IONBF, 0);
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              mergefps (f, 0, 1, o, "o", fps)));
  CHECK_FILE ("err", "sort: write failed: o: No space left on device\n");
}

TEST (mergefps_read_failure_initial_dies)
{
  make_dir ("d", 0755);
  write_file ("a", "a\n", 0644);
  char const *n[] = { "a", "d" };
  struct sortfile *f = sfiles (n, 2);
  FILE **fps = open_all (f, 2);
  FILE *o = fopen ("o", "w");
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              mergefps (f, 0, 2, o, "o", fps)));
  CHECK_FILE ("err", "sort: read failed: d: Is a directory\n");
}

TEST (mergefps_read_failure_on_refill_dies)
{
  /* The cookie stream yields one line, then fails with EIO.  */
  struct mu_cookie k = { .data = "m\n", .len = 2, .read_errno = EIO };
  write_file ("a", "a\nz\n", 0644);
  struct sortfile f[2] = { { "a", NULL }, { "cookie", NULL } };
  FILE **fps = malloc (2 * sizeof *fps);
  fps[0] = stream_open ("a", "r");
  fps[1] = mu_cookie_open (&k, "r");
  capture (stdout, "out");
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              mergefps (f, 0, 2, stdout, NULL, fps)));
  CHECK_FILE ("err", "sort: read failed: cookie: Input/output error\n");
}

TEST (mergefps_input_close_failure_at_eof_dies)
{
  struct mu_cookie k = { .data = "b\n", .len = 2, .close_errno = EIO };
  write_file ("a", "a\nc\n", 0644);
  struct sortfile f[2] = { { "a", NULL }, { "cookie", NULL } };
  FILE **fps = malloc (2 * sizeof *fps);
  fps[0] = stream_open ("a", "r");
  fps[1] = mu_cookie_open (&k, "r");
  capture (stdout, "out");
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              mergefps (f, 0, 2, stdout, NULL, fps)));
  CHECK_FILE ("err", "sort: close failed: cookie: Input/output error\n");
  CHECK_FILE ("out", "a\nb\n");         /* failed after writing "b" */
}

TEST (mergefps_empty_input_close_failure_dies)
{
  struct mu_cookie k = { .data = "", .len = 0, .close_errno = EBADF };
  struct sortfile f[1] = { { "cookie", NULL } };
  FILE **fps = malloc (sizeof *fps);
  fps[0] = mu_cookie_open (&k, "r");
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              mergefps (f, 0, 1, fopen ("o", "w"), "o", fps)));
  CHECK_FILE ("err", "sort: close failed: cookie: Bad file descriptor\n");
}

TEST (mergefps_standard_input_not_closed)
{
  /* "-" is read through stdin; xfclose only clears its EOF.  */
  set_stdin ("b\n");
  write_file ("a", "a\n", 0644);
  char const *n[] = { "-", "a" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "a\nb\n");
  CHECK (!feof (stdin));
  CHECK (fcntl (STDIN_FILENO, F_GETFD) >= 0);
}

/* ---- mergefiles ---- */

TEST (mergefiles_all_opened)
{
  write_file ("a", "1\n", 0644);
  write_file ("b", "0\n", 0644);
  char const *n[] = { "a", "b" };
  FILE *o = fopen ("o", "w");
  CHECK_INT (mergefiles (sfiles (n, 2), 0, 2, o, "o"), 2);
  CHECK_FILE ("o", "0\n1\n");
}

TEST (mergefiles_single_file)
{
  write_file ("a", "x\ny\n", 0644);
  char const *n[] = { "a" };
  FILE *o = fopen ("o", "w");
  CHECK_INT (mergefiles (sfiles (n, 1), 0, 1, o, "o"), 1);
  CHECK_FILE ("o", "x\ny\n");
}

TEST (mergefiles_second_of_two_missing_dies)
{
  write_file ("a", "1\n", 0644);
  char const *n[] = { "a", "missing" };
  FILE *o = fopen ("o", "w");
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              mergefiles (sfiles (n, 2), 0, 2, o, "o")));
  CHECK_FILE ("err", "sort: open failed: missing: No such file or directory\n");
}

TEST (mergefiles_first_missing_dies)
{
  write_file ("b", "1\n", 0644);
  char const *n[] = { "gone", "b", "b" };
  FILE *o = fopen ("o", "w");
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              mergefiles (sfiles (n, 3), 0, 3, o, "o")));
  CHECK_FILE ("err", "sort: open failed: gone: No such file or directory\n");
}

TEST (mergefiles_partial_open_merges_what_opened)
{
  /* Two or more opened: merge those and report how many.  */
  write_file ("a", "3\n", 0644);
  write_file ("b", "1\n", 0644);
  write_file ("d", "0\n", 0644);
  char const *n[] = { "a", "b", "missing", "d" };
  FILE *o = fopen ("o", "w");
  CHECK_INT (mergefiles (sfiles (n, 4), 0, 4, o, "o"), 2);
  CHECK_FILE ("o", "1\n3\n");
}

TEST (mergefiles_descriptor_shortage_returns_fewer)
{
  for (int i = 0; i < 5; i++)
    {
      char nm[4] = { 'f', '0' + i };
      char c[3] = { '9' - i, '\n' };
      write_file (nm, c, 0644);
    }
  char const *n[] = { "f0", "f1", "f2", "f3", "f4" };
  FILE *o = fopen ("o", "w");           /* fd 3 */
  set_nofile (6);                       /* fds 4 and 5 for inputs */
  size_t k = mergefiles (sfiles (n, 5), 0, 5, o, "o");
  restore_nofile ();
  CHECK_INT (k, 2);
  CHECK_FILE ("o", "8\n9\n");
}

TEST (mergefiles_descriptor_shortage_below_two_dies)
{
  write_file ("a", "1\n", 0644);
  char const *n[] = { "a", "a", "a" };
  FILE *o = fopen ("o", "w");
  set_nofile (5);                       /* only fd 4 */
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              mergefiles (sfiles (n, 3), 0, 3, o, "o")));
  CHECK_FILE ("err", "sort: open failed: a: Too many open files\n");
}

/* ---- merge ---- */

/* Point standard output at PATH without truncating it (check_output).  */
static void
stdout_to (char const *path)
{
  fflush (stdout);
  int fd = open (path, O_WRONLY | O_CREAT, 0644);
  dup2 (fd, STDOUT_FILENO);
  close (fd);
}

TEST (merge_direct_into_output)
{
  make_dir ("t", 0700);
  add_temp_dir ("t");
  write_file ("a", "b\ne\n", 0644);
  write_file ("b", "a\nd\n", 0644);
  write_file ("c", "c\n", 0644);
  char const *n[] = { "a", "b", "c" };
  stdout_to ("out");
  merge (sfiles (n, 3), 0, 3, "out");
  fflush (stdout);
  CHECK_FILE ("out", "a\nb\nc\nd\ne\n");
  CHECK_INT (count_temps ("t"), 0);     /* no temporary needed */
}

TEST (merge_truncates_existing_output)
{
  add_temp_dir (".");
  write_file ("out", "old contents that are longer than the result\n", 0644);
  write_file ("a", "x\n", 0644);
  char const *n[] = { "a" };
  stdout_to ("out");
  merge (sfiles (n, 1), 0, 1, "out");
  fflush (stdout);
  CHECK_FILE ("out", "x\n");
}

TEST (merge_to_standard_output)
{
  add_temp_dir (".");
  write_file ("a", "2\n", 0644);
  write_file ("b", "1\n", 0644);
  char const *n[] = { "a", "b" };
  capture (stdout, "out");
  merge (sfiles (n, 2), 0, 2, NULL);
  fflush (stdout);
  CHECK_FILE ("out", "1\n2\n");
}

TEST (merge_no_files_creates_empty_output)
{
  add_temp_dir (".");
  write_file ("out", "stale\n", 0644);
  stdout_to ("out");
  merge (NULL, 0, 0, "out");
  fflush (stdout);
  CHECK_FILE ("out", "");
}

/* NF files f00.. with interleaved numbers; returns the merged text.  */
static char *
many_inputs (char const ***pnames, int nf, int per)
{
  char const **names = malloc (nf * sizeof *names);
  char *want = malloc (nf * per * 6 + 1), *w = want;
  for (int i = 0; i < nf; i++)
    {
      char *nm = malloc (8);
      snprintf (nm, 8, "f%02d", i);
      names[i] = nm;
      FILE *f = fopen (nm, "w");
      for (int j = 0; j < per; j++)
        fprintf (f, "%04d\n", j * nf + i);
      fclose (f);
    }
  for (int k = 0; k < nf * per; k++)
    w += sprintf (w, "%04d\n", k);
  *pnames = names;
  return want;
}

TEST (merge_batch_size_two_uses_temporaries)
{
  make_dir ("t", 0700);
  add_temp_dir ("t");
  nmerge = 2;
  char const **n;
  char *want = many_inputs (&n, 5, 7);
  stdout_to ("out");
  merge (sfiles (n, 5), 0, 5, "out");
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);     /* every temporary removed */
  CHECK (temphead == NULL);
}

TEST (merge_batch_size_short_extra_merge)
{
  /* nmerge 3, 8 files: two full merges leave 2 files but only 1 cheap
     slot, so 2 files are merged first (cheap_slots < remainder).  */
  make_dir ("t", 0700);
  add_temp_dir ("t");
  nmerge = 3;
  char const **n;
  char *want = many_inputs (&n, 8, 3);
  stdout_to ("out");
  merge (sfiles (n, 8), 0, 8, "out");
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
}

TEST (merge_batch_size_many_passes)
{
  make_dir ("t", 0700);
  add_temp_dir ("t");
  nmerge = 2;
  char const **n;
  char *want = many_inputs (&n, 17, 4);
  stdout_to ("out");
  merge (sfiles (n, 17), 0, 17, "out");
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
}

TEST (merge_initial_temporaries_removed)
{
  /* As sort() calls it: every input is a temporary.  */
  make_dir ("t", 0700);
  add_temp_dir ("t");
  nmerge = 2;
  struct sortfile f[5] = { 0 };
  temp_with (&f[0], "c\n");
  temp_with (&f[1], "a\n");
  temp_with (&f[2], "e\n");
  temp_with (&f[3], "b\n");
  temp_with (&f[4], "d\n");
  CHECK_INT (count_temps ("t"), 5);
  stdout_to ("out");
  merge (f, 5, 5, "out");
  fflush (stdout);
  CHECK_FILE ("out", "a\nb\nc\nd\ne\n");
  CHECK_INT (count_temps ("t"), 0);
}

TEST (merge_mixed_temporaries_and_inputs_in_passes)
{
  make_dir ("t", 0700);
  add_temp_dir ("t");
  nmerge = 2;
  struct sortfile f[4] = { 0 };
  temp_with (&f[0], "3\n");
  write_file ("p", "1\n", 0644);
  write_file ("q", "0\n", 0644);
  write_file ("r", "2\n", 0644);
  f[1].name = "p";
  f[2].name = "q";
  f[3].name = "r";
  stdout_to ("out");
  merge (f, 1, 4, "out");
  fflush (stdout);
  CHECK_FILE ("out", "0\n1\n2\n3\n");
  CHECK_INT (count_temps ("t"), 0);
  CHECK (exists ("p") && exists ("q") && exists ("r"));
}

TEST (merge_output_is_an_input_by_name)
{
  /* sort -m -o out a out: "out" is copied to a temporary before the output
     is truncated.  */
  make_dir ("t", 0700);
  add_temp_dir ("t");
  write_file ("a", "b\nd\n", 0644);
  write_file ("out", "a\nc\n", 0644);
  char const *n[] = { "a", "out" };
  stdout_to ("out");
  merge (sfiles (n, 2), 0, 2, "out");
  fflush (stdout);
  CHECK_FILE ("out", "a\nb\nc\nd\n");
  CHECK_INT (count_temps ("t"), 1);     /* the copy is removed at exit */
}

TEST (merge_output_is_an_input_by_other_name)
{
  make_dir ("t", 0700);
  add_temp_dir ("t");
  write_file ("a", "2\n", 0644);
  write_file ("out", "1\n3\n", 0644);
  CHECK (link ("out", "alias") == 0);
  char const *n[] = { "alias", "a", "./out" };
  stdout_to ("out");
  merge (sfiles (n, 3), 0, 3, "out");
  fflush (stdout);
  /* Both names are replaced by the same single copy.  */
  CHECK_FILE ("out", "1\n1\n2\n3\n3\n");
  CHECK_INT (count_temps ("t"), 1);
}

TEST (merge_output_is_standard_input)
{
  make_dir ("t", 0700);
  add_temp_dir ("t");
  write_file ("out", "b\n", 0644);
  write_file ("a", "a\nc\n", 0644);
  freopen ("out", "r", stdin);
  char const *n[] = { "-", "a" };
  stdout_to ("out");
  merge (sfiles (n, 2), 0, 2, "out");
  fflush (stdout);
  CHECK_FILE ("out", "a\nb\nc\n");
}

TEST (merge_output_differs_from_inputs_no_copy)
{
  make_dir ("t", 0700);
  add_temp_dir ("t");
  write_file ("a", "1\n", 0644);
  set_stdin ("0\n");
  char const *n[] = { "a", "-" };
  stdout_to ("out");
  merge (sfiles (n, 2), 0, 2, "out");
  fflush (stdout);
  CHECK_FILE ("out", "0\n1\n");
  CHECK_INT (count_temps ("t"), 0);
}

TEST (merge_missing_input_dies)
{
  add_temp_dir (".");
  write_file ("a", "1\n", 0644);
  char const *n[] = { "a", "nofile" };
  stdout_to ("out");
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              merge (sfiles (n, 2), 0, 2, "out")));
  CHECK_FILE ("err", "sort: open failed: nofile: No such file or directory\n");
}

TEST (merge_descriptor_shortage_falls_back_to_temporaries)
{
  /* Not all inputs can be open at once: merge as many as possible into a
     temporary (closing one input to get a descriptor for it), repeat.  */
  make_dir ("t", 0700);
  add_temp_dir ("t");
  char const **n;
  char *want = many_inputs (&n, 9, 5);
  stdout_to ("out");
  set_nofile (8);                       /* fds 3..7: five inputs at most */
  merge (sfiles (n, 9), 0, 9, "out");
  restore_nofile ();
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
}

TEST (merge_descriptor_shortage_three_open)
{
  /* Exactly 3 open: after closing one, nopened is 2 and the temporary must
     be created (no EMFILE tolerance).  */
  make_dir ("t", 0700);
  add_temp_dir ("t");
  char const **n;
  char *want = many_inputs (&n, 5, 2);
  stdout_to ("out");
  set_nofile (6);                       /* fds 3, 4, 5 */
  merge (sfiles (n, 5), 0, 5, "out");
  restore_nofile ();
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
}

TEST (merge_descriptor_shortage_too_few_dies)
{
  add_temp_dir (".");
  char const **n;
  many_inputs (&n, 4, 1);
  stdout_to ("out");
  set_nofile (5);                       /* fds 3, 4: two inputs */
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              merge (sfiles (n, 4), 0, 4, "out")));
  CHECK_FILE ("err", "sort: open failed: f02: Too many open files\n");
}

TEST (merge_batch_pass_with_descriptor_shortage)
{
  /* In a --batch-size pass, mergefiles may open fewer than nmerge files;
     the pass continues from the first file not merged.  */
  make_dir ("t", 0700);
  add_temp_dir ("t");
  nmerge = 6;
  char const **n;
  char *want = many_inputs (&n, 13, 3);
  stdout_to ("out");
  set_nofile (8);                       /* temp output + 4 inputs */
  merge (sfiles (n, 13), 0, 13, "out");
  restore_nofile ();
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
}

TEST (merge_unwritable_temp_dir_dies)
{
  if (geteuid () == 0)
    SKIP ("root can write a mode-555 directory");
  make_dir ("t", 0555);
  add_temp_dir ("t");
  nmerge = 2;
  char const **n;
  many_inputs (&n, 3, 1);
  stdout_to ("out");
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              merge (sfiles (n, 3), 0, 3, "out")));
  CHECK_FILE ("err", "sort: cannot create temporary file in 't': Permission denied\n");
}

TEST (merge_compressed_temporaries)
{
  /* --compress-program: pass temporaries are written through the program
     and read back through "PROG -d".  */
  if (access ("/usr/bin/gzip", X_OK) != 0 && access ("/bin/gzip", X_OK) != 0)
    SKIP ("gzip not installed");
  setenv ("PATH", "/usr/bin:/bin", 1);
  make_dir ("t", 0700);
  add_temp_dir ("t");
  compress_program = "gzip";
  nmerge = 2;
  char const **n;
  char *want = many_inputs (&n, 5, 20);
  stdout_to ("out");
  merge (sfiles (n, 5), 0, 5, "out");
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
  reap_all ();
  CHECK_INT (nprocs, 0);
}

TEST (merge_write_failure_dies)
{
  add_temp_dir (".");
  write_file ("a", "1\n", 0644);
  char const *n[] = { "a" };
  freopen ("/dev/full", "w", stdout);
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              merge (sfiles (n, 1), 0, 1, NULL)));
  CHECK_FILE ("err",
              "sort: fflush failed: 'standard output': No space left on device\n");
}

TEST (merge_output_truncate_failure_dies)
{
  /* The output is truncated when the final merge starts; failing to
     truncate a regular file is an error.  stdout opened read-only.  */
  add_temp_dir (".");
  write_file ("a", "1\n", 0644);
  write_file ("out", "old\n", 0644);
  int fd = open ("out", O_RDONLY);
  dup2 (fd, STDOUT_FILENO);
  close (fd);
  char const *n[] = { "a" };
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              merge (sfiles (n, 1), 0, 1, "out")));
  CHECK_FILE ("err", "sort: out: error truncating: Invalid argument\n");
}

TEST (merge_output_to_pipe_truncate_error_ignored)
{
  /* ftruncate fails on a pipe (EINVAL), which is not an error for a
     non-regular output.  */
  add_temp_dir (".");
  write_file ("a", "z\n", 0644);
  int p[2];
  CHECK (pipe (p) == 0);
  dup2 (p[1], STDOUT_FILENO);
  close (p[1]);
  char const *n[] = { "a" };
  merge (sfiles (n, 1), 0, 1, "pipe-out");
  fflush (stdout);
  char buf[8] = "";
  CHECK_INT (read (p[0], buf, sizeof buf), 2);
  CHECK (memcmp (buf, "z\n", 2) == 0);
}

/* ---- additions from independent verification ---- */

TEST (mergefps_stable_tie_later_file_goes_after_earlier)
{
  /* -s -k1,1: "b 2" is refilled from file 1 and ties with "b 1" from file
     0; the line from the earlier file is output first.  */
  stable = true;
  mu_add_key (SIZE_MAX, 0);
  write_file ("a", "b 1\n", 0644);
  write_file ("b", "a 0\nb 2\n", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "a 0\nb 1\nb 2\n");
}

TEST (mergefps_unique_all_inputs_empty_writes_nothing)
{
  /* -u with no line at all: there is no saved line to flush.  */
  unique = true;
  write_file ("e1", "", 0644);
  write_file ("e2", "", 0644);
  char const *n[] = { "e1", "e2" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "");
  CHECK_INT (lowest_fd (), 3);
}

TEST (mergefps_unique_saved_key_survives_refill)
{
  /* -u -k2,2 with one-line buffers: "p 1" is saved, then its buffer is
     refilled with "q 2".  The saved key must point into the saved copy, so
     "r 1" (same key) is still recognised as a duplicate.  */
  unique = true;
  mu_add_key (1, 1);
  merge_buffer_size = MIN_MERGE_BUFFER_SIZE;
  sort_size = 0;
  write_file ("a", "p 1\nq 2\n", 0644);
  write_file ("b", "r 1\n", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "p 1\nq 2\n");
}

TEST (mergefps_refills_with_many_lines_per_buffer)
{
  /* Buffers that hold a few dozen lines: after a refill every line of the
     new buffer is used before the next refill.  */
  merge_buffer_size = 1024;
  sort_size = 0;
  FILE *a = fopen ("a", "w"), *b = fopen ("b", "w");
  char want[7 * 1500 + 1], *w = want;
  for (int i = 0; i < 1500; i++)
    {
      fprintf (i % 2 ? a : b, "%05d\n", i);
      w += sprintf (w, "%05d\n", i);
    }
  fclose (a);
  fclose (b);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", want);
}

TEST (merge_short_merge_of_temporaries_then_plain_input)
{
  /* nmerge 4, 11 files (10 temporaries, then a plain file): two full
     merges, a short merge of the last two temporaries, and the plain file
     joins the final merge.  Every temporary is removed, the plain file is
     not treated as one.  */
  make_dir ("t", 0700);
  add_temp_dir ("t");
  nmerge = 4;
  struct sortfile f[11] = { 0 };
  char want[64] = "", txt[10][4];
  for (int i = 0; i < 10; i++)
    {
      snprintf (txt[i], sizeof txt[i], "%c\n", 'a' + (i * 7) % 10);
      temp_with (&f[i], txt[i]);
    }
  for (int i = 0; i < 10; i++)
    sprintf (want + 2 * i, "%c\n", 'a' + i);
  strcat (want, "zz\n");
  write_file ("plain", "zz\n", 0644);
  f[10].name = "plain";
  stdout_to ("out");
  merge (f, 10, 11, "out");
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
  CHECK (temphead == NULL);
  CHECK (exists ("plain"));
}

TEST (merge_short_merge_with_descriptor_shortage)
{
  /* nmerge 6, 25 files, room for a temporary and only 4 inputs: every pass
     merges 4 files, including the short merge (asked for 5), and the pass
     goes on from the first file it did not merge.  */
  make_dir ("t", 0700);
  add_temp_dir ("t");
  nmerge = 6;
  char const **n;
  char *want = many_inputs (&n, 25, 2);
  stdout_to ("out");
  set_nofile (8);
  merge (sfiles (n, 25), 0, 25, "out");
  restore_nofile ();
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
}

TEST (merge_compressed_short_merge)
{
  /* The temporary written by the short merge is compressed too and must be
     read back through the decompressor.  */
  if (access ("/usr/bin/gzip", X_OK) != 0 && access ("/bin/gzip", X_OK) != 0)
    SKIP ("gzip not installed");
  setenv ("PATH", "/usr/bin:/bin", 1);
  make_dir ("t", 0700);
  add_temp_dir ("t");
  compress_program = "gzip";
  nmerge = 3;
  char const **n;
  char *want = many_inputs (&n, 8, 10);
  stdout_to ("out");
  merge (sfiles (n, 8), 0, 8, "out");
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (count_temps ("t"), 0);
  reap_all ();
  CHECK_INT (nprocs, 0);
}

TEST (mergefps_unique_saved_copy_doubles_past_line_length)
{
  /* -u: the saved copy grows from 2 bytes ("a") to hold "abcd" (5 bytes):
     doubling stops at 8, not 4 (an undersized copy is a one-byte heap
     overrun that only a sanitizer build sees).  */
  unique = true;
  write_file ("a", "a\nabcd\n", 0644);
  write_file ("b", "abcd\nabcde\n", 0644);
  char const *n[] = { "a", "b" };
  struct sortfile *f = sfiles (n, 2);
  FILE *o = fopen ("o", "w");
  mergefps (f, 0, 2, o, "o", open_all (f, 2));
  CHECK_FILE ("o", "a\nabcd\nabcde\n");
}
