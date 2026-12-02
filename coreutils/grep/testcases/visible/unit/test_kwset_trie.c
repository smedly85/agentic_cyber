/* src/kwset.c: building and preparing a keyword set.  kwsalloc, kwsincr (the
   AVL tree of edges, every rotation), kwswords, enqueue, treefails, treedelta,
   hasevery, treenext, kwsprep (Boyer-Moore versus Aho-Corasick, the delta,
   shift, gc1/gc1help/gc2 tables, translation), kwsfree, U and tr.  */
#include "kwset.c"
#include "unit.h"
#include "test_matchers_util.h"
#include <malloc.h>

SIGNATURE (U, unsigned char, char);
SIGNATURE (tr, char, const char *, char);
SIGNATURE (kwsalloc, kwset_t, const char *);
SIGNATURE (kwsincr, void, kwset_t, const char *, idx_t);
SIGNATURE (kwswords, idx_t, kwset_t);
SIGNATURE (enqueue, void, struct tree *, struct trie **);
SIGNATURE (treefails, void, const struct tree *, const struct trie *, struct trie *,
           bool);
SIGNATURE (treedelta, void, const struct tree *, idx_t, unsigned char *);
SIGNATURE (hasevery, bool, const struct tree *, const struct tree *);
SIGNATURE (treenext, void, const struct tree *, struct trie **);
SIGNATURE (kwsprep, void, kwset_t);
SIGNATURE (kwsfree, void, kwset_t);

/* ---- helpers ---- */

static char upcase[NCHAR];
static char const *
upcase_trans (void)
{
  for (int i = 0; i < NCHAR; i++)
    upcase[i] = 'a' <= i && i <= 'z' ? i - 32 : i;
  return upcase;
}

/* The child of TRIE along LABEL, or null.  */
static struct trie *
child (struct trie const *trie, unsigned char label)
{
  for (struct tree *t = trie->links; t; t = label < t->label ? t->llink : t->rlink)
    if (t->label == label)
      return t->trie;
  return NULL;
}

/* The trie node reached from the root by the LEN bytes of S, or null.  */
static struct trie *
walk (kwset_t kws, char const *s, idx_t len)
{
  struct trie *t = kws->trie;
  for (idx_t i = 0; t && i < len; i++)
    t = child (t, U (s[i]));
  return t;
}

/* Check the AVL invariants of TREE: every balance field equals
   height(right) - height(left) and lies in [-1, 1].  Return the height;
   append the labels in order to LABELS[*N].  */
static int
check_avl (struct tree const *tree, int *n, unsigned char *labels)
{
  if (!tree)
    return 0;
  int hl = check_avl (tree->llink, n, labels);
  labels[(*n)++] = tree->label;
  int hr = check_avl (tree->rlink, n, labels);
  if (tree->balance != hr - hl)
    UNIT_FAIL ("label %d: balance %d, heights %d/%d", tree->label, tree->balance,
               hl, hr);
  if (tree->balance < -1 || 1 < tree->balance)
    UNIT_FAIL ("label %d: unbalanced (%d)", tree->label, tree->balance);
  return 1 + (hl > hr ? hl : hr);
}

/* Insert the one-byte keywords of ORDER into a fresh set; check the root's
   edge tree is a valid AVL tree with exactly those labels, sorted.  Return
   the root's edge tree height.  */
static int
avl_from (unsigned char const *order, int n)
{
  kwset_t kws = kwsalloc (NULL);
  for (int i = 0; i < n; i++)
    kwsincr (kws, (char const *) &order[i], 1);
  unsigned char labels[NCHAR];
  int count = 0;
  int h = check_avl (kws->trie->links, &count, labels);
  CHECK_INT (count, n);
  for (int i = 1; i < count; i++)
    CHECK (labels[i - 1] < labels[i]);
  CHECK_INT (kwswords (kws), n);
  kwsfree (kws);
  return h;
}

/* ---- U, tr ---- */

