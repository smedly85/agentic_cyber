/* lib/exclude.c matching: fnmatch_pattern_has_wildcards (), unescape_pattern (),
   fnmatch_no_wildcards (), exclude_fnmatch (), exclude_patopts (),
   file_pattern_matches (), file_name_matches (), excluded_file_name () and the
   hash helpers string_hasher (), string_hasher_ci (), string_compare (),
   string_compare_ci ().  grep uses EXCLUDE_WILDCARDS, plus EXCLUDE_ANCHORED for
   names met while recursing and EXCLUDE_INCLUDE for --include; the other
   options are tested too, since the functions take them.  */
#include <config.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include "xalloc.h"

/* An optional electric fence for exclude.c's xmalloc (): armed, the next
   allocation ends exactly at a PROT_NONE page, so writing past the requested
   size faults.  free () releases such a block with munmap.  */
static bool fence_armed;
static char *fence_block;
static size_t fence_len;
static void *
fence_xmalloc (size_t n)
{
  if (!fence_armed)
    return xmalloc (n);
  fence_armed = false;
  long pg = sysconf (_SC_PAGESIZE);
  size_t data = (n + pg - 1) / pg * pg;
  fence_len = data + pg;
  fence_block = mmap (nullptr, fence_len, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (fence_block == MAP_FAILED)
    abort ();
  mprotect (fence_block + data, pg, PROT_NONE);
  return fence_block + data - n;
}
static void
fence_free (void *p)
{
  if (fence_block && (char *) p >= fence_block && (char *) p < fence_block + fence_len)
    {
      munmap (fence_block, fence_len);
      fence_block = nullptr;
    }
  else
    free (p);
}
#define xmalloc fence_xmalloc
#define free fence_free

#include "exclude.c"
#include "unit.h"
#include <locale.h>

SIGNATURE (fnmatch_pattern_has_wildcards, bool, const char *, int);
SIGNATURE (unescape_pattern, void, char *);
SIGNATURE (fnmatch_no_wildcards, int, const char *, const char *, int);
SIGNATURE (exclude_fnmatch, bool, const char *, const char *, int);
SIGNATURE (exclude_patopts, bool, const struct patopts *, const char *);
SIGNATURE (file_pattern_matches, bool, const struct exclude_segment *, const char *);
SIGNATURE (file_name_matches, bool, const struct exclude_segment *, const char *,
           char *);
SIGNATURE (excluded_file_name, bool, const struct exclude *, const char *);
SIGNATURE (string_hasher, size_t, const void *, size_t);
SIGNATURE (string_hasher_ci, size_t, const void *, size_t);
SIGNATURE (string_compare, bool, const void *, const void *);
SIGNATURE (string_compare_ci, bool, const void *, const void *);

enum { W = EXCLUDE_WILDCARDS, A = EXCLUDE_ANCHORED, I = EXCLUDE_INCLUDE,
       R = EXCLUDE_REGEX };

/* ---- fnmatch_pattern_has_wildcards ---- */

TEST (has_wildcards_plain)
{
  CHECK (!fnmatch_pattern_has_wildcards ("", W));
  CHECK (!fnmatch_pattern_has_wildcards ("abc.d{e}(f)", W));
  CHECK (!fnmatch_pattern_has_wildcards ("a+b@c!d", W));
  CHECK (!fnmatch_pattern_has_wildcards ("dir/file", 0));
}

TEST (has_wildcards_glob_specials)
{
  CHECK (fnmatch_pattern_has_wildcards ("*.c", W));
  CHECK (fnmatch_pattern_has_wildcards ("a?", 0));
  CHECK (fnmatch_pattern_has_wildcards ("x[ab]", W));
  CHECK (fnmatch_pattern_has_wildcards ("[", W));
  CHECK (fnmatch_pattern_has_wildcards ("abc*", W));
}

TEST (has_wildcards_backslash)
{
  /* A backslash escapes the next character...  */
  CHECK (!fnmatch_pattern_has_wildcards ("a\\*", W));
  CHECK (!fnmatch_pattern_has_wildcards ("\\?\\[\\\\", W));
  CHECK (fnmatch_pattern_has_wildcards ("\\\\*", W));
  /* ...but not with FNM_NOESCAPE, and not past the end.  */
  CHECK (fnmatch_pattern_has_wildcards ("a\\*", W | FNM_NOESCAPE));
  CHECK (!fnmatch_pattern_has_wildcards ("a\\", W));
  CHECK (!fnmatch_pattern_has_wildcards ("a\\", W | FNM_NOESCAPE));
}

TEST (has_wildcards_regex)
{
  static char const *const yes[] = { "a.b", "{", "}", "(", ")", "*", "?", "[", nullptr };
  for (char const *const *p = yes; *p; p++)
    CHECK (fnmatch_pattern_has_wildcards (*p, R));
  /* With EXCLUDE_REGEX a backslash does not hide the next character.  */
  CHECK (fnmatch_pattern_has_wildcards ("\\.", R));
  CHECK (!fnmatch_pattern_has_wildcards ("\\a", R));
  CHECK (!fnmatch_pattern_has_wildcards ("abc", R));
  CHECK (!fnmatch_pattern_has_wildcards ("a+b", R));
}

TEST (has_wildcards_extmatch)
{
  CHECK (fnmatch_pattern_has_wildcards ("+(a)", FNM_EXTMATCH));
  CHECK (fnmatch_pattern_has_wildcards ("x@(a)", FNM_EXTMATCH));
  CHECK (fnmatch_pattern_has_wildcards ("!(a)", FNM_EXTMATCH));
  CHECK (!fnmatch_pattern_has_wildcards ("+a", FNM_EXTMATCH));
  CHECK (!fnmatch_pattern_has_wildcards ("+", FNM_EXTMATCH));
  CHECK (!fnmatch_pattern_has_wildcards ("+(a)", W));
  CHECK (!fnmatch_pattern_has_wildcards ("(a)", FNM_EXTMATCH));
}

/* ---- unescape_pattern ---- */

static void
check_unescape (char const *in, char const *out)
{
  char buf[64];
  strcpy (buf, in);
  unescape_pattern (buf);
  CHECK_STR (buf, out);
}

TEST (unescape_pattern_cases)
{
  check_unescape ("", "");
  check_unescape ("abc", "abc");
  check_unescape ("a\\*b", "a*b");
  check_unescape ("\\a\\b", "ab");
  check_unescape ("a\\\\b", "a\\b");
  check_unescape ("\\\\\\\\", "\\\\");
  /* A final lone backslash stays.  */
  check_unescape ("ab\\", "ab\\");
  check_unescape ("\\", "\\");
}

/* ---- fnmatch_no_wildcards ---- */

TEST (no_wildcards_exact)
{
  CHECK_INT (fnmatch_no_wildcards ("abc", "abc", 0), 0);
  CHECK (fnmatch_no_wildcards ("abc", "abd", 0) < 0);
  CHECK (fnmatch_no_wildcards ("abd", "abc", 0) > 0);
  CHECK (fnmatch_no_wildcards ("a*", "abc", 0) != 0);
  CHECK_INT (fnmatch_no_wildcards ("a*", "a*", 0), 0);
  CHECK (fnmatch_no_wildcards ("abc", "ABC", 0) != 0);
}

TEST (no_wildcards_casefold)
{
  CHECK_INT (fnmatch_no_wildcards ("abc", "ABC", FNM_CASEFOLD), 0);
  CHECK (fnmatch_no_wildcards ("abc", "ABD", FNM_CASEFOLD) < 0);
  CHECK (fnmatch_no_wildcards ("abc", "abc/d", FNM_CASEFOLD) != 0);
}

TEST (no_wildcards_leading_dir)
{
  CHECK_INT (fnmatch_no_wildcards ("a", "a", FNM_LEADING_DIR), 0);
  CHECK_INT (fnmatch_no_wildcards ("a", "a/b/c", FNM_LEADING_DIR), 0);
  CHECK_INT (fnmatch_no_wildcards ("a/b", "a/b/c", FNM_LEADING_DIR), 0);
  /* The prefix must end at a '/'.  */
  CHECK_INT (fnmatch_no_wildcards ("a", "ab", FNM_LEADING_DIR), 'b');
  CHECK (fnmatch_no_wildcards ("b", "a/b", FNM_LEADING_DIR) != 0);
  CHECK (fnmatch_no_wildcards ("A", "a/b", FNM_LEADING_DIR) != 0);
}

TEST (no_wildcards_leading_dir_casefold)
{
  int o = FNM_LEADING_DIR | FNM_CASEFOLD;
  CHECK_INT (fnmatch_no_wildcards ("A", "a/b/c", o), 0);
  CHECK_INT (fnmatch_no_wildcards ("a/B", "A/b/c", o), 0);
  CHECK_INT (fnmatch_no_wildcards ("A/B/C", "a/b/c", o), 0);
  /* No prefix matches: nonzero, of the sign of the last comparison.  */
  CHECK (fnmatch_no_wildcards ("b", "a/b", o) > 0);
  CHECK (fnmatch_no_wildcards ("a", "b/c", o) < 0);
  CHECK (fnmatch_no_wildcards ("ab", "a", o) > 0);
  CHECK (fnmatch_no_wildcards ("a", "ab/c", o) < 0);
}

/* ---- exclude_fnmatch ---- */

TEST (exclude_fnmatch_wildcards)
{
  CHECK (exclude_fnmatch ("*.c", "a.c", W | A));
  CHECK (!exclude_fnmatch ("*.c", "a.h", W | A));
  /* Without FNM_PATHNAME '*' crosses '/'.  */
  CHECK (exclude_fnmatch ("*.c", "d/a.c", W | A));
  CHECK (!exclude_fnmatch ("*.c", "d/a.c", W | A | FNM_PATHNAME));
  CHECK (exclude_fnmatch ("*", ".x", W | A));
  CHECK (!exclude_fnmatch ("*", ".x", W | A | FNM_PERIOD));
  CHECK (exclude_fnmatch ("A*", "abc", W | A | FNM_CASEFOLD));
  CHECK (exclude_fnmatch ("a", "a/b", W | A | FNM_LEADING_DIR));
  CHECK (!exclude_fnmatch ("a", "a/b", W | A));
}

TEST (exclude_fnmatch_unanchored_tries_each_component)
{
  CHECK (exclude_fnmatch ("b", "a/b", W));
  CHECK (exclude_fnmatch ("b/c", "a/b/c", W));
  CHECK (!exclude_fnmatch ("b", "a/b", W | A));
  CHECK (!exclude_fnmatch ("b", "a/bc", W));
  /* Runs of slashes: only the last one starts a candidate.  */
  CHECK (exclude_fnmatch ("b", "a//b", W));
  CHECK (!exclude_fnmatch ("/b", "a//b", W));
  /* After a trailing slash the empty suffix is a candidate too.  */
  CHECK (exclude_fnmatch ("", "a/", W));
  CHECK (!exclude_fnmatch ("", "a/", W | A));
  CHECK (exclude_fnmatch ("", "", W));
}

TEST (exclude_fnmatch_without_wildcards_option)
{
  /* fnmatch_no_wildcards is used: '*' is ordinary.  */
  CHECK (!exclude_fnmatch ("*.c", "a.c", A));
  CHECK (exclude_fnmatch ("*.c", "*.c", A));
  CHECK (exclude_fnmatch ("a.c", "d/a.c", 0));
  CHECK (!exclude_fnmatch ("a.c", "d/a.c", A));
  CHECK (exclude_fnmatch ("D", "x/d/e", FNM_LEADING_DIR | FNM_CASEFOLD));
}

/* ---- exclude_patopts / file_pattern_matches ---- */

TEST (patopts_fnmatch_and_regex)
{
  struct patopts p = { .options = W | A, .v.pattern = "*.c" };
  CHECK (exclude_patopts (&p, "x.c"));
  CHECK (!exclude_patopts (&p, "x.h"));
  struct patopts r = { .options = R };
  CHECK (regcomp (&r.v.re, "^a.*c$", REG_NOSUB | REG_EXTENDED) == 0);
  CHECK (exclude_patopts (&r, "abc"));
  CHECK (!exclude_patopts (&r, "abd"));
  CHECK (!exclude_patopts (&r, "xabc"));
  regfree (&r.v.re);
}

TEST (file_pattern_matches_any)
{
  struct patopts pats[3] = {
    { .options = W | A, .v.pattern = "*.c" },
    { .options = W | A, .v.pattern = "x*" },
    { .options = W, .v.pattern = "z" },
  };
  struct exclude_segment seg = { .type = exclude_pattern,
                                 .v.pat = { pats, 3, 3 } };
  CHECK (file_pattern_matches (&seg, "a.c"));
  CHECK (file_pattern_matches (&seg, "xy"));
  CHECK (file_pattern_matches (&seg, "d/z"));
  CHECK (!file_pattern_matches (&seg, "d/x"));
  seg.v.pat.exclude_count = 0;
  CHECK (!file_pattern_matches (&seg, "a.c"));
}

/* ---- file_name_matches (hash segments) ---- */

static struct exclude *
hash_ex (int options, char const *const *names)
{
  struct exclude *ex = new_exclude ();
  for (; *names; names++)
    add_exclude (ex, *names, options);
  CHECK (ex->head && ex->head->type == exclude_hash && !ex->head->next);
  return ex;
}
#define NAMES(...) ((char const *const[]) { __VA_ARGS__, nullptr })

static bool
fnm (struct exclude const *ex, char const *f)
{
  char *buf = malloc (strlen (f) + 1);
  bool r = file_name_matches (ex->head, f, buf);
  free (buf);
  return r;
}

TEST (file_name_matches_anchored)
{
  struct exclude *ex = hash_ex (A, NAMES ("a", "b/c"));
  CHECK (fnm (ex, "a"));
  CHECK (fnm (ex, "b/c"));
  CHECK (!fnm (ex, "x/a"));
  CHECK (!fnm (ex, "a/x"));
  CHECK (!fnm (ex, "A"));
  free_exclude (ex);
}

TEST (file_name_matches_unanchored)
{
  struct exclude *ex = hash_ex (0, NAMES ("a", "b/c"));
  CHECK (fnm (ex, "x/a"));
  CHECK (fnm (ex, "x/y/a"));
  CHECK (fnm (ex, "x/b/c"));
  CHECK (!fnm (ex, "x/a/y"));
  CHECK (!fnm (ex, "xa"));
  CHECK (fnm (ex, "x//a"));
  free_exclude (ex);
}

TEST (file_name_matches_leading_dir)
{
  struct exclude *ex = hash_ex (A | FNM_LEADING_DIR, NAMES ("a", "b/c"));
  CHECK (fnm (ex, "a/x/y"));
  CHECK (fnm (ex, "b/c/d"));
  CHECK (!fnm (ex, "b/x"));
  CHECK (!fnm (ex, "x/a"));
  free_exclude (ex);
  ex = hash_ex (FNM_LEADING_DIR, NAMES ("b"));
  CHECK (fnm (ex, "a/b/c"));
  free_exclude (ex);
}

TEST (file_name_matches_casefold)
{
  struct exclude *ex = hash_ex (A | FNM_CASEFOLD, NAMES ("Make"));
  CHECK (fnm (ex, "make"));
  CHECK (fnm (ex, "MAKE"));
  CHECK (!fnm (ex, "makes"));
  free_exclude (ex);
}

/* ---- excluded_file_name ---- */

static struct exclude *
build (int n, char const *const *pats, int const *opts)
{
  struct exclude *ex = new_exclude ();
  for (int i = 0; i < n; i++)
    add_exclude (ex, pats[i], opts[i]);
  return ex;
}

TEST (excluded_empty_list_includes_everything)
{
  struct exclude *ex = new_exclude ();
  CHECK (!excluded_file_name (ex, "a"));
  CHECK (!excluded_file_name (ex, ""));
  free_exclude (ex);
}

TEST (excluded_exclude_only)
{
  struct exclude *ex = build (2, NAMES ("*.c", "core"), (int[]) { W | A, W | A });
  CHECK (excluded_file_name (ex, "a.c"));
  CHECK (excluded_file_name (ex, "core"));
  CHECK (!excluded_file_name (ex, "a.h"));
  CHECK (!excluded_file_name (ex, "cores"));
  free_exclude (ex);
}

TEST (excluded_include_only)
{
  struct exclude *ex = build (2, NAMES ("*.c", "Makefile"), (int[]) { W | A | I, W | A | I });
  CHECK (!excluded_file_name (ex, "a.c"));
  CHECK (!excluded_file_name (ex, "Makefile"));
  CHECK (excluded_file_name (ex, "a.h"));
  free_exclude (ex);
}

/* The last matching option decides; with no match, the opposite of the first
   option (grep -r --exclude='a*' --include='*b' ... includes "xy").  */
TEST (excluded_exclude_then_include)
{
  struct exclude *ex = build (2, NAMES ("a*", "*b"), (int[]) { W | A, W | A | I });
  CHECK (!excluded_file_name (ex, "ab"));
  CHECK (excluded_file_name (ex, "ac"));
  CHECK (!excluded_file_name (ex, "xb"));
  CHECK (!excluded_file_name (ex, "xy"));
  free_exclude (ex);
}

TEST (excluded_include_then_exclude)
{
  struct exclude *ex = build (2, NAMES ("*b", "a*"), (int[]) { W | A | I, W | A });
  CHECK (excluded_file_name (ex, "ab"));
  CHECK (excluded_file_name (ex, "ac"));
  CHECK (!excluded_file_name (ex, "xb"));
  CHECK (excluded_file_name (ex, "xy"));
  free_exclude (ex);
}

TEST (excluded_mixed_hash_and_pattern_segments)
{
  struct exclude *ex = build (4, NAMES ("keep.c", "*.c", "x", "y*"),
                              (int[]) { W | A | I, W | A, W | A, W | A | I });
  /* Segments, newest first: y* (include), x (hash), *.c, keep.c (include).  */
  CHECK (!excluded_file_name (ex, "y.c"));
  CHECK (excluded_file_name (ex, "x"));
  CHECK (excluded_file_name (ex, "keep.c"));   /* *.c came later */
  CHECK (excluded_file_name (ex, "q.c"));
  CHECK (excluded_file_name (ex, "other"));   /* default: first was --include */
  free_exclude (ex);
}

TEST (excluded_command_line_style_unanchored)
{
  struct exclude *ex = build (2, NAMES ("*.c", "sub"), (int[]) { W, W });
  CHECK (excluded_file_name (ex, "d/a.c"));
  CHECK (excluded_file_name (ex, "d/sub"));
  CHECK (excluded_file_name (ex, "sub"));
  CHECK (!excluded_file_name (ex, "d/sub/x"));
  free_exclude (ex);
}

TEST (excluded_regex)
{
  struct exclude *ex = build (1, NAMES ("^a.*c$"), (int[]) { R });
  CHECK (excluded_file_name (ex, "abc"));
  CHECK (!excluded_file_name (ex, "abd"));
  free_exclude (ex);
  ex = build (1, NAMES ("^A.C$"), (int[]) { R | FNM_CASEFOLD });
  CHECK (excluded_file_name (ex, "abc"));
  free_exclude (ex);
}

/* ---- the hash helpers ---- */

TEST (string_hasher_is_hash_string)
{
  static char const *const s[] = { "", "a", "abc", "dir/file.c", "\377", nullptr };
  for (char const *const *p = s; *p; p++)
    for (size_t n = 1; n < 100; n += 7)
      CHECK_INT (string_hasher (*p, n), hash_string (*p, n));
}

static size_t
ci_ref (char const *s, size_t n)
{
  size_t v = 0;
  for (; *s; s++)
    v = v * 31 + tolower ((unsigned char) *s);
  return v % n;
}

TEST (string_hasher_ci_folds_case)
{
  setlocale (LC_ALL, "C");
  CHECK_INT (string_hasher_ci ("", 97), 0);
  CHECK_INT (string_hasher_ci ("Abc", SIZE_MAX), ci_ref ("abc", SIZE_MAX));
  for (size_t n = 1; n < 300; n += 13)
    {
      CHECK_INT (string_hasher_ci ("MiXeD/Case", n), string_hasher_ci ("mixed/case", n));
      CHECK_INT (string_hasher_ci ("MiXeD/Case", n), ci_ref ("mixed/case", n));
      CHECK (string_hasher_ci ("abc", n) < n);
    }
}

TEST (string_hasher_ci_multibyte_and_errors)
{
  if (!setlocale (LC_ALL, "C.UTF-8"))
    SKIP ("no C.UTF-8 locale");
  /* E acute and e acute hash alike.  */
  CHECK_INT (string_hasher_ci ("\xc3\x89", SIZE_MAX), string_hasher_ci ("\xc3\xa9", SIZE_MAX));
  CHECK_INT (string_hasher_ci ("\xc3\xa9", SIZE_MAX), 0xe9);
  /* An encoding error byte B contributes c32tolower (0) - B, computed in
     the 32-bit wint_t of c32tolower.  */
  size_t err = (wint_t) (c32tolower (0) - 0xff);
  CHECK_INT (err, 4294967041u);
  CHECK_INT (string_hasher_ci ("\xff", SIZE_MAX), err);
  CHECK_INT (string_hasher_ci ("A\xff", SIZE_MAX), string_hasher_ci ("a\xff", SIZE_MAX));
  CHECK_INT (string_hasher_ci ("A\xff", SIZE_MAX), (size_t) 'a' * 31 + err);
}

TEST (string_compare_exact)
{
  CHECK (string_compare ("abc", "abc"));
  CHECK (string_compare ("", ""));
  CHECK (!string_compare ("abc", "ABC"));
  CHECK (!string_compare ("abc", "abcd"));
}

TEST (string_compare_ci_folds)
{
  setlocale (LC_ALL, "C");
  CHECK (string_compare_ci ("abc", "ABC"));
  CHECK (string_compare_ci ("", ""));
  CHECK (!string_compare_ci ("abc", "abd"));
  CHECK (!string_compare_ci ("abc", "ab"));
  if (setlocale (LC_ALL, "C.UTF-8"))
    {
      CHECK (string_compare_ci ("\xc3\x89t\xc3\xa9", "\xc3\xa9T\xc3\x89"));
      CHECK (!string_compare_ci ("\xc3\xa9", "e"));
    }
}

/* ---- additions ---- */

/* A trailing backslash escapes nothing: the scan stops at the terminating
   NUL and never looks at the bytes after it.  */
TEST (has_wildcards_trailing_backslash_stops_at_nul)
{
  static char const buf[] = "a\\\0*?[";
  CHECK (!fnmatch_pattern_has_wildcards (buf, 0));
  CHECK (!fnmatch_pattern_has_wildcards (buf, W | A));
  CHECK (!fnmatch_pattern_has_wildcards (buf, FNM_NOESCAPE));
  CHECK (!fnmatch_pattern_has_wildcards (buf, R));
  static char const buf2[] = "\\\0*";
  CHECK (!fnmatch_pattern_has_wildcards (buf2, 0));
}

/* excluded_file_name () copies F into a buffer of exactly strlen (F) + 1
   bytes for the hash segments: with an electric fence after it, the lookup
   (including FNM_LEADING_DIR truncation and the unanchored suffixes) stays
   inside.  */
TEST (excluded_hash_buffer_fits_name)
{
  struct exclude *ex = new_exclude ();
  add_exclude (ex, "zz", FNM_LEADING_DIR);
  static char const *const names[] = { "a/b/zz/c", "zz", "nomatch/longer/name", "",
                                       nullptr };
  for (char const *const *n = names; *n; n++)
    {
      fence_armed = true;
      bool r = excluded_file_name (ex, *n);
      CHECK (!fence_armed);         /* the fenced block was the copy */
      CHECK (fence_block == nullptr);   /* and it was freed */
      CHECK_INT (r, strcmp (*n, "a/b/zz/c") == 0 || strcmp (*n, "zz") == 0);
    }
  free_exclude (ex);
}
