/* readtokens0.c (gnulib) smoke test.  */
#include "readtokens0.c"
#include "unit.h"

SIGNATURE (readtokens0_init, void, struct Tokens *);
SIGNATURE (readtokens0_free, void, struct Tokens *);
SIGNATURE (save_token, void, struct Tokens *);
SIGNATURE (readtokens0, bool, FILE *, struct Tokens *);

TEST (smoke_readtokens0_splits_on_nul)
{
  FILE *f = fopen ("in", "w+");
  CHECK (f);
  CHECK_INT (fwrite ("a\0bc\0", 1, 5, f), 5);
  rewind (f);
  struct Tokens t;
  readtokens0_init (&t);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 2);
  CHECK_STR (t.tok[0], "a");
  CHECK_STR (t.tok[1], "bc");
  CHECK_INT (t.tok_len[1], 2);
  readtokens0_free (&t);
  fclose (f);
}
