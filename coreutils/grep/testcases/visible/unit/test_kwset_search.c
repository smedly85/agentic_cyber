/* src/kwset.c: searching.  kwsexec, bmexec, bmexec_trans, bm_delta2_search,
   memchr_kwset, acexec and acexec_trans, each checked on hand-made cases and
   against a naive reference over many deterministic pseudo-random keyword sets
   and texts (with and without a translation table, short and long texts, so
   that both the unrolled Boyer-Moore skip loop and its tail run).  */
#include "kwset.c"
#include "unit.h"
#include "test_matchers_util.h"

SIGNATURE (kwsexec, ptrdiff_t, kwset_t, const char *, idx_t, struct kwsmatch *, bool);
SIGNATURE (bmexec, ptrdiff_t, kwset_t, const char *, idx_t, struct kwsmatch *, bool);
SIGNATURE (bmexec_trans, ptrdiff_t, kwset_t, const char *, idx_t);
SIGNATURE (bm_delta2_search, bool, const char **, const char *, const char *, idx_t,
           const char *, char, char, const unsigned char *, kwset_t);
SIGNATURE (memchr_kwset, const char *, const char *, idx_t, kwset_t);
SIGNATURE (acexec, ptrdiff_t, kwset_t, const char *, idx_t, struct kwsmatch *, bool);
SIGNATURE (acexec_trans, ptrdiff_t, kwset_t, const char *, idx_t, struct kwsmatch *,
           bool);

static char upcase[NCHAR];
static char const *
upcase_trans (void)
{
  for (int i = 0; i < NCHAR; i++)
    upcase[i] = 'a' <= i && i <= 'z' ? i - 32 : i;
  return upcase;
}

static kwset_t
build (char const *trans, char const *const *words, int n)
{
  kwset_t kws = kwsalloc (trans);
  for (int i = 0; i < n; i++)
    kwsincr (kws, words[i], strlen (words[i]));
  kwsprep (kws);
  return kws;
}

/* ---- reference ---- */

struct word { char const *s; idx_t len; };

static bool
match_at (char const *trans, char const *text, idx_t size, idx_t at,
          struct word w)
{
  if (size - at < w.len)
    return false;
  for (idx_t i = 0; i < w.len; i++)
    if (tr (trans, text[at + i]) != tr (trans, w.s[i]))
      return false;
  return true;
}

/* Index of the first word equal (after translation) to W.  */
static idx_t
first_index (char const *trans, struct word const *w, int n, int k)
{
  for (int i = 0; i < n; i++)
    if (w[i].len == w[k].len && match_at (trans, w[i].s, w[i].len, 0, w[k]))
      return i;
  abort ();
}

/* Check one kwsexec result against the reference.  With LONGEST: the
   leftmost match, then the longest there.  Without: a match that ends
   first, the longest of those.  */
static void
check_search (kwset_t kws, char const *trans, struct word const *w, int n,
              char const *text, idx_t size, bool longest)
{
  ptrdiff_t best = -1;
  idx_t best_len = 0, best_end = 0;
  int best_k = -1;
  for (idx_t at = 0; at <= size; at++)
    for (int k = 0; k < n; k++)
      if (match_at (trans, text, size, at, w[k]))
        {
          idx_t end = at + w[k].len;
          bool better;
          if (best < 0)
            better = true;
          else if (longest || n == 1)
            better = at == best && w[k].len > best_len;
          else
            better = end < best_end || (end == best_end && w[k].len > best_len);
          if (better)
            best = at, best_len = w[k].len, best_end = end, best_k = k;
        }
  struct kwsmatch m;
  memset (&m, 0x55, sizeof m);
  ptrdiff_t got = kwsexec (kws, text, size, &m, longest);
  if (got != best)
    UNIT_FAIL ("kwsexec (n=%d, size=%td, longest=%d) = %td, expected %td",
               n, (ptrdiff_t) size, longest, got, best);
  if (0 <= got)
    {
      CHECK_INT (m.offset, got);
      CHECK_INT (m.size, best_len);
      if (n == 1)
        CHECK_INT (m.index, 0);
      else
        {
          /* Any word with those bytes may be reported; it must be the
             first such word in insertion order.  */
          CHECK (m.index < n);
          CHECK_INT (m.index, first_index (trans, w, n, best_k));
        }
    }
}

/* Random words and texts over a small alphabet (so matches are frequent),
   sometimes with high bytes and NULs.  */