TEST (kwset_U_maps_char_to_unsigned)
{
  CHECK_INT (U ('a'), 97);
  CHECK_INT (U ('\0'), 0);
  CHECK_INT (U ((char) 0x80), 0x80);
  CHECK_INT (U ((char) 0xff), 0xff);
  for (int i = 0; i < NCHAR; i++)
    CHECK_INT (U ((char) i), i);
}

TEST (kwset_tr_null_table_is_identity)
{
  for (int i = 0; i < NCHAR; i++)
    CHECK_INT (U (tr (NULL, (char) i)), i);
}

TEST (kwset_tr_uses_table_indexed_by_unsigned_byte)
{
  char t[NCHAR];
  for (int i = 0; i < NCHAR; i++)
    t[i] = (char) (NCHAR - 1 - i);
  CHECK_INT (U (tr (t, 'a')), 255 - 'a');
  /* A negative char must index the table as unsigned, not before it.  */
  CHECK_INT (U (tr (t, (char) 0xff)), 0);
  CHECK_INT (U (tr (t, (char) 0x80)), 0x7f);
}

/* ---- kwsalloc ---- */

TEST (kwset_kwsalloc_initial_state)
{
  kwset_t kws = kwsalloc (NULL);
  CHECK (kws != NULL);
  CHECK_INT (kws->words, 0);
  CHECK (kws->trie != NULL);
  CHECK_INT (kws->trie->accepting, 0);
  CHECK (kws->trie->links == NULL);
  CHECK (kws->trie->parent == NULL);
  CHECK (kws->trie->next == NULL);
  CHECK (kws->trie->fail == NULL);
  CHECK_INT (kws->trie->depth, 0);
  CHECK_INT (kws->trie->shift, 0);
  CHECK_INT (kws->mind, IDX_MAX);
  CHECK (kws->target == NULL);
  CHECK (kws->trans == NULL);
  CHECK (kws->kwsexec == acexec);
  CHECK_INT (kwswords (kws), 0);
  kwsfree (kws);
}

TEST (kwset_kwsalloc_keeps_translation_pointer)
{
  char const *t = upcase_trans ();
  kwset_t kws = kwsalloc (t);
  CHECK (kws->trans == t);
  CHECK (kws->kwsexec == acexec);
  kwsfree (kws);
}

/* ---- kwsincr, kwswords ---- */

TEST (kwset_kwsincr_builds_trie_and_counts_words)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "abc", 3);
  CHECK_INT (kwswords (kws), 1);
  CHECK_INT (kws->mind, 3);
  struct trie *a = walk (kws, "a", 1), *ab = walk (kws, "ab", 2),
    *abc = walk (kws, "abc", 3);
  CHECK (a && ab && abc);
  CHECK_INT (a->depth, 1);
  CHECK_INT (abc->depth, 3);
  CHECK (abc->parent == ab && ab->parent == a && a->parent == kws->trie);
  CHECK_INT (a->accepting, 0);
  CHECK_INT (abc->accepting, 1);          /* 2 * 0 + 1 */

  kwsincr (kws, "ab", 2);                  /* a prefix: no new node */
  CHECK_INT (kwswords (kws), 2);
  CHECK (walk (kws, "ab", 2) == ab);
  CHECK_INT (ab->accepting, 3);           /* 2 * 1 + 1 */
  CHECK_INT (kws->mind, 2);

  kwsincr (kws, "xyzw", 4);                /* longer: mind unchanged */
  CHECK_INT (kwswords (kws), 3);
  CHECK_INT (kws->mind, 2);
  CHECK_INT (walk (kws, "xyzw", 4)->accepting, 5);
  kwsfree (kws);
}

TEST (kwset_kwsincr_duplicate_keeps_first_index)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "dup", 3);
  kwsincr (kws, "other", 5);
  kwsincr (kws, "dup", 3);
  /* The word count includes the duplicate, but the node keeps index 0.  */
  CHECK_INT (kwswords (kws), 3);
  CHECK_INT (walk (kws, "dup", 3)->accepting, 1);
  kwsfree (kws);
}

