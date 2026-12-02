/* lib/dfa.c parser: dfaparse, regexp, branch, closure, atom, nsubtoks,
   copytoks, addtok, addtok_mb, addtok_wc, add_utf8_anychar; the postfix
   token arrays they build, the depth/leaf bookkeeping, and the parser's
   error messages.  */
#include "dfa.c"
#include "unit.h"
#include "test_dfa_util.h"

SIGNATURE (dfaparse, void, const char *, idx_t, struct dfa *);
SIGNATURE (regexp, void, struct dfa *);
SIGNATURE (branch, void, struct dfa *);
SIGNATURE (closure, void, struct dfa *);
SIGNATURE (atom, void, struct dfa *);
SIGNATURE (nsubtoks, idx_t, const struct dfa *, idx_t);
SIGNATURE (copytoks, void, struct dfa *, idx_t, idx_t);
SIGNATURE (addtok, void, struct dfa *, token);
SIGNATURE (addtok_mb, void, struct dfa *, token, char);
SIGNATURE (addtok_wc, void, struct dfa *, wint_t);
SIGNATURE (add_utf8_anychar, void, struct dfa *);

#define G RE_SYNTAX_GREP
#define E RE_SYNTAX_EGREP
#define A RE_SYNTAX_AWK

static void
parse_is (reg_syntax_t bits, char const *pat, char const *expected)
{
  struct dfa *d = t_parse (pat, bits, 0);
  char const *got = t_tokens (d);
  if (strcmp (got, expected) != 0)
    UNIT_FAIL ("parse \"%s\" = \"%s\", expected \"%s\"", pat, got, expected);
  t_free (d);
}

/* ---- dfaparse: whole patterns (C locale) ---- */

TEST (parse_concatenation_and_end)
{
  t_locale ("C");
  parse_is (G, "a", "BEG a END CAT");
  parse_is (G, "ab", "BEG a b CAT END CAT");
  parse_is (G, "abc", "BEG a b CAT c CAT END CAT");
  parse_is (G, "", "BEG EMPTY END CAT");
}

TEST (parse_alternation)
{
  t_locale ("C");
  parse_is (E, "a|b", "BEG a b OR END CAT");
  parse_is (E, "a|b|c", "BEG a b OR c OR END CAT");
  parse_is (E, "ab|c", "BEG a b CAT c OR END CAT");
  parse_is (E, "a|", "BEG a EMPTY OR END CAT");
  parse_is (E, "|a", "BEG EMPTY a OR END CAT");
  parse_is (G, "a\\|b", "BEG a b OR END CAT");
  parse_is (G, "a\nb", "BEG a b OR END CAT");
}

TEST (parse_grouping)
{
  t_locale ("C");
  parse_is (E, "(a)", "BEG a END CAT");
  parse_is (E, "()", "BEG EMPTY END CAT");
  parse_is (E, "(a|b)c", "BEG a b OR c CAT END CAT");
  parse_is (E, "a(b|c)", "BEG a b c OR CAT END CAT");
  parse_is (E, "((a))", "BEG a END CAT");
  parse_is (G, "\\(ab\\)*", "BEG a b CAT STAR END CAT");
  parse_is (E, "(|a)", "BEG EMPTY a OR END CAT");
}

TEST (parse_postfix_operators)
{
  t_locale ("C");
  parse_is (E, "a*", "BEG a STAR END CAT");
  parse_is (E, "a+", "BEG a PLUS END CAT");
  parse_is (E, "a?", "BEG a QMARK END CAT");
  parse_is (E, "a*?+", "BEG a STAR QMARK PLUS END CAT");
  parse_is (E, "ab*", "BEG a b STAR CAT END CAT");
  parse_is (G, "*a", "BEG * a CAT END CAT");
  /* ERE "*" at the start applies to the empty string.  */
  parse_is (E, "*a", "BEG EMPTY STAR a CAT END CAT");
}

