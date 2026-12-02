/* sort.c and the locale's collation: keycompare and compare go through
   xmemcoll0 (and so strcoll) exactly when LC_COLLATE is "hard", never for
   an empty key or line, and die with xmemcoll's diagnostic when collation
   fails.  keycompare's translated/ignored key copies live in a 4000-byte
   stack buffer or in an xmalloc'ed one of exactly the size they need,
   which is freed.

   C.UTF-8 collates in code point order, which is byte order, so the only
   way to see whether collation was used is to replace it: this program
   defines strcoll itself (memcoll.o, linked in, resolves to it), and
   wraps sort.c's xmalloc.  */
#include <config.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

enum { COLL_BYTES, COLL_REVERSED, COLL_FAILS };
static int coll_mode;           /* how strcoll behaves */
static int coll_calls;

int
strcoll (char const *a, char const *b)
{
  coll_calls++;
  int r = strcmp (a, b);
  if (coll_mode == COLL_FAILS)
    errno = EILSEQ;
  return coll_mode == COLL_REVERSED ? -r : r;
}

static int xmalloc_calls;
static size_t xmalloc_size;     /* the last request */

#define xmalloc t_xmalloc
#define main sort_main
#include "sort.c"
#undef main
#undef xmalloc
#include <malloc.h>
#include "unit.h"
#include "test_compare_util.h"

/* xalloc.h declared t_xmalloc in xmalloc's place.  */
void *xmalloc (size_t);

void *
t_xmalloc (size_t n)
{
  xmalloc_calls++;
  xmalloc_size = n;
  return xmalloc (n);
}

SIGNATURE (keycompare, int, struct line const *, struct line const *);
SIGNATURE (compare, int, struct line const *, struct line const *);

#define KC(a, b) cmp_lines (keycompare, (a), (b))
#define LC(a, b) cmp_lines (compare, (a), (b))

static size_t
heap_in_use (void)
{
  return mallinfo2 ().uordblks;
}

/* ---- keycompare ---- */

TEST (coll_key_hard_locale_uses_collation)
{
  cmp_locale ("C.UTF-8");
  CHECK (hard_LC_COLLATE);
  coll_mode = COLL_REVERSED;
  cmp_key ("1");
  coll_calls = 0;
  CHECK_INT (KC ("a", "b"), 1);
  CHECK_INT (KC ("b", "a"), -1);
  CHECK (coll_calls >= 2);
  keylist = NULL;
  cmp_key ("2,2");
  CHECK_INT (KC ("x a", "x b"), 1);
  keylist = NULL;
  cmp_key ("1f");                      /* the folded copy is collated too */
  CHECK_INT (KC ("a", "B"), 1);
  keylist = NULL;
  cmp_key ("1d");                      /* and so is the copy without '-' */
  CHECK_INT (KC ("a-", "-b"), 1);
}

TEST (coll_key_soft_locale_never_collates)
{
  cmp_locale ("C");
  CHECK (!hard_LC_COLLATE);
  coll_mode = COLL_FAILS;
  coll_calls = 0;
  cmp_key ("1");
  CHECK_INT (KC ("a", "b"), -1);
  keylist = NULL;
  cmp_key ("1f");
  CHECK_INT (KC ("a", "B"), -1);
  keylist = NULL;
  cmp_key ("1d");
  CHECK_INT (KC ("a-", "-b"), -1);
  CHECK_INT (coll_calls, 0);
}

TEST (coll_key_empty_or_equal_keys_skip_collation)
{
  /* Empty keys are ordered without strcoll, and so are byte-identical
     keys (memcoll0's shortcut): a failing collation is never reached.  */
  cmp_locale ("C.UTF-8");
  coll_mode = COLL_FAILS;
  coll_calls = 0;
  cmp_key ("2,2");
  CHECK_INT (KC ("a", "b x"), -1);
  CHECK_INT (KC ("b x", "a"), 1);
  CHECK_INT (KC ("a", "b"), 0);
  CHECK_INT (KC ("a same", "b same"), 0);
  keylist = NULL;
  cmp_key ("1d");
  CHECK_INT (KC ("--", "-x"), -1);     /* empty only after ignoring */
  CHECK_INT (KC ("-x", "--"), 1);
  CHECK_INT (coll_calls, 0);
}

TEST (coll_key_collation_failure_exits)
{
  cmp_locale ("C.UTF-8");
  exit_failure = SORT_FAILURE;         /* as main sets it */
  coll_mode = COLL_FAILS;
  cmp_key ("2,2");
  capture (stderr, "err");
  CHECK_EXITS (SORT_FAILURE, KC ("1 apple 9", "2 pear 8"));
  /* The strings compared are the keys, not the lines.  */
  cmp_file_is ("err",
               "sort: string comparison failed: Invalid or incomplete "
               "multibyte or wide character\n"
               "sort: Set LC_ALL='C' to work around the problem.\n"
               "sort: The strings compared were ‘ apple’ and "
               "‘ pear’.\n");
}

/* ---- compare ---- */

TEST (coll_line_hard_locale_uses_collation)
{
  cmp_locale ("C.UTF-8");
  coll_mode = COLL_REVERSED;
  coll_calls = 0;
  CHECK_INT (LC ("a", "b"), 1);
  CHECK_INT (LC ("b", "a"), -1);
  CHECK (coll_calls >= 2);
  reverse = true;
  CHECK_INT (LC ("a", "b"), -1);
  /* The last resort after equal keys collates too.  */
  reverse = false;
  cmp_key ("1,1");
  CHECK_INT (LC ("k a", "k b"), 1);
}

