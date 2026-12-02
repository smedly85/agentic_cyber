/* lib/dfa.c against glibc's regex: for many generated patterns (fixed
   seed, so every run is identical) the searching DFA that dfacomp builds
   must accept exactly the lines that re_search accepts, as grep relies on
   (grep only asks regex when the DFA sets *BACKREF).  The patterns combine
   literals, '.', bracket expressions, \w \W \s \S, the anchors ^ $ \< \>
   \b \B \` \', grouping, alternation, * + ? and intervals, in BRE and ERE,
   with and without case folding, in C and C.UTF-8; the lines mix word
   characters, spaces, multibyte characters and encoding errors.  This
   exercises build_state's context handling (newline/letter/other
   transitions and constraint elimination), state_index, the epsilon
   closure, dfaoptimize/merge_nfa_state, the transition caches and
   dfaexec_main's newline handling, all compared with an independent
   implementation.

   The exact (non-searching) DFA is compared with re_match at the start
   of each line.  Then the same patterns run over a buffer of many lines
   at once, the way grep calls dfaexec: the first match must be in the
   first line regex accepts, and *COUNT must be the number of line
   terminators before it.  Lines end in a newline, or in NUL as with
   grep -z (DFA_EOL_NUL); the other byte then occurs inside lines.  */
#include "dfa.c"
#include "unit.h"
#include "test_dfa_util.h"
#include <regex.h>

static unsigned long long rng_state;

/* Stray-backslash and similar warnings go to a file; failures are
   reported on the real stderr.  */
static int real_stderr = -1;
#define DFAIL(...) \
  do { fflush (stderr); if (0 <= real_stderr) dup2 (real_stderr, 2); \
       UNIT_FAIL (__VA_ARGS__); } while (0)

static unsigned
rnd (unsigned n)
{
  rng_state ^= rng_state << 13;
  rng_state ^= rng_state >> 7;
  rng_state ^= rng_state << 17;
  return rng_state % n;
}

struct gen
{
  char buf[512];
  int len;
  bool ere;
  int loc;
};

enum { LOC_C, LOC_UTF8, LOC_EUCJP };

static void
put (struct gen *g, char const *s)
{
  int n = strlen (s);
  if (g->len + n < (int) sizeof g->buf - 1)
    {
      memcpy (g->buf + g->len, s, n);
      g->len += n;
      g->buf[g->len] = '\0';
    }
}

static void gen_alt (struct gen *g, int depth);

/* An operand (something a postfix operator may follow).  */
static void
gen_atom (struct gen *g, int depth)
{
  static char const *const sb[] = {
    "a", "b", "A", "_", " ", ".", "[ab]", "[^a]", "[a-c]", "[[:space:]]",
    "[[:alpha:]_]", "[^[:alnum:]]", "[[:digit:]]", "\\w", "\\W", "\\s", "\\S",
    "1", "[^ ]", "x",
  };
  static char const *const mb[][6] = {
    [LOC_UTF8] = { "\xc3\xa9", "\xc3\x89", ".", "[\xc3\xa9" "a]", "[^a]",
                   "\xe2\x82\xac" },
    [LOC_EUCJP] = { "\xa4\xa2", "\xa4\xa4", ".", "[\xa4\xa2" "a]", "[^a]",
                    "[^\xa4\xa4]" },
  };
  unsigned k = rnd (g->loc != LOC_C ? 26 : 20);
  if (depth < 3 && rnd (6) == 0)
    {
      put (g, g->ere ? "(" : "\\(");
      gen_alt (g, depth + 1);
      put (g, g->ere ? ")" : "\\)");
    }
  else if (k < 20)
    put (g, sb[k]);
  else
    put (g, mb[g->loc][k - 20]);
}

