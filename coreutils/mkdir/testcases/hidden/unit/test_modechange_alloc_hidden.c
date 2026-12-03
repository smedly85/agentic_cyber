/* modechange.c (gnulib): allocation failure (hidden dual of
   test_modechange_alloc.c).  mode_compile, make_node_op_equals
   (numeric modes) and mode_create_from_ref allocate with xmalloc/xnmalloc,
   which on failure print "<program>: memory exhausted" and exit with status 1
   (gnulib xalloc_die).  Failure is injected with RLIMIT_AS.  */
#include "modechange.c"
#include "unit.h"
#include "test_modechange_util.h"

#include <sys/resource.h>

SIGNATURE (mode_compile, struct mode_change *, char const *);
SIGNATURE (make_node_op_equals, struct mode_change *, mode_t, mode_t);
SIGNATURE (mode_create_from_ref, struct mode_change *, char const *);

/* Current virtual size in bytes. */
static unsigned long
vm_size (void)
{
  char *s = read_file ("/proc/self/statm");
  if (!s)
    UNIT_FAIL ("cannot read /proc/self/statm");
  unsigned long pages = strtoul (s, NULL, 10);
  free (s);
  return pages * (unsigned long) sysconf (_SC_PAGESIZE);
}

static void
limit_as (unsigned long extra)
{
  struct rlimit rl = { vm_size () + extra, RLIM_INFINITY };
  struct rlimit cur;
  getrlimit (RLIMIT_AS, &cur);
  rl.rlim_max = cur.rlim_max;
  if (setrlimit (RLIMIT_AS, &rl) != 0)
    UNIT_FAIL ("setrlimit: %s", strerror (errno));
}

/* Blocks taken by exhaust_heap, chained through their first word, and given
   back at exit so that exit-time handlers (e.g. the coverage writer) can
   allocate again. */
static void *reserve;

static void
release_reserve (void)
{
  while (reserve)
    {
      void *next = *(void **) reserve;
      free (reserve);
      reserve = next;
    }
}

/* Use up the heap: allocate blocks of decreasing size until even the smallest
   fails.  Stderr goes to "err" first (only in the process that dies, so a
   failing check in the test itself stays visible). */
static void
exhaust_heap (void)
{
  capture (stderr, "err");
  atexit (release_reserve);
  limit_as (1 << 20);
  for (size_t sz = 1 << 20; sz >= sizeof (void *); sz /= 2)
    for (void *p; (p = malloc (sz)); reserve = p)
      *(void **) p = reserve;
}

static void
limit_as_quiet (unsigned long extra)
{
  capture (stderr, "err");
  limit_as (extra);
}

static void
check_exhausted_message (void)
{
  char *e = read_file ("err");
  CHECK (e);
  CHECK_STR (e, "mkdir: memory exhausted\n");
  free (e);
}

TEST (compile_symbolic_large_array_fails)
{
  /* 6M operators need 6M+1 entries (~96 MiB); allow far less. */
  char *s = repeat_str ("+", 6u << 20);
  CHECK_EXITS (1, (limit_as_quiet (12u << 20), mode_compile (s)));
  check_exhausted_message ();
  free (s);
}

TEST (compile_symbolic_large_array_ok_without_limit)
{
  char *s = repeat_str ("-", 6u << 20);
  struct mode_change *m = mode_compile (s);
  CHECK (m);
  CHECK_INT (m[0].op, '-');
  CHECK_INT (m[(6u << 20) - 1].op, '-');
  CHECK_INT (m[6u << 20].flag, MODE_DONE);
  free (m);
  free (s);
}

TEST (compile_symbolic_small_fails_when_heap_exhausted)
{
  CHECK_EXITS (1, (exhaust_heap (), mode_compile ("g-w")));
  check_exhausted_message ();
}

TEST (compile_octal_fails_when_heap_exhausted)
{
  CHECK_EXITS (1, (exhaust_heap (), mode_compile ("0640")));
  check_exhausted_message ();
}

TEST (make_node_op_equals_fails_when_heap_exhausted)
{
  CHECK_EXITS (1, (exhaust_heap (), make_node_op_equals (0750, 01777)));
  check_exhausted_message ();
}

TEST (create_from_ref_fails_when_heap_exhausted)
{
  write_file ("ref", "data", 0600);
  CHECK_EXITS (1, (exhaust_heap (), mode_create_from_ref ("ref")));
  check_exhausted_message ();
}

TEST (invalid_string_checked_after_allocation)
{
  /* The result array is allocated before parsing, so even an invalid string
     with many operators dies under memory pressure instead of returning NULL. */
  char *s = repeat_str ("-", 6u << 20);
  s[(6u << 20) - 1] = 'q';
  CHECK_EXITS (1, (limit_as_quiet (12u << 20), mode_compile (s)));
  check_exhausted_message ();
  /* Without the limit it is simply rejected. */
  CHECK (mode_compile (s) == NULL);
  free (s);
}
