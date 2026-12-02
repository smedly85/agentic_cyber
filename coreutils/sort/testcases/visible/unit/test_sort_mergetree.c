/* sort.c internal sort: mergelines and sequential_sort (single thread), and
   the threaded merge tree: merge_tree_init / merge_tree_destroy / init_node
   (node layout), compare_nodes (queue priority), lock_node / unlock_node,
   queue_init / queue_insert / queue_pop / queue_destroy, mergelines_node
   (per-level merge budget, exhausted sides, output at the root),
   queue_check_insert / queue_check_insert_parent, merge_loop,
   sortlines_thread and sortlines (one thread, a subthread per half once a
   node has SUBTHREAD_LINES_HEURISTIC lines, -u).  Line arrays are in sort's
   reverse layout (see test_merge_util.h).  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_merge_util.h"

SIGNATURE (mergelines, void, struct line *restrict, size_t, struct line const *restrict);
SIGNATURE (sequential_sort, void, struct line *restrict, size_t, struct line *restrict, bool);
SIGNATURE (merge_tree_init, struct merge_node *, size_t, size_t, struct line *);
SIGNATURE (merge_tree_destroy, void, size_t, struct merge_node *);
SIGNATURE (init_node, struct merge_node *, struct merge_node *restrict, struct merge_node *restrict,
           struct line *, size_t, size_t, bool);
SIGNATURE (compare_nodes, int, void const *, void const *);
SIGNATURE (lock_node, void, struct merge_node *);
SIGNATURE (unlock_node, void, struct merge_node *);
SIGNATURE (queue_destroy, void, struct merge_node_queue *);
SIGNATURE (queue_init, void, struct merge_node_queue *, size_t);
SIGNATURE (queue_insert, void, struct merge_node_queue *, struct merge_node *);
SIGNATURE (queue_pop, struct merge_node *, struct merge_node_queue *);
SIGNATURE (mergelines_node, void, struct merge_node *restrict, size_t, FILE *, char const *);
SIGNATURE (queue_check_insert, void, struct merge_node_queue *, struct merge_node *);
SIGNATURE (queue_check_insert_parent, void, struct merge_node_queue *, struct merge_node *);
SIGNATURE (merge_loop, void, struct merge_node_queue *, size_t, FILE *, char const *);
SIGNATURE (sortlines_thread, void *, void *);
SIGNATURE (sortlines, void, struct line *restrict, size_t, size_t, struct merge_node *,
           struct merge_node_queue *, FILE *, char const *);

/* heap.c's struct heap, mirrored to inspect the queue's heap.  */
struct heap_view { void **array; idx_t capacity; idx_t count; int (*compare) (void const *, void const *); };
#define HEAP(q) ((struct heap_view *) (q)->priority_queue)

/* ---- mergelines ---- */

/* T's array holds NLINES slots; LO's sorted half is put in LOBUF and the
   hi half (nlines - nlines/2 lines) in the bottom of T.  */
static struct line *
setup_merge (char const *const *lo, char const *const *hi, size_t nlines,
             struct line **plo)
{
  size_t nlo = nlines / 2, nhi = nlines - nlo;
  struct line *lo_end = mk_lines (lo, nlo, 0);
  struct line *hi_end = mk_lines (hi, nhi, 0);
  /* The hi half sits at the bottom of T's NLINES slots.  */
  struct line *t = (struct line *) calloc (nlines, sizeof *t) + nlines;
  for (size_t i = 0; i < nhi; i++)
    t[-(ptrdiff_t) nlo - 1 - (ptrdiff_t) i] = hi_end[-1 - (ptrdiff_t) i];
  *plo = lo_end;
  return t;
}

TEST (mergelines_lo_exhausted_first_leaves_hi_in_place)
{
  char const *lo[] = { "a", "c" }, *hi[] = { "b", "d" };
  struct line *lop, *t = setup_merge (lo, hi, 4, &lop);
  mergelines (t, 4, lop);
  CHECK_STR (rev_join (t, 4, ','), "a,b,c,d,");
}

TEST (mergelines_hi_exhausted_first_copies_rest_of_lo)
{
  char const *lo[] = { "c", "d" }, *hi[] = { "a", "b" };
  struct line *lop, *t = setup_merge (lo, hi, 4, &lop);
  mergelines (t, 4, lop);
  CHECK_STR (rev_join (t, 4, ','), "a,b,c,d,");
}

TEST (mergelines_odd_count_more_in_hi)
{
  char const *lo[] = { "m" }, *hi[] = { "a", "z" };
  struct line *lop, *t = setup_merge (lo, hi, 3, &lop);
  mergelines (t, 3, lop);
  CHECK_STR (rev_join (t, 3, ','), "a,m,z,");
}

TEST (mergelines_ties_take_lo_first)
{
  /* With -s and a key, equal keys keep input order: LO (earlier) first.  */
  stable = true;
  mu_add_key (SIZE_MAX, 0);
  char const *lo[] = { "x 1", "y 1" }, *hi[] = { "x 0", "y 0" };
  struct line *lop, *t = setup_merge (lo, hi, 4, &lop);
  mergelines (t, 4, lop);
  CHECK_STR (rev_join (t, 4, ','), "x 1,x 0,y 1,y 0,");
}

/* ---- sequential_sort ---- */

TEST (sequential_sort_two_in_place_no_swap)
{
  char const *s[] = { "a", "b" };
  struct line *end = mk_lines (s, 2, 2);
  char *t0 = end[-1].text;
  sequential_sort (end, 2, end - 2, false);
  CHECK_STR (rev_join (end, 2, ','), "a,b,");
  CHECK (end[-1].text == t0);
}

TEST (sequential_sort_two_in_place_swap)
{
  char const *s[] = { "b", "a" };
  struct line *end = mk_lines (s, 2, 1);
  sequential_sort (end, 2, end - 2, false);   /* temp: one slot used */
  CHECK_STR (rev_join (end, 2, ','), "a,b,");
}