TEST (kwset_kwsincr_empty_word_accepts_root)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "zz", 2);
  kwsincr (kws, "", 0);
  CHECK_INT (kwswords (kws), 2);
  CHECK_INT (kws->trie->accepting, 3);
  CHECK_INT (kws->mind, 0);
  kwsfree (kws);
}

TEST (kwset_kwsincr_translates_labels)
{
  kwset_t kws = kwsalloc (upcase_trans ());
  kwsincr (kws, "aBc", 3);
  CHECK (walk (kws, "ABC", 3) != NULL);
  CHECK (walk (kws, "a", 1) == NULL);
  kwsincr (kws, "AbC", 3);                 /* same word after translation */
  CHECK_INT (kwswords (kws), 2);
  CHECK_INT (walk (kws, "ABC", 3)->accepting, 1);
  kwsfree (kws);
}

TEST (kwset_kwsincr_reverses_words_for_boyer_moore)
{
  kwset_t kws = kwsalloc (NULL);
  kws->kwsexec = bmexec;
  kwsincr (kws, "abc", 3);
  CHECK (walk (kws, "cba", 3) != NULL);
  CHECK (walk (kws, "abc", 3) == NULL);
  CHECK_INT (walk (kws, "cba", 3)->accepting, 1);
  kwsfree (kws);
}

TEST (kwset_kwsincr_high_bytes_and_nul)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "\0\xff\x80", 3);
  CHECK (walk (kws, "\0\xff\x80", 3) != NULL);
  CHECK_INT (walk (kws, "\0\xff\x80", 3)->accepting, 1);
  kwsfree (kws);
}

/* Each single rotation and double rotation of the AVL insertion.  */
TEST (kwset_kwsincr_avl_left_left_rotation)
{
  unsigned char o[] = { 'c', 'b', 'a' };
  CHECK_INT (avl_from (o, 3), 2);
}

TEST (kwset_kwsincr_avl_right_right_rotation)
{
  unsigned char o[] = { 'a', 'b', 'c' };
  CHECK_INT (avl_from (o, 3), 2);
}

TEST (kwset_kwsincr_avl_left_right_rotation)
{
  unsigned char o[] = { 'c', 'a', 'b' };
  CHECK_INT (avl_from (o, 3), 2);
}

TEST (kwset_kwsincr_avl_right_left_rotation)
{
  unsigned char o[] = { 'a', 'c', 'b' };
  CHECK_INT (avl_from (o, 3), 2);
}

/* Double rotations where the pivot T has balance -1, 0 or +1 (the three
   arms of "l->balance = t->balance != 1 ? 0 : -1" and its mirror), and
   rotations below the root of the edge tree.  */
TEST (kwset_kwsincr_avl_double_rotations_with_unbalanced_pivot)
{
  /* LR, inserting into the pivot's left (t->balance -1) and right (+1).  */
  unsigned char lr1[] = { 50, 30, 70, 20, 40, 35 };
  unsigned char lr2[] = { 50, 30, 70, 20, 40, 45 };
  /* RL, both ways.  */
  unsigned char rl1[] = { 50, 30, 70, 60, 80, 55 };
  unsigned char rl2[] = { 50, 30, 70, 60, 80, 65 };
  CHECK_INT (avl_from (lr1, 6), 3);
  CHECK_INT (avl_from (lr2, 6), 3);
  CHECK_INT (avl_from (rl1, 6), 3);
  CHECK_INT (avl_from (rl2, 6), 3);
  /* A rotation in a subtree (links[depth - 1] is a tree node, not the root
     pointer), on both sides.  */
  unsigned char deep1[] = { 50, 30, 70, 20, 40, 60, 80, 10, 5 };
  unsigned char deep2[] = { 50, 30, 70, 20, 40, 60, 80, 90, 95 };
  CHECK_INT (avl_from (deep1, 9), 4);
  CHECK_INT (avl_from (deep2, 9), 4);
}