static void
gen_piece (struct gen *g, int depth)
{
  /* Anchors and word assertions are not operands.  They appear only
     outside groups: glibc's regex mishandles anchors inside repeated
     groups (it finds a match for the BRE \(^.[ab]*\)\{2\}a in "ab ba",
     and for \W\(\<.\)\+\>$ in "ab ba"), so it is no reference there.  */
  switch (depth ? 99 : rnd (14))
    {
    case 0: put (g, "\\<"); return;
    case 1: put (g, "\\>"); return;
    case 2: put (g, "\\b"); return;
    case 3: put (g, "\\B"); return;
    case 4:
      if (rnd (4) == 0)
        {
          put (g, rnd (2) ? "\\`" : "\\'");
          return;
        }
      break;
    default:
      break;
    }
  gen_atom (g, depth);
  switch (rnd (9))
    {
    case 0: put (g, "*"); break;
    case 1: put (g, g->ere ? "+" : "\\+"); break;
    case 2: put (g, g->ere ? "?" : "\\?"); break;
    case 3:
      {
        static char const *const iv[] = { "{2}", "{0,1}", "{1,}", "{,2}",
                                          "{0}", "{1,3}", "{2,2}" };
        char const *s = iv[rnd (7)];
        if (g->ere)
          put (g, s);
        else
          {
            put (g, "\\{");
            char tmp[8];
            snprintf (tmp, sizeof tmp, "%.*s", (int) strlen (s) - 2, s + 1);
            put (g, tmp);
            put (g, "\\}");
          }
        break;
      }
    default: break;
    }
}

static void
gen_branch (struct gen *g, int depth)
{
  if (!depth && rnd (5) == 0)
    put (g, "^");
  int n = 1 + rnd (3);
  for (int i = 0; i < n; i++)
    gen_piece (g, depth);
  if (!depth && rnd (5) == 0)
    put (g, "$");
}

static void
gen_alt (struct gen *g, int depth)
{
  gen_branch (g, depth);
  while (rnd (4) == 0)
    {
      put (g, g->ere ? "|" : "\\|");
      gen_branch (g, depth);
    }
}

/* A random line (no line terminator) of up to 7 characters, stored in
   OUT; return its length (it may contain NUL bytes and, with -z, newlines).  */
static int
gen_line (char *out, int loc, char eol)
{
  static char const *const sb[] = { "a", "b", "A", "B", "_", " ", "1", "x",
                                    "\t", "-" };
  /* Multibyte characters, an invalid byte and an incomplete character.  */
  static char const *const mb[][5] = {
    [LOC_UTF8] = { "\xc3\xa9", "\xc3\x89", "\xe2\x82\xac", "\xff", "\xc3" },
    [LOC_EUCJP] = { "\xa4\xa2", "\xa4\xa4", "\xa4\xa2", "\xff", "\xa4" },
  };
  int n = rnd (8), len = 0;
  for (int i = 0; i < n; i++)
    {
      unsigned k = rnd (loc != LOC_C ? 15 : 10);
      char const *s = k < 10 ? sb[k] : mb[loc][k - 10];
      if (loc == LOC_C && rnd (8) == 0)
        s = "\xe9";            /* a high byte in the C locale */
      if (rnd (10) == 0)
        {
          /* The byte that is not the line terminator: an ordinary
             character (newline with -z, NUL otherwise).  */
          out[len++] = eol == '\n' ? '\0' : '\n';
          continue;
        }
      strcpy (out + len, s);
      len += strlen (s);
      /* In EUC-JP a trail byte followed by a lead byte can look like a
         character to dfaexec (a GNU bug, see
         exec_mb_match_across_character_boundary in test_dfa_exec.c), so
         there multibyte characters and invalid bytes are kept apart.  */
      if (loc == LOC_EUCJP && k >= 10)
        out[len++] = '-';
    }
  out[len] = '\0';
  return len;
}

/* LINE (LEN bytes) for a diagnostic, with C escapes.  */
static char const *
show (char const *line, int len)
{
  static char out[4][512];
  static int k;
  char *o = out[k++ % 4];
  int n = 0;
  for (int i = 0; i < len && n < 500; i++)
    {
      unsigned char c = line[i];
      n += snprintf (o + n, 512 - n, 0x20 <= c && c < 0x7f && c != '\\'
                     ? "%c" : "\\x%02x", c);
    }
  o[n] = '\0';
  return o;
}

struct stats { long compared, undecided, skipped, matches; };

/* Compare dfaexec with glibc's regex for one pattern over NLINES lines,
   each terminated by EOL ('\n', or NUL as with grep -z).  */