TEST (sequential_sort_two_to_temp)
{
  char const *s[] = { "b", "a" };
  struct line *end = mk_lines (s, 2, 2);
  struct line *temp = end - 2;
  sequential_sort (end, 2, temp, true);
  CHECK_STR (rev_join (temp, 2, ','), "a,b,");
  CHECK_STR (rev_join (end, 2, ','), "b,a,");  /* input untouched */
  char const *u[] = { "a", "b" };
  end = mk_lines (u, 2, 2);
  sequential_sort (end, 2, end - 2, true);
  CHECK_STR (rev_join (end - 2, 2, ','), "a,b,");
}

TEST (sequential_sort_three_in_place_and_to_temp)
{
  /* nlines 3: the lo half is a single line (copied to TEMP in place).  */
  char const *s[] = { "c", "a", "b" };
  struct line *end = mk_lines (s, 3, 3);
  sequential_sort (end, 3, end - 3, false);
  CHECK_STR (rev_join (end, 3, ','), "a,b,c,");
  end = mk_lines (s, 3, 3);
  sequential_sort (end, 3, end - 3, true);
  CHECK_STR (rev_join (end - 3, 3, ','), "a,b,c,");
}

static int
cmp_cstr (void const *a, void const *b)
{
  return strcmp (*(char const *const *) a, *(char const *const *) b);
}

TEST (sequential_sort_random_sizes_both_modes)
{
  char buf[64][8];
  char const *s[64], *sorted[64];
  mu_rng = 7;
  for (size_t n = 2; n <= 64; n++)
    for (int to_temp = 0; to_temp <= 1; to_temp++)
      {
        for (size_t i = 0; i < n; i++)
          {
            snprintf (buf[i], sizeof buf[i], "%03llu", mu_next () % 200);
            s[i] = sorted[i] = buf[i];
          }
        qsort (sorted, n, sizeof *sorted, cmp_cstr);
        char want[64 * 8] = "";
        for (size_t i = 0; i < n; i++)
          strcat (strcat (want, sorted[i]), ",");
        /* In place, TEMP needs n/2 slots; to TEMP, n slots.  */
        struct line *end = mk_lines (s, n, n);
        sequential_sort (end, n, end - n, to_temp);
        CHECK_STR (rev_join (to_temp ? end - n : end, n, ','), want);
      }
}

TEST (sequential_sort_reverse)
{
  reverse = true;
  char const *s[] = { "b", "d", "a", "c", "e" };
  struct line *end = mk_lines (s, 5, 5);
  sequential_sort (end, 5, end - 5, false);
  CHECK_STR (rev_join (end, 5, ','), "e,d,c,b,a,");
}

TEST (sequential_sort_stable_with_key)
{
  stable = true;
  mu_add_key (SIZE_MAX, 0);             /* -s -k1,1 */
  char const *s[] = { "b 1", "a 1", "b 2", "a 2", "b 3", "a 3", "b 0" };
  struct line *end = mk_lines (s, 7, 7);
  sequential_sort (end, 7, end - 7, false);
  CHECK_STR (rev_join (end, 7, ','), "a 1,a 2,a 3,b 1,b 2,b 3,b 0,");
}

/* ---- merge_tree_init / init_node / merge_tree_destroy ---- */

TEST (merge_tree_init_one_thread)
{
  struct line dest[1];
  struct line *d = dest + 1;
  struct merge_node *t = merge_tree_init (1, 101, d);
  struct merge_node *root = &t[0], *n = &t[1];
  CHECK (root->lo == NULL && root->hi == NULL && root->end_lo == NULL && root->end_hi == NULL);
  CHECK (root->dest == NULL && root->parent == NULL);
  CHECK_INT (root->nlo, 101);
  CHECK_INT (root->nhi, 101);
  CHECK_INT (root->level, MERGE_END);
  CHECK (!root->queued);
  CHECK (n->parent == root);
  CHECK_INT (n->level, MERGE_ROOT);
  CHECK_INT (n->nlo, 50);
  CHECK_INT (n->nhi, 51);
  CHECK (n->lo == d - 101 && n->end_lo == n->lo);
  CHECK (n->hi == d - 101 - 50 && n->end_hi == n->hi);
  CHECK (n->dest == &root->end_hi);
  CHECK (n->lo_child == NULL && n->hi_child == NULL);
  CHECK (!n->queued);
  CHECK_INT (pthread_mutex_trylock (&n->lock), 0);   /* initialised, unlocked */
  CHECK_INT (pthread_mutex_trylock (&root->lock), 0);
  pthread_mutex_unlock (&n->lock);
  pthread_mutex_unlock (&root->lock);
  merge_tree_destroy (1, t);
}

TEST (merge_tree_init_four_threads_layout)
{
  struct line *d = (struct line *) 0 + 1000;   /* only pointer arithmetic */
  struct merge_node *t = merge_tree_init (4, 100, d);
  struct merge_node *n1 = &t[1];
  CHECK (n1->lo_child == &t[2] && n1->hi_child == &t[5]);
  CHECK (t[2].lo_child == &t[3] && t[2].hi_child == &t[4]);
  CHECK (t[5].lo_child == &t[6] && t[5].hi_child == &t[7]);
  for (int i = 3; i <= 7; i++)
    if (i != 5)
      CHECK (t[i].lo_child == NULL && t[i].hi_child == NULL);
  int levels[8] = { 0, 1, 2, 3, 3, 2, 3, 3 };
  size_t nlo[8] = { 100, 50, 25, 12, 12, 25, 12, 12 };
  size_t nhi[8] = { 100, 50, 25, 13, 13, 25, 13, 13 };
  for (int i = 0; i < 8; i++)
    {
      CHECK_INT (t[i].level, levels[i]);
      CHECK_INT (t[i].nlo, nlo[i]);
      CHECK_INT (t[i].nhi, nhi[i]);
      CHECK (!t[i].queued);
    }
  CHECK (t[2].parent == n1 && t[5].parent == n1);
  CHECK (t[3].parent == &t[2] && t[4].parent == &t[2]);
  CHECK (t[2].dest == &n1->end_lo && t[5].dest == &n1->end_hi);
  CHECK (t[3].dest == &t[2].end_lo && t[4].dest == &t[2].end_hi);
  /* A child's lines start TOTAL_LINES below the destination it was given:
     the parent's LO (lo child) or HI (hi child).  */
  CHECK (n1->lo == d - 100 && n1->hi == d - 150);
  CHECK (t[2].lo == n1->lo - 100 && t[2].hi == t[2].lo - 25);
  CHECK (t[5].lo == n1->hi - 100 && t[5].hi == t[5].lo - 25);
  CHECK (t[3].lo == t[2].lo - 100 && t[3].hi == t[3].lo - 12);
  CHECK (t[4].lo == t[2].hi - 100);
  CHECK (t[6].lo == t[5].lo - 100 && t[7].lo == t[5].hi - 100);
  merge_tree_destroy (4, t);
}

