/* heap.c (gnulib), the priority queue behind sort's merge-node queue:
   heap_alloc (reservation, default comparison), heap_default_compare,
   heap_insert (growth), heap_remove_top (empty heap, order), heap_free,
   and the internal heapify_up / heapify_down on hand-built arrays.
   The top of the heap is the item that compares LARGEST.  */
#include "heap.c"
#include "unit.h"

SIGNATURE (heap_alloc, struct heap *, int (*) (void const *, void const *), idx_t);
SIGNATURE (heap_default_compare, int, void const *, void const *);
SIGNATURE (heap_free, void, struct heap *);
SIGNATURE (heap_insert, int, struct heap *, void *);
SIGNATURE (heap_remove_top, void *, struct heap *);
SIGNATURE (heapify_down, void, void **, idx_t, idx_t, int (*) (void const *, void const *));
SIGNATURE (heapify_up, void, void **, idx_t, int (*) (void const *, void const *));

static int ncmp;

static int
cmp_int (void const *a, void const *b)
{
  ncmp++;
  int x = *(int const *) a, y = *(int const *) b;
  return (x > y) - (x < y);
}

/* Compares the first field; used to see which of equal items comes out.  */
struct item { int key, id; };
static int
cmp_key (void const *a, void const *b)
{
  struct item const *x = a, *y = b;
  return (x->key > y->key) - (x->key < y->key);
}

/* ---- heap_alloc ---- */

TEST (heap_alloc_reserves_and_initialises)
{
  struct heap *h = heap_alloc (cmp_int, 5);
  CHECK (h != NULL);
  CHECK_INT (h->capacity, 5);
  CHECK_INT (h->count, 0);
  CHECK (h->array[0] == NULL);           /* slot 0 is unused */
  CHECK (h->compare == cmp_int);
  heap_free (h);
}

TEST (heap_alloc_zero_reserve_means_one)
{
  struct heap *h = heap_alloc (cmp_int, 0);
  CHECK_INT (h->capacity, 1);
  CHECK_INT (h->count, 0);
  heap_free (h);
}

TEST (heap_alloc_null_compare_uses_default)
{
  struct heap *h = heap_alloc (NULL, 2);
  CHECK (h->compare == heap_default_compare);
  heap_free (h);
}

TEST (heap_alloc_overflow_dies)
{
  /* xnmalloc reports a reservation that cannot be allocated and exits with
     exit_failure (1 here: gnulib's default).  */
  CHECK_EXITS (EXIT_FAILURE, (capture (stderr, "err"),
                              heap_alloc (cmp_int, IDX_MAX / 2)));
  char *e = read_file ("err");
  CHECK_STR (e, "sort: memory exhausted\n");
}

/* ---- heap_default_compare ---- */

TEST (heap_default_compare_always_zero)
{
  int a = 1, b = 2;
  CHECK_INT (heap_default_compare (&a, &b), 0);
  CHECK_INT (heap_default_compare (&b, &a), 0);
  CHECK_INT (heap_default_compare (NULL, NULL), 0);
}

TEST (heap_default_order_is_last_in_first_out)
{
  /* With every item equal, heapify_up moves each new item to the top
     (it stops only when the parent compares greater), so pops are LIFO
     for this sequence.  */
  int v[3] = { 10, 20, 30 };
  struct heap *h = heap_alloc (NULL, 0);
  for (int i = 0; i < 3; i++)
    heap_insert (h, &v[i]);
  CHECK (heap_remove_top (h) == &v[2]);
  CHECK (heap_remove_top (h) == &v[1]);
  CHECK (heap_remove_top (h) == &v[0]);
  CHECK (heap_remove_top (h) == NULL);
  heap_free (h);
}

/* ---- heap_insert ---- */

TEST (heap_insert_returns_zero_and_counts)
{
  int v[4] = { 3, 1, 4, 1 };
  struct heap *h = heap_alloc (cmp_int, 10);
  for (int i = 0; i < 4; i++)
    {
      CHECK_INT (heap_insert (h, &v[i]), 0);
      CHECK_INT (h->count, i + 1);
    }
  CHECK_INT (h->capacity, 10);           /* no growth needed */
  CHECK_INT (*(int *) h->array[1], 4);   /* largest on top */
  heap_free (h);
}

TEST (heap_insert_grows_when_full)
{
  /* capacity counts slot 0: a heap of capacity C holds C - 1 items before
     it grows.  */
  int v[100];
  struct heap *h = heap_alloc (cmp_int, 1);
  CHECK_INT (h->capacity, 1);
  heap_insert (h, &v[0]);
  CHECK (h->capacity >= 2);
  idx_t cap = h->capacity;
  for (int i = 1; i < 100; i++)
    {
      v[i] = i;
      heap_insert (h, &v[i]);
      CHECK (h->count < h->capacity);
    }
  CHECK (h->capacity > cap);
  CHECK_INT (h->count, 100);
  heap_free (h);
}

