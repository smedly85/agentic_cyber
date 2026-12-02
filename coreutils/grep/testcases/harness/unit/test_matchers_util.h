/* Shared helpers for the matcher unit tests (test_kwset_*, test_kwsearch_*,
   test_dfasearch_*, test_pcresearch_*, test_searchutils_*).

   Include it after the translation unit and unit.h.  It provides:
   - a deterministic PRNG (rng_*), so the differential tests are repeatable;
   - mkbuf(): a search buffer laid out the way grep's fillbuf lays it out (an
     end-of-line byte before the buffer, the text, and writable slack after it,
     which dfaexec overwrites with a sentinel and restores);
   - use_locale(): setlocale + init_localeinfo + wordinit, as grep's main does;
   - use_mb_locale(): builds and selects a private non-UTF-8 multibyte locale
     ("xx", see below), because the agent-c image has only C, POSIX and C.utf8 and
     no /usr/share/i18n.  It needs localedef; without it the test SKIPs;
   - use_sb_locale(): the same for a private unibyte Latin-5 locale ("l5").  */

#ifndef TEST_MATCHERS_UTIL_H
#define TEST_MATCHERS_UTIL_H

#include <ctype.h>
#include <locale.h>
#include <stdint.h>
#include <search.h>
#include <wchar.h>

/* ---- deterministic PRNG (xorshift64*) ---- */
static uint64_t rng_state = 0x9e3779b97f4a7c15u;
static void rng_seed (uint64_t s) { rng_state = s ? s : 1; }
static uint64_t
rng_next (void)
{
  rng_state ^= rng_state >> 12;
  rng_state ^= rng_state << 25;
  rng_state ^= rng_state >> 27;
  return rng_state * 2685821657736338717u;
}
/* Uniform in [0, n).  */
static unsigned rng_below (unsigned n) { return rng_next () % n; }

/* ---- buffers ---- */

/* Return a buffer B holding the LEN bytes of TEXT, with B[-1] == EOL (as
   grep's buffer has) and 64 writable bytes after B[LEN].  Never freed: each
   test runs in its own process.  */
static char *
mkbuf_eol (char const *text, idx_t len, char eol)
{
  char *mem = malloc (len + 66);
  if (!mem)
    abort ();
  mem[0] = eol;
  memcpy (mem + 1, text, len);
  memset (mem + 1 + len, eol, 65);
  return mem + 1;
}

static char *
mkbuf (char const *text, idx_t len)
{
  return mkbuf_eol (text, len, '\n');
}

/* A pattern as grep passes it to a compile function: LEN bytes in a malloc'd
   buffer (fgrep_to_grep_pattern frees and replaces it) followed by '\n'.  */
static char *
mkpat (char const *text, idx_t len)
{
  char *p = malloc (len + 1);
  if (!p)
    abort ();
  memcpy (p, text, len);
  p[len] = '\n';
  return p;
}

/* ---- locales ---- */

static void
use_locale (char const *name)
{
  if (!setlocale (LC_ALL, name))
    SKIP ("locale %s is not available", name);
  init_localeinfo (&localeinfo);
  wordinit ();
}

/* The private locale "xx" uses glibc's GBK converter (a two-byte encoding whose
   trail bytes include ASCII), with an LC_CTYPE that classifies just the
   characters the tests use:
   - 0x00..0x7F are ASCII, and 0x80 is U+20AC (EURO SIGN, punctuation);
   - 0x81 0x41 is U+4E04 and 0x81 0x5C is U+4E57 (CJK ideographs: alphabetic,
     so word constituents);
   - 0xA8 0x44 is U+2015 (HORIZONTAL BAR), 0xA9 0x5C is U+2010 (HYPHEN) and
     0xA8 0x5C is U+2558 (box drawing): punctuation, not word constituents;
   - 0xFF, and 0x81 followed by a byte below 0x40, are encoding errors.
   Trail bytes can be ASCII, so '\\' (0x5C) and letters such as 'A' (0x41) can
   be the second byte of a character, which is exactly what grep's non-UTF-8
   multibyte code paths (mb_goback, Fexecute's mb_check, the bs_safe test of
   possible_backrefs_in_pattern) guard against.  */