TEST (merge_tree_init_three_threads_uneven)
{
  /* 3 threads: the lo child gets 1 (a leaf), the hi child 2 (two leaves);
     2 * 3 nodes are allocated and exactly that many are used.  */
  struct line *d = (struct line *) 0 + 100;
  struct merge_node *t = merge_tree_init (3, 9, d);
  CHECK (t[1].lo_child == &t[2] && t[1].hi_child == &t[3]);
  CHECK (t[2].lo_child == NULL);
  CHECK (t[3].lo_child == &t[4] && t[3].hi_child == &t[5]);
  CHECK_INT (t[1].nlo, 4);
  CHECK_INT (t[1].nhi, 5);
  CHECK_INT (t[2].nlo, 2);
  CHECK_INT (t[2].nhi, 2);
  CHECK_INT (t[3].nlo, 2);
  CHECK_INT (t[3].nhi, 3);
  CHECK_INT (t[5].nlo, 1);
  CHECK_INT (t[5].nhi, 2);
  CHECK_INT (t[5].level, 3);
  merge_tree_destroy (3, t);
}

TEST (init_node_returns_next_free_node)
{
  struct merge_node pool[8], parent;
  memset (&parent, 0, sizeof parent);
  parent.nlo = 10;
  parent.nhi = 7;
  parent.level = 4;
  struct line *d = (struct line *) 0 + 100;
  CHECK (init_node (&parent, pool, d, 1, 30, true) == pool + 1);
  CHECK_INT (pool[0].nlo, 5);
  CHECK_INT (pool[0].nhi, 5);
  CHECK_INT (pool[0].level, 5);
  CHECK (pool[0].dest == &parent.end_lo);
  CHECK (pool[0].lo == d - 30 && pool[0].hi == d - 35);
  CHECK (init_node (&parent, pool, d, 1, 30, false) == pool + 1);
  CHECK_INT (pool[0].nlo, 3);           /* hi child: parent->nhi = 7 */
  CHECK_INT (pool[0].nhi, 4);
  CHECK (pool[0].dest == &parent.end_hi);
  CHECK (init_node (&parent, pool, d, 2, 30, false) == pool + 3);
  CHECK (init_node (&parent, pool, d, 4, 30, true) == pool + 7);
  CHECK (init_node (&parent, pool, d, 3, 30, true) == pool + 5);
}

TEST (merge_tree_destroy_many_threads)
{
  /* All 2 * NTHREADS mutexes are destroyed and the array freed, including
     the unused trailing node.  */
  for (size_t n = 1; n <= 9; n++)
    {
      struct merge_node *t = merge_tree_init (n, 1000, (struct line *) 0 + 5000);
      merge_tree_destroy (n, t);
    }
}

/* ---- compare_nodes ---- */

TEST (compare_nodes_lower_level_first_then_fewer_lines)
{
  struct merge_node a, b;
  memset (&a, 0, sizeof a);
  memset (&b, 0, sizeof b);
  a.level = 1; b.level = 2;
  a.nlo = 100; b.nlo = 1;
  CHECK_INT (compare_nodes (&a, &b), 1);
  CHECK_INT (compare_nodes (&b, &a), 0);
  b.level = 1;
  a.nlo = 3; a.nhi = 4;                 /* 7 lines */
  b.nlo = 5; b.nhi = 5;                 /* 10 lines */
  CHECK_INT (compare_nodes (&a, &b), 1);
  CHECK_INT (compare_nodes (&b, &a), 0);
  b.nlo = 3; b.nhi = 4;
  CHECK_INT (compare_nodes (&a, &b), 0);
}

/* ---- lock_node / unlock_node ---- */

TEST (lock_node_and_unlock_node)
{
  struct merge_node n;
  pthread_mutex_init (&n.lock, NULL);
  lock_node (&n);
  CHECK_INT (pthread_mutex_trylock (&n.lock), EBUSY);
  unlock_node (&n);
  CHECK_INT (pthread_mutex_trylock (&n.lock), 0);
  pthread_mutex_unlock (&n.lock);
}

static struct merge_node lock_shared;
static int lock_counter;
static void *
lock_worker (void *arg)
{
  for (int i = 0; i < 100000; i++)
    {
      lock_node (&lock_shared);
      lock_counter++;
      unlock_node (&lock_shared);
    }
  return arg;
}

TEST (lock_node_excludes_other_threads)
{
  pthread_mutex_init (&lock_shared.lock, NULL);
  pthread_t th[4];
  for (int i = 0; i < 4; i++)
    pthread_create (&th[i], NULL, lock_worker, NULL);
  for (int i = 0; i < 4; i++)
    pthread_join (th[i], NULL);
  CHECK_INT (lock_counter, 400000);
}

/* ---- queue_init / queue_insert / queue_pop / queue_destroy ---- */

TEST (queue_init_reserves_two_per_thread)
{
  struct merge_node_queue q;
  queue_init (&q, 5);
  CHECK_INT (HEAP (&q)->capacity, 10);
  CHECK_INT (HEAP (&q)->count, 0);
  CHECK (HEAP (&q)->compare == compare_nodes);
  CHECK_INT (pthread_mutex_trylock (&q.mutex), 0);
  pthread_mutex_unlock (&q.mutex);
  queue_destroy (&q);
}

static struct merge_node *
node_at (struct merge_node *n, unsigned level, size_t nlo, size_t nhi)
{
  memset (n, 0, sizeof *n);
  n->level = level;
  n->nlo = nlo;
  n->nhi = nhi;
  pthread_mutex_init (&n->lock, NULL);
  return n;
}

