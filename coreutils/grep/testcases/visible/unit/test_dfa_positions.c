/* lib/dfa.c position sets: alloc_position_set, copy, insert, append,
   merge_constrained, merge, merge2, delete, replace, and compare (the
   qsort comparator reorder_tokens uses).  */
#include "dfa.c"
#include "unit.h"
#include "test_dfa_util.h"
#include <malloc.h>

SIGNATURE (alloc_position_set, void, position_set *, idx_t);
SIGNATURE (copy, void, const position_set *, position_set *);
SIGNATURE (insert, void, position, position_set *);
SIGNATURE (append, void, position, position_set *);
SIGNATURE (merge_constrained, void, const position_set *, const position_set *,
           unsigned int, position_set *);
SIGNATURE (merge, void, const position_set *, const position_set *, position_set *);
SIGNATURE (merge2, void, position_set *, const position_set *, position_set *);
SIGNATURE (delete, unsigned int, idx_t, position_set *);
SIGNATURE (replace, void, position_set *, idx_t, position_set *, unsigned int,
           position_set *);
SIGNATURE (compare, int, const void *, const void *);

static position
P (idx_t index, unsigned constraint)
{
  return (position) { index, constraint };
}

/* "i/c i/c ..." for a set, constraints in octal.  */
static char const *
S (position_set const *s)
{
  static char out[4][2048];
  static int k;
  char *o = out[k++ % 4];
  size_t n = 0;
  o[0] = '\0';
  for (idx_t i = 0; i < s->nelem; i++)
    n += snprintf (o + n, 2048 - n, "%s%td/%o", i ? " " : "", s->elems[i].index,
                   s->elems[i].constraint);
  return o;
}

static position_set
mkset (int n, ...)
{
  position_set s;
  alloc_position_set (&s, n ? n : 1);
  va_list ap;
  va_start (ap, n);
  for (int i = 0; i < n; i++)
    {
      idx_t idx = va_arg (ap, int);
      unsigned c = va_arg (ap, unsigned);
      append (P (idx, c), &s);
    }
  va_end (ap);
  return s;
}

TEST (alloc_position_set_is_empty_with_room)
{
  position_set s;
  alloc_position_set (&s, 5);
  CHECK_INT (s.nelem, 0);
  CHECK_INT (s.alloc, 5);
  CHECK (s.elems != NULL);
  for (int i = 0; i < 5; i++)
    s.elems[i] = P (i, 0);       /* writable */
  free (s.elems);
  alloc_position_set (&s, 0);
  CHECK_INT (s.alloc, 0);
  CHECK_INT (s.nelem, 0);
  free (s.elems);
}

TEST (append_keeps_order_and_grows)
{
  position_set s;
  alloc_position_set (&s, 1);
  append (P (9, 1), &s);
  append (P (2, 2), &s);
  append (P (9, 4), &s);        /* no merging, no sorting */
  CHECK_STR (S (&s), "9/1 2/2 9/4");
  CHECK (s.alloc >= 3);
  for (int i = 0; i < 100; i++)
    append (P (i, 0777), &s);
  CHECK_INT (s.nelem, 103);
  CHECK_INT (s.elems[102].index, 99);
  free (s.elems);
}

TEST (insert_sorts_by_index_and_merges_constraints)
{
  position_set s;
  alloc_position_set (&s, 1);
  insert (P (5, 01), &s);
  insert (P (2, 02), &s);
  insert (P (9, 04), &s);
  insert (P (7, 010), &s);
  insert (P (0, 020), &s);
  CHECK_STR (S (&s), "0/20 2/2 5/1 7/10 9/4");
  insert (P (5, 0700), &s);
  insert (P (0, 01), &s);
  insert (P (9, 04), &s);
  CHECK_STR (S (&s), "0/21 2/2 5/701 7/10 9/4");
  CHECK_INT (s.nelem, 5);
  /* Many inserts in reverse order: grows and stays sorted.  */
  for (int i = 200; i >= 10; i--)
    insert (P (i, 1), &s);
  CHECK_INT (s.nelem, 5 + 191);
  for (idx_t i = 1; i < s.nelem; i++)
    CHECK (s.elems[i - 1].index < s.elems[i].index);
  free (s.elems);
}