TEST (parse_intervals_expand)
{
  t_locale ("C");
  parse_is (E, "a{1}", "BEG a END CAT");
  parse_is (E, "a{2}", "BEG a a CAT END CAT");
  parse_is (E, "a{3}", "BEG a a CAT a CAT END CAT");
  parse_is (E, "a{2,}", "BEG a PLUS a CAT END CAT");
  parse_is (E, "a{1,}", "BEG a PLUS END CAT");
  parse_is (E, "a{,2}", "BEG a QMARK a QMARK CAT END CAT");
  parse_is (E, "a{,}", "BEG a PLUS QMARK END CAT");
  parse_is (E, "a{0,1}", "BEG a QMARK END CAT");
  parse_is (E, "a{1,3}", "BEG a a QMARK CAT a QMARK CAT END CAT");
  parse_is (E, "a{2,3}", "BEG a a CAT a QMARK CAT END CAT");
  parse_is (E, "(ab){2}", "BEG a b CAT a b CAT CAT END CAT");
  parse_is (E, "(a|b){2}", "BEG a b OR a b OR CAT END CAT");
  parse_is (E, "a*{2}", "BEG a STAR a STAR CAT END CAT");
  parse_is (G, "x\\{2\\}", "BEG x x CAT END CAT");
}

TEST (parse_interval_zero_removes_the_operand)
{
  t_locale ("C");
  parse_is (E, "a{0}", "BEG EMPTY END CAT");
  parse_is (E, "a{0}b", "BEG b END CAT");
  /* At the end of a branch the removed operand leaves an EMPTY atom.  */
  parse_is (E, "ba{0}", "BEG b EMPTY CAT END CAT");
  parse_is (E, "a{0,0}b", "BEG b END CAT");
  parse_is (E, "(ab){0}c", "BEG c END CAT");
  parse_is (E, "ba{0}*", "BEG b EMPTY STAR CAT END CAT");
}

TEST (parse_anchors_and_word_tokens)
{
  t_locale ("C");
  parse_is (G, "^a$", "BEG BEGLINE a CAT ENDLINE CAT END CAT");
  parse_is (G, "\\<a\\>", "BEG BEGWORD a CAT ENDWORD CAT END CAT");
  parse_is (G, "\\ba\\B", "BEG LIMWORD a CAT NOTLIMWORD CAT END CAT");
  parse_is (G, "\\(a\\)\\1", "BEG a BACKREF CAT END CAT");
}

TEST (parse_sets_in_c_locale)
{
  t_locale ("C");
  parse_is (G, "[ab]c", "BEG CSET0 c CAT END CAT");
  parse_is (G, ".x.", "BEG CSET0 x CAT CSET0 CAT END CAT");
  parse_is (G | RE_ICASE, "ab", "BEG CSET0 CSET1 CAT END CAT");
  parse_is (G, "[[=a=]]", "BEG BACKREF END CAT");
}

TEST (parse_multiple_patterns_or_together)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  dfaparse ("a", 1, d);
  CHECK_INT (d->nregexps, 1);
  dfaparse ("b", 1, d);
  CHECK_INT (d->nregexps, 2);
  dfaparse ("c", 1, d);
  CHECK_STR (t_tokens (d),
             "BEG a END CAT b END2 CAT OR c END3 CAT OR");
  t_free (d);
}

TEST (parse_pattern_with_nul_byte)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  dfaparse ("a\0b", 3, d);
  CHECK_STR (t_tokens (d), "BEG a x00 CAT b CAT END CAT");
  t_free (d);
}

TEST (parse_bookkeeping)
{
  t_locale ("C");
  struct dfa *d = t_parse ("a", G, 0);
  CHECK_INT (d->nleaves, 3);          /* BEG a END */
  CHECK_INT (d->depth, 3);
  CHECK (!d->epsilon);
  CHECK (d->fast);
  CHECK_INT (d->lex.lasttok, END);
  t_free (d);
  d = t_parse ("^a\\|b*", G, 0);
  CHECK (d->epsilon);
  CHECK_INT (d->nleaves, 5);          /* BEG BEGLINE a b END */
  t_free (d);
  d = t_parse ("\\(a\\)\\1", G, 0);
  CHECK (!d->fast);
  t_free (d);
  d = t_parse ("a|", E, 0);
  CHECK (d->epsilon);                 /* EMPTY */
  t_free (d);
}

/* ---- errors ---- */

TEST (parse_unbalanced_left_paren)
{
  t_locale ("C");
  struct dfa *d = t_new (E, 0);
  CHECK_DFAERROR ("unbalanced (", dfaparse ("(a", 2, d));
  t_free (d);
  d = t_new (E, 0);
  CHECK_DFAERROR ("unbalanced (", dfaparse ("((a)", 4, d));
  t_free (d);
  d = t_new (G, 0);
  CHECK_DFAERROR ("unbalanced (", dfaparse ("\\(a", 3, d));
  t_free (d);
}

