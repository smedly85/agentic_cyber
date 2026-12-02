/* heap.c (gnulib) smoke test.  */
#include "heap.c"
#include "unit.h"

SIGNATURE (heap_alloc, struct heap *, int (*) (void const *, void const *), idx_t);
SIGNATURE (heap_default_compare, int, void const *, void const *);
SIGNATURE (heap_free, void, struct heap *);
SIGNATURE (heap_insert, int, struct heap *, void *);
SIGNATURE (heap_remove_top, void *, struct heap *);
SIGNATURE (heapify_down, void, void **, idx_t, idx_t, int (*) (void const *, void const *));
SIGNATURE (heapify_up, void, void **, idx_t, int (*) (void const *, void const *));

static int
cmp_int (void const *a, void const *b)
{
  return *(int const *) a - *(int const *) b;
}

TEST (smoke_heap_pops_largest_first)
{
  /* With a comparison function, the top is the item that compares largest.  */
  int items[3] = { 1, 3, 2 };
  struct heap *h = heap_alloc (cmp_int, 0);
  for (int i = 0; i < 3; i++)
    CHECK_INT (heap_insert (h, &items[i]), 0);
  CHECK_INT (*(int *) heap_remove_top (h), 3);
  CHECK_INT (*(int *) heap_remove_top (h), 2);
  CHECK_INT (*(int *) heap_remove_top (h), 1);
  CHECK (heap_remove_top (h) == NULL);
  heap_free (h);
}
