/* lib/exclude.c list building and freeing: new_exclude (), new_exclude_segment (),
   add_exclude () (segment reuse, hash vs pattern segments, regexes, EXCLUDE_ALLOC,
   unescaping), exclude_add_pattern_buffer (), free_exclude_segment () and
   free_exclude ().  */
#include <config.h>
#include <stdlib.h>

/* Every free () made by exclude.c, including the one hash_free () makes
   through the data freer new_exclude_segment () passes it, is recorded.  */
enum { MAX_FREED = 4096 };
static void *freed[MAX_FREED];
static int nfreed;
static void
counted_free (void *p)
{
  if (nfreed < MAX_FREED)
    freed[nfreed++] = p;
  free (p);
}
#define free counted_free

/* Every regfree () made by exclude.c (regex.h is included first, so only
   exclude.c's own calls are renamed).  */
#include <regex.h>
static regex_t *regfreed[64];
static int nregfreed;
static void
counted_regfree (regex_t *re)
{
  if (nregfreed < 64)
    regfreed[nregfreed++] = re;
  regfree (re);
}
#define regfree counted_regfree

#include "exclude.c"
#include "unit.h"

static bool
was_freed (void const *p)
{
  for (int i = 0; i < nfreed; i++)
    if (freed[i] == p)
      return true;
  return false;
}

SIGNATURE (new_exclude, struct exclude *, void);
SIGNATURE (new_exclude_segment, void, struct exclude *, enum exclude_type, int);
SIGNATURE (add_exclude, void, struct exclude *, const char *, int);
SIGNATURE (exclude_add_pattern_buffer, void, struct exclude *, char *);
SIGNATURE (free_exclude_segment, void, struct exclude_segment *);
SIGNATURE (free_exclude, void, struct exclude *);

enum { W = EXCLUDE_WILDCARDS, A = EXCLUDE_ANCHORED, I = EXCLUDE_INCLUDE,
       R = EXCLUDE_REGEX, AL = EXCLUDE_ALLOC };

static int
nsegs (struct exclude const *ex)
{
  int n = 0;
  for (struct exclude_segment *s = ex->head; s; s = s->next)
    n++;
  return n;
}

/* ---- new_exclude / new_exclude_segment ---- */

TEST (new_exclude_is_empty)
{
  struct exclude *ex = new_exclude ();
  CHECK (ex->head == nullptr);
  CHECK (ex->patbuf == nullptr);
  free_exclude (ex);
}

TEST (new_segment_pattern)
{
  struct exclude *ex = new_exclude ();
  new_exclude_segment (ex, exclude_pattern, W | I);
  CHECK (ex->head && ex->head->next == nullptr);
  CHECK_INT (ex->head->type, exclude_pattern);
  CHECK_INT (ex->head->options, W | I);
  CHECK (ex->head->v.pat.exclude == nullptr);
  CHECK_INT (ex->head->v.pat.exclude_alloc, 0);
  CHECK_INT (ex->head->v.pat.exclude_count, 0);
  struct exclude_segment *first = ex->head;
  /* New segments go to the front.  */
  new_exclude_segment (ex, exclude_hash, 0);
  CHECK (ex->head->next == first);
  CHECK_INT (nsegs (ex), 2);
  free_exclude (ex);
}

TEST (new_segment_hash_functions)
{
  struct exclude *ex = new_exclude ();
  new_exclude_segment (ex, exclude_hash, A);
  Hash_table *t = ex->head->v.table;
  CHECK (t != nullptr);
  CHECK (hash_insert (t, xstrdup ("Abc")) != nullptr);
  CHECK (hash_lookup (t, "Abc") != nullptr);
  CHECK (hash_lookup (t, "abc") == nullptr);
  new_exclude_segment (ex, exclude_hash, A | FNM_CASEFOLD);
  t = ex->head->v.table;
  CHECK (hash_insert (t, xstrdup ("Abc")) != nullptr);
  CHECK (hash_lookup (t, "aBC") != nullptr);
  CHECK (hash_lookup (t, "abd") == nullptr);
  free_exclude (ex);
}