TEST (parse_unbalanced_right_paren)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  CHECK_DFAERROR ("unbalanced )", dfaparse ("a\\)", 3, d));
  t_free (d);
  d = t_new (E & ~RE_UNMATCHED_RIGHT_PAREN_ORD, 0);
  CHECK_DFAERROR ("unbalanced )", dfaparse ("a)", 2, d));
  t_free (d);
  /* With RE_UNMATCHED_RIGHT_PAREN_ORD (grep -E) it is a literal.  */
  parse_is (E, "a)", "BEG a ) CAT END CAT");
}

TEST (parse_without_syntax_is_an_error)
{
  struct dfa *d = dfaalloc ();
  memset (d, 0, sizeof *d);
  CHECK_DFAERROR ("no syntax specified", dfaparse ("a", 1, d));
  free (d);
}

/* ---- multibyte ---- */

TEST (parse_utf8_characters_become_byte_sequences)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_parse ("a\xc3\xa9\xe2\x82\xac", G, 0);
  CHECK_STR (t_tokens (d),
             "BEG a xc3 xa9 CAT CAT xe2 x82 CAT xac CAT CAT END CAT");
  /* multibyte_prop: bit 0 first byte, bit 1 last byte.  */
  static char const props[] = { 3, 3, 1, 2, 3, 3, 1, 0, 3, 2, 3, 3, 3, 3 };
  CHECK_INT (d->tindex, sizeof props);
  for (idx_t i = 0; i < d->tindex; i++)
    if (d->tokens[i] < NOTCHAR && d->tokens[i] >= 0)
      CHECK_INT (d->multibyte_prop[i], props[i]);
  t_free (d);
}

TEST (parse_utf8_case_fold_alternatives)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_parse ("\xc3\xa9", G | RE_ICASE, 0);
  CHECK_STR (t_tokens (d), "BEG xc3 xa9 CAT xc3 x89 CAT OR END CAT");
  t_free (d);
  d = t_parse ("s", G | RE_ICASE, 0);
  CHECK_STR (t_tokens (d), "BEG s S OR xc5 xbf CAT OR END CAT");
  t_free (d);
  /* Characters without case: no alternatives.  */
  d = t_parse ("1", G | RE_ICASE, 0);
  CHECK_STR (t_tokens (d), "BEG 1 END CAT");
  t_free (d);
}

TEST (parse_utf8_encoding_error_is_backref)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_parse ("a\xff", G, 0);
  CHECK_STR (t_tokens (d), "BEG a BACKREF CAT END CAT");
  CHECK (!d->fast);
  t_free (d);
}

TEST (parse_utf8_period_is_lowered)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_parse (".", G, 0);
  CHECK_STR (t_tokens (d),
             "BEG CSET0 CSET1 xe0 CSET3 CAT OR xed CSET5 CAT OR CSET4 xf0 "
             "CSET6 CAT OR xf4 CSET8 CAT OR CSET7 CSET2 CAT OR CSET2 CAT OR "
             "CSET2 CAT OR END CAT");
  /* The classes are exactly the UTF-8 byte ranges.  */
  CHECK_INT (d->canychar, 0);
  CHECK_INT (d->cindex, 9);
  charclass x;
  zeroset (&x);
  for (int b = 0; b < 0x80; b++)
    setbit (b, &x);
  CHECK (equal (&d->charclasses[0], &x));
  zeroset (&x);
  for (int b = 0xc2; b <= 0xdf; b++)
    setbit (b, &x);
  CHECK (equal (&d->charclasses[1], &x));
  zeroset (&x);
  for (int b = 0x80; b <= 0xbf; b++)
    setbit (b, &x);
  CHECK (equal (&d->charclasses[2], &x));
  zeroset (&x);
  for (int b = 0xa0; b <= 0xbf; b++)
    setbit (b, &x);
  CHECK (equal (&d->charclasses[3], &x));
  zeroset (&x);
  for (int b = 0xe1; b <= 0xef; b++)
    if (b != 0xed)
      setbit (b, &x);
  CHECK (equal (&d->charclasses[4], &x));
  zeroset (&x);
  for (int b = 0x80; b <= 0x9f; b++)
    setbit (b, &x);
  CHECK (equal (&d->charclasses[5], &x));
  zeroset (&x);
  for (int b = 0x90; b <= 0xbf; b++)
    setbit (b, &x);
  CHECK (equal (&d->charclasses[6], &x));
  zeroset (&x);
  for (int b = 0xf1; b <= 0xf3; b++)
    setbit (b, &x);
  CHECK (equal (&d->charclasses[7], &x));
  zeroset (&x);
  for (int b = 0x80; b <= 0x8f; b++)
    setbit (b, &x);
  CHECK (equal (&d->charclasses[8], &x));
  t_free (d);
}

