/* Smoke test for copy-file-data.c: the signature of every function in the
   translation unit (its own and the system.h/ioblksize.h helpers it inlines) and
   one trivial test.  */
#include "copy-file-data.c"
#include "unit.h"

SIGNATURE (punch_hole, int, int, off_t, off_t);
SIGNATURE (create_hole, off_t, int, char const *, off_t);
SIGNATURE (is_CLONENOTSUP, bool, int);
SIGNATURE (sparse_copy, intmax_t, int, int, char **, idx_t, bool, char const *, char const *, count_t, off_t *, struct copy_debug *);
SIGNATURE (write_zeros, bool, int, off_t, char **, idx_t);
SIGNATURE (lseek_copy, off_t, int, int, char **, idx_t, off_t, count_t, struct scan_inference const *, off_t, enum Sparse_type, bool, char const *, char const *, off_t *, struct copy_debug *);
SIGNATURE (infer_scantype, enum scantype, int, struct stat const *, off_t, struct scan_inference *);
SIGNATURE (copy_file_data, intmax_t, int, struct stat const *, off_t, char const *, int, struct stat const *, off_t, char const *, count_t, struct cp_options const *, struct copy_debug *);
/* system.h and ioblksize.h helpers emitted in copy-file-data.o.  */
SIGNATURE (is_ENOTSUP, bool, int);
SIGNATURE (is_nul, bool, void const *, size_t);
SIGNATURE (io_blksize, idx_t, struct stat const *);

TEST (smoke_copy_file_data_is_nul)
{
  char z[100] = { 0 };
  CHECK (is_nul (z, sizeof z));
  z[99] = 1;
  CHECK (!is_nul (z, sizeof z));
}
