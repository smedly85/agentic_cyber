/* memcoll.c (gnulib): strcoll_loop, memcoll and memcoll0, the locale
   comparison sort uses outside the C locale.  glibc's strcoll never fails
   in the available locales, so strcoll is wrapped in this test TU to set
   errno on demand (and to count calls); otherwise it is the real one.  */
#include <config.h>
#include <string.h>
#include <errno.h>

static int coll_errno;      /* nonzero: strcoll sets errno to this */
static int coll_equal;      /* nonzero: strcoll reports every pair equal */
static int coll_calls;

static int
t_strcoll (char const *a, char const *b)
{
  coll_calls++;
  int r = coll_equal ? 0 : strcoll (a, b);
  if (coll_errno)
    errno = coll_errno;
  return r;
}

#define strcoll t_strcoll
#include "memcoll.c"
#undef strcoll
#include <locale.h>
#include "unit.h"

SIGNATURE (strcoll_loop, int, char const *, size_t, char const *, size_t);
SIGNATURE (memcoll, int, char *, size_t, char *, size_t);
SIGNATURE (memcoll0, int, char const *, size_t, char const *, size_t);

#define SGN(x) (((x) > 0) - ((x) < 0))

static void
locale_is (char const *name)
{
  if (!setlocale (LC_ALL, name))
    UNIT_FAIL ("setlocale %s", name);
}

/* ---- strcoll_loop ---- */

TEST (loop_single_strings)
{
  locale_is ("C");
  errno = EINVAL;
  CHECK (strcoll_loop ("a", 2, "b", 2) < 0);
  CHECK_ERRNO (0);
  CHECK (strcoll_loop ("b", 2, "a", 2) > 0);
  CHECK (strcoll_loop ("B", 2, "a", 2) < 0);
  coll_calls = 0;
  CHECK_INT (strcoll_loop ("same", 5, "same", 5), 0);
  CHECK_INT (coll_calls, 1);
}

TEST (loop_steps_over_nuls)
{
  locale_is ("C");
  coll_calls = 0;
  CHECK (strcoll_loop ("a\0b", 4, "a\0c", 4) < 0);
  CHECK_INT (coll_calls, 2);
  CHECK (strcoll_loop ("a\0c", 4, "a\0b", 4) > 0);
  CHECK_INT (strcoll_loop ("a\0b", 4, "a\0b", 4), 0);
  CHECK_INT (strcoll_loop ("\0\0", 3, "\0\0", 3), 0);
}

TEST (loop_shorter_runs_out_first)
{
  locale_is ("C");
  CHECK_INT (strcoll_loop ("a", 2, "a\0b", 4), -1);
  CHECK_INT (strcoll_loop ("a\0b", 4, "a", 2), 1);
  CHECK_INT (strcoll_loop ("a", 2, "a\0", 3), -1);   /* an empty part counts */
  CHECK_INT (strcoll_loop ("\0", 2, "", 1), 1);
}

TEST (loop_stops_on_error)
{
  locale_is ("C");
  coll_errno = EINVAL;
  coll_calls = 0;
  int r = strcoll_loop ("a\0b", 4, "a\0c", 4);
  CHECK_ERRNO (EINVAL);
  CHECK_INT (r, 0);            /* strcoll's result, though the parts differ */
  CHECK_INT (coll_calls, 1);
  r = strcoll_loop ("x", 2, "y", 2);
  CHECK_ERRNO (EINVAL);
  CHECK (r < 0);
}

TEST (loop_utf8_locale)
{
  locale_is ("C.UTF-8");
  CHECK (strcoll_loop ("\xc3\xa9", 3, "z", 2) > 0);
  CHECK (strcoll_loop ("a", 2, "\xc3\xa9", 3) < 0);
  CHECK_ERRNO (0);
}

/* ---- memcoll ---- */

TEST (memcoll_equal_bytes_skip_strcoll)
{
  locale_is ("C");
  char a[] = "abcX", b[] = "abcY";
  errno = EIO;
  coll_calls = 0;
  CHECK_INT (memcoll (a, 3, b, 3), 0);
  CHECK_ERRNO (0);
  CHECK_INT (coll_calls, 0);
  CHECK_INT (memcoll (a, 0, b, 0), 0);
  CHECK_INT (coll_calls, 0);
}

TEST (memcoll_restores_following_bytes)
{
  locale_is ("C");
  char a[] = "abcX", b[] = "abdY";
  CHECK (memcoll (a, 3, b, 3) < 0);
  CHECK_ERRNO (0);
  CHECK_STR (a, "abcX");
  CHECK_STR (b, "abdY");
  CHECK (memcoll (b, 3, a, 3) > 0);
  CHECK_STR (a, "abcX");
  CHECK_STR (b, "abdY");
}