TEST (parse_utf8_period_classes_reused_and_dot_bits)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_parse ("..", G, 0);
  CHECK_INT (d->cindex, 9);          /* second period reuses them */
  t_free (d);
  /* awk: '.' excludes NUL; without RE_DOT_NEWLINE it excludes newline. */
  d = t_parse (".", A, 0);
  token a = d->utf8_anychar_classes[0];
  CHECK (!tstbit ('\0', &d->charclasses[a - CSET]));
  CHECK (tstbit ('\n', &d->charclasses[a - CSET]));
  t_free (d);
  d = t_parse (".", G & ~RE_DOT_NEWLINE, 0);
  a = d->utf8_anychar_classes[0];
  CHECK (!tstbit ('\n', &d->charclasses[a - CSET]));
  CHECK (tstbit ('\0', &d->charclasses[a - CSET]));
  t_free (d);
}

TEST (parse_add_utf8_anychar_builds_classes_itself)
{
  /* Called directly (no prior '.'), it builds class A from scratch,
     honouring the dot syntax bits.  */
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (A & ~RE_DOT_NEWLINE, 0);
  add_utf8_anychar (d);
  CHECK_INT (d->cindex, 9);
  token a = d->utf8_anychar_classes[0];
  CHECK_INT (a, CSET);
  CHECK (!tstbit ('\n', &d->charclasses[0]));
  CHECK (!tstbit ('\0', &d->charclasses[0]));
  CHECK (tstbit ('a', &d->charclasses[0]));
  CHECK_INT (d->tindex, 29);
  idx_t depth = d->parse.depth;
  add_utf8_anychar (d);              /* again: same classes, 29 more */
  CHECK_INT (d->cindex, 9);
  CHECK_INT (d->tindex, 58);
  CHECK_INT (d->parse.depth, depth + 1);
  t_free (d);
}

TEST (parse_generic_multibyte_period_is_anychar)
{
  t_locale_mb_generic ();
  struct dfa *d = t_parse ("a.", G, 0);
  CHECK_STR (t_tokens (d), "BEG a ANYCHAR CAT END CAT");
  t_free (d);
}

TEST (parse_utf8_bracket_expressions_expand)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_parse ("[a\xc3\xa9]", G, 0);
  CHECK_STR (t_tokens (d), "BEG xc3 xa9 CAT CSET0 OR END CAT");
  t_free (d);
  d = t_parse ("[\xc3\xa9\xc3\xa8]", G, 0);
  CHECK_STR (t_tokens (d), "BEG xc3 xa9 CAT xc3 xa8 CAT OR END CAT");
  t_free (d);
  d = t_parse ("[ab]", G, 0);
  CHECK_STR (t_tokens (d), "BEG CSET0 END CAT");
  t_free (d);
  d = t_parse ("[[:alpha:]]x", G, 0);
  CHECK_STR (t_tokens (d), "BEG BACKREF x CAT END CAT");
  t_free (d);
}

TEST (parse_utf8_case_fold_bracket)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_parse ("[s]", G | RE_ICASE, 0);
  CHECK_STR (t_tokens (d), "BEG xc5 xbf CAT CSET0 OR END CAT");
  CHECK_STR (t_cset (d, 0), "Ss");
  t_free (d);
}

/* ---- addtok family, directly ---- */