TEST (queue_insert_marks_queued_and_pop_locks)
{
  struct merge_node_queue q;
  struct merge_node n;
  queue_init (&q, 1);
  node_at (&n, 1, 2, 2);
  queue_insert (&q, &n);
  CHECK (n.queued);
  CHECK_INT (HEAP (&q)->count, 1);
  CHECK_INT (pthread_mutex_trylock (&q.mutex), 0);   /* queue lock released */
  pthread_mutex_unlock (&q.mutex);
  CHECK (queue_pop (&q) == &n);
  CHECK (!n.queued);
  CHECK_INT (pthread_mutex_trylock (&n.lock), EBUSY); /* returned locked */
  unlock_node (&n);
  CHECK_INT (HEAP (&q)->count, 0);
  queue_destroy (&q);
}

TEST (queue_pop_priority_order)
{
  struct merge_node_queue q;
  struct merge_node n[5];
  queue_init (&q, 1);                   /* grows past its reservation */
  queue_insert (&q, node_at (&n[0], 3, 1, 1));
  queue_insert (&q, node_at (&n[1], 1, 50, 50));
  queue_insert (&q, node_at (&n[2], 2, 10, 10));
  queue_insert (&q, node_at (&n[3], 2, 1, 2));
  queue_insert (&q, node_at (&n[4], 0, 9, 9));
  struct merge_node *want[5] = { &n[4], &n[1], &n[3], &n[2], &n[0] };
  for (int i = 0; i < 5; i++)
    {
      struct merge_node *p = queue_pop (&q);
      CHECK (p == want[i]);
      unlock_node (p);
    }
  queue_destroy (&q);
}

static struct merge_node_queue delayed_q;
static struct merge_node delayed_n;
static void *
delayed_insert (void *arg)
{
  usleep (100000);
  queue_insert (&delayed_q, &delayed_n);
  return arg;
}

TEST (queue_pop_waits_for_insert)
{
  queue_init (&delayed_q, 2);
  node_at (&delayed_n, 1, 1, 1);
  pthread_t th;
  pthread_create (&th, NULL, delayed_insert, NULL);
  CHECK (queue_pop (&delayed_q) == &delayed_n);   /* blocks until inserted */
  pthread_join (th, NULL);
  CHECK (!delayed_n.queued);
  unlock_node (&delayed_n);
  queue_destroy (&delayed_q);
}

TEST (queue_destroy_after_use)
{
  struct merge_node_queue q;
  struct merge_node n;
  queue_init (&q, 3);
  queue_insert (&q, node_at (&n, 1, 1, 1));
  queue_destroy (&q);                   /* items need not be popped */
}

/* ---- mergelines_node ---- */

/* A node with sorted halves LO and HI available (all of each), NLO_TOTAL and
   NHI_TOTAL lines expected in all, merging into a fresh destination.  */
static struct line *dest_ptr;
static struct line *dest_end;
static void
setup_node (struct merge_node *n, unsigned level,
            char const *const *lo, size_t nlo_avail, size_t nlo_total,
            char const *const *hi, size_t nhi_avail, size_t nhi_total)
{
  memset (n, 0, sizeof *n);
  n->level = level;
  n->lo = mk_lines (lo, nlo_avail, 0);
  n->end_lo = n->lo - nlo_avail;
  n->hi = mk_lines (hi, nhi_avail, 0);
  n->end_hi = n->hi - nhi_avail;
  n->nlo = nlo_total;
  n->nhi = nhi_total;
  dest_end = (struct line *) calloc (32, sizeof (struct line)) + 32;
  dest_ptr = dest_end;
  n->dest = &dest_ptr;
  pthread_mutex_init (&n->lock, NULL);
}

TEST (mergelines_node_inner_budget_one_line_per_call)
{
  /* MAX_MERGE (4, 2) = (4 >> 6) + 1 = 1 line per call.  */
  struct merge_node n;
  char const *lo[] = { "a", "c" }, *hi[] = { "b", "d" };
  setup_node (&n, 2, lo, 2, 2, hi, 2, 2);
  mergelines_node (&n, 4, NULL, NULL);
  CHECK_INT (dest_end - dest_ptr, 1);
  CHECK_INT (n.nlo, 1);
  CHECK_INT (n.nhi, 2);
  mergelines_node (&n, 4, NULL, NULL);
  mergelines_node (&n, 4, NULL, NULL);
  CHECK_INT (n.nlo, 0);
  CHECK_INT (n.nhi, 1);
  CHECK_STR (rev_join (dest_end, 3, ','), "a,b,c,");
  /* LO is now exhausted: the rest of HI is copied.  */
  mergelines_node (&n, 4, NULL, NULL);
  CHECK_INT (n.nhi, 0);
  CHECK_STR (rev_join (dest_end, 4, ','), "a,b,c,d,");
  CHECK (*n.dest == dest_end - 4);
}

TEST (mergelines_node_lo_exhausted_copies_hi)
{
  struct merge_node n;
  char const *lo[] = { "a" }, *hi[] = { "b", "c" };
  setup_node (&n, 2, lo, 1, 1, hi, 2, 2);
  mergelines_node (&n, 1024, NULL, NULL);   /* budget 17 */
  CHECK_STR (rev_join (dest_end, 3, ','), "a,b,c,");
  CHECK_INT (n.nlo, 0);
  CHECK_INT (n.nhi, 0);
  CHECK (n.lo == n.end_lo && n.hi == n.end_hi);
}

TEST (mergelines_node_hi_exhausted_copies_lo)
{
  struct merge_node n;
  char const *lo[] = { "b", "c" }, *hi[] = { "a" };
  setup_node (&n, 3, lo, 2, 2, hi, 1, 1);
  mergelines_node (&n, 1024, NULL, NULL);   /* MAX_MERGE (1024, 3) = 5 */
  CHECK_STR (rev_join (dest_end, 3, ','), "a,b,c,");
  CHECK_INT (n.nlo, 0);
  CHECK_INT (n.nhi, 0);
}

