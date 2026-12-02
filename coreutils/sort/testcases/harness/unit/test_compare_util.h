/* Helpers for the comparison-layer tests of sort.c (test_sort_cmp*.c).
   Include after sort.c and unit.h.  Static functions only.

   cmp_locale () repeats what sort's main does before any comparison: set the
   locale, record whether LC_COLLATE/LC_TIME are "hard", take the locale's
   decimal point and thousands separator (single byte only), and build the
   character tables with inittables ().
   cmp_key () parses a -k POS1[,POS2] spec exactly as main's 'k' case does,
   with sort.c's own key_init, parse_field_count and set_ordering, and appends
   the key to keylist with insertkey.
   cmp_line () lays out a line as fillbuf does: the delimiter is replaced by
   '\0', length counts it, and keybeg/keylim are precomputed for keylist's
   first key.  */

#ifndef TEST_COMPARE_UTIL_H
#define TEST_COMPARE_UTIL_H

static void
cmp_locale (char const *name)
{
  if (!setlocale (LC_ALL, name))
    UNIT_FAIL ("setlocale (LC_ALL, \"%s\") failed", name);
  hard_LC_COLLATE = hard_locale (LC_COLLATE);
#if HAVE_NL_LANGINFO
  hard_LC_TIME = hard_locale (LC_TIME);
#endif
  struct lconv const *locale = localeconv ();
  decimal_point = locale->decimal_point[0];
  if (! decimal_point || locale->decimal_point[1])
    decimal_point = '.';
  thousands_sep = locale->thousands_sep[0];
  if (thousands_sep && locale->thousands_sep[1])
    thousands_sep_ignored = true;
  if (! thousands_sep || locale->thousands_sep[1])
    thousands_sep = NON_CHAR;
  inittables ();
}

/* Parse SPEC ("2,2n", "1.3b,1.5", "3r", ...) and append it to keylist.  */
static struct keyfield *
cmp_key (char const *spec)
{
  struct keyfield key_buf;
  struct keyfield *key = key_init (&key_buf);
  char const *s = parse_field_count (spec, &key->sword, NULL);
  if (!s || !key->sword--)
    UNIT_FAIL ("bad key start in %s", spec);
  if (*s == '.')
    {
      s = parse_field_count (s + 1, &key->schar, NULL);
      if (!s || !key->schar--)
        UNIT_FAIL ("bad key start char in %s", spec);
    }
  if (! (key->sword || key->schar))
    key->sword = SIZE_MAX;
  s = set_ordering (s, key, bl_start);
  if (*s != ',')
    {
      key->eword = SIZE_MAX;
      key->echar = 0;
    }
  else
    {
      s = parse_field_count (s + 1, &key->eword, NULL);
      if (!s || !key->eword--)
        UNIT_FAIL ("bad key end in %s", spec);
      if (*s == '.')
        s = parse_field_count (s + 1, &key->echar, NULL);
      s = set_ordering (s, key, bl_end);
    }
  if (*s)
    UNIT_FAIL ("stray character in %s", spec);
  insertkey (key);
  struct keyfield *last = keylist;
  while (last->next)
    last = last->next;
  return last;
}

/* Fill L from the LEN bytes at S (which may contain NULs), as fillbuf
   would: BUF gets the bytes and a '\0' in place of the delimiter.  */
static void
cmp_line_mem (struct line *l, char *buf, char const *s, size_t len)
{
  memcpy (buf, s, len);
  buf[len] = '\0';
  l->text = buf;
  l->length = len + 1;
  l->keybeg = l->keylim = NULL;
  struct keyfield const *key = keylist;
  if (key)
    {
      char *p = buf + len;
      l->keylim = key->eword == SIZE_MAX ? p : limfield (l, key);
      if (key->sword != SIZE_MAX)
        l->keybeg = begfield (l, key);
      else
        {
          char *start = buf;
          if (key->skipsblanks)
            while (blanks[to_uchar (*start)])
              start++;
          l->keybeg = start;
        }
    }
}

static void
cmp_line (struct line *l, char *buf, char const *s)
{
  cmp_line_mem (l, buf, s, strlen (s));
}

static int
cmp_sign (int v)
{
  return (v > 0) - (v < 0);
}

/* Sign of compare () / keycompare () on two strings.  */
static int
cmp_lines (int (*fn) (struct line const *, struct line const *),
           char const *a, char const *b)
{
  size_t la = strlen (a), lb = strlen (b);
  char *ba = malloc (la + 2), *bb = malloc (lb + 2);
  struct line x, y;
  cmp_line (&x, ba, a);
  cmp_line (&y, bb, b);
  int r = fn (&x, &y);
  /* The comparison must leave both lines as they were.  */
  if (memcmp (ba, a, la) != 0 || ba[la] != '\0'
      || memcmp (bb, b, lb) != 0 || bb[lb] != '\0')
    UNIT_FAIL ("comparing \"%s\" and \"%s\" modified a line", a, b);
  free (ba);
  free (bb);
  return cmp_sign (r);
}

/* Read the whole file PATH (as read_file) and compare it with EXPECTED.  */
static void
cmp_file_is (char const *path, char const *expected)
{
  char *got = read_file (path);
  if (!got)
    UNIT_FAIL ("cannot read %s", path);
  if (strcmp (got, expected) != 0)
    {
      /* stderr may be the captured file: report on stdout too.  */
      printf ("    %s is \"%s\", expected \"%s\"\n", path, got, expected);
      fflush (stdout);
      UNIT_FAIL ("%s is \"%s\", expected \"%s\"", path, got, expected);
    }
  free (got);
}

#endif