TEST (addtok_mb_bookkeeping)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  addtok_mb (d, 'a', 3);
  CHECK_INT (d->tindex, 1);
  CHECK_INT (d->tokens[0], 'a');
  CHECK_INT (d->nleaves, 1);
  CHECK_INT (d->parse.depth, 1);
  CHECK_INT (d->depth, 1);
  addtok_mb (d, 'b', 3);
  CHECK_INT (d->parse.depth, 2);
  CHECK_INT (d->depth, 2);
  addtok_mb (d, CAT, 3);
  CHECK_INT (d->parse.depth, 1);
  CHECK_INT (d->depth, 2);
  addtok_mb (d, STAR, 3);
  addtok_mb (d, QMARK, 3);
  addtok_mb (d, PLUS, 3);
  CHECK_INT (d->parse.depth, 1);
  CHECK_INT (d->nleaves, 2);
  CHECK (!d->epsilon);
  addtok_mb (d, EMPTY, 3);
  CHECK (d->epsilon);
  CHECK_INT (d->nleaves, 2);
  CHECK_INT (d->parse.depth, 2);
  addtok_mb (d, OR, 3);
  CHECK_INT (d->parse.depth, 1);
  CHECK (d->fast);
  addtok_mb (d, BACKREF, 3);
  CHECK (!d->fast);
  CHECK_INT (d->nleaves, 3);
  token const zw[] = { BEGLINE, ENDLINE, BEGWORD, ENDWORD, LIMWORD, NOTLIMWORD };
  for (int i = 0; i < 6; i++)
    {
      d->epsilon = false;
      addtok_mb (d, zw[i], 3);
      CHECK (d->epsilon);
    }
  CHECK_INT (d->nleaves, 9);
  addtok_mb (d, CSET + 4, 3);
  addtok_mb (d, ANYCHAR, 3);
  addtok_mb (d, END, 3);
  CHECK_INT (d->nleaves, 12);
  CHECK (d->multibyte_prop == NULL);   /* unibyte: not maintained */
  t_free (d);
}

TEST (addtok_mb_grows_arrays)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, 0);
  for (int i = 0; i < 1000; i++)
    addtok_mb (d, 'a' + i % 26, i % 4);
  CHECK_INT (d->tindex, 1000);
  CHECK (d->talloc >= 1000);
  for (int i = 0; i < 1000; i++)
    {
      CHECK_INT (d->tokens[i], 'a' + i % 26);
      CHECK_INT (d->multibyte_prop[i], i % 4);
    }
  t_free (d);
}

TEST (addtok_plain_token_has_prop_3)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, 0);
  addtok (d, 'x');
  addtok (d, CSET + 2);
  CHECK_INT (d->multibyte_prop[0], 3);
  CHECK_INT (d->multibyte_prop[1], 3);
  t_free (d);
}

TEST (addtok_mbcset_empty_set_adds_nothing)
{
  /* An MBCSET whose characters were all handled and whose cset is -1
     adds no token at all.  */
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, 0);
  d->lex.brack.nchars = 0;
  d->lex.brack.cset = -1;
  addtok (d, MBCSET);
  CHECK_INT (d->tindex, 0);
  /* Only a cset: just that CSET.  */
  d->lex.brack.cset = 3;
  addtok (d, MBCSET);
  CHECK_STR (t_tokens (d), "CSET3");
  t_free (d);
}

TEST (addtok_mbcset_three_chars)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, 0);
  d->lex.brack.chars = xnmalloc (3, sizeof *d->lex.brack.chars);
  d->lex.brack.nchars_alloc = 3;
  d->lex.brack.chars[0] = 0xe9;
  d->lex.brack.chars[1] = L'z';
  d->lex.brack.chars[2] = 0x3b1;
  d->lex.brack.nchars = 3;
  d->lex.brack.cset = 1;
  addtok (d, MBCSET);
  CHECK_STR (t_tokens (d),
             "xc3 xa9 CAT z OR xce xb1 CAT OR CSET1 OR");
  CHECK_INT (d->lex.brack.nchars, 0);
  t_free (d);
}

TEST (addtok_wc_encodings)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, 0);
  addtok_wc (d, L'a');
  CHECK_STR (t_tokens (d), "a");
  CHECK_INT (d->multibyte_prop[0], 3);
  addtok_wc (d, 0x1f600);
  CHECK_STR (t_tokens (d), "a xf0 x9f CAT x98 CAT x80 CAT");
  CHECK_INT (d->multibyte_prop[1], 1);
  CHECK_INT (d->multibyte_prop[2], 0);
  CHECK_INT (d->multibyte_prop[4], 0);
  CHECK_INT (d->multibyte_prop[6], 2);
  t_free (d);
}

TEST (addtok_wc_unencodable_character_becomes_nul)
{
  /* c32rtomb fails (beyond what UTF-8 can encode): the stop-gap adds a
     NUL token.  */
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, 0);
  addtok_wc (d, 0x80000000);
  CHECK_STR (t_tokens (d), "x00");
  CHECK_INT (d->multibyte_prop[0], 3);
  t_free (d);
}

