/* sort.c threaded sort with pthread_create wrapped at compile time (this
   test TU only): how many subthreads sortlines starts for a given thread
   count and input size, and that a failing pthread_create (EAGAIN, as when
   the thread limit is reached) falls back to sorting in the calling thread
   with the same output, both in sortlines and through sort().  */
#include <config.h>
#include <pthread.h>
int t_pthread_create (pthread_t *restrict, pthread_attr_t const *restrict,
                      void *(*) (void *), void *restrict);
#define pthread_create t_pthread_create
#define main sort_main
#include "sort.c"
#undef main
#undef pthread_create
#include "unit.h"
#include "test_merge_util.h"

SIGNATURE (sortlines, void, struct line *restrict, size_t, size_t, struct merge_node *,
           struct merge_node_queue *, FILE *, char const *);
SIGNATURE (sortlines_thread, void *, void *);
SIGNATURE (sort, void, char *const *, size_t, char const *, size_t);

static int create_calls;   /* pthread_create attempts */
static int create_fail;    /* nonzero: fail with this error number */

int
t_pthread_create (pthread_t *restrict th, pthread_attr_t const *restrict attr,
                  void *(*fn) (void *), void *restrict arg)
{
  __atomic_add_fetch (&create_calls, 1, __ATOMIC_SEQ_CST);
  if (create_fail)
    return create_fail;
  return pthread_create (th, attr, fn, arg);
}

static int
cmp_cstr (void const *a, void const *b)
{
  return strcmp (*(char const *const *) a, *(char const *const *) b);
}

/* Sort N random lines with sortlines and NTHREADS threads into "o"; return
   the expected output.  */
static char *
run (size_t n, size_t nthreads, unsigned long long seed)
{
  mu_rng = seed;
  char **v = malloc (n * sizeof *v), **c = malloc (n * sizeof *c);
  for (size_t i = 0; i < n; i++)
    {
      v[i] = malloc (8);
      snprintf (v[i], 8, "%07llu", mu_next () % 10000000);
      c[i] = v[i];
    }
  qsort (c, n, sizeof *c, cmp_cstr);
  char *want = malloc (n * 8 + 1), *w = want;
  for (size_t i = 0; i < n; i++)
    w += sprintf (w, "%s\n", c[i]);
  struct line *end = mk_lines ((char const *const *) v, n, 3 * n);
  struct merge_node_queue q;
  queue_init (&q, nthreads);
  struct merge_node *t = merge_tree_init (nthreads, n, end);
  FILE *f = fopen ("o", "w");
  sortlines (end, nthreads, n, t + 1, &q, f, "o");
  fclose (f);
  merge_tree_destroy (nthreads, t);
  queue_destroy (&q);
  return want;
}

TEST (sortlines_no_thread_below_heuristic)
{
  char *want = run (SUBTHREAD_LINES_HEURISTIC - 1, 8, 1);
  CHECK_INT (create_calls, 0);
  CHECK_FILE ("o", want);
}

TEST (sortlines_one_subthread_for_two_threads)
{
  char *want = run (SUBTHREAD_LINES_HEURISTIC, 2, 2);
  CHECK_INT (create_calls, 1);
  CHECK_FILE ("o", want);
}

TEST (sortlines_three_subthreads_for_four_threads)
{
  /* Each half has at least SUBTHREAD_LINES_HEURISTIC lines, so both split
     again: 1 + 2 subthreads.  */
  char *want = run (2 * SUBTHREAD_LINES_HEURISTIC, 4, 3);
  CHECK_INT (create_calls, 3);
  CHECK_FILE ("o", want);
}

TEST (sortlines_halves_below_heuristic_split_once)
{
  /* Four threads but the halves are too small to split again.  */
  char *want = run (2 * SUBTHREAD_LINES_HEURISTIC - 2, 4, 4);
  CHECK_INT (create_calls, 1);
  CHECK_FILE ("o", want);
}

TEST (sortlines_pthread_create_failure_falls_back)
{
  create_fail = EAGAIN;
  char *want = run (SUBTHREAD_LINES_HEURISTIC + 77, 2, 5);
  CHECK_INT (create_calls, 1);          /* tried once, then sorted alone */
  CHECK_FILE ("o", want);
}

