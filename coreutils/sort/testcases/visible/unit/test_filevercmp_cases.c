/* filevercmp.c (gnulib), what sort -V uses: file_prefixlen (suffix
   cutting), order (per-byte weight), verrevcmp (the Debian version
   algorithm), filevercmp and filenvercmp (the special cases for empty
   names and leading dots, the two passes).  */
#include "filevercmp.c"
#include "unit.h"

SIGNATURE (file_prefixlen, idx_t, char const *, ptrdiff_t *);
SIGNATURE (order, int, char const *, idx_t, idx_t);
SIGNATURE (verrevcmp, int, char const *, idx_t, char const *, idx_t);
SIGNATURE (filevercmp, int, char const *, char const *);
SIGNATURE (filenvercmp, int, char const *, ptrdiff_t, char const *, ptrdiff_t);

#define SGN(x) (((x) > 0) - ((x) < 0))

static void
prefix_is (char const *s, ptrdiff_t len, idx_t expected, ptrdiff_t expected_len)
{
  ptrdiff_t l = len;
  idx_t p = file_prefixlen (s, &l);
  if (p != expected || l != expected_len)
    UNIT_FAIL ("file_prefixlen (\"%s\", %td) == %td (len %td), expected %td (len %td)",
               s, len, p, l, expected, expected_len);
}

/* filevercmp and filenvercmp with lengths and with -1 must agree.  */
static int
fv (char const *a, char const *b)
{
  int r = filevercmp (a, b);
  if (SGN (filenvercmp (a, strlen (a), b, strlen (b))) != SGN (r)
      || SGN (filenvercmp (a, -1, b, -1)) != SGN (r))
    UNIT_FAIL ("filevercmp and filenvercmp disagree on \"%s\", \"%s\"", a, b);
  return SGN (r);
}

/* ---- file_prefixlen ---- */

TEST (prefixlen_strings)
{
  prefix_is ("foo.tar.gz", -1, 3, 10);
  prefix_is ("foo", -1, 3, 3);
  prefix_is ("", -1, 0, 0);
  prefix_is (".bashrc", -1, 7, 7);      /* never all of a nonempty name */
  prefix_is ("a.b", -1, 1, 3);
  prefix_is ("a.1", -1, 3, 3);          /* '.' + digit is not a suffix */
  prefix_is ("a.~", -1, 1, 3);
  prefix_is ("a.b.c", -1, 1, 5);
  prefix_is ("a.b1~.c2", -1, 1, 8);
  prefix_is ("a.b-1", -1, 5, 5);        /* a suffix must reach the end */
  prefix_is ("a.", -1, 2, 2);
  prefix_is ("a..b", -1, 2, 4);
  prefix_is ("x.tar.1.gz", -1, 7, 10);
  prefix_is ("..", -1, 2, 2);
  prefix_is ("a.B", -1, 1, 3);
}

TEST (prefixlen_arrays)
{
  prefix_is ("a.bXYZ", 3, 1, 3);       /* only the first 3 bytes count */
  prefix_is ("a.b", 2, 2, 2);          /* "a." */
  prefix_is ("a\0.b", 4, 2, 4);        /* NUL bytes are ordinary */
  prefix_is ("abc", 0, 0, 0);
  prefix_is ("a.bc", 3, 1, 3);
  prefix_is ("a.b.", 4, 4, 4);
}

/* ---- order ---- */

TEST (order_weights)
{
  CHECK_INT (order ("a", 1, 1), -1);   /* end of string */
  CHECK_INT (order ("7", 0, 1), 0);    /* digits */
  CHECK_INT (order ("a", 0, 1), 'a');
  CHECK_INT (order ("Z", 0, 1), 'Z');
  CHECK_INT (order ("~", 0, 1), -2);   /* before everything, even the end */
  CHECK_INT (order (".", 0, 1), '.' + 256);
  CHECK_INT (order ("-", 0, 1), '-' + 256);
  CHECK_INT (order ("\xff", 0, 1), 255 + 256);
  CHECK_INT (order ("\x80", 0, 1), 128 + 256);
  CHECK_INT (order ("\0", 0, 1), 256);
  CHECK_INT (order ("ab", 1, 2), 'b');
}

