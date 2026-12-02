/* xmemcoll.c (gnulib): xmemcoll, xmemcoll0 and collate_error, which sort's
   compare and keycompare use in a locale other than C/POSIX.  A collation
   error cannot be produced with glibc in the available locales, so memcoll
   and memcoll0 are wrapped in this test TU to fail on demand; otherwise
   they are the real ones (memcoll.o).  */
#include <config.h>
#include <errno.h>
#include "memcoll.h"

static int coll_errno;      /* nonzero: memcoll/memcoll0 fail with this */
static size_t last_len[2];

static int
t_memcoll (char *a, size_t alen, char *b, size_t blen)
{
  last_len[0] = alen, last_len[1] = blen;
  int r = memcoll (a, alen, b, blen);
  if (coll_errno)
    errno = coll_errno;
  return r;
}

static int
t_memcoll0 (char const *a, size_t asize, char const *b, size_t bsize)
{
  last_len[0] = asize, last_len[1] = bsize;
  int r = memcoll0 (a, asize, b, bsize);
  if (coll_errno)
    errno = coll_errno;
  return r;
}

#define memcoll t_memcoll
#define memcoll0 t_memcoll0
#include "xmemcoll.c"
#undef memcoll
#undef memcoll0
#include <locale.h>
#include "unit.h"

SIGNATURE (collate_error, void, int, char const *, size_t, char const *, size_t);
SIGNATURE (xmemcoll, int, char *, size_t, char *, size_t);
SIGNATURE (xmemcoll0, int, char const *, size_t, char const *, size_t);

static void
locale_is (char const *name)
{
  if (!setlocale (LC_ALL, name))
    UNIT_FAIL ("setlocale %s", name);
}

static void
file_is (char const *path, char const *expected)
{
  char *got = read_file (path);
  if (!got || strcmp (got, expected) != 0)
    {
      /* stderr may be the captured file: report on stdout too.  */
      printf ("    %s is \"%s\", expected \"%s\"\n", path, got ? got : "(null)", expected);
      fflush (stdout);
      UNIT_FAIL ("%s is \"%s\", expected \"%s\"", path, got ? got : "(null)", expected);
    }
  free (got);
}

/* ---- xmemcoll ---- */

TEST (xmemcoll_compares)
{
  locale_is ("C");
  char a[] = "abcX", b[] = "abdY";
  CHECK (xmemcoll (a, 3, b, 3) < 0);
  CHECK (xmemcoll (b, 3, a, 3) > 0);
  CHECK_INT (xmemcoll (a, 2, b, 2), 0);
  CHECK_STR (a, "abcX");                 /* bytes after the keys restored */
  CHECK_STR (b, "abdY");
  CHECK_INT (last_len[0], 2);
  CHECK_INT (last_len[1], 2);
}

TEST (xmemcoll_utf8_locale)
{
  locale_is ("C.UTF-8");
  char a[] = "\xc3\xa9", b[] = "z";
  CHECK (xmemcoll (a, 2, b, 1) > 0);
  CHECK (xmemcoll (b, 1, a, 2) < 0);
}

TEST (xmemcoll_error_exits)
{
  locale_is ("C");
  char a[] = "a\nb", b[] = "c";
  coll_errno = EINVAL;
  capture (stderr, "err");
  CHECK_EXITS (EXIT_FAILURE, xmemcoll (a, 3, b, 1));
  file_is ("err",
           "sort: string comparison failed: Invalid argument\n"
           "sort: Set LC_ALL='C' to work around the problem.\n"
           "sort: The strings compared were 'a\\nb' and 'c'.\n");
}

TEST (xmemcoll_error_uses_exit_failure)
{
  /* sort sets exit_failure to 2 (SORT_FAILURE).  */
  locale_is ("C");
  exit_failure = 2;
  char a[] = "x", b[] = "y";
  coll_errno = EILSEQ;
  capture (stderr, "err");
  CHECK_EXITS (2, xmemcoll (a, 1, b, 1));
}