TEST (mergelines_node_budget_limits_copying_the_rest)
{
  /* MAX_MERGE (64, 2) = 2: one merged line, then one copied line.  */
  struct merge_node n;
  char const *lo[] = { "a" }, *hi[] = { "b", "c", "d" };
  setup_node (&n, 2, lo, 1, 1, hi, 3, 3);
  mergelines_node (&n, 64, NULL, NULL);
  CHECK_INT (dest_end - dest_ptr, 2);
  CHECK_STR (rev_join (dest_end, 2, ','), "a,b,");
  CHECK_INT (n.nhi, 2);
  char const *lo2[] = { "b", "c", "d" }, *hi2[] = { "a" };
  setup_node (&n, 2, lo2, 3, 3, hi2, 1, 1);
  mergelines_node (&n, 64, NULL, NULL);
  CHECK_STR (rev_join (dest_end, 2, ','), "a,b,");
  CHECK_INT (n.nlo, 2);
  CHECK_INT (n.nhi, 0);
}

TEST (mergelines_node_waits_for_pending_lines)
{
  /* LO has 1 line available but 3 expected: after it is merged, HI's lines
     must wait (more LO lines may be smaller).  */
  struct merge_node n;
  char const *lo[] = { "a" }, *hi[] = { "b", "c" };
  setup_node (&n, 2, lo, 1, 3, hi, 2, 2);
  mergelines_node (&n, 1024, NULL, NULL);
  CHECK_INT (dest_end - dest_ptr, 1);
  CHECK_INT (n.nlo, 2);
  CHECK_INT (n.nhi, 2);
  /* Same for HI pending.  */
  char const *lo2[] = { "b", "c" }, *hi2[] = { "a" };
  setup_node (&n, 2, lo2, 2, 2, hi2, 1, 4);
  mergelines_node (&n, 1024, NULL, NULL);
  CHECK_INT (dest_end - dest_ptr, 1);
  CHECK_INT (n.nhi, 3);
}

TEST (mergelines_node_root_writes_output)
{
  struct merge_node n;
  char const *lo[] = { "b", "d" }, *hi[] = { "a", "c", "e" };
  setup_node (&n, MERGE_ROOT, lo, 2, 2, hi, 3, 3);
  FILE *f = fopen ("o", "w");
  mergelines_node (&n, 5, f, "o");      /* MAX_MERGE (5, 1) = 1 */
  fflush (f);
  CHECK_FILE ("o", "a\n");
  mergelines_node (&n, 1024, f, "o");   /* budget 65: the rest */
  fclose (f);
  CHECK_FILE ("o", "a\nb\nc\nd\ne\n");
  CHECK_INT (n.nlo, 0);
  CHECK_INT (n.nhi, 0);
  CHECK (dest_ptr == dest_end);         /* nothing goes to *dest at the root */
}

TEST (mergelines_node_root_lo_rest_and_hi_rest)
{
  struct merge_node n;
  char const *lo[] = { "x", "y" }, *hi[] = { "a" };
  setup_node (&n, MERGE_ROOT, lo, 2, 2, hi, 1, 1);
  FILE *f = fopen ("o", "w");
  mergelines_node (&n, 1024, f, "o");
  fclose (f);
  CHECK_FILE ("o", "a\nx\ny\n");
  char const *lo2[] = { "a" }, *hi2[] = { "x", "y" };
  setup_node (&n, MERGE_ROOT, lo2, 1, 1, hi2, 2, 2);
  f = fopen ("p", "w");
  mergelines_node (&n, 1024, f, "p");
  fclose (f);
  CHECK_FILE ("p", "a\nx\ny\n");
}

TEST (mergelines_node_root_budget_limits_rest)
{
  /* MAX_MERGE (16, 1) = 2.  */
  struct merge_node n;
  char const *lo[] = { "a" }, *hi[] = { "b", "c", "d" };
  setup_node (&n, MERGE_ROOT, lo, 1, 1, hi, 3, 3);
  FILE *f = fopen ("o", "w");
  mergelines_node (&n, 16, f, "o");
  fflush (f);
  CHECK_FILE ("o", "a\nb\n");
  CHECK_INT (n.nhi, 2);
  char const *lo2[] = { "b", "c", "d" }, *hi2[] = { "a" };
  setup_node (&n, MERGE_ROOT, lo2, 3, 3, hi2, 1, 1);
  FILE *g = fopen ("p", "w");
  mergelines_node (&n, 16, g, "p");
  fclose (g);
  CHECK_FILE ("p", "a\nb\n");
  CHECK_INT (n.nlo, 2);
}

TEST (mergelines_node_root_unique)
{
  unique = true;
  struct merge_node n;
  char const *lo[] = { "a", "b", "b" }, *hi[] = { "a", "b", "c" };
  setup_node (&n, MERGE_ROOT, lo, 3, 3, hi, 3, 3);
  FILE *f = fopen ("o", "w");
  mergelines_node (&n, 1024, f, "o");
  fclose (f);
  CHECK_FILE ("o", "a\nb\nc\n");
}

TEST (mergelines_node_root_write_error_dies)
{
  struct merge_node n;
  char const *lo[] = { "a" }, *hi[] = { "b" };
  setup_node (&n, MERGE_ROOT, lo, 1, 1, hi, 1, 1);
  FILE *f = fopen ("/dev/full", "w");
  setvbuf (f, NULL, _IONBF, 0);
  CHECK_EXITS (SORT_FAILURE, (capture (stderr, "err"),
                              mergelines_node (&n, 1024, f, "tmpout")));
  CHECK_FILE ("err", "sort: write failed: tmpout: No space left on device\n");
}

/* ---- queue_check_insert / queue_check_insert_parent ---- */

/* Set N's availability: LO lines available / remaining, likewise HI.  */
static void
avail (struct merge_node *n, struct line *base, size_t lo_av, size_t nlo,
       size_t hi_av, size_t nhi)
{
  n->lo = base + 10;
  n->end_lo = n->lo - lo_av;
  n->hi = base + 20;
  n->end_hi = n->hi - hi_av;
  n->nlo = nlo;
  n->nhi = nhi;
  n->queued = false;
}

