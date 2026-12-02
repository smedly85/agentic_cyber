/* lib/dfa.c public interface and life cycle: dfaalloc, dfasyntax,
   dfacopysyntax, dfacomp (including grep's dfaparse-then-dfacomp (NULL)
   sequence), dfassbuild, dfasuperset, dfasupported, dfaisfast,
   maybe_disable_superset_dfa, free_mbdata, dfafree; and end-to-end match
   decisions for grep's syntaxes.  */
#include "dfa.c"
#include "unit.h"
#include "test_dfa_util.h"

SIGNATURE (dfaalloc, struct dfa *, void);
SIGNATURE (dfasyntax, void, struct dfa *, const struct localeinfo *, reg_syntax_t, int);
SIGNATURE (dfacopysyntax, void, struct dfa *, const struct dfa *);
SIGNATURE (dfacomp, void, const char *, idx_t, struct dfa *, bool);
SIGNATURE (dfassbuild, void, struct dfa *);
SIGNATURE (dfasuperset, struct dfa *, const struct dfa *);
SIGNATURE (dfasupported, bool, const struct dfa *);
SIGNATURE (dfaisfast, bool, const struct dfa *);
SIGNATURE (maybe_disable_superset_dfa, void, struct dfa *);
SIGNATURE (free_mbdata, void, struct dfa *);
SIGNATURE (dfafree, void, struct dfa *);

#define G RE_SYNTAX_GREP
#define E RE_SYNTAX_EGREP
#define A RE_SYNTAX_AWK

/* ---- dfaalloc, dfasyntax ---- */

TEST (dfaalloc_returns_usable_storage)
{
  struct dfa *d = dfaalloc ();
  CHECK (d != NULL);
  memset (d, 0xa5, sizeof *d);
  struct dfa *e = dfaalloc ();
  CHECK (e != d);
  free (d);
  free (e);
}

TEST (dfasyntax_unibyte)
{
  t_locale ("C");
  struct dfa *d = dfaalloc ();
  memset (d, 0xa5, sizeof *d);
  dfasyntax (d, &t_li, G | RE_ICASE, T_GREP_OPTS);
  CHECK (d->dfaexec == dfaexec_sb);
  CHECK (d->fast);
  CHECK_INT (d->canychar, -1);
  CHECK (d->syntax.syntax_bits_set);
  CHECK (d->syntax.case_fold);
  CHECK_INT (d->syntax.eolbyte, '\n');
  CHECK (d->syntax.syntax_bits == (G | RE_ICASE));
  CHECK_INT (d->syntax.dfaopts, T_GREP_OPTS);
  CHECK (memcmp (&d->localeinfo, &t_li, sizeof t_li) == 0);
  /* Everything before dfaexec was cleared.  */
  CHECK_INT (d->tindex, 0);
  CHECK (d->tokens == NULL);
  CHECK (d->charclasses == NULL);
  CHECK (d->superset == NULL);
  CHECK_INT (d->nregexps, 0);
  CHECK_INT (d->sindex, 0);
  /* Context tables.  */
  for (int c = 0; c < NOTCHAR; c++)
    {
      int ctx = c == '\n' ? CTX_NEWLINE
                : isalnum (c) || c == '_' ? CTX_LETTER : CTX_NONE;
      CHECK_INT (d->syntax.sbit[c], ctx);
      CHECK_INT (tstbit (c, &d->syntax.letters), ctx == CTX_LETTER);
      CHECK_INT (tstbit (c, &d->syntax.newline), ctx == CTX_NEWLINE);
      CHECK_INT (d->syntax.never_trail[c],
                 c == '\n' || c == '\r' || c == '.' || c == '/' || c == 0);
    }
  t_free (d);
}

TEST (dfasyntax_options)
{
  t_locale ("C");
  struct dfa *d = t_new (E, DFA_EOL_NUL);
  CHECK (!d->syntax.case_fold);
  CHECK_INT (d->syntax.eolbyte, '\0');
  CHECK_INT (d->syntax.sbit[0], CTX_NEWLINE);
  CHECK_INT (d->syntax.sbit['\n'], CTX_NONE);
  t_free (d);
  d = t_new (E, DFA_ANCHOR | DFA_EOL_NUL);
  CHECK_INT (d->syntax.sbit[0], CTX_NONE);
  t_free (d);
}