TEST (kwset_kwsincr_avl_all_bytes_in_many_orders)
{
  unsigned char o[NCHAR];
  for (int i = 0; i < NCHAR; i++)
    o[i] = i;
  CHECK (avl_from (o, NCHAR) <= 9);        /* ascending */
  for (int i = 0; i < NCHAR; i++)
    o[i] = NCHAR - 1 - i;
  CHECK (avl_from (o, NCHAR) <= 9);        /* descending */
  rng_seed (42);
  for (int round = 0; round < 200; round++)
    {
      for (int i = NCHAR - 1; 0 < i; i--)
        {
          int j = rng_below (i + 1);
          unsigned char t = o[i]; o[i] = o[j]; o[j] = t;
        }
      int n = 1 + rng_below (NCHAR);
      /* An AVL tree of N nodes is at most 1.44 log2 (N + 2) high.  */
      int h = avl_from (o, n);
      CHECK (h <= 12);
    }
}

/* ---- enqueue, treenext, treedelta, hasevery, treefails ---- */

TEST (kwset_enqueue_appends_children_in_tree_order)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "b", 1);
  kwsincr (kws, "a", 1);
  kwsincr (kws, "c", 1);
  struct trie *last = kws->trie;
  kws->trie->next = NULL;
  enqueue (kws->trie->links, &last);
  /* Postorder: left subtree, right subtree, then the node itself.  */
  struct trie *q = kws->trie->next;
  CHECK (q == walk (kws, "a", 1));
  CHECK (q->next == walk (kws, "c", 1));
  CHECK (q->next->next == walk (kws, "b", 1));
  CHECK (last == walk (kws, "b", 1));
  struct trie *before = last;
  enqueue (NULL, &last);                   /* empty tree: no change */
  CHECK (last == before);
  kwsfree (kws);
}

TEST (kwset_treenext_fills_vector_by_label)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "q", 1);
  kwsincr (kws, "\xfe", 1);
  kwsincr (kws, "A", 1);
  struct trie *next[NCHAR];
  memset (next, 0, sizeof next);
  treenext (kws->trie->links, next);
  for (int i = 0; i < NCHAR; i++)
    if (i == 'q' || i == 0xfe || i == 'A')
      CHECK (next[i] == child (kws->trie, i));
    else
      CHECK (next[i] == NULL);
  treenext (NULL, next);                   /* no-op */
  kwsfree (kws);
}

TEST (kwset_treedelta_lowers_only_larger_entries)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "x", 1);
  kwsincr (kws, "y", 1);
  kwsincr (kws, "z", 1);
  unsigned char delta[NCHAR];
  memset (delta, 9, sizeof delta);
  delta['y'] = 2;
  treedelta (kws->trie->links, 5, delta);
  CHECK_INT (delta['x'], 5);
  CHECK_INT (delta['y'], 2);               /* already smaller: kept */
  CHECK_INT (delta['z'], 5);
  CHECK_INT (delta['w'], 9);
  treedelta (kws->trie->links, 5, delta);  /* equal: kept */
  CHECK_INT (delta['x'], 5);
  treedelta (NULL, 0, delta);
  CHECK_INT (delta['x'], 5);
  kwsfree (kws);
}