TEST (queue_check_insert_truth_table)
{
  struct line base[32];
  struct { size_t lo_av, nlo, hi_av, nhi; bool insert; } t[] = {
    { 1, 1, 1, 1, true },     /* both available */
    { 1, 3, 0, 0, true },     /* LO available, HI finished */
    { 1, 3, 0, 2, false },    /* LO available, HI pending */
    { 0, 0, 2, 2, true },     /* HI available, LO finished */
    { 0, 1, 2, 2, false },    /* HI available, LO pending */
    { 0, 0, 0, 0, false },    /* nothing available */
    { 0, 5, 0, 5, false },
  };
  for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
    {
      struct merge_node_queue q;
      struct merge_node n;
      queue_init (&q, 1);
      node_at (&n, 2, 0, 0);
      avail (&n, base, t[i].lo_av, t[i].nlo, t[i].hi_av, t[i].nhi);
      queue_check_insert (&q, &n);
      if (n.queued != t[i].insert || HEAP (&q)->count != (t[i].insert ? 1 : 0))
        UNIT_FAIL ("row %zu: queued %d, expected %d", i, n.queued, t[i].insert);
      queue_destroy (&q);
    }
}

TEST (queue_check_insert_already_queued_not_reinserted)
{
  struct line base[32];
  struct merge_node_queue q;
  struct merge_node n;
  queue_init (&q, 1);
  node_at (&n, 2, 0, 0);
  avail (&n, base, 1, 1, 1, 1);
  queue_check_insert (&q, &n);
  queue_check_insert (&q, &n);
  CHECK_INT (HEAP (&q)->count, 1);
  queue_destroy (&q);
}

TEST (queue_check_insert_parent_inner_node)
{
  /* Level > MERGE_ROOT: the parent is queued if it can now work, and its
     lock is released again.  */
  struct line base[32];
  struct merge_node_queue q;
  struct merge_node parent, child;
  queue_init (&q, 2);
  node_at (&parent, 1, 0, 0);
  node_at (&child, 2, 0, 0);
  child.parent = &parent;
  avail (&parent, base, 0, 1, 1, 1);    /* parent's LO pending: no */
  queue_check_insert_parent (&q, &child);
  CHECK (!parent.queued);
  avail (&parent, base, 1, 1, 1, 1);
  queue_check_insert_parent (&q, &child);
  CHECK (parent.queued);
  CHECK_INT (pthread_mutex_trylock (&parent.lock), 0);
  pthread_mutex_unlock (&parent.lock);
  queue_destroy (&q);
}

TEST (queue_check_insert_parent_root_finished_queues_end)
{
  struct merge_node_queue q;
  struct merge_node end, root;
  queue_init (&q, 1);
  node_at (&end, MERGE_END, 5, 5);
  node_at (&root, MERGE_ROOT, 0, 1);
  root.parent = &end;
  queue_check_insert_parent (&q, &root);   /* 1 line left: nothing */
  CHECK (!end.queued);
  CHECK_INT (HEAP (&q)->count, 0);
  root.nhi = 0;
  queue_check_insert_parent (&q, &root);
  CHECK (end.queued);
  CHECK (queue_pop (&q) == &end);
  unlock_node (&end);
  queue_destroy (&q);
}

/* ---- merge_loop ---- */

/* Build a one-thread tree over the reverse array END of N lines whose two
   halves are already sorted, as sortlines' leaf does.  */
static struct merge_node *
leaf_tree (struct line *end, size_t n, struct merge_node_queue *q)
{
  queue_init (q, 1);
  struct merge_node *t = merge_tree_init (1, n, end);
  struct merge_node *node = t + 1;
  size_t nlo = node->nlo;
  node->lo = end;
  node->hi = end - nlo;
  node->end_lo = end - nlo;
  node->end_hi = end - n;
  return t;
}

TEST (merge_loop_merges_to_output_and_requeues_end)
{
  char const *s[] = { "b", "d", "f", "a", "c", "e", "g" };   /* halves sorted */
  struct line *end = mk_lines (s, 7, 7);
  struct merge_node_queue q;
  struct merge_node *t = leaf_tree (end, 7, &q);
  queue_insert (&q, t + 1);
  FILE *f = fopen ("o", "w");
  merge_loop (&q, 7, f, "o");
  fclose (f);
  CHECK_FILE ("o", "a\nb\nc\nd\ne\nf\ng\n");
  CHECK_INT (t[1].nlo + t[1].nhi, 0);
  /* The MERGE_END node is put back for other threads to see.  */
  CHECK (t[0].queued);
  CHECK_INT (HEAP (&q)->count, 1);
  CHECK_INT (pthread_mutex_trylock (&t[0].lock), 0);
  pthread_mutex_unlock (&t[0].lock);
  CHECK_INT (pthread_mutex_trylock (&t[1].lock), 0);
  pthread_mutex_unlock (&t[1].lock);
  merge_tree_destroy (1, t);
  queue_destroy (&q);
}

TEST (merge_loop_many_lines_small_budget)
{
  /* With 64 lines the root merges MAX_MERGE (64, 1) = 5 lines per pop, so
     the node is re-queued many times.  */
  char buf[64][4];
  char const *s[64];
  for (int i = 0; i < 32; i++)
    snprintf (buf[i], 4, "%02d", 2 * i);         /* lo half: evens */
  for (int i = 0; i < 32; i++)
    snprintf (buf[32 + i], 4, "%02d", 2 * i + 1); /* hi half: odds */
  for (int i = 0; i < 64; i++)
    s[i] = buf[i];
  struct line *end = mk_lines (s, 64, 64);
  struct merge_node_queue q;
  struct merge_node *t = leaf_tree (end, 64, &q);
  queue_insert (&q, t + 1);
  capture (stdout, "out");
  merge_loop (&q, 64, stdout, NULL);
  fflush (stdout);
  char want[64 * 3 + 1], *w = want;
  for (int i = 0; i < 64; i++)
    w += sprintf (w, "%02d\n", i);
  CHECK_FILE ("out", want);
  merge_tree_destroy (1, t);
  queue_destroy (&q);
}

TEST (merge_loop_end_node_first_returns_immediately)
{
  struct merge_node_queue q;
  struct merge_node end;
  queue_init (&q, 1);
  node_at (&end, MERGE_END, 0, 0);
  queue_insert (&q, &end);
  merge_loop (&q, 0, NULL, NULL);
  CHECK (end.queued);
  queue_destroy (&q);
}