TEST (dfasyntax_multibyte)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, 0);
  CHECK (d->dfaexec == dfaexec_mb);
  CHECK (!d->fast);
  CHECK (d->localeinfo.multibyte);
  CHECK (d->localeinfo.using_utf8);
  for (int c = 0x80; c < NOTCHAR; c++)
    CHECK_INT (d->syntax.sbit[c], CTX_NONE);
  t_free (d);
}

TEST (dfacopysyntax_copies_settings_not_state)
{
  t_locale ("C");
  struct dfa *from = t_comp ("abc", G | RE_ICASE, T_GREP_OPTS, true);
  struct dfa *to = dfaalloc ();
  memset (to, 0x5a, sizeof *to);
  dfacopysyntax (to, from);
  CHECK (to->tokens == NULL);
  CHECK_INT (to->tindex, 0);
  CHECK (to->superset == NULL);
  CHECK_INT (to->canychar, -1);
  CHECK_INT (to->fast, from->fast);
  CHECK (to->dfaexec == from->dfaexec);
  CHECK (memcmp (&to->syntax, &from->syntax, sizeof to->syntax) == 0);
  CHECK (memcmp (&to->localeinfo, &from->localeinfo, sizeof to->localeinfo) == 0);
  /* The copy compiles and matches on its own.  */
  dfacomp ("xy", 2, to, true);
  CHECK_INT (t_exec (to, "aXYb\n"), 3);
  CHECK_INT (t_exec (from, "aXYb\n"), -1);
  t_free (to);
  t_free (from);
}

/* ---- dfacomp ---- */

TEST (dfacomp_after_dfaparse_as_grep_does)
{
  t_locale ("C");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  dfaparse ("a\nbc", 4, d);          /* grep joins patterns with newlines */
  struct dfamust *dm = dfamust (d);
  CHECK (dm == NULL);
  dfacomp (NULL, 0, d, true);
  CHECK (dfasupported (d));
  CHECK_INT (t_exec (d, "xbc\n"), 3);
  CHECK_INT (t_exec (d, "xa\n"), 2);
  CHECK_INT (t_exec (d, "xb\n"), -1);
  t_free (d);
}

TEST (dfacomp_exact_and_searching)
{
  t_locale ("C");
  struct dfa *d = t_comp ("ab", G, 0, false);
  CHECK (!d->searchflag);
  CHECK_INT (t_exec (d, "xab\n"), -1);
  t_free (d);
  d = t_comp ("ab", G, 0, true);
  CHECK (d->searchflag);
  CHECK_INT (t_exec (d, "xab\n"), 3);
  t_free (d);
}

TEST (dfacomp_unsupported_uses_noop_and_superset)
{
  t_locale ("C");
  struct dfa *d = t_comp ("\\(a\\)\\1b", G, 0, true);
  CHECK (!dfasupported (d));
  CHECK (d->dfaexec == dfaexec_noop);
  struct dfa *sup = dfasuperset (d);
  CHECK (sup != NULL);
  CHECK (dfasupported (sup));
  CHECK (sup->dfaexec == dfaexec_sb);
  CHECK (dfaisfast (d));
  /* The superset replaces the back-reference by "any string".  */
  CHECK_STR (t_tokens (sup), "BEG a CSET0 b");
  CHECK_INT (t_exec (sup, "aZZZb\n"), 5);
  CHECK_INT (t_exec (sup, "b\n"), -1);
  t_free (d);
}

/* ---- dfassbuild ---- */

TEST (dfassbuild_c_locale_without_backref_has_no_superset)
{
  t_locale ("C");
  struct dfa *d = t_comp ("a.c", G, 0, true);
  CHECK (dfasuperset (d) == NULL);
  CHECK (dfaisfast (d));
  t_free (d);
}