TEST (addtok_wc_c_locale)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  addtok_wc (d, L'q');
  CHECK_STR (t_tokens (d), "q");
  t_free (d);
}

/* ---- nsubtoks, copytoks ---- */

static void
set_tokens (struct dfa *d, token const *t, idx_t n)
{
  for (idx_t i = 0; i < n; i++)
    addtok_mb (d, t[i], 3);
}

TEST (nsubtoks_counts_subexpressions)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  /* a b CAT c STAR OR QMARK */
  token const t[] = { 'a', 'b', CAT, 'c', STAR, OR, QMARK };
  set_tokens (d, t, 7);
  CHECK_INT (nsubtoks (d, 1), 1);       /* a */
  CHECK_INT (nsubtoks (d, 3), 3);       /* a b CAT */
  CHECK_INT (nsubtoks (d, 4), 1);       /* c */
  CHECK_INT (nsubtoks (d, 5), 2);       /* c STAR */
  CHECK_INT (nsubtoks (d, 6), 6);       /* (a b CAT) (c STAR) OR */
  CHECK_INT (nsubtoks (d, 7), 7);
  t_free (d);
  d = t_new (G, 0);
  token const u[] = { 'x', PLUS };
  set_tokens (d, u, 2);
  CHECK_INT (nsubtoks (d, 2), 2);
  t_free (d);
}

TEST (copytoks_unibyte_and_multibyte)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  token const t[] = { 'a', 'b', CAT };
  set_tokens (d, t, 3);
  copytoks (d, 0, 3);
  CHECK_STR (t_tokens (d), "a b CAT a b CAT");
  t_free (d);
  t_locale ("C.UTF-8");
  d = t_new (G, 0);
  addtok_wc (d, 0xe9);
  copytoks (d, 0, 3);
  CHECK_STR (t_tokens (d), "xc3 xa9 CAT xc3 xa9 CAT");
  CHECK_INT (d->multibyte_prop[3], 1);
  CHECK_INT (d->multibyte_prop[4], 2);
  CHECK_INT (d->multibyte_prop[5], 3);
  t_free (d);
}

TEST (copytoks_keeps_multibyte_props_in_intervals)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_parse ("\xc3\xa9\\{2\\}", G, 0);
  CHECK_STR (t_tokens (d), "BEG xc3 xa9 CAT xc3 xa9 CAT CAT END CAT");
  CHECK_INT (d->multibyte_prop[4], 1);
  CHECK_INT (d->multibyte_prop[5], 2);
  t_free (d);
}

/* ---- atom/closure/branch/regexp driven directly ---- */

TEST (atom_takes_one_token_or_empty)
{
  t_locale ("C");
  struct dfa *d = t_new (E, 0);
  d->lex.ptr = "ab";
  d->lex.left = 2;
  d->lex.lasttok = END;
  d->lex.laststart = true;
  d->parse.tok = lex (d);
  atom (d);
  CHECK_STR (t_tokens (d), "a");
  CHECK_INT (d->parse.tok, 'b');
  /* A token that cannot start an atom: EMPTY, and the token stays.  */
  d->parse.tok = OR;
  atom (d);
  CHECK_STR (t_tokens (d), "a EMPTY");
  CHECK_INT (d->parse.tok, OR);
  d->parse.tok = RPAREN;
  atom (d);
  CHECK_STR (t_tokens (d), "a EMPTY EMPTY");
  d->parse.tok = BEG;           /* BEG is an atom */
  d->lex.left = 0;
  atom (d);
  CHECK_STR (t_tokens (d), "a EMPTY EMPTY BEG");
  CHECK_INT (d->parse.tok, END);
  t_free (d);
}

TEST (closure_branch_regexp_directly)
{
  t_locale ("C");
  struct dfa *d = t_new (E, 0);
  char const *p = "a*b|c";
  d->lex.ptr = p;
  d->lex.left = strlen (p);
  d->lex.lasttok = END;
  d->lex.laststart = true;
  d->parse.tok = lex (d);
  closure (d);
  CHECK_STR (t_tokens (d), "a STAR");
  CHECK_INT (d->parse.tok, 'b');
  branch (d);
  CHECK_STR (t_tokens (d), "a STAR b");
  CHECK_INT (d->parse.tok, OR);
  d->parse.tok = lex (d);
  regexp (d);
  CHECK_STR (t_tokens (d), "a STAR b c");
  CHECK_INT (d->parse.tok, END);
  t_free (d);
}