/* ---- sortlines / sortlines_thread ---- */

/* Sort the N strings S with sortlines and NTHREADS threads into file "o",
   the way sort() does (queue, merge tree, lines with temporary room).  */
static void
run_sortlines (char const *const *s, size_t n, size_t nthreads, bool via_thread_fn)
{
  struct line *end = mk_lines (s, n, 3 * n);
  struct merge_node_queue q;
  queue_init (&q, nthreads);
  struct merge_node *t = merge_tree_init (nthreads, n, end);
  FILE *f = fopen ("o", "w");
  if (via_thread_fn)
    {
      struct thread_args args = { end, nthreads, n, t + 1, &q, f, "o" };
      CHECK (sortlines_thread (&args) == NULL);
    }
  else
    sortlines (end, nthreads, n, t + 1, &q, f, "o");
  fclose (f);
  merge_tree_destroy (nthreads, t);
  queue_destroy (&q);
}

TEST (sortlines_one_thread)
{
  char const *s[] = { "q", "w", "e", "r", "t", "y", "u", "i", "o" };
  run_sortlines (s, 9, 1, false);
  CHECK_FILE ("o", "e\ni\no\nq\nr\nt\nu\nw\ny\n");
}

TEST (sortlines_two_lines_and_one_per_half)
{
  char const *s[] = { "b", "a" };
  run_sortlines (s, 2, 1, false);
  CHECK_FILE ("o", "a\nb\n");
  char const *u[] = { "c", "b", "a" };
  run_sortlines (u, 3, 1, false);
  CHECK_FILE ("o", "a\nb\nc\n");
}

TEST (sortlines_several_threads_below_heuristic_stay_single)
{
  /* Fewer than SUBTHREAD_LINES_HEURISTIC lines: no subthread; the node
     sorts both halves itself.  */
  char const *s[] = { "5", "3", "9", "1", "7", "2", "8" };
  run_sortlines (s, 7, 4, false);
  CHECK_FILE ("o", "1\n2\n3\n5\n7\n8\n9\n");
}

TEST (sortlines_thread_wrapper)
{
  char const *s[] = { "z", "x", "y" };
  run_sortlines (s, 3, 1, true);
  CHECK_FILE ("o", "x\ny\nz\n");
}

TEST (sortlines_unique_one_thread)
{
  unique = true;
  char const *s[] = { "b", "a", "b", "c", "a" };
  run_sortlines (s, 5, 1, false);
  CHECK_FILE ("o", "a\nb\nc\n");
}

/* N random 7-digit lines; returns the expected sorted output.  */
static char *
random_strings (char ***pv, size_t n, unsigned long long seed, bool uniq)
{
  mu_rng = seed;
  char **v = malloc (n * sizeof *v), **c = malloc (n * sizeof *c);
  for (size_t i = 0; i < n; i++)
    {
      v[i] = malloc (8);
      snprintf (v[i], 8, "%07llu", mu_next () % (uniq ? 1000 : 10000000));
      c[i] = v[i];
    }
  qsort (c, n, sizeof *c, cmp_cstr);
  char *want = malloc (n * 8 + 1), *w = want;
  for (size_t i = 0; i < n; i++)
    if (!uniq || i == 0 || strcmp (c[i], c[i - 1]) != 0)
      w += sprintf (w, "%s\n", c[i]);
  free (c);
  *pv = v;
  return want;
}

TEST (sortlines_two_threads_above_heuristic)
{
  /* SUBTHREAD_LINES_HEURISTIC (131072) lines or more: the lo half is
     sorted by a new thread while this one sorts the hi half, and both then
     merge through the shared queue.  */
  size_t n = SUBTHREAD_LINES_HEURISTIC + 4321;
  char **v;
  char *want = random_strings (&v, n, 11, false);
  run_sortlines ((char const *const *) v, n, 2, false);
  CHECK_FILE ("o", want);
}

TEST (sortlines_four_threads_two_levels)
{
  /* 2 * SUBTHREAD_LINES_HEURISTIC lines: both halves split again.  */
  size_t n = 2 * SUBTHREAD_LINES_HEURISTIC + 99;
  char **v;
  char *want = random_strings (&v, n, 12, false);
  run_sortlines ((char const *const *) v, n, 4, false);
  CHECK_FILE ("o", want);
}

TEST (sortlines_three_threads_uneven_split)
{
  size_t n = 2 * SUBTHREAD_LINES_HEURISTIC + 5;
  char **v;
  char *want = random_strings (&v, n, 13, false);
  run_sortlines ((char const *const *) v, n, 3, false);
  CHECK_FILE ("o", want);
}

TEST (sortlines_threads_unique)
{
  unique = true;
  size_t n = SUBTHREAD_LINES_HEURISTIC + 10;
  char **v;
  char *want = random_strings (&v, n, 14, true);
  run_sortlines ((char const *const *) v, n, 2, false);
  CHECK_FILE ("o", want);
}

TEST (sortlines_threads_stable_keys)
{
  /* -s -k1,1: equal keys keep their input order across threads.  */
  stable = true;
  mu_add_key (SIZE_MAX, 0);
  size_t n = SUBTHREAD_LINES_HEURISTIC + 1000;
  char **v = malloc (n * sizeof *v);
  for (size_t i = 0; i < n; i++)
    {
      v[i] = malloc (16);
      snprintf (v[i], 16, "%c %07zu", (int) "ba"[i % 2], i);
    }
  run_sortlines ((char const *const *) v, n, 2, false);
  char *got = read_file ("o");
  char *p = got;
  /* all "a" lines (odd i) ascending, then all "b" (even i) ascending */
  for (size_t i = 1; i < n; i += 2)
    {
      char exp[16];
      snprintf (exp, sizeof exp, "a %07zu\n", i);
      if (strncmp (p, exp, 10) != 0)
        UNIT_FAIL ("line for %zu: %.10s", i, p);
      p += 10;
    }
  for (size_t i = 0; i < n; i += 2)
    {
      char exp[16];
      snprintf (exp, sizeof exp, "b %07zu\n", i);
      if (strncmp (p, exp, 10) != 0)
        UNIT_FAIL ("line for %zu: %.10s", i, p);
      p += 10;
    }
  CHECK (*p == '\0');
}