/* ---- add_exclude: wildcard patterns ---- */

TEST (add_wildcards_share_a_segment)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "*.c", W | A);
  add_exclude (ex, "*.h", W | A);
  add_exclude (ex, "x?", W);       /* other options, same INCLUDE bit */
  CHECK_INT (nsegs (ex), 1);
  struct exclude_pattern *pat = &ex->head->v.pat;
  CHECK_INT (pat->exclude_count, 3);
  CHECK (pat->exclude_count <= pat->exclude_alloc);
  CHECK_STR (pat->exclude[0].v.pattern, "*.c");
  CHECK_INT (pat->exclude[2].options, W);
  /* The segment keeps the first options.  */
  CHECK_INT (ex->head->options, W | A);
  free_exclude (ex);
}

TEST (add_wildcards_include_bit_starts_new_segment)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "*.c", W);
  add_exclude (ex, "*.h", W | I);
  add_exclude (ex, "*.y", W | I);
  add_exclude (ex, "*.l", W);
  CHECK_INT (nsegs (ex), 3);
  CHECK_INT (ex->head->v.pat.exclude_count, 1);
  CHECK_INT (ex->head->next->v.pat.exclude_count, 2);
  free_exclude (ex);
}

TEST (add_wildcards_after_hash_segment)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "plain", W);
  add_exclude (ex, "*.c", W);
  add_exclude (ex, "other", W);
  CHECK_INT (nsegs (ex), 3);
  CHECK_INT (ex->head->type, exclude_hash);
  CHECK_INT (ex->head->next->type, exclude_pattern);
  free_exclude (ex);
}

TEST (add_many_patterns_grows_array)
{
  struct exclude *ex = new_exclude ();
  static char pats[500][8];
  for (int i = 0; i < 500; i++)
    {
      snprintf (pats[i], sizeof pats[i], "*%d", i);
      add_exclude (ex, pats[i], W | A);
    }
  CHECK_INT (nsegs (ex), 1);
  CHECK_INT (ex->head->v.pat.exclude_count, 500);
  CHECK (excluded_file_name (ex, "x499"));
  CHECK (!excluded_file_name (ex, "x500y"));
  free_exclude (ex);
}

TEST (add_without_alloc_keeps_callers_string)
{
  struct exclude *ex = new_exclude ();
  char buf[] = "*.c";
  add_exclude (ex, buf, W | A);
  CHECK (ex->head->v.pat.exclude[0].v.pattern == buf);
  CHECK (ex->patbuf == nullptr);
  buf[2] = 'h';
  CHECK (excluded_file_name (ex, "a.h"));
  free_exclude (ex);
}

TEST (add_with_alloc_copies)
{
  struct exclude *ex = new_exclude ();
  char buf[] = "*.c";
  add_exclude (ex, buf, W | A | AL);
  CHECK (ex->head->v.pat.exclude[0].v.pattern != buf);
  CHECK (ex->patbuf != nullptr);
  CHECK (ex->patbuf->base == ex->head->v.pat.exclude[0].v.pattern);
  buf[2] = 'h';
  CHECK (excluded_file_name (ex, "a.c"));
  CHECK (!excluded_file_name (ex, "a.h"));
  free_exclude (ex);
}

/* ---- add_exclude: regular expressions ---- */

TEST (add_regex)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "^a.c$", R);
  CHECK_INT (ex->head->type, exclude_pattern);
  CHECK_INT (ex->head->v.pat.exclude_count, 1);
  CHECK (excluded_file_name (ex, "abc"));
  CHECK (!excluded_file_name (ex, "abcd"));
  CHECK (!excluded_file_name (ex, "ABC"));
  /* Extended syntax.  */
  add_exclude (ex, "^(x|y)+$", R);
  CHECK (excluded_file_name (ex, "xyx"));
  free_exclude (ex);
}