TEST (dfassbuild_backref_followed_by_repetition)
{
  t_locale ("C");
  struct dfa *d = t_parse ("\\(a\\)\\1*b", G, 0);
  dfassbuild (d);
  struct dfa *sup = d->superset;
  CHECK (sup != NULL);
  /* BACKREF STAR becomes CSET(all) STAR, the original STAR dropped.  */
  CHECK_STR (t_tokens (sup), "BEG a CSET0 STAR CAT b CAT END CAT");
  CHECK (!sup->localeinfo.multibyte);
  CHECK (sup->dfaexec == dfaexec_sb);
  CHECK (sup->superset == NULL);
  CHECK_INT (sup->talloc, 2 * d->tindex);
  charclass all;
  fillset (&all);
  CHECK (equal (&sup->charclasses[0], &all));
  t_free (d);
  /* QMARK and PLUS likewise.  */
  d = t_parse ("\\(a\\)\\1\\?b\\(c\\)\\2\\+", G, 0);
  dfassbuild (d);
  CHECK_STR (t_tokens (d->superset),
             "BEG a CSET0 STAR CAT b CAT c CAT CSET0 STAR CAT END CAT");
  t_free (d);
}

TEST (dfassbuild_without_ordinary_characters)
{
  t_locale ("C");
  /* Only a back-reference: no ordinary character, no superset.  */
  struct dfa *d = t_parse ("\\(\\)\\1", G, 0);
  dfassbuild (d);
  CHECK (d->superset == NULL);
  t_free (d);
}

TEST (dfassbuild_keeps_existing_charclasses)
{
  t_locale ("C");
  struct dfa *d = t_parse ("[xy]\\(a\\)\\1", G, 0);
  dfassbuild (d);
  CHECK (d->superset != NULL);
  CHECK_INT (d->superset->cindex, 2);
  CHECK (equal (&d->superset->charclasses[0], &d->charclasses[0]));
  t_free (d);
}

TEST (dfassbuild_multibyte_word_tokens_become_empty)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_comp ("\\<a\\b\\Bb\\>", G, 0, true);
  CHECK (!dfasupported (d));
  CHECK (d->dfaexec == dfaexec_noop);
  struct dfa *sup = dfasuperset (d);
  CHECK (sup != NULL);
  CHECK_STR (t_tokens (sup), "BEG a b");
  CHECK (dfaisfast (d));
  CHECK_INT (t_exec (sup, "xab\n"), 3);
  t_free (d);
}

TEST (dfassbuild_utf8_unknown_bracket)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_comp ("[[:alpha:]]x", G, 0, true);
  CHECK (d->dfaexec == dfaexec_noop);
  CHECK (dfasuperset (d) != NULL);
  CHECK_INT (t_exec (dfasuperset (d), "\xc3\xa9x\n"), 3);
  t_free (d);
}

TEST (dfassbuild_generic_multibyte_anychar)
{
  t_locale_mb_generic ();
  struct dfa *d = t_comp ("a.c", G, 0, true);
  CHECK (dfasupported (d));
  CHECK (d->dfaexec == dfaexec_mb);
  struct dfa *sup = dfasuperset (d);
  CHECK (sup != NULL);
  CHECK_STR (t_tokens (sup), "BEG a CSET1 c");
  CHECK (dfaisfast (d));
  /* The superset is looser: "a" then anything then "c".  */
  CHECK_INT (t_exec (sup, "aXYc\n"), 4);
  CHECK_INT (t_exec (d, "aXYc\n"), -1);
  t_free (d);
  /* Only ANYCHAR: no superset, and a multibyte DFA is not fast.  */
  d = t_comp (".", G, 0, true);
  CHECK (dfasuperset (d) == NULL);
  CHECK (!dfaisfast (d));
  t_free (d);
  /* Ordinary characters in a multibyte locale: superset kept.  */
  d = t_comp ("ab", G, 0, true);
  CHECK (dfasuperset (d) != NULL);
  CHECK (dfaisfast (d));
  t_free (d);
}

/* ---- maybe_disable_superset_dfa ---- */

TEST (maybe_disable_superset_utf8_supported_pattern)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_comp ("a\xc3\xa9.", G, 0, true);
  /* UTF-8 and supported: single-byte matcher, superset dropped.  */
  CHECK (d->dfaexec == dfaexec_sb);
  CHECK (!d->localeinfo.multibyte);
  CHECK (dfasuperset (d) == NULL);
  CHECK (dfaisfast (d));
  t_free (d);
}

TEST (maybe_disable_superset_keeps_superset_with_backref)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_parse ("\\(a\\)\\1b", G, 0);
  dfassbuild (d);
  CHECK (d->superset != NULL);
  maybe_disable_superset_dfa (d);
  CHECK (d->superset != NULL);
  CHECK (!d->localeinfo.multibyte);
  CHECK (d->dfaexec == dfaexec_sb);
  CHECK (d->fast);
  t_free (d);
}