TEST (heap_insert_exact_capacity_boundary)
{
  int v[3] = { 1, 2, 3 };
  struct heap *h = heap_alloc (cmp_int, 3);
  heap_insert (h, &v[0]);
  heap_insert (h, &v[1]);
  CHECK_INT (h->capacity, 3);            /* 2 items fit in capacity 3 */
  heap_insert (h, &v[2]);
  CHECK (h->capacity > 3);
  heap_free (h);
}

/* ---- heap_remove_top ---- */

TEST (heap_remove_top_empty_returns_null)
{
  struct heap *h = heap_alloc (cmp_int, 0);
  CHECK (heap_remove_top (h) == NULL);
  CHECK_INT (h->count, 0);
  heap_free (h);
}

TEST (heap_remove_top_yields_descending_order)
{
  enum { N = 257 };
  int v[N];
  unsigned x = 12345;
  struct heap *h = heap_alloc (cmp_int, 4);
  for (int i = 0; i < N; i++)
    {
      x = x * 1103515245 + 12345;
      v[i] = (x >> 8) % 1000;
      heap_insert (h, &v[i]);
    }
  int prev = 1 << 30;
  for (int i = 0; i < N; i++)
    {
      int *p = heap_remove_top (h);
      CHECK (p != NULL);
      CHECK (*p <= prev);
      prev = *p;
      CHECK_INT (h->count, N - 1 - i);
    }
  CHECK (heap_remove_top (h) == NULL);
  heap_free (h);
}

TEST (heap_remove_top_single_item)
{
  int a = 7;
  struct heap *h = heap_alloc (cmp_int, 2);
  heap_insert (h, &a);
  CHECK (heap_remove_top (h) == &a);
  CHECK_INT (h->count, 0);
  CHECK (heap_remove_top (h) == NULL);
  heap_free (h);
}

TEST (heap_interleaved_insert_and_remove)
{
  int v[6] = { 5, 9, 1, 7, 3, 8 };
  struct heap *h = heap_alloc (cmp_int, 0);
  heap_insert (h, &v[0]);
  heap_insert (h, &v[1]);
  CHECK_INT (*(int *) heap_remove_top (h), 9);
  heap_insert (h, &v[2]);
  heap_insert (h, &v[3]);
  CHECK_INT (*(int *) heap_remove_top (h), 7);
  heap_insert (h, &v[4]);
  heap_insert (h, &v[5]);
  CHECK_INT (*(int *) heap_remove_top (h), 8);
  CHECK_INT (*(int *) heap_remove_top (h), 5);
  CHECK_INT (*(int *) heap_remove_top (h), 3);
  CHECK_INT (*(int *) heap_remove_top (h), 1);
  CHECK (heap_remove_top (h) == NULL);
  heap_free (h);
}

TEST (heap_equal_keys_newest_wins_ties_on_insert)
{
  /* heapify_up moves past a parent that compares equal (<= 0), so among
     equal keys the most recently inserted one reaches the top.  */
  struct item it[3] = { { 1, 0 }, { 1, 1 }, { 0, 2 } };
  struct heap *h = heap_alloc (cmp_key, 0);
  heap_insert (h, &it[0]);
  heap_insert (h, &it[1]);
  heap_insert (h, &it[2]);
  CHECK_INT (((struct item *) heap_remove_top (h))->id, 1);
  CHECK_INT (((struct item *) heap_remove_top (h))->id, 0);
  CHECK_INT (((struct item *) heap_remove_top (h))->id, 2);
  heap_free (h);
}

/* ---- heap_free ---- */

TEST (heap_free_with_items_left)
{
  /* heap_free releases the array and the heap, not the items.  */
  int a = 1, b = 2;
  struct heap *h = heap_alloc (cmp_int, 0);
  heap_insert (h, &a);
  heap_insert (h, &b);
  heap_free (h);
  CHECK_INT (a + b, 3);
}

/* ---- heapify_up ---- */

TEST (heapify_up_moves_new_item_to_root)
{
  int v[5] = { 0, 5, 3, 4, 9 };
  void *arr[5] = { NULL, &v[1], &v[2], &v[3], &v[4] };
  /* arr[4] = 9 is new; its parent is arr[2] (3), then arr[1] (5).  */
  heapify_up (arr, 4, cmp_int);
  CHECK (arr[1] == &v[4]);
  CHECK (arr[2] == &v[1]);
  CHECK (arr[3] == &v[3]);
  CHECK (arr[4] == &v[2]);
}