TEST (copy_into_smaller_and_larger_sets)
{
  position_set a = mkset (3, 1, 01u, 4, 02u, 6, 04u);
  position_set b;
  alloc_position_set (&b, 1);
  copy (&a, &b);                 /* reallocates */
  CHECK_STR (S (&b), "1/1 4/2 6/4");
  CHECK (b.alloc >= 3);
  position_set c;
  alloc_position_set (&c, 10);
  append (P (99, 1), &c);
  copy (&a, &c);                 /* fits: keeps its array */
  CHECK_INT (c.alloc, 10);
  CHECK_STR (S (&c), "1/1 4/2 6/4");
  position_set empty;
  alloc_position_set (&empty, 0);
  copy (&empty, &c);
  CHECK_INT (c.nelem, 0);
  free (a.elems);
  free (b.elems);
  free (c.elems);
  free (empty.elems);
}

TEST (merge_constrained_masks_second_set)
{
  position_set s1 = mkset (2, 1, 0001u, 3, 0010u);
  position_set s2 = mkset (3, 1, 0700u, 2, 0444u, 4, 0002u);
  position_set m;
  alloc_position_set (&m, 1);
  merge_constrained (&s1, &s2, 0707, &m);
  /* 1: in both, s1 | (s2 & c2); 2: only s2, masked to 0404; 3: s1 only;
     4: s2 & c2 == 2.  */
  CHECK_STR (S (&m), "1/701 2/404 3/10 4/2");
  /* A position of S2 whose masked constraint is 0 is dropped.  */
  merge_constrained (&s1, &s2, 0070, &m);
  CHECK_STR (S (&m), "1/1 2/40 3/10");
  merge_constrained (&s1, &s2, 0, &m);
  CHECK_STR (S (&m), "1/1 3/10");
  free (s1.elems);
  free (s2.elems);
  free (m.elems);
}

TEST (merge_constrained_reuses_large_enough_destination)
{
  position_set s1 = mkset (1, 2, 1u);
  position_set s2 = mkset (1, 1, 1u);
  position_set m;
  alloc_position_set (&m, 8);
  position *old = m.elems;
  merge_constrained (&s1, &s2, -1, &m);
  CHECK (m.elems == old);
  CHECK_STR (S (&m), "1/1 2/1");
  free (s1.elems);
  free (s2.elems);
  free (m.elems);
}

TEST (merge_is_union)
{
  position_set s1 = mkset (3, 0, 1u, 2, 2u, 8, 4u);
  position_set s2 = mkset (3, 2, 010u, 3, 020u, 9, 040u);
  position_set m;
  alloc_position_set (&m, 0);
  merge (&s1, &s2, &m);
  CHECK_STR (S (&m), "0/1 2/12 3/20 8/4 9/40");
  /* Either side empty.  */
  position_set e;
  alloc_position_set (&e, 0);
  merge (&e, &s2, &m);
  CHECK_STR (S (&m), "2/10 3/20 9/40");
  merge (&s1, &e, &m);
  CHECK_STR (S (&m), "0/1 2/2 8/4");
  merge (&e, &e, &m);
  CHECK_INT (m.nelem, 0);
  free (s1.elems);
  free (s2.elems);
  free (m.elems);
  free (e.elems);
}

TEST (merge2_small_source_inserts)
{
  position_set dst = mkset (2, 1, 1u, 5, 1u);
  position_set src = mkset (3, 0, 2u, 5, 4u, 9, 2u);
  position_set m;
  alloc_position_set (&m, 1);
  m.elems[0] = P (77, 77);
  merge2 (&dst, &src, &m);
  CHECK_STR (S (&dst), "0/2 1/1 5/5 9/2");
  /* M untouched on the insert path.  */
  CHECK_INT (m.elems[0].index, 77);
  free (dst.elems);
  free (src.elems);
  free (m.elems);
}

TEST (merge2_large_source_merges_through_temporary)
{
  position_set dst = mkset (2, 1, 1u, 5, 1u);
  position_set src = mkset (4, 0, 2u, 3, 2u, 5, 4u, 9, 2u);
  position_set m;
  alloc_position_set (&m, 1);
  merge2 (&dst, &src, &m);
  CHECK_STR (S (&dst), "0/2 1/1 3/2 5/5 9/2");
  CHECK_STR (S (&m), "0/2 1/1 3/2 5/5 9/2");
  free (dst.elems);
  free (src.elems);
  free (m.elems);
}

