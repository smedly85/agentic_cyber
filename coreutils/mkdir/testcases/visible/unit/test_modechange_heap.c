/* modechange.c (gnulib): heap contract of mode_compile, make_node_op_equals and
   mode_create_from_ref -- the returned array is big enough for every change
   plus the MODE_DONE sentinel (checked with malloc_usable_size), the sentinel is
   written explicitly (not left to zeroed memory: the block is pre-dirtied), the
   array is the only allocation that survives a call, and a rejected string or
   failed stat leaks nothing (checked with mallinfo2).  */
#include "modechange.c"
#include "unit.h"
#include "test_modechange_util.h"

#include <malloc.h>

SIGNATURE (mode_compile, struct mode_change *, char const *);
SIGNATURE (make_node_op_equals, struct mode_change *, mode_t, mode_t);
SIGNATURE (mode_create_from_ref, struct mode_change *, char const *);
SIGNATURE (mode_adjust, mode_t, mode_t, bool, mode_t, struct mode_change const *, mode_t *);

/* Free a block of N bytes filled with 0xa5, so that the next allocation of
   the same size (served from the same malloc bin) starts out dirty. */
static void
dirty (size_t n)
{
  unsigned char *p = malloc (n);
  if (!p)
    UNIT_FAIL ("malloc");
  memset (p, 0xa5, n);
  free (p);
}

static size_t
in_use (void)
{
  return mallinfo2 ().uordblks;
}

/* "+r", "+r-w", "+r-w=x", ... with K operators, cycling through + - =. */
static char *
k_ops (size_t k)
{
  char *s = malloc (2 * k + 1);
  for (size_t i = 0; i < k; i++)
    s[2 * i] = "+-="[i % 3], s[2 * i + 1] = "rwx"[i % 3];
  s[2 * k] = '\0';
  return s;
}

TEST (compile_array_holds_changes_and_sentinel)
{
  for (size_t k = 1; k <= 130; k++)
    {
      char *s = k_ops (k);
      struct mode_change *m = mode_compile (s);
      CHECK (m);
      if (malloc_usable_size (m) < (k + 1) * sizeof *m)
        UNIT_FAIL ("%zu operators: block of %zu bytes, need %zu", k,
                   malloc_usable_size (m), (k + 1) * sizeof *m);
      free (m);
      free (s);
    }
  /* Operators spread over clauses count too; who letters and commas do not
     need entries. */
  struct mode_change *m = mode_compile ("u+r,g-w,o=x,a+X,ug-s,+t");
  CHECK (malloc_usable_size (m) >= 7 * sizeof *m);
  free (m);
}

TEST (single_node_arrays_hold_sentinel)
{
  struct mode_change *m = make_node_op_equals (0644, 07777);
  CHECK (malloc_usable_size (m) >= 2 * sizeof *m);
  free (m);
  m = mode_compile ("755");
  CHECK (malloc_usable_size (m) >= 2 * sizeof *m);
  free (m);
  write_file ("f", "", 0640);
  m = mode_create_from_ref ("f");
  CHECK (malloc_usable_size (m) >= 2 * sizeof *m);
  free (m);
}

TEST (compile_writes_sentinel_on_dirty_heap)
{
  for (size_t k = 1; k <= 60; k++)
    {
      char *s = k_ops (k);
      dirty ((k + 1) * sizeof (struct mode_change));
      struct mode_change *m = mode_compile (s);
      CHECK (m);
      for (size_t i = 0; i < k; i++)
        CHECK (m[i].flag != MODE_DONE);
      if (m[k].flag != MODE_DONE)
        UNIT_FAIL ("%zu operators: entry %zu flag %d, expected MODE_DONE", k, k,
                   m[k].flag);
      free (m);
      free (s);
    }
  /* Applied on a dirty heap: exactly the compiled changes. */
  dirty (4 * sizeof (struct mode_change));
  struct mode_change *m = mode_compile ("u=rwx,g=rx,o=");
  mode_t bits;
  CHECK_INT (mode_adjust (07777, false, 0, m, &bits), 0750);
  CHECK_INT (bits, 07777);
  free (m);
}

TEST (single_node_sentinel_on_dirty_heap)
{
  size_t n = 2 * sizeof (struct mode_change);
  dirty (n);
  struct mode_change *m = make_node_op_equals (0644, 07777);
  CHECK_INT (m[1].flag, MODE_DONE);
  free (m);
  dirty (n);
  m = mode_compile ("0755");
  CHECK_INT (m[1].flag, MODE_DONE);
  CHECK_INT (mode_adjust (0, false, 0, m, NULL), 0755);
  free (m);
  write_file ("f", "", 0604);
  dirty (n);
  m = mode_create_from_ref ("f");
  CHECK_INT (m[1].flag, MODE_DONE);
  CHECK_INT (mode_adjust (07777, false, 0, m, NULL), 0604);
  free (m);
}

TEST (rejected_strings_leak_nothing)
{
  static char const *const bad[] = {
    "u+r,g+z", "u+r,", "+r=755x", "u=gg", "a+7", "z", "u", ",", "u+r,,g+w",
    "=10000", "u+r-w=x+X!", "7558", "10000", "",
  };
  /* Warm up anything stdio or the allocator set up lazily. */
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    CHECK_INVALID (bad[i]);
  size_t before = in_use ();
  for (int r = 0; r < 200; r++)
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
      CHECK_INVALID (bad[i]);
  char *big = repeat_str ("+r", 5000);
  big[9999] = '!';                       /* "...+r+!": 5000 entries, then rejected */
  for (int r = 0; r < 50; r++)
    CHECK_INVALID (big);
  free (big);
  CHECK_INT (in_use (), before);
}

TEST (accepted_strings_allocate_only_the_result)
{
  static char const *const good[] = { "u+r,g-w", "755", "00755", "=", "a=u+X-o" };
  for (size_t i = 0; i < sizeof good / sizeof *good; i++)
    free (mode_compile (good[i]));
  size_t before = in_use ();
  for (int r = 0; r < 100; r++)
    for (size_t i = 0; i < sizeof good / sizeof *good; i++)
      {
        struct mode_change *m = mode_compile (good[i]);
        CHECK (m);
        free (m);
      }
  write_file ("f", "", 0644);
  for (int r = 0; r < 100; r++)
    {
      free (make_node_op_equals (0, 0));
      free (mode_create_from_ref ("f"));
      CHECK (mode_create_from_ref ("missing") == NULL);
    }
  CHECK_INT (in_use (), before);
}