TEST (maybe_disable_superset_mbcset_keeps_multibyte)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_parse ("ab", G, 0);
  dfassbuild (d);
  d->tokens[1] = MBCSET;           /* as if a multibyte bracket remained */
  CHECK (!dfasupported (d));
  maybe_disable_superset_dfa (d);
  CHECK (d->localeinfo.multibyte);
  CHECK (d->dfaexec == dfaexec_mb);
  CHECK (d->superset != NULL);
  t_free (d);
}

TEST (maybe_disable_superset_not_utf8_is_noop)
{
  t_locale_mb_generic ();
  struct dfa *d = t_parse ("ab", G, 0);
  dfassbuild (d);
  struct dfa *sup = d->superset;
  maybe_disable_superset_dfa (d);
  CHECK (d->superset == sup);
  CHECK (d->localeinfo.multibyte);
  CHECK (d->dfaexec == dfaexec_mb);
  t_free (d);
  t_locale ("C");
  d = t_parse ("ab", G, 0);
  maybe_disable_superset_dfa (d);
  CHECK (d->dfaexec == dfaexec_sb);
  t_free (d);
}

/* ---- dfasupported ---- */

TEST (dfasupported_token_by_token)
{
  t_locale ("C");
  struct dfa *d = t_parse ("a", G, 0);
  CHECK (dfasupported (d));
  token const ok_unibyte[] = { BEGWORD, ENDWORD, LIMWORD, NOTLIMWORD,
                               BEGLINE, ENDLINE, ANYCHAR, CSET, EMPTY };
  for (size_t i = 0; i < sizeof ok_unibyte / sizeof *ok_unibyte; i++)
    {
      d->tokens[1] = ok_unibyte[i];
      CHECK (dfasupported (d));
    }
  d->tokens[1] = BACKREF;
  CHECK (!dfasupported (d));
  d->tokens[1] = MBCSET;
  CHECK (!dfasupported (d));
  d->tokens[1] = 'a';
  t_free (d);
  t_locale ("C.UTF-8");
  d = t_parse ("a", G, 0);
  CHECK (dfasupported (d));
  token const bad_multibyte[] = { BEGWORD, ENDWORD, LIMWORD, NOTLIMWORD,
                                  BACKREF, MBCSET };
  for (size_t i = 0; i < sizeof bad_multibyte / sizeof *bad_multibyte; i++)
    {
      d->tokens[1] = bad_multibyte[i];
      CHECK (!dfasupported (d));
    }
  d->tokens[1] = BEGLINE;
  CHECK (dfasupported (d));
  d->tokens[1] = 'a';
  t_free (d);
}

TEST (dfaisfast_reflects_flag)
{
  t_locale ("C");
  struct dfa *d = t_comp ("abc", G, 0, true);
  CHECK (dfaisfast (d));
  d->fast = false;
  CHECK (!dfaisfast (d));
  d->fast = true;
  t_free (d);
}

/* ---- free_mbdata / dfafree ---- */

TEST (free_mbdata_releases_multibyte_tables)
{
  t_locale_mb_generic ();
  struct dfa *d = t_comp ("a.c", G, 0, true);
  CHECK_INT (t_exec (d, "a\xc3\xa9" "c\n"), 4);
  CHECK (d->mb_trans != NULL);
  CHECK (d->multibyte_prop != NULL);
  free_mbdata (d);
  /* What maybe_disable_superset_dfa does next.  */
  d->localeinfo.multibyte = false;
  t_free (d);
}

TEST (free_mbdata_without_tables)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, 0);
  free_mbdata (d);
  free (d);
}

TEST (dfafree_on_every_stage)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  t_free (d);                               /* never parsed */
  d = t_parse ("a\\|b", G, 0);
  t_free (d);                               /* parsed only */
  d = t_comp ("a\\|b", G, 0, true);
  t_free (d);                               /* compiled, never run */
  d = t_comp ("a\\|b", G, 0, true);
  CHECK_INT (t_exec (d, "b\n"), 1);
  t_free (d);                               /* with transition tables */
  d = t_comp ("\\(a\\)\\1x", G, 0, true);
  CHECK_INT (t_exec (dfasuperset (d), "ax\n"), 2);
  t_free (d);                               /* with a used superset */
  t_locale_mb_generic ();
  d = t_comp ("a.", G, 0, true);
  CHECK_INT (t_exec (d, "a\xc3\xa9\n"), 3);
  t_free (d);                               /* multibyte tables */
}

