/* lib/localeinfo.c: using_simple_locale and init_localeinfo in a locale
   whose collation is not byte order.  The agent-c image has only C and
   C.UTF-8, whose single-byte collation is byte order, so strcoll is
   replaced for this translation unit by a wrapper that can disagree with
   byte order at one chosen pair.  */
#include <config.h>
#include <string.h>

static int unit_strcoll (char const *, char const *);
#define strcoll unit_strcoll
#include "localeinfo.c"
#undef strcoll
#include "unit.h"

SIGNATURE (using_simple_locale, bool, bool);
SIGNATURE (init_localeinfo, void, struct localeinfo *);

/* When FAKE_AT >= 0, comparing the one-byte string {FAKE_AT} with
   {FAKE_AT + 1} returns FAKE_RESULT; everything else is the real strcoll. */
static int fake_at = -1, fake_result;
static int ncalls;

static int
unit_strcoll (char const *a, char const *b)
{
  ncalls++;
  if (fake_at >= 0 && (unsigned char) a[0] == fake_at
      && (unsigned char) b[0] == fake_at + 1 && !a[1] && !b[1])
    return fake_result;
  return strcoll (a, b);
}

TEST (simple_when_collation_is_byte_order)
{
  setlocale (LC_ALL, "C");
  ncalls = 0;
  CHECK (using_simple_locale (false));
  CHECK_INT (ncalls, UCHAR_MAX);         /* every adjacent pair checked */
  /* Multibyte: no collation check at all.  */
  ncalls = 0;
  CHECK (!using_simple_locale (true));
  CHECK_INT (ncalls, 0);
}

TEST (not_simple_when_two_bytes_collate_equal)
{
  setlocale (LC_ALL, "C");
  fake_at = 'b';
  fake_result = 0;
  ncalls = 0;
  CHECK (!using_simple_locale (false));
  CHECK_INT (ncalls, 'b' + 1);           /* stops at the first disagreement */
}

TEST (not_simple_when_bytes_collate_reversed)
{
  setlocale (LC_ALL, "C");
  fake_at = 0;
  fake_result = 1;
  CHECK (!using_simple_locale (false));
  fake_at = 254;
  CHECK (!using_simple_locale (false));
  fake_result = -1;                      /* agreeing: still simple */
  CHECK (using_simple_locale (false));
}

TEST (init_localeinfo_records_non_simple_locale)
{
  setlocale (LC_ALL, "C");
  fake_at = 'A';
  fake_result = 1;
  struct localeinfo li;
  init_localeinfo (&li);
  CHECK (!li.simple);
  CHECK (!li.multibyte);
  CHECK (!li.using_utf8);
  CHECK_INT (li.sbclen['A'], 1);
}