/* ---- verrevcmp ---- */

static int
vr (char const *a, char const *b)
{
  return verrevcmp (a, strlen (a), b, strlen (b));
}

TEST (verrevcmp_values)
{
  CHECK_INT (vr ("", ""), 0);
  CHECK_INT (vr ("a1", "a2"), -1);
  CHECK_INT (vr ("a01", "a1"), 0);      /* leading zeros */
  CHECK_INT (vr ("123", "129"), -6);    /* first differing digit */
  CHECK_INT (vr ("9", "10"), -1);       /* more digits */
  CHECK_INT (vr ("10", "9"), 1);
  CHECK_INT (vr ("12", "012"), 0);
  CHECK_INT (vr ("1.2", "1.10"), -1);
  CHECK_INT (vr ("a", "b"), -1);
  CHECK_INT (vr ("a~", "a"), -1);       /* ~ before the end */
  CHECK_INT (vr ("a", "a~"), 1);
  CHECK_INT (vr ("a~~", "a~"), -1);
  CHECK_INT (vr ("a.", "a"), '.' + 256 + 1);
  CHECK_INT (vr ("abc", "ab"), 'c' + 1);
  CHECK_INT (vr ("a", "1"), 'a');       /* letters after digits */
  CHECK_INT (vr ("1a2", "1a10"), -1);
  CHECK_INT (vr ("a", "."), 'a' - '.' - 256);  /* letters before others */
  CHECK_INT (vr ("0", ""), 0);          /* a zero is nothing */
  CHECK_INT (vr ("00a", "a"), -97);    /* digit (0) vs letter (97) */
  CHECK_INT (vr ("1~", "1"), -1);
  CHECK_INT (vr ("2.0", "2"), '.' + 256 + 1);
}

TEST (verrevcmp_lengths)
{
  CHECK_INT (verrevcmp ("abc9", 3, "abc1", 3), 0);
  CHECK_INT (verrevcmp ("a\0b", 3, "a\0c", 3), -1);
  CHECK_INT (verrevcmp ("a\0", 2, "a", 1), 256 + 1);
  CHECK_INT (verrevcmp ("x", 0, "y", 0), 0);
}

/* ---- filevercmp / filenvercmp ---- */

TEST (filever_empty_names)
{
  CHECK_INT (filevercmp ("", ""), 0);
  CHECK_INT (filevercmp ("", "a"), -1);
  CHECK_INT (filevercmp ("a", ""), 1);
  CHECK_INT (filevercmp ("", "."), -1);
  CHECK_INT (filenvercmp ("abc", 0, "", -1), 0);
  CHECK_INT (filenvercmp ("abc", 0, "x", 1), -1);
  CHECK_INT (filenvercmp ("x", 1, "abc", 0), 1);
}

TEST (filever_leading_dots)
{
  CHECK_INT (filevercmp (".", ".."), -1);
  CHECK_INT (filevercmp ("..", "."), 1);
  CHECK_INT (filevercmp (".", "."), 0);
  CHECK_INT (filevercmp ("..", ".."), 0);
  CHECK_INT (filevercmp (".", "x"), -1);
  CHECK_INT (filevercmp (".a", "x"), -1);
  CHECK_INT (filevercmp ("x", ".a"), 1);
  CHECK_INT (filevercmp ("..", ".a"), -1);
  CHECK_INT (filevercmp (".a", ".."), 1);
  CHECK_INT (filevercmp (".a", "."), 1);
  CHECK_INT (filevercmp ("...", ".."), 1);
  CHECK_INT (fv (".a1", ".a10"), -1);   /* then version order */
  CHECK_INT (fv (".b", ".a"), 1);
  CHECK_INT (fv ("~", ".x"), 1);         /* the dot rule comes first */
}

TEST (filever_leading_dots_with_lengths)
{
  CHECK_INT (filenvercmp (".x", 1, "..", 2), -1);  /* "." vs ".." */
  CHECK_INT (filenvercmp ("..x", 2, ".", 1), 1);
  CHECK_INT (filenvercmp ("..x", 2, "..y", 2), 0);
  CHECK_INT (filenvercmp (".a", 2, "..z", 2), 1);
  CHECK_INT (filenvercmp ("..z", 2, ".a", 2), -1);
  CHECK_INT (filenvercmp (".", 1, ".", 1), 0);
}