TEST (delete_present_absent_last)
{
  position_set s = mkset (4, 1, 01u, 3, 02u, 5, 04u, 7, 010u);
  CHECK_INT (delete (3, &s), 02);
  CHECK_STR (S (&s), "1/1 5/4 7/10");
  CHECK_INT (delete (4, &s), 0);
  CHECK_INT (delete (0, &s), 0);
  CHECK_INT (delete (100, &s), 0);
  CHECK_STR (S (&s), "1/1 5/4 7/10");
  CHECK_INT (delete (7, &s), 010);
  CHECK_STR (S (&s), "1/1 5/4");
  CHECK_INT (delete (1, &s), 01);
  CHECK_INT (delete (5, &s), 04);
  CHECK_INT (s.nelem, 0);
  CHECK_INT (delete (5, &s), 0);
  free (s.elems);
}

TEST (replace_substitutes_constrained_follow)
{
  position_set dst = mkset (3, 1, 0777u, 4, 0444u, 6, 0777u);
  position_set add = mkset (2, 2, 0777u, 6, 0070u);
  position_set tmp;
  alloc_position_set (&tmp, 1);
  /* Position 4 (constraint 0444) is replaced by ADD with 0444 & 0707.  */
  replace (&dst, 4, &add, 0707, &tmp);
  CHECK_STR (S (&dst), "1/777 2/404 6/777");
  /* Absent position: nothing happens.  */
  replace (&dst, 3, &add, 0777, &tmp);
  CHECK_STR (S (&dst), "1/777 2/404 6/777");
  /* Constraint masks to zero: the position is removed, nothing added.  */
  replace (&dst, 2, &add, 0070, &tmp);
  CHECK_STR (S (&dst), "1/777 6/777");
  free (dst.elems);
  free (add.elems);
  free (tmp.elems);
}

TEST (compare_orders_by_index_only)
{
  position a = P (3, 0777), b = P (5, 0), c = P (3, 0);
  CHECK (compare (&a, &b) < 0);
  CHECK (compare (&b, &a) > 0);
  CHECK_INT (compare (&a, &c), 0);
  CHECK_INT (compare (&a, &a), 0);
  position big = P (PTRDIFF_MAX, 0), small = P (0, 0);
  CHECK_INT (compare (&big, &small), 1);
  CHECK_INT (compare (&small, &big), -1);
  position arr[] = { P (9, 1), P (2, 2), P (7, 3), P (0, 4) };
  qsort (arr, 4, sizeof *arr, compare);
  CHECK_INT (arr[0].index, 0);
  CHECK_INT (arr[1].index, 2);
  CHECK_INT (arr[2].index, 7);
  CHECK_INT (arr[3].index, 9);
  CHECK_INT (arr[3].constraint, 1);
}

/* Bytes glibc's malloc has handed out and not yet had back.  Freed
   chunks that go to the thread cache still count as in use, so the
   arrays below are bigger than the largest tcache size (1032 bytes).  */
static size_t
in_use (void)
{
  return mallinfo2 ().uordblks;
}

static position_set
big_set (int n, int first)
{
  position_set s;
  alloc_position_set (&s, n);
  for (int i = 0; i < n; i++)
    append (P (first + 2 * i, 1), &s);
  return s;
}

TEST (copy_and_merge_constrained_free_the_array_they_replace)
{
  /* When the destination is too small, the old array is freed before the
     new one is allocated: after freeing the result, less memory is in use
     than before the call (the old array is gone too).  */
  position_set a = big_set (400, 0);
  position_set b;
  alloc_position_set (&b, 100);
  size_t before = in_use ();
  copy (&a, &b);
  CHECK_INT (b.nelem, 400);
  free (b.elems);
  CHECK (in_use () + 100 * sizeof (position) <= before);

  position_set s1 = big_set (300, 0);
  position_set s2 = big_set (300, 1);
  position_set m;
  alloc_position_set (&m, 100);
  before = in_use ();
  merge_constrained (&s1, &s2, -1, &m);
  CHECK_INT (m.nelem, 600);
  for (int i = 0; i < 600; i++)
    CHECK_INT (m.elems[i].index, i);
  free (m.elems);
  CHECK (in_use () + 100 * sizeof (position) <= before);
  free (a.elems);
  free (s1.elems);
  free (s2.elems);
}