TEST (xmemcoll_equal_bytes_never_fail)
{
  /* A stale errno is not taken for a collation error.  */
  locale_is ("C");
  char a[] = "same", b[] = "same";
  errno = EIO;
  CHECK_INT (xmemcoll (a, 4, b, 4), 0);
  CHECK_ERRNO (0);
}

/* ---- xmemcoll0 ---- */

TEST (xmemcoll0_compares)
{
  locale_is ("C");
  CHECK (xmemcoll0 ("abc", 4, "abd", 4) < 0);
  CHECK (xmemcoll0 ("abd", 4, "abc", 4) > 0);
  CHECK_INT (xmemcoll0 ("abc", 4, "abc", 4), 0);
  CHECK (xmemcoll0 ("a\0b", 4, "a\0c", 4) < 0);
  CHECK_INT (last_len[0], 4);
}

TEST (xmemcoll0_error_quotes_without_final_nul)
{
  locale_is ("C");
  coll_errno = EINVAL;
  capture (stderr, "err");
  CHECK_EXITS (EXIT_FAILURE, xmemcoll0 ("a\0b", 4, "it's", 5));
  file_is ("err",
           "sort: string comparison failed: Invalid argument\n"
           "sort: Set LC_ALL='C' to work around the problem.\n"
           "sort: The strings compared were 'a\\0b' and 'it\\'s'.\n");
}

TEST (xmemcoll0_error_utf8_quotes)
{
  locale_is ("C.UTF-8");
  coll_errno = EILSEQ;
  capture (stderr, "err");
  CHECK_EXITS (EXIT_FAILURE, xmemcoll0 ("\xc3\xa9", 3, "\xff", 2));
  file_is ("err",
           "sort: string comparison failed: "
           "Invalid or incomplete multibyte or wide character\n"
           "sort: Set LC_ALL='C' to work around the problem.\n"
           "sort: The strings compared were \u2018\xc3\xa9\u2019 and "
           "\u2018\\377\u2019.\n");
}

/* ---- collate_error ---- */

TEST (collate_error_without_errno)
{
  locale_is ("C");
  capture (stderr, "err");
  CHECK_EXITS (EXIT_FAILURE, collate_error (0, "ab", 1, "cd", 2));
  file_is ("err",
           "sort: string comparison failed\n"
           "sort: Set LC_ALL='C' to work around the problem.\n"
           "sort: The strings compared were 'a' and 'cd'.\n");
}

TEST (collate_error_empty_strings)
{
  locale_is ("C");
  exit_failure = 3;
  capture (stderr, "err");
  CHECK_EXITS (3, collate_error (ENOMEM, "", 0, "", 0));
  file_is ("err",
           "sort: string comparison failed: Cannot allocate memory\n"
           "sort: Set LC_ALL='C' to work around the problem.\n"
           "sort: The strings compared were '' and ''.\n");
}

TEST (collate_error_returns_if_exit_failure_is_zero)
{
  /* error () only exits for a nonzero status; with exit_failure 0 (which
     sort never sets) collate_error reports and returns, and xmemcoll
     returns memcoll's result.  */
  locale_is ("C");
  exit_failure = 0;
  capture (stderr, "err");
  collate_error (EINVAL, "p", 1, "q", 1);
  char a[] = "a", b[] = "b";
  coll_errno = EINVAL;
  CHECK (xmemcoll (a, 1, b, 1) < 0);
  CHECK (xmemcoll0 ("b", 2, "a", 2) > 0);
  fflush (stderr);
  file_is ("err",
           "sort: string comparison failed: Invalid argument\n"
           "sort: Set LC_ALL='C' to work around the problem.\n"
           "sort: The strings compared were 'p' and 'q'.\n"
           "sort: string comparison failed: Invalid argument\n"
           "sort: Set LC_ALL='C' to work around the problem.\n"
           "sort: The strings compared were 'a' and 'b'.\n"
           "sort: string comparison failed: Invalid argument\n"
           "sort: Set LC_ALL='C' to work around the problem.\n"
           "sort: The strings compared were 'b' and 'a'.\n");
}