TEST (filever_suffixes)
{
  CHECK_INT (fv ("a.tar.gz", "a-1.tar.gz"), -1);
  CHECK_INT (fv ("foo-1.2.tar.gz", "foo-1.10.tar.gz"), -1);
  CHECK_INT (fv ("foo-1.10.tar.gz", "foo-1.2.tar.gz"), 1);
  CHECK_INT (fv ("a.txt", "a.zip"), -1);  /* equal prefixes: second pass */
  CHECK_INT (fv ("a.zip", "a.txt"), 1);
  CHECK_INT (fv ("a.txt", "a.txt"), 0);
  CHECK_INT (fv ("a", "a.txt"), -1);
  CHECK_INT (fv ("a1.c", "a10.b"), -1);   /* prefixes decide first */
  CHECK_INT (fv ("x.a~", "x.a"), -1);
}

TEST (filever_versions)
{
  CHECK_INT (fv ("a1.2~rc1", "a1.2"), -1);
  CHECK_INT (fv ("b~", "b"), -1);
  CHECK_INT (fv ("a1.0", "a1"), 1);
  CHECK_INT (fv ("a1.1", "a1.0"), 1);
  CHECK_INT (fv ("a1.10", "a1.2"), 1);
  CHECK_INT (fv ("a10", "a2"), 1);
  CHECK_INT (fv ("c-1", "c_1"), -1);
  CHECK_INT (fv ("a", "a0"), 0);          /* a zero adds nothing */
  CHECK_INT (fv ("A", "a"), -1);
  CHECK_INT (fv ("a", "a\xff"), -1);
}

TEST (filever_byte_arrays)
{
  CHECK_INT (filenvercmp ("abc9", 3, "abc1", 3), 0);
  CHECK (filenvercmp ("a\0b", 3, "a\0c", 3) < 0);
  CHECK (filenvercmp ("v1.2XX", 4, "v1.10", 5) < 0);
  CHECK (filenvercmp ("v1.10", 5, "v1.2XX", 4) > 0);
  CHECK_INT (filenvercmp ("f.tar", 5, "f.tar.gz", 5), 0);
}

TEST (filever_antisymmetric)
{
  char const *v[] = { "", ".", "..", ".a", "a", "a1", "a01", "a2", "a10",
                      "a~", "a.b", "a.1", "a.tar.gz", "a-1.tar.gz", "~", "1",
                      "a\xff", "Z" };
  int n = sizeof v / sizeof *v;
  for (int i = 0; i < n; i++)
    for (int j = 0; j < n; j++)
      if (fv (v[i], v[j]) != -fv (v[j], v[i]))
        UNIT_FAIL ("\"%s\" vs \"%s\" not antisymmetric", v[i], v[j]);
}

/* ---- gaps found by mutation testing ---- */

TEST (verrevcmp_first_differing_digit_decides)
{
  /* In a run of digits of equal length, the first difference decides, not
     the last.  */
  CHECK_INT (vr ("12", "21"), -1);
  CHECK_INT (vr ("21", "12"), 1);
  CHECK_INT (vr ("a19", "a91"), -8);
  CHECK_INT (fv ("x12", "x21"), -1);
}

TEST (filever_dotdot_needs_exact_length)
{
  /* Only ".." itself is special: "..1" is an ordinary dot name, after
     ".a" because a letter sorts before '.'.  */
  CHECK_INT (fv (".a", "..1"), -1);
  CHECK_INT (fv ("..1", ".a"), 1);
  CHECK_INT (filenvercmp (".a", 2, "..1", 3), 'a' - '.' - 256);
  CHECK_INT (filenvercmp ("..1", 3, ".a", 2), '.' + 256 - 'a');
  CHECK_INT (fv (".~", "..b"), -1);      /* "..b" has the suffix ".b" */
  CHECK_INT (fv ("..b", ".~"), 1);
  CHECK_INT (fv ("..", "..b"), -1);
  CHECK_INT (fv ("..b", ".."), 1);
}