static void
fuzz (int seed, int rounds, char const *trans, int maxwords, int maxwlen,
      int maxtext)
{
  static char const alpha[] = "abAB\0\xff";
  rng_seed (seed);
  for (int round = 0; round < rounds; round++)
    {
      int n = 1 + rng_below (maxwords);
      int nalpha = 2 + rng_below (5);
      struct word w[16];
      char store[16][64];
      for (int k = 0; k < n; k++)
        {
          int len = rng_below (maxwlen + 1);
          if (len == 0 && rng_below (4))
            len = 1;
          for (int i = 0; i < len; i++)
            store[k][i] = alpha[rng_below (nalpha)];
          w[k] = (struct word) { store[k], len };
        }
      kwset_t kws = kwsalloc (trans);
      for (int k = 0; k < n; k++)
        kwsincr (kws, w[k].s, w[k].len);
      kwsprep (kws);
      CHECK (kws->kwsexec == (n == 1 ? bmexec : acexec));
      for (int t = 0; t < 6; t++)
        {
          idx_t size = rng_below (maxtext + 1);
          char *text = malloc (size + 1);
          int tal = nalpha + (rng_below (3) == 0);
          for (idx_t i = 0; i < size; i++)
            text[i] = tal > 6 ? (char) rng_next () : alpha[rng_below (tal)];
          /* Sometimes plant a word near the end.  */
          if (size && rng_below (2))
            {
              int k = rng_below (n);
              if (w[k].len <= size)
                {
                  idx_t at = rng_below (size - w[k].len + 1);
                  memcpy (text + at, w[k].s, w[k].len);
                }
            }
          check_search (kws, trans, w, n, text, size, true);
          check_search (kws, trans, w, n, text, size, false);
          free (text);
        }
      kwsfree (kws);
    }
}

/* ---- Boyer-Moore ---- */

TEST (kwset_bmexec_basic)
{
  char const *w[] = { "needle" };
  kwset_t kws = build (NULL, w, 1);
  struct kwsmatch m;
  char const t[] = "haystack with a needle and another needle";
  CHECK_INT (kwsexec (kws, t, strlen (t), &m, false), 16);
  CHECK_INT (m.index, 0);
  CHECK_INT (m.offset, 16);
  CHECK_INT (m.size, 6);
  CHECK_INT (bmexec (kws, t, strlen (t), &m, true), 16);
  CHECK_INT (bmexec (kws, t + 17, strlen (t) - 17, &m, true), 35 - 17);
  CHECK_INT (kwsexec (kws, "needl", 5, &m, true), -1);
  CHECK_INT (m.offset, -1);
  CHECK_INT (m.size, 6);                   /* set even on failure */
  CHECK_INT (kwsexec (kws, "", 0, &m, true), -1);
  CHECK_INT (kwsexec (kws, "needle", 6, &m, true), 0);
  kwsfree (kws);
}

TEST (kwset_bmexec_trans_direct)
{
  char const *w[] = { "abc" };
  kwset_t kws = build (upcase_trans (), w, 1);
  CHECK_INT (bmexec_trans (kws, "xxABcx", 6), 2);
  CHECK_INT (bmexec_trans (kws, "xxABdx", 6), -1);
  CHECK_INT (bmexec_trans (kws, "ab", 2), -1);       /* len > size */
  kwsfree (kws);
  char const *e[] = { "" };
  kws = build (NULL, e, 1);
  CHECK_INT (bmexec_trans (kws, "abc", 3), 0);       /* empty word */
  CHECK_INT (bmexec_trans (kws, "", 0), 0);
  kwsfree (kws);
  char const *one[] = { "q" };
  kws = build (NULL, one, 1);
  CHECK_INT (bmexec_trans (kws, "abcq", 4), 3);      /* len == 1: memchr */
  CHECK_INT (bmexec_trans (kws, "abc", 3), -1);
  kwsfree (kws);
}

TEST (kwset_bmexec_empty_word_matches_at_start)
{
  char const *w[] = { "" };
  kwset_t kws = build (NULL, w, 1);
  struct kwsmatch m;
  CHECK_INT (kwsexec (kws, "xyz", 3, &m, true), 0);
  CHECK_INT (m.size, 0);
  CHECK_INT (kwsexec (kws, "", 0, &m, false), 0);
  kwsfree (kws);
}

