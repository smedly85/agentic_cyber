/* lib/exclude.c smoke test: the signature of every function in it, and one call.  */
#include "exclude.c"
#include "unit.h"

/* lib/exclude.c */
SIGNATURE (add_exclude, void, struct exclude *, const char *, int);
SIGNATURE (add_exclude_file, int, void (*)(struct exclude *, const char *, int),
           struct exclude *, const char *, int, char);
SIGNATURE (add_exclude_fp, int, void (*)(struct exclude *, const char *, int, void *),
           struct exclude *, FILE *, int, char, void *);
SIGNATURE (call_addfn, void, struct exclude *, const char *, int, void *);
SIGNATURE (exclude_add_pattern_buffer, void, struct exclude *, char *);
SIGNATURE (excluded_file_name, bool, const struct exclude *, const char *);
SIGNATURE (exclude_fnmatch, bool, const char *, const char *, int);
SIGNATURE (exclude_patopts, bool, const struct patopts *, const char *);
SIGNATURE (file_name_matches, bool, const struct exclude_segment *, const char *,
           char *);
SIGNATURE (file_pattern_matches, bool, const struct exclude_segment *, const char *);
SIGNATURE (fnmatch_no_wildcards, int, const char *, const char *, int);
SIGNATURE (fnmatch_pattern_has_wildcards, bool, const char *, int);
SIGNATURE (free_exclude, void, struct exclude *);
SIGNATURE (free_exclude_segment, void, struct exclude_segment *);
SIGNATURE (new_exclude, struct exclude *, void);
SIGNATURE (new_exclude_segment, void, struct exclude *, enum exclude_type, int);
SIGNATURE (string_compare, bool, const void *, const void *);
SIGNATURE (string_compare_ci, bool, const void *, const void *);
SIGNATURE (string_hasher, size_t, const void *, size_t);
SIGNATURE (string_hasher_ci, size_t, const void *, size_t);
SIGNATURE (unescape_pattern, void, char *);

TEST (smoke_exclude_wildcard)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "*.c", EXCLUDE_WILDCARDS);
  CHECK (excluded_file_name (ex, "a.c"));
  CHECK (!excluded_file_name (ex, "a.h"));
  free_exclude (ex);
}