static void
compare_one (char const *pat, reg_syntax_t bits, char eol, char lines[][64],
             int const *lens, int nlines, struct stats *st)
{
  struct re_pattern_buffer re;
  memset (&re, 0, sizeof re);
  re.fastmap = malloc (UCHAR_MAX + 1);   /* regfree frees it */
  re_set_syntax (bits | RE_NO_SUB);
  if (re_compile_pattern (pat, strlen (pat), &re))
    {
      st->skipped++;
      return;
    }
  re.newline_anchor = eol == '\n';       /* as grep's EGexecute */
  int opts = ((bits & RE_CONTEXT_INDEP_OPS ? T_EGREP_OPTS : T_GREP_OPTS)
              | (eol ? 0 : DFA_EOL_NUL));
  struct dfa *d = t_comp (pat, bits, opts, true);
  struct dfa *x = t_comp (pat, bits, opts, false);

  /* Line by line, each with its terminator.  */
  int first = -1;
  bool decided = true;
  for (int i = 0; i < nlines; i++)
    {
      bool want = 0 <= re_search (&re, lines[i], lens[i], 0, lens[i], NULL);
      bool backref = false;
      idx_t count = 0;
      char line[72];
      memcpy (line, lines[i], lens[i]);
      line[lens[i]] = eol;
      long r = t_exec_len (d, line, lens[i] + 1, false, &count, &backref);
      if (backref)
        {
          st->undecided++;
          decided = false;
          continue;
        }
      /* As in grep's EGexecute, a match at END (the sentinel) is none.  */
      bool got = 0 <= r && r != lens[i] + 1;
      st->compared++;
      st->matches += want;
      if (got != want)
        DFAIL ("pattern \"%s\" (syntax %#lx, eol %#x) line \"%s\": dfa %s, "
               "regex %s", pat, (unsigned long) bits, eol,
               show (lines[i], lens[i]), got ? "matches" : "does not match",
               want ? "matches" : "does not match");
      /* No match: the line's terminator was counted.  A match is found
         before or at the terminator, which is then not counted.  */
      if (count != !got)
        DFAIL ("pattern \"%s\" line \"%s\": count %td", pat,
               show (lines[i], lens[i]), count);
      if (got && first < 0)
        first = i;

      /* The exact (non-searching) DFA: a match that starts at the
         beginning of the line.  */
      bool want_x = 0 <= re_match (&re, lines[i], lens[i], 0, NULL);
      backref = false;
      r = t_exec_len (x, line, lens[i] + 1, false, NULL, &backref);
      if (!backref)
        {
          bool got_x = 0 <= r && r != lens[i] + 1;
          if (got_x != want_x)
            DFAIL ("pattern \"%s\" (syntax %#lx, eol %#x) line \"%s\": exact "
                   "dfa %s, re_match %s", pat, (unsigned long) bits, eol,
                   show (lines[i], lens[i]),
                   got_x ? "matches" : "does not match",
                   want_x ? "matches" : "does not match");
        }
    }

  /* All lines in one buffer, as grep searches: the first match lies in
     the first matching line, and the terminators before it were counted.
     (grep never passes ALLOW_NL, and with it '.', [[:space:]] etc. can
     match the terminator, which regex has no equivalent for.)  Only
     meaningful when the DFA decided every line.  */
  char buf[64 * 72];
  int off[65], blen = 0;
  for (int i = 0; i < nlines; i++)
    {
      off[i] = blen;
      memcpy (buf + blen, lines[i], lens[i]);
      blen += lens[i];
      buf[blen++] = eol;
    }
  off[nlines] = blen;
  if (decided)
    {
      bool backref = false;
      idx_t count = 0;
      long r = t_exec_len (d, buf, blen, false, &count, &backref);
      if (r == blen)
        r = -1;
      if (backref)
        DFAIL ("pattern \"%s\": backref on the buffer only", pat);
      if (first < 0)
        {
          if (r != -1 || count != nlines)
            DFAIL ("pattern \"%s\": buffer result %ld count %td, expected "
                   "no match", pat, r, count);
        }
      else
        {
          if (!(off[first] <= r && r <= off[first + 1] - 1))
            DFAIL ("pattern \"%s\": buffer match ends at %ld, expected in "
                   "line %d [%d, %d]", pat, r, first, off[first],
                   off[first + 1] - 1);
          if (count != first)
            DFAIL ("pattern \"%s\": count %td, expected %d", pat, count,
                   first);
        }
    }
  t_free (d);
  t_free (x);
  regfree (&re);
}