/* ---- additions from independent verification ---- */

TEST (sequential_sort_two_equal_keys_keep_order)
{
  /* -s -k1,1: two lines with equal keys are not swapped, in place or into
     TEMP.  */
  stable = true;
  mu_add_key (SIZE_MAX, 0);
  char const *s[] = { "a 2", "a 1" };
  struct line *end = mk_lines (s, 2, 2);
  sequential_sort (end, 2, end - 2, false);
  CHECK_STR (rev_join (end, 2, ','), "a 2,a 1,");
  end = mk_lines (s, 2, 2);
  sequential_sort (end, 2, end - 2, true);
  CHECK_STR (rev_join (end - 2, 2, ','), "a 2,a 1,");
}

TEST (compare_nodes_counts_both_halves)
{
  /* The size is nlo + nhi of each node: 1 + 10 = 11 lines is not fewer
     than 5 + 5 = 10.  */
  struct merge_node a, b;
  memset (&a, 0, sizeof a);
  memset (&b, 0, sizeof b);
  a.level = b.level = 1;
  a.nlo = 1; a.nhi = 10;
  b.nlo = 5; b.nhi = 5;
  CHECK_INT (compare_nodes (&a, &b), 0);
  CHECK_INT (compare_nodes (&b, &a), 1);
}

TEST (init_node_leaf_children_null_in_dirty_pool)
{
  /* Leaves get null children even if the pool held garbage.  */
  struct merge_node pool[8], parent;
  memset (pool, 0xa5, sizeof pool);
  memset (&parent, 0, sizeof parent);
  parent.nlo = parent.nhi = 9;
  parent.level = 1;
  struct line *d = (struct line *) 0 + 100;
  CHECK (init_node (&parent, pool, d, 1, 18, true) == pool + 1);
  CHECK (pool[0].lo_child == NULL && pool[0].hi_child == NULL);
  CHECK (!pool[0].queued);
  CHECK (pool[0].parent == &parent);
  memset (pool, 0xa5, sizeof pool);
  CHECK (init_node (&parent, pool, d, 2, 18, false) == pool + 3);
  CHECK (pool[0].lo_child == &pool[1] && pool[0].hi_child == &pool[2]);
  for (int i = 1; i <= 2; i++)
    CHECK (pool[i].lo_child == NULL && pool[i].hi_child == NULL
           && !pool[i].queued && pool[i].parent == &pool[0]);
}

TEST (merge_tree_init_dirty_memory)
{
  /* merge_tree_init sets every field it relies on, whatever xmalloc's
     memory held before (a freed block of the same size is reused).  */
  size_t sz = 2 * 4 * sizeof (struct merge_node);
  void *junk = malloc (sz);
  memset (junk, 0xa5, sz);
  free (junk);
  struct line *d = (struct line *) 0 + 1000;
  struct merge_node *t = merge_tree_init (4, 100, d);
  CHECK (t[0].lo == NULL && t[0].hi == NULL && t[0].end_lo == NULL && t[0].end_hi == NULL);
  CHECK (t[0].dest == NULL && t[0].parent == NULL && !t[0].queued);
  for (int i = 1; i <= 7; i++)
    CHECK (!t[i].queued);
  int leaves[4] = { 3, 4, 6, 7 };
  for (int i = 0; i < 4; i++)
    CHECK (t[leaves[i]].lo_child == NULL && t[leaves[i]].hi_child == NULL);
  merge_tree_destroy (4, t);
}

/* Threads that block on the queue's mutex.  */
static struct merge_node_queue blk_q;
static struct merge_node blk_n;
static struct merge_node *volatile blk_popped;
static void *
blk_insert (void *arg)
{
  queue_insert (&blk_q, &blk_n);
  return arg;
}
static void *
blk_pop (void *arg)
{
  blk_popped = queue_pop (&blk_q);
  return arg;
}

TEST (queue_insert_takes_the_queue_lock)
{
  queue_init (&blk_q, 1);
  node_at (&blk_n, 1, 1, 1);
  pthread_mutex_lock (&blk_q.mutex);
  pthread_t th;
  pthread_create (&th, NULL, blk_insert, NULL);
  usleep (100000);
  CHECK (!blk_n.queued);                /* still waiting for the lock */
  CHECK_INT (HEAP (&blk_q)->count, 0);
  pthread_mutex_unlock (&blk_q.mutex);
  pthread_join (th, NULL);
  CHECK (blk_n.queued);
  CHECK_INT (HEAP (&blk_q)->count, 1);
}

TEST (queue_pop_takes_the_queue_lock)
{
  queue_init (&blk_q, 1);
  node_at (&blk_n, 1, 1, 1);
  queue_insert (&blk_q, &blk_n);
  pthread_mutex_lock (&blk_q.mutex);
  pthread_t th;
  pthread_create (&th, NULL, blk_pop, NULL);
  usleep (100000);
  CHECK (blk_popped == NULL);           /* still waiting for the lock */
  CHECK_INT (HEAP (&blk_q)->count, 1);
  pthread_mutex_unlock (&blk_q.mutex);
  pthread_join (th, NULL);
  CHECK (blk_popped == &blk_n);
  CHECK_INT (HEAP (&blk_q)->count, 0);
}

static struct merge_node blk_parent, blk_child;
static void *
blk_check_parent (void *arg)
{
  queue_check_insert_parent (&blk_q, &blk_child);
  return arg;
}

TEST (queue_check_insert_parent_takes_the_parent_lock)
{
  /* An inner node's parent is examined only while its lock is held.  */
  struct line base[32];
  queue_init (&blk_q, 2);
  node_at (&blk_parent, 1, 0, 0);
  node_at (&blk_child, 2, 0, 0);
  blk_child.parent = &blk_parent;
  avail (&blk_parent, base, 1, 1, 1, 1);
  lock_node (&blk_parent);
  pthread_t th;
  pthread_create (&th, NULL, blk_check_parent, NULL);
  usleep (100000);
  CHECK (!blk_parent.queued);
  unlock_node (&blk_parent);
  pthread_join (th, NULL);
  CHECK (blk_parent.queued);
}