static void
use_mb_locale (void)
{
  FILE *f = fopen ("xx.charmap", "w");
  if (!f)
    UNIT_FAIL ("fopen: %s", strerror (errno));
  fprintf (f, "<code_set_name> GBK\n<escape_char> /\n<comment_char> %%\n"
           "<mb_cur_min> 1\n<mb_cur_max> 2\nCHARMAP\n");
  for (int i = 0; i < 0x80; i++)
    fprintf (f, "<U%04X> /x%02x\n", i, i);
  fprintf (f, "<U20AC> /x80\n<U4E04> /x81/x41\n<U4E57> /x81/x5c\n"
           "<U2015> /xa8/x44\n<U2010> /xa9/x5c\n<U2558> /xa8/x5c\n"
           "END CHARMAP\n");
  fclose (f);
  f = fopen ("xx.src", "w");
  if (!f)
    UNIT_FAIL ("fopen: %s", strerror (errno));
  fprintf (f, "LC_CTYPE\n"
           "upper <U0041>..<U005A>\n"
           "lower <U0061>..<U007A>\n"
           "alpha <U0041>..<U005A>;<U0061>..<U007A>;<U4E04>;<U4E57>\n"
           "digit <U0030>..<U0039>\n"
           "space <U0020>;<U000A>;<U0009>;<U000B>;<U000C>;<U000D>\n"
           "cntrl <U0000>..<U001F>;<U007F>\n"
           "punct <U0021>..<U002F>;<U003A>..<U0040>;<U005B>..<U0060>;"
           "<U007B>..<U007E>;<U20AC>;<U2015>;<U2010>;<U2558>\n"
           "xdigit <U0030>..<U0039>;<U0041>..<U0046>;<U0061>..<U0066>\n"
           "blank <U0020>;<U0009>\n"
           "toupper ");
  for (int c = 'a'; c <= 'z'; c++)
    fprintf (f, "%s(<U%04X>,<U%04X>)", c == 'a' ? "" : ";", c, c - 32);
  fprintf (f, "\ntolower ");
  for (int c = 'A'; c <= 'Z'; c++)
    fprintf (f, "%s(<U%04X>,<U%04X>)", c == 'A' ? "" : ";", c, c + 32);
  fprintf (f, "\nEND LC_CTYPE\n");
  fclose (f);
  if (mkdir ("loc", 0700) != 0)
    UNIT_FAIL ("mkdir loc: %s", strerror (errno));
  /* -c: the source defines only LC_CTYPE, which is all grep's matchers use.  */
  if (system ("localedef -c -f ./xx.charmap -i ./xx.src ./loc/xx >/dev/null 2>&1") < 0
      || !exists ("loc/xx/LC_CTYPE"))
    SKIP ("localedef cannot build the test locale");
  char dir[4096];
  if (!getcwd (dir, sizeof dir - 8))
    UNIT_FAIL ("getcwd: %s", strerror (errno));
  strcat (dir, "/loc");
  setenv ("LOCPATH", dir, 1);
  if (!setlocale (LC_ALL, "xx"))
    SKIP ("the test locale built by localedef does not load");
  if (MB_CUR_MAX != 2)
    UNIT_FAIL ("test locale has MB_CUR_MAX %zu", (size_t) MB_CUR_MAX);
  /* The GBK converter must be there: 0x81 0x41 is one character.  */
  mbstate_t mbs = { 0 };
  if (mbrlen ("\x81\x41", 2, &mbs) != 2)
    SKIP ("glibc's GBK converter is not available");
  init_localeinfo (&localeinfo);
  wordinit ();
}

/* The private unibyte locale "l5" uses glibc's ISO-8859-9 (Latin-5) converter,
   with an LC_CTYPE that classifies just the characters the tests use:
   - 0x00..0x7F are ASCII;
   - 0xE0 is U+00E0 (a with grave), 0xFD is U+0131 (dotless i) and 0xFF is
     U+00FF (y with diaeresis): lowercase letters, so word constituents, that
     the C locale treats as non-characters;
   - 0xA7 is U+00A7 (section sign): punctuation.
   Its toupper maps U+0131 to 'I' while tolower maps 'I' to 'i', exactly as
   glibc's shared "i18n" LC_CTYPE does in every locale that is not Turkish or
   Azeri, so case folding by toupper differs from folding by tolower.  This
   reaches what the C, C.UTF-8 and GBK locales cannot: a unibyte locale with
   letters above 0x7F (sbwordchar[0xFF], PCRE's locale character tables) and
   an asymmetric case mapping.  */