static void
run_eol (int loc, reg_syntax_t bits, char eol, unsigned long long seed,
         int npatterns, struct stats *st)
{
  if (loc == LOC_C)
    t_locale ("C");
  else if (loc == LOC_UTF8)
    t_locale ("C.UTF-8");
  else
    t_locale_eucjp ();
  rng_state = seed;
  if (real_stderr < 0)
    real_stderr = dup (2);
  capture (stderr, "err");
  char lines[40][64];
  int lens[40];
  for (int i = 0; i < 40; i++)
    lens[i] = gen_line (lines[i], loc, eol);
  /* (So no EUC-JP line ends in a multibyte character either: dfaexec
     misses a match at a newline that follows one, another GNU bug, see
     exec_mb_end_of_line_after_multibyte_character.)  Some fixed lines put
     every context at both ends.  */
  static char const *const fixed[] = { "", "a", " ", "_a_", "a b", "ab ba" };
  for (int i = 0; i < 6; i++)
    lens[i] = strlen (strcpy (lines[i], fixed[i]));
  for (int p = 0; p < npatterns; p++)
    {
      struct gen g = { .len = 0, .ere = (bits & RE_NO_BK_PARENS) != 0,
                       .loc = loc };
      g.buf[0] = '\0';
      gen_alt (&g, 0);
      compare_one (g.buf, bits, eol, lines, lens, 40, st);
    }
}

static void
run (int loc, reg_syntax_t bits, unsigned long long seed, int npatterns,
     struct stats *st)
{
  run_eol (loc, bits, '\n', seed, npatterns, st);
}

static void
check_stats (struct stats const *st, long min_compared)
{
  /* Guard against a generator that stops producing useful cases.  */
  if (st->compared < min_compared || st->matches == 0
      || st->matches == st->compared)
    DFAIL ("compared %ld (undecided %ld, skipped %ld, matching %ld)",
               st->compared, st->undecided, st->skipped, st->matches);
}

TEST (differential_ere_c_locale)
{
  struct stats st = { 0 };
  run (LOC_C, RE_SYNTAX_EGREP, 0x9e3779b97f4a7c15ULL, 6000, &st);
  check_stats (&st, 200000);
}

TEST (differential_bre_c_locale)
{
  struct stats st = { 0 };
  run (LOC_C, RE_SYNTAX_GREP, 0x2545f4914f6cdd1dULL, 6000, &st);
  check_stats (&st, 200000);
}

TEST (differential_ere_icase_c_locale)
{
  struct stats st = { 0 };
  run (LOC_C, RE_SYNTAX_EGREP | RE_ICASE, 0x5851f42d4c957f2dULL, 3000, &st);
  check_stats (&st, 100000);
}

TEST (differential_awk_c_locale)
{
  /* --awk-style syntaxes: \` and \' are stray there, intervals differ.  */
  struct stats st = { 0 };
  run (LOC_C, RE_SYNTAX_GNU_AWK, 0x14057b7ef767814fULL, 2000, &st);
  check_stats (&st, 50000);
}

TEST (differential_ere_utf8)
{
  struct stats st = { 0 };
  run (LOC_UTF8, RE_SYNTAX_EGREP, 0xd1b54a32d192ed03ULL, 4000, &st);
  check_stats (&st, 15000);
}

TEST (differential_bre_icase_utf8)
{
  struct stats st = { 0 };
  run (LOC_UTF8, RE_SYNTAX_GREP | RE_ICASE, 0x8cb92ba72f3d8dd7ULL, 2000,
       &st);
  check_stats (&st, 7000);
}

TEST (differential_ere_eucjp)
{
  /* A real multibyte locale that is not UTF-8: '.' and [^...] are not
     lowered to byte sequences, so dfaexec_mb runs transit_state, its
     multibyte transition cache and skip_remains_mb.  */
  struct stats st = { 0 };
  run (LOC_EUCJP, RE_SYNTAX_EGREP, 0xbf58476d1ce4e5b9ULL, 3000, &st);
  check_stats (&st, 10000);
}

TEST (differential_bre_icase_eucjp)
{
  struct stats st = { 0 };
  run (LOC_EUCJP, RE_SYNTAX_GREP | RE_ICASE, 0x94d049bb133111ebULL, 1500, &st);
  check_stats (&st, 5000);
}