TEST (sortlines_pthread_create_failure_four_threads)
{
  create_fail = EAGAIN;
  char *want = run (2 * SUBTHREAD_LINES_HEURISTIC + 3, 4, 6);
  CHECK_INT (create_calls, 1);          /* the root failed: no deeper tries */
  CHECK_FILE ("o", want);
}

TEST (sort_pthread_create_failure_same_output)
{
  create_fail = EAGAIN;
  char *want = gen_random_file ("in", SUBTHREAD_LINES_HEURISTIC + 10, 7, 7);
  add_temp_dir (".");
  fflush (stdout);
  int fd = open ("out", O_WRONLY | O_CREAT, 0644);
  dup2 (fd, STDOUT_FILENO);
  close (fd);
  char *f[] = { (char *) "in" };
  sort (f, 1, "out", 2);
  fflush (stdout);
  CHECK_INT (create_calls, 1);
  CHECK_FILE ("out", want);
}

TEST (sort_threads_started_through_sort)
{
  char *want = gen_random_file ("in", SUBTHREAD_LINES_HEURISTIC + 10, 7, 8);
  add_temp_dir (".");
  capture (stdout, "out");
  char *f[] = { (char *) "in" };
  sort (f, 1, NULL, 2);
  fflush (stdout);
  CHECK_INT (create_calls, 1);
  CHECK_FILE ("out", want);
}

/* ---- additions from independent verification ----
   Temporary files are created with mkostemp (create_temp_file); this
   definition in the test binary takes the place of the C library's, so the
   tests below can count how many temporaries merge and sort create.  */

static int temps_made;

int
mkostemp (char *tmpl, int flags)
{
  temps_made++;
  return mkostemps (tmpl, 0, flags);
}

static void
out_to (char const *path)
{
  fflush (stdout);
  int fd = open (path, O_WRONLY | O_CREAT, 0644);
  dup2 (fd, STDOUT_FILENO);
  close (fd);
}

/* NF files g00.. with one line each, in reverse order of name; returns the
   sorted text.  */
static char *
inputs (char const ***pnames, int nf)
{
  char const **names = malloc (nf * sizeof *names);
  char *want = malloc (nf * 5 + 1), *w = want;
  for (int i = 0; i < nf; i++)
    {
      char *nm = malloc (8);
      snprintf (nm, 8, "g%02d", i);
      names[i] = nm;
      char line[8];
      snprintf (line, sizeof line, "%03d\n", nf - 1 - i);
      write_file (nm, line, 0644);
      w += sprintf (w, "%03d\n", i);
    }
  *pnames = names;
  return want;
}

static struct sortfile *
as_sortfiles (char const **names, int n)
{
  struct sortfile *f = calloc (n + 1, sizeof *f);
  for (int i = 0; i < n; i++)
    f[i].name = names[i];
  return f;
}

TEST (merge_exactly_nmerge_files_uses_no_temporary)
{
  add_temp_dir (".");
  nmerge = 2;
  char const **n;
  char *want = inputs (&n, 2);
  out_to ("out");
  merge (as_sortfiles (n, 2), 0, 2, "out");
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (temps_made, 0);
}

TEST (merge_one_file_over_nmerge_one_temporary)
{
  /* nmerge 2, 3 files: one full merge into a temporary; the third file fits
     the last window, so no short merge.  */
  add_temp_dir (".");
  nmerge = 2;
  char const **n;
  char *want = inputs (&n, 3);
  out_to ("out");
  merge (as_sortfiles (n, 3), 0, 3, "out");
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (temps_made, 1);
}

TEST (merge_short_merge_merges_as_few_files_as_possible)
{
  /* nmerge 3, 8 files: two full merges and one short merge of 2 files
     leave 3 temporaries for the final merge.  */
  add_temp_dir (".");
  nmerge = 3;
  char const **n;
  char *want = inputs (&n, 8);
  out_to ("out");
  merge (as_sortfiles (n, 8), 0, 8, "out");
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (temps_made, 3);
}

TEST (sort_concatenates_small_inputs_without_temporaries)
{
  /* Several inputs that fit one buffer are sorted together straight into
     the output.  */
  add_temp_dir (".");
  char const **n;
  char *want = inputs (&n, 5);
  out_to ("out");
  sort ((char *const *) n, 5, "out", 1);
  fflush (stdout);
  CHECK_FILE ("out", want);
  CHECK_INT (temps_made, 0);
}