static void
use_sb_locale (void)
{
  FILE *f = fopen ("l5.charmap", "w");
  if (!f)
    UNIT_FAIL ("fopen: %s", strerror (errno));
  fprintf (f, "<code_set_name> ISO-8859-9\n<escape_char> /\n<comment_char> %%\n"
           "<mb_cur_min> 1\n<mb_cur_max> 1\nCHARMAP\n");
  for (int i = 0; i < 0x80; i++)
    fprintf (f, "<U%04X> /x%02x\n", i, i);
  fprintf (f, "<U00A7> /xa7\n<U00E0> /xe0\n<U0131> /xfd\n<U00FF> /xff\n"
           "END CHARMAP\n");
  fclose (f);
  f = fopen ("l5.src", "w");
  if (!f)
    UNIT_FAIL ("fopen: %s", strerror (errno));
  fprintf (f, "LC_CTYPE\n"
           "upper <U0041>..<U005A>\n"
           "lower <U0061>..<U007A>;<U00E0>;<U0131>;<U00FF>\n"
           "alpha <U0041>..<U005A>;<U0061>..<U007A>;<U00E0>;<U0131>;<U00FF>\n"
           "digit <U0030>..<U0039>\n"
           "space <U0020>;<U000A>;<U0009>;<U000B>;<U000C>;<U000D>\n"
           "cntrl <U0000>..<U001F>;<U007F>\n"
           "punct <U0021>..<U002F>;<U003A>..<U0040>;<U005B>..<U0060>;"
           "<U007B>..<U007E>;<U00A7>\n"
           "xdigit <U0030>..<U0039>;<U0041>..<U0046>;<U0061>..<U0066>\n"
           "blank <U0020>;<U0009>\n"
           "toupper ");
  for (int c = 'a'; c <= 'z'; c++)
    fprintf (f, "(<U%04X>,<U%04X>);", c, c - 32);
  fprintf (f, "(<U0131>,<U0049>)\ntolower ");
  for (int c = 'A'; c <= 'Z'; c++)
    fprintf (f, "%s(<U%04X>,<U%04X>)", c == 'A' ? "" : ";", c, c + 32);
  fprintf (f, "\nEND LC_CTYPE\n");
  fclose (f);
  if (mkdir ("loc5", 0700) != 0)
    UNIT_FAIL ("mkdir loc5: %s", strerror (errno));
  if (system ("localedef -c -f ./l5.charmap -i ./l5.src ./loc5/l5 >/dev/null 2>&1") < 0
      || !exists ("loc5/l5/LC_CTYPE"))
    SKIP ("localedef cannot build the unibyte test locale");
  char dir[4096];
  if (!getcwd (dir, sizeof dir - 8))
    UNIT_FAIL ("getcwd: %s", strerror (errno));
  strcat (dir, "/loc5");
  setenv ("LOCPATH", dir, 1);
  if (!setlocale (LC_ALL, "l5"))
    SKIP ("the unibyte test locale built by localedef does not load");
  if (MB_CUR_MAX != 1)
    UNIT_FAIL ("unibyte test locale has MB_CUR_MAX %zu", (size_t) MB_CUR_MAX);
  /* The ISO-8859-9 converter must be there: 0xFD is U+0131.  */
  wchar_t wc = 0;
  mbstate_t mbs = { 0 };
  if (mbrtowc (&wc, "\xfd", 1, &mbs) != 1 || wc != 0x131)
    SKIP ("glibc's ISO-8859-9 converter is not available");
  if (toupper (0xfd) != 'I' || tolower ('I') != 'i' || !isalpha (0xff))
    UNIT_FAIL ("unibyte test locale: unexpected case mapping or classes");
  init_localeinfo (&localeinfo);
  wordinit ();
}

/* ---- driving an execute function the way grep does ---- */

typedef ptrdiff_t (*exec_fn) (void *, char const *, idx_t, idx_t *, char const *);

/* Scan the LEN bytes of TEXT (lines ending in EOL) as grepbuf does, calling
   EX with no start pointer.  Each result must be a whole line (offset at a
   line start, size through its EOL).  Set HIT[i] for each matching line i
   (at most MAXLINES) and return the number of matching lines.  */
static int
exec_lines (exec_fn ex, void *compiled, char const *text, idx_t len, char eol,
            bool *hit, int maxlines)
{
  char *buf = mkbuf_eol (text, len, eol);
  char const *lim = buf + len;
  for (int i = 0; i < maxlines; i++)
    hit[i] = false;
  int n = 0;
  for (char const *p = buf; p < lim; )
    {
      idx_t size = -1;
      ptrdiff_t off = ex (compiled, p, lim - p, &size, NULL);
      if (off < 0)
        break;
      char const *b = p + off;
      if (b == lim)
        break;
      if (b < p || lim < b + size)
        UNIT_FAIL ("execute returned [%td, +%td) outside [0, %td)", off,
                   (ptrdiff_t) size, lim - p);
      if (b != buf && b[-1] != eol)
        UNIT_FAIL ("execute returned offset %td, not a line start", b - buf);
      char const *e = memchr (b, eol, lim - b);
      if (!e || b + size != e + 1)
        UNIT_FAIL ("execute returned size %td, not the line's", (ptrdiff_t) size);
      int line = 0;
      for (char const *q = buf; q < b; q++)
        line += *q == eol;
      if (line < maxlines)
        hit[line] = true;
      n++;
      p = b + size;
    }
  return n;
}

/* Find the matches in one LINE (LEN bytes, ending in EOL) as print_line_middle
   does for -o and --color, calling EX with a start pointer.  Store up to
   MAX nonempty matches as offset/length pairs in OUT; return their number.  */
static int
exec_only (exec_fn ex, void *compiled, char const *line, idx_t len,
           idx_t (*out)[2], int max)
{
  char *beg = mkbuf (line, len);
  char const *lim = beg + len;
  int n = 0;
  idx_t size;
  ptrdiff_t off;
  for (char const *cur = beg;
       cur < lim && 0 <= (off = ex (compiled, beg, lim - beg, &size, cur));
       cur = beg + off + size)
    {
      char const *b = beg + off;
      if (b == lim)
        break;
      if (b < cur || lim < b + size)
        UNIT_FAIL ("match [%td, +%td) outside [%td, %td)", off, (ptrdiff_t) size,
                   cur - beg, lim - beg);
      if (size == 0)
        {
          size = 1;
          continue;
        }
      if (n < max)
        out[n][0] = off, out[n][1] = size;
      n++;
    }
  return n;
}

#endif