TEST (heapify_up_stops_below_greater_parent)
{
  int v[4] = { 0, 9, 8, 7 };
  void *arr[4] = { NULL, &v[1], &v[2], &v[3] };
  ncmp = 0;
  heapify_up (arr, 3, cmp_int);          /* 7 under 9: stays */
  CHECK (arr[1] == &v[1] && arr[2] == &v[2] && arr[3] == &v[3]);
  CHECK_INT (ncmp, 1);
}

TEST (heapify_up_at_root_compares_nothing)
{
  int a = 1;
  void *arr[2] = { NULL, &a };
  ncmp = 0;
  heapify_up (arr, 1, cmp_int);
  CHECK (arr[1] == &a);
  CHECK_INT (ncmp, 0);
}

TEST (heapify_up_equal_parent_is_passed)
{
  int v[3] = { 0, 4, 4 };
  void *arr[3] = { NULL, &v[1], &v[2] };
  heapify_up (arr, 2, cmp_int);
  CHECK (arr[1] == &v[2]);
  CHECK (arr[2] == &v[1]);
}

/* ---- heapify_down ---- */

TEST (heapify_down_sinks_to_leaf_via_larger_child)
{
  /* Root 1 with children 9 and 8, grandchildren 7 6 5 4.  */
  int v[8] = { 0, 1, 9, 8, 7, 6, 5, 4 };
  void *arr[8];
  arr[0] = NULL;
  for (int i = 1; i < 8; i++)
    arr[i] = &v[i];
  heapify_down (arr, 7, 1, cmp_int);
  CHECK (arr[1] == &v[2]);               /* 9 */
  CHECK (arr[2] == &v[4]);               /* 7 (larger child of 9's slot) */
  CHECK (arr[4] == &v[1]);               /* 1 sinks to a leaf */
  CHECK (arr[3] == &v[3]);
}

TEST (heapify_down_picks_right_child_when_larger)
{
  int v[4] = { 0, 1, 5, 6 };
  void *arr[4] = { NULL, &v[1], &v[2], &v[3] };
  heapify_down (arr, 3, 1, cmp_int);
  CHECK (arr[1] == &v[3]);
  CHECK (arr[3] == &v[1]);
  CHECK (arr[2] == &v[2]);
}

TEST (heapify_down_single_child_at_end)
{
  /* count even: the last parent has only a left child (child == count).  */
  int v[3] = { 0, 1, 5 };
  void *arr[3] = { NULL, &v[1], &v[2] };
  heapify_down (arr, 2, 1, cmp_int);
  CHECK (arr[1] == &v[2]);
  CHECK (arr[2] == &v[1]);
}

TEST (heapify_down_stops_when_children_not_greater)
{
  int v[4] = { 0, 5, 5, 2 };
  void *arr[4] = { NULL, &v[1], &v[2], &v[3] };
  heapify_down (arr, 3, 1, cmp_int);     /* equal child: no swap */
  CHECK (arr[1] == &v[1] && arr[2] == &v[2] && arr[3] == &v[3]);
}

TEST (heapify_down_from_inner_node)
{
  int v[6] = { 0, 9, 1, 8, 4, 5 };
  void *arr[6];
  arr[0] = NULL;
  for (int i = 1; i < 6; i++)
    arr[i] = &v[i];
  heapify_down (arr, 5, 2, cmp_int);     /* 1 at index 2, children 4 and 5 */
  CHECK (arr[2] == &v[5]);
  CHECK (arr[5] == &v[2]);
  CHECK (arr[1] == &v[1] && arr[4] == &v[4]);
}

TEST (heapify_down_empty_and_leaf_noop)
{
  int a = 3;
  void *arr[2] = { NULL, &a };
  ncmp = 0;
  heapify_down (arr, 1, 1, cmp_int);
  heapify_down (arr, 0, 1, cmp_int);
  CHECK (arr[1] == &a);
  CHECK_INT (ncmp, 0);
}

/* ---- additions from independent verification ---- */

TEST (heapify_down_equal_children_takes_left)
{
  /* The right child is chosen only if it is strictly greater.  */
  struct item it[3] = { { 1, 0 }, { 5, 1 }, { 5, 2 } };
  void *arr[4] = { NULL, &it[0], &it[1], &it[2] };
  heapify_down (arr, 3, 1, cmp_key);
  CHECK (arr[1] == &it[1]);
  CHECK (arr[2] == &it[0]);
  CHECK (arr[3] == &it[2]);
}

TEST (heap_alloc_slot_zero_null_in_dirty_memory)
{
  /* heap_alloc stores NULL in the unused slot 0 itself; a freed block of the
     array's size full of garbage is reused for it.  */
  void *junk = malloc (10 * sizeof (void *));
  memset (junk, 0xa5, 10 * sizeof (void *));
  free (junk);
  struct heap *h = heap_alloc (cmp_int, 10);
  CHECK (h->array[0] == NULL);
  heap_free (h);
}