/* ---- end to end, as grep -G / -E / --awk-style decide lines ---- */

struct mcase { char const *pat; reg_syntax_t bits; char const *line; int want; };

TEST (end_to_end_c_locale)
{
  t_locale ("C");
  static struct mcase const cases[] = {
    { "hello", G, "say hello", 1 },
    { "hello", G, "say hell", 0 },
    { "^say", G, "say hello", 1 },
    { "^hello", G, "say hello", 0 },
    { "hello$", G, "say hello", 1 },
    { "h.llo", G, "hallo", 1 },
    { "h[aeiou]llo", G, "hyllo", 0 },
    { "h[^aeiou]llo", G, "hyllo", 1 },
    { "a\\{3\\}", G, "caaab", 1 },
    { "a\\{3\\}", G, "caab", 0 },
    { "ab*c", G, "ac", 1 },
    { "ab\\+c", G, "ac", 0 },
    { "ab+c", E, "abbc", 1 },
    { "ab+c", G, "ab+c", 1 },
    { "colou?r", E, "color", 1 },
    { "(cat|dog)s", E, "dogs", 1 },
    { "(cat|dog)s", E, "cows", 0 },
    { "\\<is\\>", G, "this is", 1 },
    { "\\<is\\>", G, "this", 0 },
    { "[[:digit:]]\\+", G, "abc123", 1 },
    { "[[:upper:]]", G, "abc", 0 },
    { "x\\sy", G, "x y", 1 },
    { "x\\Sy", G, "x y", 0 },
    { "\\w\\W", G, "a-", 1 },
    { "a{1,2}b", E, "aab", 1 },
    { "a{,2}b", E, "b", 1 },
    { "a{2,}b", E, "ab", 0 },
    { "a{1", E, "a{1", 1 },
    { "a|b", G, "a|b", 1 },
    { "a|b", G, "a", 0 },
    { "\\(a\\)\\1", G, "aa", -1 },
    { "[[=a=]]", G, "a", -1 },
    { "[.]", G, "a", 0 },
    { "a.b", A, "axb", 1 },
    { "a+b", A, "aab", 1 },
    { "a{2}", A, "a{2}", 1 },
    { "^*", G, "*", 1 },
    { "x*", E, "", 1 },
    { "", G, "anything", 1 },
  };
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
    {
      int opts = cases[i].bits & RE_CONTEXT_INDEP_OPS ? T_EGREP_OPTS : T_GREP_OPTS;
      capture (stderr, "err");
      int got = t_match (cases[i].pat, cases[i].bits, opts, cases[i].line);
      if (got != cases[i].want)
        UNIT_FAIL ("\"%s\" on \"%s\": %d, expected %d", cases[i].pat,
                   cases[i].line, got, cases[i].want);
    }
}

TEST (end_to_end_utf8)
{
  t_locale ("C.UTF-8");
  static struct mcase const cases[] = {
    { "caf\xc3\xa9", G, "un caf\xc3\xa9", 1 },
    { "caf.$", G, "un caf\xc3\xa9", 1 },
    { "caf..$", G, "un caf\xc3\xa9", 0 },
    { "^.$", G, "\xe2\x82\xac", 1 },
    { "^.$", G, "\xff", 0 },
    { "[\xc3\xa9\xc3\xa8]t\xc3\xa9", G, "\xc3\xa8t\xc3\xa9", 1 },
    { "CAF\xc3\x89", G | RE_ICASE, "caf\xc3\xa9", 1 },
    { "[[:alpha:]]", G, "\xc3\xa9", -1 },
    { "\\<word", G, "a word", -1 },
    { "[0-9]", G, "x5", 1 },
    { "[a-z]", G, "x", -1 },
  };
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
    {
      int got = t_match (cases[i].pat, cases[i].bits, T_GREP_OPTS, cases[i].line);
      if (got != cases[i].want)
        UNIT_FAIL ("\"%s\" on \"%s\": %d, expected %d", cases[i].pat,
                   cases[i].line, got, cases[i].want);
    }
}