TEST (kwset_hasevery_subset_tests)
{
  kwset_t a = kwsalloc (NULL), b = kwsalloc (NULL), c = kwsalloc (NULL);
  char const *wa[] = { "d", "b", "f", "a", "c", "e", "g" };
  for (int i = 0; i < 7; i++)
    kwsincr (a, wa[i], 1);
  kwsincr (b, "c", 1); kwsincr (b, "a", 1); kwsincr (b, "g", 1);
  CHECK (hasevery (a->trie->links, b->trie->links));
  CHECK (hasevery (a->trie->links, NULL));
  CHECK (hasevery (NULL, NULL));
  CHECK (!hasevery (NULL, b->trie->links));
  CHECK (!hasevery (b->trie->links, a->trie->links));
  /* Missing label only in B's left subtree, only in its right subtree, and
     only at B's root.  */
  kwsincr (c, "m", 1); kwsincr (c, "a", 1); kwsincr (c, "z", 1);
  kwset_t d = kwsalloc (NULL);
  kwsincr (d, "m", 1); kwsincr (d, "z", 1);
  CHECK (!hasevery (d->trie->links, c->trie->links));       /* 'a' missing */
  kwset_t e = kwsalloc (NULL);
  kwsincr (e, "m", 1); kwsincr (e, "a", 1);
  CHECK (!hasevery (e->trie->links, c->trie->links));       /* 'z' missing */
  kwset_t f = kwsalloc (NULL);
  kwsincr (f, "a", 1); kwsincr (f, "z", 1);
  CHECK (!hasevery (f->trie->links, c->trie->links));       /* 'm' missing */
  CHECK (hasevery (c->trie->links, f->trie->links));
  kwsfree (a), kwsfree (b), kwsfree (c), kwsfree (d), kwsfree (e), kwsfree (f);
}

TEST (kwset_treefails_sets_failure_links_and_marks_accepting)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "abcd", 4);
  kwsincr (kws, "bc", 2);
  kwsincr (kws, "cx", 2);
  kwsprep (kws);                           /* Aho-Corasick */
  CHECK (kws->kwsexec == acexec);
  struct trie *a = walk (kws, "a", 1), *ab = walk (kws, "ab", 2),
    *abc = walk (kws, "abc", 3), *abcd = walk (kws, "abcd", 4),
    *b = walk (kws, "b", 1), *bc = walk (kws, "bc", 2), *c = walk (kws, "c", 1);
  CHECK (a->fail == kws->trie);            /* recourse: the root */
  CHECK (ab->fail == b);
  CHECK (abc->fail == bc);
  CHECK (bc->fail == c);
  CHECK (abcd->fail == kws->trie);
  /* "abc" is not a word, but its failure node "bc" is: marked -1.  */
  CHECK_INT (abc->accepting, -1);
  CHECK_INT (abcd->accepting, 1);
  CHECK_INT (bc->accepting, 3);
  CHECK_INT (ab->accepting, 0);
  kwsfree (kws);
}

TEST (kwset_treefails_direct_calls)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "ab", 2);
  kwsincr (kws, "b", 1);
  struct trie *ab = walk (kws, "ab", 2), *a = walk (kws, "a", 1),
    *b = walk (kws, "b", 1);
  /* A null tree: nothing.  */
  treefails (NULL, kws->trie, kws->trie, false);
  /* Reverse (Boyer-Moore): the failure link is set but nothing is marked.  */
  ab->accepting = 0;
  treefails (a->links, kws->trie, kws->trie, true);
  CHECK (ab->fail == b);
  CHECK_INT (ab->accepting, 0);
  treefails (a->links, kws->trie, kws->trie, false);
  CHECK_INT (ab->accepting, -1);
  /* Already accepting: kept.  */
  ab->accepting = 7;
  treefails (a->links, kws->trie, kws->trie, false);
  CHECK_INT (ab->accepting, 7);
  /* No node in the fail chain has the label: the recourse is used.  */
  struct trie recourse = { 0 };
  treefails (a->links, NULL, &recourse, false);
  CHECK (ab->fail == &recourse);
  kwsfree (kws);
}

/* ---- kwsprep ---- */

TEST (kwset_kwsprep_single_word_uses_boyer_moore)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "hello", 5);
  kwsprep (kws);
  CHECK (kws->kwsexec == bmexec);
  CHECK_INT (kwswords (kws), 1);
  CHECK_INT (kws->mind, 5);
  CHECK (memcmp (kws->target, "hello", 5) == 0);
  /* Delta: distance from each byte's last occurrence (excluding the final
     byte) to the end; the pattern length for absent bytes.  */
  CHECK_INT (kws->delta['o'], 0);
  CHECK_INT (kws->delta['l'], 1);
  CHECK_INT (kws->delta['e'], 3);
  CHECK_INT (kws->delta['h'], 4);
  CHECK_INT (kws->delta['z'], 5);
  CHECK_INT (kws->gc1, 'o');
  CHECK_INT (kws->gc1help, 'o');
  CHECK_INT (kws->gc2, 'l');
  CHECK (kws->shift != NULL);
  for (int i = 0; i < 4; i++)
    CHECK (1 <= kws->shift[i] && kws->shift[i] <= 5);
  kwsfree (kws);
}