TEST (kwset_bmexec_case_folded)
{
  char const *w[] = { "Hello" };
  kwset_t kws = build (upcase_trans (), w, 1);
  struct kwsmatch m;
  CHECK_INT (kwsexec (kws, "say hELLo", 9, &m, true), 4);
  CHECK_INT (m.size, 5);
  kwsfree (kws);
  kws = build (NULL, w, 1);
  CHECK_INT (kwsexec (kws, "say hELLo", 9, &m, true), -1);
  kwsfree (kws);
}

/* A long text drives the unrolled delta1 loop, the memchr heuristic (bytes
   that never occur in the word), and delta2 after partial matches.  */
TEST (kwset_bmexec_long_texts)
{
  char const *w[] = { "abcabd" };
  kwset_t kws = build (NULL, w, 1);
  struct kwsmatch m;
  idx_t n = 100000;
  char *t = malloc (n);
  /* Bytes absent from the word: big skips, then memchr_kwset.  */
  memset (t, 'z', n);
  CHECK_INT (kwsexec (kws, t, n, &m, true), -1);
  memcpy (t + n - 6, "abcabd", 6);
  CHECK_INT (kwsexec (kws, t, n, &m, true), n - 6);
  memcpy (t + 5000, "abcabd", 6);
  CHECK_INT (kwsexec (kws, t, n, &m, true), 5000);
  /* Near misses everywhere: delta2.  */
  for (idx_t i = 0; i < n; i++)
    t[i] = "abcab"[i % 5];
  CHECK_INT (kwsexec (kws, t, n, &m, true), -1);
  memcpy (t + 77777, "abcabd", 6);
  CHECK_INT (kwsexec (kws, t, n, &m, true), 77777);
  /* Short advances (repeated final byte): the memchr heuristic.  */
  memset (t, 'd', n);
  CHECK_INT (kwsexec (kws, t, n, &m, true), -1);
  memcpy (t + 40000, "abcabd", 6);
  CHECK_INT (kwsexec (kws, t, n, &m, true), 40000);
  free (t);
  kwsfree (kws);

  char const *w2[] = { "XY" };
  kws = build (upcase_trans (), w2, 1);
  t = malloc (n);
  memset (t, 'y', n);
  CHECK_INT (kwsexec (kws, t, n, &m, true), -1);
  t[n - 2] = 'x';
  CHECK_INT (kwsexec (kws, t, n, &m, true), n - 2);
  t[12345] = 'X';
  CHECK_INT (kwsexec (kws, t, n, &m, true), 12345);
  free (t);
  kwsfree (kws);
}

TEST (kwset_bmexec_matches_reference)
{
  fuzz (1, 3000, NULL, 1, 8, 60);
  fuzz (2, 300, NULL, 1, 4, 3000);
}

TEST (kwset_bmexec_trans_matches_reference)
{
  fuzz (3, 3000, upcase_trans (), 1, 8, 60);
  fuzz (4, 300, upcase_trans (), 1, 4, 3000);
}

TEST (kwset_bm_delta2_search_direct)
{
  char const *w[] = { "xabab" };
  kwset_t kws = build (NULL, w, 1);
  char const *sp = kws->target + kws->mind;
  /* TP points just past a full occurrence: found, *TP moved to its start.  */
  char const text[] = "zzxababzz";
  char const *tp = text + 7;
  CHECK (bm_delta2_search (&tp, text + 9, sp, 5, NULL, kws->gc1, kws->gc2,
                           kws->delta, kws));
  CHECK (tp == text + 2);
  /* The last two bytes match but not the rest; the shift then passes the
     end: not found, *TP advanced.  */
  char const t2[] = "zzyababzz";
  tp = t2 + 7;
  CHECK (!bm_delta2_search (&tp, t2 + 9, sp, 5, NULL, kws->gc1, kws->gc2,
                            kws->delta, kws));
  CHECK (tp > t2 + 7);
  /* The shifted position's last byte is not gc1: with D1, a further delta1
     shift is applied; without D1, not.  */
  char const t3[] = "zzzzbabqbqzzzzzzzz";
  tp = t3 + 7;
  char const *tp2 = tp;
  CHECK (!bm_delta2_search (&tp, t3 + 18, sp, 5, NULL, kws->gc1, kws->gc2,
                            kws->delta, kws));
  CHECK (!bm_delta2_search (&tp2, t3 + 18, sp, 5, NULL, kws->gc1, kws->gc2,
                            NULL, kws));
  CHECK (tp >= tp2);
  /* The penultimate byte differs from gc2.  */
  char const t4[] = "zzzzzzzb";
  tp = t4 + 8;
  CHECK (!bm_delta2_search (&tp, t4 + 8, sp, 5, NULL, kws->gc1, kws->gc2,
                            NULL, kws));
  kwsfree (kws);

  /* With a translation table.  */
  char const *w2[] = { "ab" };
  kws = build (upcase_trans (), w2, 1);
  char const t5[] = "xxABxx";
  tp = t5 + 4;
  CHECK (bm_delta2_search (&tp, t5 + 6, kws->target + 2, 2, kws->trans, kws->gc1,
                           kws->gc2, kws->delta, kws));
  CHECK (tp == t5 + 2);
  kwsfree (kws);
}