TEST (add_regex_casefold)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "^a.c$", R | FNM_CASEFOLD);
  CHECK (excluded_file_name (ex, "ABC"));
  free_exclude (ex);
}

TEST (add_regex_leading_dir)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "^d.r/", R | FNM_LEADING_DIR);
  CHECK_INT (ex->head->v.pat.exclude_count, 1);
  /* Trailing slashes are dropped and "(/.*)?" appended.  */
  CHECK (excluded_file_name (ex, "dir"));
  CHECK (excluded_file_name (ex, "dir/x/y"));
  CHECK (excluded_file_name (ex, "dur/x"));
  CHECK (!excluded_file_name (ex, "di"));
  free_exclude (ex);
}

TEST (add_regex_leading_dir_strips_all_trailing_slashes)
{
  struct exclude *ex = new_exclude ();
  /* ".//" becomes ".(/.*)?".  */
  add_exclude (ex, ".//", R | FNM_LEADING_DIR);
  CHECK_INT (ex->head->v.pat.exclude_count, 1);
  CHECK (excluded_file_name (ex, "x"));
  /* "(//" becomes "((/.*)?", which does not compile: dropped.  */
  add_exclude (ex, "(//", R | FNM_LEADING_DIR);
  CHECK_INT (ex->head->v.pat.exclude_count, 1);
  free_exclude (ex);
}

TEST (add_regex_invalid_is_dropped)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "(", R);
  /* The segment exists but holds no pattern.  */
  CHECK_INT (nsegs (ex), 1);
  CHECK_INT (ex->head->v.pat.exclude_count, 0);
  CHECK (!excluded_file_name (ex, "("));
  add_exclude (ex, "a[", R);
  CHECK_INT (ex->head->v.pat.exclude_count, 0);
  add_exclude (ex, "a.", R);
  CHECK_INT (ex->head->v.pat.exclude_count, 1);
  free_exclude (ex);
}

/* A pattern made only of slashes has no regex special character, so it never
   reaches the slash-stripping loop (whose "len == 0" branch, exclude.c:535-539,
   is therefore unreachable): it is a hash entry.  */
TEST (add_only_slashes_leading_dir_regex)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "///", R | FNM_LEADING_DIR);
  CHECK_INT (ex->head->type, exclude_hash);
  CHECK (excluded_file_name (ex, "///"));
  free_exclude (ex);
  ex = new_exclude ();
  /* "*(/.*)?" does not compile either.  */
  add_exclude (ex, "*", R | FNM_LEADING_DIR);
  CHECK_INT (ex->head->v.pat.exclude_count, 0);
  free_exclude (ex);
}

/* ---- add_exclude: plain names (hash segments) ---- */

TEST (add_plain_names_share_hash_segment)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "a", W | A);
  add_exclude (ex, "b", W | A);
  /* Options outside INCLUDE|ANCHORED|LEADING_DIR|CASEFOLD do not matter.  */
  add_exclude (ex, "c", A | FNM_PERIOD);
  CHECK_INT (nsegs (ex), 1);
  CHECK_INT (hash_get_n_entries (ex->head->v.table), 3);
  CHECK (excluded_file_name (ex, "c"));
  free_exclude (ex);
}

TEST (add_plain_names_flag_changes_start_segments)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "a", W | A);
  add_exclude (ex, "b", W);
  add_exclude (ex, "c", W | A | I);
  add_exclude (ex, "d", W | A | I | FNM_CASEFOLD);
  add_exclude (ex, "e", W | A | I | FNM_CASEFOLD | FNM_LEADING_DIR);
  CHECK_INT (nsegs (ex), 5);
  free_exclude (ex);
}

TEST (add_plain_duplicates_stored_once)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "a", A);
  add_exclude (ex, "a", A);
  add_exclude (ex, "a\\", A | W);     /* unescaped: stays "a\\" */
  CHECK_INT (hash_get_n_entries (ex->head->v.table), 2);
  free_exclude (ex);
}