TEST (coll_line_soft_locale_never_collates)
{
  cmp_locale ("C");
  coll_mode = COLL_FAILS;
  coll_calls = 0;
  CHECK_INT (LC ("a", "b"), -1);
  CHECK_INT (LC ("b", "a"), 1);
  CHECK_INT (coll_calls, 0);
}

TEST (coll_line_empty_lines_skip_collation)
{
  cmp_locale ("C.UTF-8");
  coll_mode = COLL_FAILS;
  coll_calls = 0;
  CHECK_INT (LC ("", "a"), -1);
  CHECK_INT (LC ("a", ""), 1);
  CHECK_INT (LC ("", ""), 0);
  CHECK_INT (LC ("same", "same"), 0);
  reverse = true;
  CHECK_INT (LC ("", "a"), 1);
  CHECK_INT (LC ("a", ""), -1);
  CHECK_INT (coll_calls, 0);
}

TEST (coll_line_collation_failure_exits)
{
  cmp_locale ("C.UTF-8");
  exit_failure = SORT_FAILURE;
  coll_mode = COLL_FAILS;
  capture (stderr, "err");
  CHECK_EXITS (SORT_FAILURE, LC ("first line", "second"));
  cmp_file_is ("err",
               "sort: string comparison failed: Invalid or incomplete "
               "multibyte or wide character\n"
               "sort: Set LC_ALL='C' to work around the problem.\n"
               "sort: The strings compared were ‘first line’ and "
               "‘second’.\n");
}

TEST (coll_line_unique_and_stable_skip_last_resort)
{
  /* With -u or -s, equal keys end the comparison: no collation of the
     whole lines.  */
  cmp_locale ("C.UTF-8");
  coll_mode = COLL_FAILS;
  cmp_key ("1,1n");
  unique = true;
  coll_calls = 0;
  CHECK_INT (LC ("1 b", "01 a"), 0);
  unique = false;
  stable = true;
  CHECK_INT (LC ("1 b", "01 a"), 0);
  CHECK_INT (coll_calls, 0);
}

/* ---- keycompare's copies of translated or ignored keys ---- */

static int
kc_sizes (size_t la, size_t lb)
{
  /* Keys of LA and LB '7's (the last of B an '8'), compared with -k1nf.  */
  char *a = malloc (la + 1), *b = malloc (lb + 1);
  memset (a, '7', la); a[la] = 0;
  memset (b, '7', lb); b[lb] = 0;
  if (lb)
    b[lb - 1] = '8';
  struct line x, y;
  char *bx = malloc (la + 2), *by = malloc (lb + 2);
  cmp_line (&x, bx, a);
  cmp_line (&y, by, b);
  xmalloc_calls = 0;
  size_t before = heap_in_use ();
  int r = keycompare (&x, &y);
  CHECK_INT (heap_in_use (), before);        /* the copy is freed */
  CHECK (memcmp (bx, a, la) == 0 && bx[la] == 0);
  CHECK (memcmp (by, b, lb) == 0 && by[lb] == 0);
  free (a); free (b); free (bx); free (by);
  return cmp_sign (r);
}

TEST (coll_key_copy_buffer_sizes)
{
  cmp_locale ("C");
  cmp_key ("1nf");
  /* Both copies and their NULs fit in 4000 bytes: the stack is used.  */
  CHECK_INT (kc_sizes (1999, 1999), -1);
  CHECK_INT (xmalloc_calls, 0);
  /* One byte more: exactly lena + 1 + lenb + 1 bytes are allocated.  */
  CHECK_INT (kc_sizes (2000, 1999), 1);
  CHECK_INT (xmalloc_calls, 1);
  CHECK_INT (xmalloc_size, 4001);
  CHECK_INT (kc_sizes (3000, 3000), -1);
  CHECK_INT (xmalloc_calls, 1);
  CHECK_INT (xmalloc_size, 6002);
  /* Without -f, -d or -i nothing is copied.  */
  keylist = NULL;
  cmp_key ("1n");
  CHECK_INT (kc_sizes (3000, 3000), -1);
  CHECK_INT (xmalloc_calls, 0);
}

/* ---- -i/-d keys in the C locale (compared in place) ---- */

TEST (coll_ignore_stops_at_key_end)
{
  /* With -i or -d and no collation, the comparison stops when either key
     ends; the bytes after a key (here the -t separator '~', greater than
     any letter) are never compared.  */
  cmp_locale ("C");
  tab = '~';
  cmp_key ("1,1i");
  CHECK_INT (KC ("ab~z", "abc~z"), -1);
  CHECK_INT (KC ("abc~z", "ab~z"), 1);
  CHECK_INT (KC ("ab~z", "ab~a"), 0);
  keylist = NULL;
  cmp_key ("1,1d");
  CHECK_INT (KC ("ab~z", "abc~z"), -1);
  keylist = NULL;
  cmp_key ("1,1if");
  CHECK_INT (KC ("ab~z", "ABC~z"), -1);
}

/* ---- -V keys with ignored characters ---- */

TEST (coll_version_key_uses_kept_bytes)
{
  /* -V compares the copy without the ignored characters, of its own
     length.  */
  cmp_locale ("C");
  cmp_key ("1Vd");
  CHECK_INT (KC ("a-1", "a1"), 0);
  CHECK_INT (KC ("a1", "a-1"), 0);
  CHECK (KC ("a-2", "a10") < 0);
  keylist = NULL;
  cmp_key ("1Vi");
  CHECK_INT (KC ("v\0011.2", "v1.2"), 0);
}