TEST (kwset_memchr_kwset_paths)
{
  /* gc1help >= 0: byte-at-a-time until aligned, then memchr2.  */
  char const *w[] = { "ab", "ac" };
  kwset_t kws = build (NULL, w, 2);
  CHECK_INT (kws->gc1help, 'a');
  char buf[200];
  memset (buf, 'z', sizeof buf);
  for (int at = 0; at < 64; at++)
    for (int start = 0; start < 17; start++)
      {
        if (at < start)
          continue;
        buf[at] = 'a';
        CHECK (memchr_kwset (buf + start, 100 - start, kws) == buf + at);
        buf[at] = 'z';
      }
  CHECK (memchr_kwset (buf, 100, kws) == NULL);
  CHECK (memchr_kwset (buf, 0, kws) == NULL);
  kwsfree (kws);

  /* Two terminal bytes (gc1 'p', gc1help 'r').  */
  char const *w2[] = { "p1", "r2" };
  kws = build (NULL, w2, 2);
  memset (buf, 'z', sizeof buf);
  buf[90] = 'r';
  buf[150] = 'p';
  CHECK (memchr_kwset (buf, 200, kws) == buf + 90);
  CHECK (memchr_kwset (buf + 91, 109, kws) == buf + 150);
  kwsfree (kws);

  /* gc1help < 0: a scan of the next[] table.  */
  static char t3[NCHAR];
  for (int i = 0; i < NCHAR; i++)
    t3[i] = i == 'y' || i == 'z' ? 'x' : i;
  char const *w3[] = { "x1", "x2" };
  kws = build (t3, w3, 2);
  CHECK_INT (kws->gc1help, -1);
  memset (buf, 'q', sizeof buf);
  buf[120] = 'z';
  CHECK (memchr_kwset (buf, 200, kws) == buf + 120);
  buf[120] = 'q';
  CHECK (memchr_kwset (buf, 200, kws) == NULL);
  kwsfree (kws);
}

/* ---- Aho-Corasick ---- */

TEST (kwset_acexec_basic)
{
  char const *w[] = { "he", "she", "his", "hers" };
  kwset_t kws = build (NULL, w, 4);
  struct kwsmatch m;
  char const t[] = "ushers";
  /* Not longest: the first match to end ("she" at 1).  */
  CHECK_INT (kwsexec (kws, t, 6, &m, false), 1);
  CHECK_INT (m.index, 1);
  CHECK_INT (m.size, 3);
  /* Longest: still leftmost at 1 ("she"; "hers" starts later).  */
  CHECK_INT (kwsexec (kws, t, 6, &m, true), 1);
  CHECK_INT (m.size, 3);
  CHECK_INT (acexec (kws, "hxhis", 5, &m, true), 2);
  CHECK_INT (m.index, 2);
  CHECK_INT (acexec (kws, "xxxx", 4, &m, true), -1);
  CHECK_INT (acexec (kws, "h", 1, &m, true), -1);    /* shorter than mind */
  CHECK_INT (acexec (kws, "", 0, &m, false), -1);
  kwsfree (kws);
}

TEST (kwset_acexec_longest_extends_match)
{
  char const *w[] = { "bc", "abcd" };
  kwset_t kws = build (NULL, w, 2);
  struct kwsmatch m;
  CHECK_INT (kwsexec (kws, "abcd", 4, &m, false), 1);
  CHECK_INT (m.index, 0);
  CHECK_INT (kwsexec (kws, "abcd", 4, &m, true), 0);
  CHECK_INT (m.index, 1);
  CHECK_INT (m.size, 4);
  /* "abce": the longer word fails; the shorter one stands.  */
  CHECK_INT (kwsexec (kws, "abce", 4, &m, true), 1);
  CHECK_INT (m.size, 2);
  kwsfree (kws);

  char const *w2[] = { "a", "aa", "aaa" };
  kws = build (NULL, w2, 3);
  CHECK_INT (kwsexec (kws, "xaaaa", 5, &m, true), 1);
  CHECK_INT (m.size, 3);
  CHECK_INT (m.index, 2);
  CHECK_INT (kwsexec (kws, "xaaaa", 5, &m, false), 1);
  CHECK_INT (m.size, 1);
  kwsfree (kws);
}