TEST (kwset_kwsprep_shift_table_for_periodic_word)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "abab", 4);
  kwsprep (kws);
  CHECK (kws->kwsexec == bmexec);
  /* Good-suffix shifts: after only the final "b" matched (the byte before it
     is not 'a'), the next alignment that could match is a whole 4 away;
     after "ab" or "bab" matched, "abab" can recur 2 further on.  */
  CHECK_INT (kws->shift[0], 4);
  CHECK_INT (kws->shift[1], 2);
  CHECK_INT (kws->shift[2], 2);
  kwsfree (kws);

  kws = kwsalloc (NULL);
  kwsincr (kws, "abcd", 4);
  kwsprep (kws);
  for (int i = 0; i < 3; i++)
    CHECK_INT (kws->shift[i], 4);
  kwsfree (kws);
}

TEST (kwset_kwsprep_one_byte_word_has_no_shift_table)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "x", 1);
  kwsprep (kws);
  CHECK (kws->kwsexec == bmexec);
  CHECK_INT (kws->mind, 1);
  CHECK_INT (kws->target[0], 'x');
  CHECK_INT (kws->gc1, 'x');
  CHECK_INT (kws->delta['x'], 0);
  CHECK_INT (kws->delta['y'], 1);
  kwsfree (kws);
}

TEST (kwset_kwsprep_long_word_delta_saturates)
{
  char w[300];
  memset (w, 'a', sizeof w);
  w[sizeof w - 1] = 'b';
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, w, sizeof w);
  kwsprep (kws);
  CHECK_INT (kws->mind, 300);
  CHECK_INT (kws->delta['z'], UCHAR_MAX);  /* MIN (mind, UCHAR_MAX) */
  CHECK_INT (kws->delta['a'], 1);
  CHECK_INT (kws->delta['b'], 0);
  kwsfree (kws);
}

TEST (kwset_kwsprep_empty_single_word)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "", 0);
  kwsprep (kws);
  CHECK (kws->kwsexec == bmexec);
  CHECK_INT (kws->mind, 0);
  CHECK_INT (kws->gc1, -2);                /* no terminal bytes at all */
  CHECK_INT (kws->gc1help, -1);
  for (int i = 0; i < NCHAR; i++)
    CHECK_INT (kws->delta[i], 0);
  kwsfree (kws);
}

TEST (kwset_kwsprep_multiple_words_use_aho_corasick)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "abc", 3);
  kwsincr (kws, "xbc", 3);
  kwsincr (kws, "q", 1);
  kwsprep (kws);
  CHECK (kws->kwsexec == acexec);
  CHECK (kws->target == NULL);
  CHECK_INT (kws->mind, 1);
  CHECK_INT (kws->gc1, -1);                /* three different first bytes */
  CHECK (kws->next['a'] == walk (kws, "a", 1));
  CHECK (kws->next['x'] == walk (kws, "x", 1));
  CHECK (kws->next['q'] == walk (kws, "q", 1));
  CHECK (kws->next['b'] == NULL);
  /* delta: smallest depth of an edge with that label.  */
  CHECK_INT (kws->delta['a'], 0);
  CHECK_INT (kws->delta['b'], 1);
  CHECK_INT (kws->delta['c'], 1);          /* MIN (mind, ...) = 1 */
  kwsfree (kws);
}