TEST (memcoll_lengths)
{
  locale_is ("C");
  char a[] = "abcZ", b[] = "abcZ";
  CHECK (memcoll (a, 2, b, 3) < 0);     /* "ab" < "abc" */
  CHECK (memcoll (a, 3, b, 2) > 0);
  CHECK_STR (a, "abcZ");
  CHECK_STR (b, "abcZ");
  CHECK (memcoll (a, 0, b, 1) < 0);
  CHECK (memcoll (a, 1, b, 0) > 0);
}

TEST (memcoll_embedded_nul)
{
  locale_is ("C");
  char a[] = { 'a', 0, 'b', '!' }, b[] = { 'a', 0, 'c', '?' };
  CHECK (memcoll (a, 3, b, 3) < 0);
  CHECK_INT (a[3], '!');
  CHECK_INT (b[3], '?');
  char c[] = { 'a', 0, '#' };
  CHECK (memcoll (c, 2, b, 3) < 0);     /* "a\0" < "a\0c" */
  CHECK_INT (c[2], '#');
}

TEST (memcoll_error_restores_and_reports)
{
  locale_is ("C");
  char a[] = "keyA", b[] = "keyB";
  coll_errno = EILSEQ;
  memcoll (a, 3, b, 4);
  CHECK_ERRNO (EILSEQ);
  CHECK_STR (a, "keyA");
  CHECK_STR (b, "keyB");
  /* Equal bytes are not compared, so there is no error.  */
  memcoll (a, 3, b, 3);
  CHECK_ERRNO (0);
}

TEST (memcoll_utf8_locale)
{
  locale_is ("C.UTF-8");
  char a[] = "\xc3\xa9t\xc3\xa9", b[] = "zoo";
  CHECK (memcoll (a, 5, b, 3) > 0);
  CHECK (SGN (memcoll (b, 3, a, 5)) == -1);
  CHECK_STR (a, "\xc3\xa9t\xc3\xa9");
}

/* ---- memcoll0 ---- */

TEST (memcoll0_equal_blocks)
{
  locale_is ("C");
  errno = EIO;
  coll_calls = 0;
  CHECK_INT (memcoll0 ("abc", 4, "abc", 4), 0);
  CHECK_ERRNO (0);
  CHECK_INT (coll_calls, 0);
  CHECK_INT (memcoll0 ("a\0b", 4, "a\0b", 4), 0);
  CHECK_INT (coll_calls, 0);
}

TEST (memcoll0_compares)
{
  locale_is ("C");
  CHECK (memcoll0 ("abc", 4, "abd", 4) < 0);
  CHECK (memcoll0 ("abd", 4, "abc", 4) > 0);
  CHECK (memcoll0 ("ab", 3, "abc", 4) < 0);
  CHECK_INT (memcoll0 ("a\0b", 4, "a", 2), 1);
  CHECK_INT (memcoll0 ("a", 2, "a\0b", 4), -1);
  CHECK_INT (memcoll0 ("", 1, "\0", 2), -1);
  CHECK_ERRNO (0);
}

TEST (memcoll0_error)
{
  locale_is ("C");
  coll_errno = ENOMEM;
  memcoll0 ("x", 2, "y", 2);
  CHECK_ERRNO (ENOMEM);
}

/* ---- gaps found by mutation testing ---- */

TEST (loop_collation_equal_parts_count_sizes)
{
  /* Strings that collate equal but differ in bytes (possible in real
     locales; modelled here by a strcoll that sees no difference): the
     loop walks every NUL-separated part, and then the one with fewer
     parts sorts first.  */
  locale_is ("C");
  coll_equal = 1;
  CHECK_INT (strcoll_loop ("a", 2, "b", 2), 0);
  CHECK_INT (strcoll_loop ("a", 2, "b\0c", 4), -1);
  CHECK_INT (strcoll_loop ("a\0c", 4, "b", 2), 1);
  CHECK_INT (strcoll_loop ("a\0c", 4, "b\0d", 4), 0);
  char a[] = "aX", b[] = "bcY";
  CHECK_INT (memcoll (a, 1, b, 1), 0);
  CHECK_ERRNO (0);
  CHECK_INT (memcoll (a, 1, b, 2), 0);    /* still one part each */
  CHECK_STR (a, "aX");
  CHECK_STR (b, "bcY");
  CHECK_INT (memcoll0 ("a", 2, "b", 2), 0);
  CHECK_INT (memcoll0 ("a", 2, "b\0c", 4), -1);
}