TEST (kwset_acexec_empty_word_matches_at_start)
{
  char const *w[] = { "abc", "" };
  kwset_t kws = build (NULL, w, 2);
  struct kwsmatch m;
  CHECK_INT (kwsexec (kws, "zzabc", 5, &m, false), 0);
  CHECK_INT (m.size, 0);
  CHECK_INT (m.index, 1);
  /* Longest at offset 0: "abc" only if the text starts with it.  */
  CHECK_INT (kwsexec (kws, "abcz", 4, &m, true), 0);
  CHECK_INT (m.size, 3);
  CHECK_INT (kwsexec (kws, "", 0, &m, true), 0);
  kwsfree (kws);
}

TEST (kwset_acexec_case_folded)
{
  char const *w[] = { "foo", "BAR" };
  kwset_t kws = build (upcase_trans (), w, 2);
  struct kwsmatch m;
  CHECK_INT (kwsexec (kws, "xxbAr foo", 9, &m, true), 2);
  CHECK_INT (m.index, 1);
  CHECK_INT (acexec_trans (kws, "FoO", 3, &m, false), 0);
  CHECK_INT (m.index, 0);
  kwsfree (kws);
}

TEST (kwset_acexec_failure_chain_to_accepting_node)
{
  /* In "abx", after "ab" the 'x' fails from "ab" to "b", which is a word:
     the match "b" ends before the current byte.  */
  char const *w[] = { "abc", "b" };
  kwset_t kws = build (NULL, w, 2);
  struct kwsmatch m;
  CHECK_INT (kwsexec (kws, "abx", 3, &m, false), 1);
  CHECK_INT (m.size, 1);
  CHECK_INT (m.index, 1);
  kwsfree (kws);
}

TEST (kwset_acexec_matches_reference)
{
  fuzz (5, 3000, NULL, 6, 5, 40);
  fuzz (6, 300, NULL, 12, 3, 2000);
}

TEST (kwset_acexec_trans_matches_reference)
{
  fuzz (7, 3000, upcase_trans (), 6, 5, 40);
  fuzz (8, 300, upcase_trans (), 12, 3, 2000);
}

/* A long word over a text of bytes it does not contain: every delta1 step
   advances by the whole word, so the unrolled loop keeps going without the
   memchr heuristic.  */
TEST (kwset_bmexec_long_word_big_skips)
{
  char const *w[] = { "0123456789abcdefghij" };
  kwset_t kws = build (NULL, w, 1);
  struct kwsmatch m;
  idx_t n = 50000;
  char *t = malloc (n);
  memset (t, '-', n);
  CHECK_INT (kwsexec (kws, t, n, &m, true), -1);
  memcpy (t + 31337, w[0], 20);
  CHECK_INT (kwsexec (kws, t, n, &m, true), 31337);
  free (t);
  kwsfree (kws);
}

/* kwset assumes an idempotent translation table (grep's is toupper): the
   text byte is translated, and kwset->next[] (already indexed through the
   table) is then indexed by the translated byte.  With a table that is not
   idempotent ('x' -> 'y' -> 'z'), the byte 'x' restarts the automaton at the
   root's "z" edge after a failure, so "xq" is reported as "zq".  This is the
   only way to reach the "goto have_trie" restart in acexec_trans.  */
TEST (kwset_acexec_restart_after_failure_at_root)
{
  static char t[NCHAR];
  for (int i = 0; i < NCHAR; i++)
    t[i] = i == 'x' ? 'y' : i == 'y' ? 'z' : i;
  char const *w[] = { "zq", "zr" };
  kwset_t kws = build (t, w, 2);
  struct kwsmatch m;
  CHECK_INT (kwsexec (kws, "zxq", 3, &m, false), 1);
  CHECK_INT (m.index, 0);
  CHECK_INT (m.size, 2);
  /* The same failure with no restart: the text ends.  */
  CHECK_INT (kwsexec (kws, "zw", 2, &m, false), -1);
  kwsfree (kws);
}
