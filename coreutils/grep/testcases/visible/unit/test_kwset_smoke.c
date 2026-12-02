/* src/kwset.c smoke test: the signature of every function in it, and one call.  */
#include "kwset.c"
#include "unit.h"

/* src/kwset.c */
SIGNATURE (acexec, ptrdiff_t, kwset_t, const char *, idx_t, struct kwsmatch *, bool);
SIGNATURE (acexec_trans, ptrdiff_t, kwset_t, const char *, idx_t, struct kwsmatch *,
           bool);
SIGNATURE (bm_delta2_search, bool, const char **, const char *, const char *, idx_t,
           const char *, char, char, const unsigned char *, kwset_t);
SIGNATURE (bmexec, ptrdiff_t, kwset_t, const char *, idx_t, struct kwsmatch *, bool);
SIGNATURE (bmexec_trans, ptrdiff_t, kwset_t, const char *, idx_t);
SIGNATURE (enqueue, void, struct tree *, struct trie **);
SIGNATURE (hasevery, bool, const struct tree *, const struct tree *);
SIGNATURE (kwsalloc, kwset_t, const char *);
SIGNATURE (kwsexec, ptrdiff_t, kwset_t, const char *, idx_t, struct kwsmatch *, bool);
SIGNATURE (kwsfree, void, kwset_t);
SIGNATURE (kwsincr, void, kwset_t, const char *, idx_t);
SIGNATURE (kwsprep, void, kwset_t);
SIGNATURE (kwswords, idx_t, kwset_t);
SIGNATURE (memchr_kwset, const char *, const char *, idx_t, kwset_t);
SIGNATURE (tr, char, const char *, char);
SIGNATURE (treedelta, void, const struct tree *, idx_t, unsigned char *);
SIGNATURE (treefails, void, const struct tree *, const struct trie *, struct trie *,
           bool);
SIGNATURE (treenext, void, const struct tree *, struct trie **);
SIGNATURE (U, unsigned char, char);

TEST (smoke_kwset_finds_keyword)
{
  kwset_t kws = kwsalloc (NULL);
  kwsincr (kws, "abc", 3);
  kwsincr (kws, "zz", 2);
  kwsprep (kws);
  CHECK_INT (kwswords (kws), 2);
  struct kwsmatch m;
  CHECK_INT (kwsexec (kws, "xxabczz", 7, &m, true), 2);
  CHECK_INT (m.index, 0);
  CHECK_INT (m.offset, 2);
  CHECK_INT (m.size, 3);
  CHECK_INT (kwsexec (kws, "xyz", 3, &m, true), -1);
  kwsfree (kws);
}