TEST (kwset_kwsprep_gc1_same_first_byte)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "ab", 2);
  kwsincr (kws, "ac", 2);
  kwsprep (kws);
  CHECK (kws->kwsexec == acexec);
  CHECK_INT (kws->gc1, 'a');
  CHECK_INT (kws->gc1help, 'a');
  kwsfree (kws);
}

TEST (kwset_kwsprep_gc1_two_first_bytes_use_gc1help)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "pq", 2);
  kwsincr (kws, "rs", 2);
  kwsprep (kws);
  CHECK_INT (kws->gc1, 'p');
  CHECK_INT (kws->gc1help, 'r');
  kwsfree (kws);
}

TEST (kwset_kwsprep_gc1_with_translation)
{
  /* With a case-folding table, "a" is reached from 'A' and 'a': gc1 is the
     translated byte and gc1help the other one.  */
  kwset_t kws = kwsalloc (upcase_trans ());
  kwsincr (kws, "ax", 2);
  kwsincr (kws, "ay", 2);
  kwsprep (kws);
  CHECK_INT (kws->gc1, 'A');
  CHECK_INT (kws->gc1help, 'a');
  CHECK (kws->next['a'] == kws->next['A']);
  CHECK (kws->next['a'] != NULL);
  /* The delta table is translated too.  */
  CHECK_INT (kws->delta['x'], kws->delta['X']);
  kwsfree (kws);

  /* Three bytes translating to one: no single helper byte.  */
  static char t3[NCHAR];
  for (int i = 0; i < NCHAR; i++)
    t3[i] = i == 'y' || i == 'z' ? 'x' : i;
  kws = kwsalloc (t3);
  kwsincr (kws, "x1", 2);
  kwsincr (kws, "x2", 2);
  kwsprep (kws);
  CHECK_INT (kws->gc1, 'x');
  CHECK_INT (kws->gc1help, -1);
  kwsfree (kws);

  /* Two different translated first bytes: disagreement.  */
  kws = kwsalloc (upcase_trans ());
  kwsincr (kws, "a1", 2);
  kwsincr (kws, "b2", 2);
  kwsprep (kws);
  CHECK_INT (kws->gc1, -1);
  kwsfree (kws);
}

TEST (kwset_kwsprep_boyer_moore_with_translation)
{
  kwset_t kws = kwsalloc (upcase_trans ());
  kwsincr (kws, "aBc", 3);
  kwsprep (kws);
  CHECK (kws->kwsexec == bmexec);
  CHECK (memcmp (kws->target, "ABC", 3) == 0);
  CHECK_INT (kws->gc1, 'C');
  CHECK_INT (kws->gc1help, 'c');
  CHECK_INT (kws->gc2, 'B');
  CHECK_INT (kws->delta['c'], 0);
  CHECK_INT (kws->delta['C'], 0);
  CHECK_INT (kws->delta['b'], 1);
  CHECK_INT (kws->delta['a'], 2);
  CHECK_INT (kws->delta['A'], 2);
  CHECK_INT (kws->delta['q'], 3);
  kwsfree (kws);
}

/* ---- kwsfree ---- */

TEST (kwset_kwsfree_releases_everything)
{
  /* Warm up malloc's arenas, then check a build/prep/free cycle returns
     every byte it allocated.  */
  for (int round = 0; round < 2; round++)
    {
      kwset_t kws = kwsalloc (NULL);
      kwsincr (kws, "warm", 4);
      kwsprep (kws);
      kwsfree (kws);
    }
  struct mallinfo2 before = mallinfo2 ();
  for (int round = 0; round < 50; round++)
    {
      kwset_t kws = kwsalloc (round & 1 ? upcase_trans () : NULL);
      char w[64];
      for (int i = 0; i < 1 + round % 7; i++)
        {
          snprintf (w, sizeof w, "word%d-%d", round, i);
          kwsincr (kws, w, strlen (w));
        }
      kwsprep (kws);
      kwsfree (kws);
    }
  struct mallinfo2 after = mallinfo2 ();
  CHECK_INT (after.uordblks, before.uordblks);
}
