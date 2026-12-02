/* Smoke test for cp-hash.c: the signature of every function in the translation
   unit and one trivial test.  */
#include "cp-hash.c"
#include "unit.h"

SIGNATURE (src_to_dest_hash, size_t, void const *, size_t);
SIGNATURE (src_to_dest_compare, bool, void const *, void const *);
SIGNATURE (src_to_dest_free, void, void *);
SIGNATURE (forget_created, void, ino_t, dev_t);
SIGNATURE (src_to_dest_lookup, char *, ino_t, dev_t);
SIGNATURE (remember_copied, char *, char const *, ino_t, dev_t);
SIGNATURE (hash_init, void, void);

TEST (smoke_cp_hash_remember_lookup)
{
  hash_init ();
  CHECK (remember_copied ("a", 1, 2) == NULL);
  CHECK_STR (src_to_dest_lookup (1, 2), "a");
  forget_created (1, 2);
  CHECK (src_to_dest_lookup (1, 2) == NULL);
}