TEST (add_plain_unescapes_with_wildcards)
{
  struct exclude *ex = new_exclude ();
  /* "\*" has no wildcard (escaped): stored as "*" and matched literally.  */
  add_exclude (ex, "a\\*b", W | A);
  CHECK_INT (ex->head->type, exclude_hash);
  CHECK (hash_lookup (ex->head->v.table, "a*b") != nullptr);
  CHECK (excluded_file_name (ex, "a*b"));
  CHECK (!excluded_file_name (ex, "axb"));
  free_exclude (ex);
  /* Without EXCLUDE_WILDCARDS, or with FNM_NOESCAPE, it is kept as is.  */
  ex = new_exclude ();
  add_exclude (ex, "a\\*b", A);
  CHECK (hash_lookup (ex->head->v.table, "a\\*b") != nullptr);
  free_exclude (ex);
  ex = new_exclude ();
  add_exclude (ex, "a\\b", A | W | FNM_NOESCAPE);
  CHECK (hash_lookup (ex->head->v.table, "a\\b") != nullptr);
  free_exclude (ex);
}

TEST (add_wildcard_chars_without_wildcards_option)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "*.c", A);
  CHECK_INT (ex->head->type, exclude_hash);
  CHECK (excluded_file_name (ex, "*.c"));
  CHECK (!excluded_file_name (ex, "a.c"));
  free_exclude (ex);
}

/* ---- exclude_add_pattern_buffer ---- */

TEST (pattern_buffer_list)
{
  struct exclude *ex = new_exclude ();
  char *a = xstrdup ("a"), *b = xstrdup ("b");
  exclude_add_pattern_buffer (ex, a);
  CHECK (ex->patbuf->base == a && ex->patbuf->next == nullptr);
  exclude_add_pattern_buffer (ex, b);
  CHECK (ex->patbuf->base == b && ex->patbuf->next->base == a);
  free_exclude (ex);   /* frees a and b */
}

/* ---- freeing ---- */

TEST (free_exclude_empty)
{
  struct exclude *ex = new_exclude ();
  nfreed = 0;
  free_exclude (ex);
  CHECK_INT (nfreed, 1);
  CHECK (freed[0] == ex);
}

TEST (free_exclude_releases_everything)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "*.c", W | A);
  add_exclude (ex, "^r.x$", R);
  add_exclude (ex, "(bad", R);
  add_exclude (ex, "name", W | A);
  add_exclude (ex, "other", W | A);
  add_exclude (ex, "Name", W | A | FNM_CASEFOLD);
  add_exclude (ex, "*.h", W | A | AL);
  char *extra = xstrdup ("extra");
  exclude_add_pattern_buffer (ex, extra);
  /* Segments: *.h (pattern), Name (ci hash), name+other (hash), *.c+regex.  */
  CHECK_INT (nsegs (ex), 4);
  void *segs[4], *arrays[2], *bufs[2] = { extra, ex->patbuf->next->base };
  void *pbufs[2] = { ex->patbuf, ex->patbuf->next };
  int i = 0;
  for (struct exclude_segment *s = ex->head; s; s = s->next)
    segs[i++] = s;
  arrays[0] = ex->head->v.pat.exclude;
  arrays[1] = ex->head->next->next->next->v.pat.exclude;
  nfreed = 0;
  free_exclude (ex);
  for (i = 0; i < 4; i++)
    CHECK (was_freed (segs[i]));
  CHECK (was_freed (arrays[0]) && was_freed (arrays[1]));
  CHECK (was_freed (bufs[0]) && was_freed (bufs[1]));
  CHECK (was_freed (pbufs[0]) && was_freed (pbufs[1]));
  CHECK (was_freed (ex));
  /* 4 segments, 2 pattern arrays, 3 hashed names, 2 buffers + 2 nodes, ex.  */
  CHECK_INT (nfreed, 4 + 2 + 3 + 4 + 1);
  CHECK (freed[nfreed - 1] == ex);
}