TEST (differential_ere_eol_nul_c_locale)
{
  /* grep -z: lines end in NUL and newline is an ordinary character
     (which '.' and [^...] still do not match, as in regex).  */
  struct stats st = { 0 };
  run_eol (LOC_C, RE_SYNTAX_EGREP, '\0', 0x4cf5ad432745937fULL, 3000, &st);
  check_stats (&st, 100000);
}

TEST (differential_bre_eol_nul_utf8)
{
  struct stats st = { 0 };
  run_eol (LOC_UTF8, RE_SYNTAX_GREP, '\0', 0x2f0f2a9f1d6b3c27ULL, 2000, &st);
  check_stats (&st, 7000);
}

/* ---- dfaexec with ALLOW_NL ----
   grep never passes ALLOW_NL, and regex has nothing to compare it with
   (with it the line terminator can be consumed by '.', [[:space:]] etc.),
   so this pins what GNU grep 3.12's dfa.c returns: an FNV-1a hash of
   (offset, *COUNT, *BACKREF) for every generated pattern on a buffer of
   generated lines, searching and exact, recorded from the unmodified
   source.  A change in build_state's newline transitions (d->newlines),
   the context it computes for them, or dfaexec_main's ALLOW_NL path
   changes the hash.  */

static unsigned long long
fnv (unsigned long long h, long long v)
{
  for (int i = 0; i < 8; i++)
    {
      h ^= (unsigned char) (v >> (8 * i));
      h *= 0x100000001b3ULL;
    }
  return h;
}

static unsigned long long
allow_nl_hash (int loc, reg_syntax_t bits, char eol, unsigned long long seed,
               int npatterns)
{
  if (loc == LOC_C)
    t_locale ("C");
  else if (loc == LOC_UTF8)
    t_locale ("C.UTF-8");
  else
    t_locale_eucjp ();
  rng_state = seed;
  if (real_stderr < 0)
    real_stderr = dup (2);
  capture (stderr, "err");
  char buf[40 * 72];
  int blen = 0;
  for (int i = 0; i < 40; i++)
    {
      blen += gen_line (buf + blen, loc, eol);
      buf[blen++] = eol;
    }
  unsigned long long h = 0xcbf29ce484222325ULL;
  int opts = ((bits & RE_CONTEXT_INDEP_OPS ? T_EGREP_OPTS : T_GREP_OPTS)
              | (eol ? 0 : DFA_EOL_NUL));
  for (int p = 0; p < npatterns; p++)
    {
      struct gen g = { .len = 0, .ere = (bits & RE_NO_BK_PARENS) != 0,
                       .loc = loc };
      g.buf[0] = '\0';
      gen_alt (&g, 0);
      for (int search = 0; search <= 1; search++)
        {
          struct dfa *d = t_comp (g.buf, bits, opts, search);
          /* From every line start, as a caller resuming after a match.  */
          for (int start = 0; start < blen; start++)
            if (start == 0 || buf[start - 1] == eol)
              {
                bool backref = false;
                idx_t count = 0;
                long r = t_exec_len (d, buf + start, blen - start, true,
                                     &count, &backref);
                h = fnv (fnv (fnv (h, r), count), backref);
              }
          t_free (d);
        }
    }
  return h;
}

static void
check_hash (char const *what, unsigned long long got, unsigned long long want)
{
  if (got != want)
    DFAIL ("%s: ALLOW_NL results hash %#llx, recorded %#llx", what, got,
           want);
}

TEST (allow_nl_results_are_unchanged)
{
  check_hash ("C ERE", allow_nl_hash (LOC_C, RE_SYNTAX_EGREP, '\n',
                                      0x1d8e4e27c47d124fULL, 300),
              0xa9f75fce1ef5fa4bULL);
  check_hash ("C BRE -z", allow_nl_hash (LOC_C, RE_SYNTAX_GREP, '\0',
                                         0x632be59bd9b4e019ULL, 300),
              0x45bb3bab0d6a788aULL);
  check_hash ("C.UTF-8 ERE", allow_nl_hash (LOC_UTF8, RE_SYNTAX_EGREP, '\n',
                                            0x85ebca77c2b2ae63ULL, 300),
              0xa2133cd49ee26f6cULL);
  check_hash ("EUC-JP ERE", allow_nl_hash (LOC_EUCJP, RE_SYNTAX_EGREP, '\n',
                                           0x27d4eb2f165667c5ULL, 300),
              0x95ae2a7d2b657830ULL);
}