TEST (free_exclude_segment_pattern)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "^a.c$", R);
  add_exclude (ex, "x*", W);
  struct exclude_segment *seg = ex->head;
  void *arr = seg->v.pat.exclude;
  ex->head = nullptr;
  nfreed = 0;
  free_exclude_segment (seg);
  CHECK_INT (nfreed, 2);
  CHECK (freed[0] == arr && freed[1] == seg);
  free_exclude (ex);
}

TEST (free_exclude_segment_empty_pattern)
{
  struct exclude *ex = new_exclude ();
  new_exclude_segment (ex, exclude_pattern, 0);
  struct exclude_segment *seg = ex->head;
  ex->head = nullptr;
  nfreed = 0;
  free_exclude_segment (seg);
  CHECK_INT (nfreed, 2);
  CHECK (freed[0] == nullptr && freed[1] == seg);
  free_exclude (ex);
}

TEST (free_exclude_segment_hash)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "a", A);
  add_exclude (ex, "b", A);
  struct exclude_segment *seg = ex->head;
  void *a = hash_lookup (seg->v.table, "a"), *b = hash_lookup (seg->v.table, "b");
  ex->head = nullptr;
  nfreed = 0;
  free_exclude_segment (seg);
  CHECK_INT (nfreed, 3);
  CHECK (was_freed (a) && was_freed (b));
  CHECK (freed[2] == seg);
  free_exclude (ex);
}

/* ---- additions: regex release, INCLUDE in hash segments, anchoring ---- */

/* Only the regex entries of a pattern segment are regfree'd, each once.  */
TEST (free_exclude_segment_regfrees_regexes)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "^a.c", R);
  add_exclude (ex, "b*", W);
  add_exclude (ex, "(c)$", R | FNM_LEADING_DIR);
  struct exclude_pattern *pat = &ex->head->v.pat;
  CHECK_INT (pat->exclude_count, 3);
  regex_t *re0 = &pat->exclude[0].v.re, *re2 = &pat->exclude[2].v.re;
  nregfreed = 0;
  free_exclude (ex);
  CHECK_INT (nregfreed, 2);
  CHECK (regfreed[0] == re0 && regfreed[1] == re2);
  /* A hash segment and a wildcard-only segment release no regex.  */
  ex = new_exclude ();
  add_exclude (ex, "plain", W);
  add_exclude (ex, "*.c", W);
  nregfreed = 0;
  free_exclude (ex);
  CHECK_INT (nregfreed, 0);
}

/* A plain --include name after a plain --exclude name (same other options)
   starts a new hash segment, so each keeps its own sense.  */
TEST (add_plain_include_bit_starts_new_segment)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "a", W | A);
  add_exclude (ex, "b", W | A | I);
  add_exclude (ex, "c", W | A | I);
  CHECK_INT (nsegs (ex), 2);
  CHECK_INT (hash_get_n_entries (ex->head->v.table), 2);
  CHECK (ex->head->options & I);
  CHECK (!(ex->head->next->options & I));
  /* "b" is included, "a" excluded; a name matching neither gets the
     opposite of the first option (an exclusion): it is not excluded.  */
  CHECK (!excluded_file_name (ex, "b"));
  CHECK (excluded_file_name (ex, "a"));
  CHECK (!excluded_file_name (ex, "x"));
  free_exclude (ex);
}

/* A wildcard pattern keeps its EXCLUDE_ANCHORED option: anchored, it must
   match the whole name; unanchored, any suffix after a '/'.  */
TEST (add_wildcards_keep_anchoring)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "a*", W | A);
  CHECK_INT (ex->head->v.pat.exclude[0].options, W | A);
  CHECK (excluded_file_name (ex, "a.c"));
  CHECK (!excluded_file_name (ex, "d/a.c"));
  free_exclude (ex);
  ex = new_exclude ();
  add_exclude (ex, "a*", W);
  CHECK (excluded_file_name (ex, "a.c"));
  CHECK (excluded_file_name (ex, "d/a.c"));
  free_exclude (ex);
}
