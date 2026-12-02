/* lib/dfa.c: character-set primitives, contexts and constraints, and the
   small helpers (str_eq, c_isdigit, to_uchar, maybe_realloc, charclass_index,
   unibyte_word_constituent, char_context, setbit_wc, setbit_case_fold_c,
   mbs_to_wchar, find_pred).  */
#include "dfa.c"
#include "unit.h"
#include "test_dfa_util.h"

SIGNATURE (str_eq, bool, const char *, const char *);
SIGNATURE (c_isdigit, bool, char);
SIGNATURE (to_uchar, unsigned char, char);
SIGNATURE (tstbit, bool, unsigned int, const charclass *);
SIGNATURE (setbit, void, unsigned int, charclass *);
SIGNATURE (clrbit, void, unsigned int, charclass *);
SIGNATURE (zeroset, void, charclass *);
SIGNATURE (fillset, void, charclass *);
SIGNATURE (notset, void, charclass *);
SIGNATURE (equal, bool, const charclass *, const charclass *);
SIGNATURE (emptyset, bool, const charclass *);
SIGNATURE (maybe_realloc, void *, void *, idx_t, idx_t *, ptrdiff_t, idx_t);
SIGNATURE (charclass_index, idx_t, struct dfa *, const charclass *);
SIGNATURE (unibyte_word_constituent, bool, const struct dfa *, unsigned char);
SIGNATURE (char_context, int, const struct dfa *, unsigned char);
SIGNATURE (setbit_wc, bool, char32_t, charclass *);
SIGNATURE (setbit_case_fold_c, void, int, charclass *);
SIGNATURE (newline_constraint, int, int);
SIGNATURE (letter_constraint, int, int);
SIGNATURE (other_constraint, int, int);
SIGNATURE (succeeds_in_context, bool, int, int, int);
SIGNATURE (prev_newline_dependent, bool, int);
SIGNATURE (prev_letter_dependent, bool, int);
SIGNATURE (mbs_to_wchar, int, wint_t *, const char *, idx_t, struct dfa *);
SIGNATURE (find_pred, const struct dfa_ctype *, const char *);

/* ---- str_eq, c_isdigit, to_uchar ---- */

TEST (str_eq_compares_whole_strings)
{
  CHECK (str_eq ("", ""));
  CHECK (str_eq ("alpha", "alpha"));
  CHECK (!str_eq ("alpha", "alph"));
  CHECK (!str_eq ("alph", "alpha"));
  CHECK (!str_eq ("Alpha", "alpha"));
}

TEST (c_isdigit_only_ascii_digits)
{
  for (int c = CHAR_MIN; c <= CHAR_MAX; c++)
    CHECK_INT (c_isdigit (c), '0' <= c && c <= '9');
}

TEST (c_isdigit_ignores_locale)
{
  t_locale ("C.UTF-8");
  CHECK (c_isdigit ('7'));
  CHECK (!c_isdigit ((char) 0xd9));   /* would be a lead byte, never a digit */
  CHECK (!c_isdigit ('a'));
}

TEST (to_uchar_maps_negative_chars_to_high_bytes)
{
  CHECK_INT (to_uchar ('a'), 0x61);
  CHECK_INT (to_uchar ((char) -1), 0xff);
  CHECK_INT (to_uchar ((char) -128), 0x80);
  CHECK_INT (to_uchar (0), 0);
}

/* ---- bit sets ---- */

TEST (charclass_bits_set_test_clear)
{
  charclass c;
  zeroset (&c);
  CHECK (emptyset (&c));
  for (unsigned b = 0; b < NOTCHAR; b++)
    CHECK (!tstbit (b, &c));
  unsigned const probes[] = { 0, 1, 63, 64, 65, 127, 128, 191, 192, 254, 255 };
  for (size_t i = 0; i < sizeof probes / sizeof *probes; i++)
    {
      setbit (probes[i], &c);
      CHECK (tstbit (probes[i], &c));
      CHECK (!emptyset (&c));
    }
  int n = 0;
  for (unsigned b = 0; b < NOTCHAR; b++)
    n += tstbit (b, &c);
  CHECK_INT (n, sizeof probes / sizeof *probes);
  /* setbit is idempotent */
  setbit (64, &c);
  CHECK (tstbit (64, &c));
  for (size_t i = 0; i < sizeof probes / sizeof *probes; i++)
    {
      clrbit (probes[i], &c);
      CHECK (!tstbit (probes[i], &c));
    }
  CHECK (emptyset (&c));
  /* clrbit of an unset bit leaves the set alone */
  clrbit (5, &c);
  CHECK (emptyset (&c));
}

TEST (charclass_word_layout)
{
  /* Bit B lives in word B / 64 at position B % 64.  */
  charclass c;
  zeroset (&c);
  setbit (0, &c);
  setbit (65, &c);
  setbit (255, &c);
  CHECK (c.w[0] == 1);
  CHECK (c.w[1] == 2);
  CHECK (c.w[2] == 0);
  CHECK (c.w[3] == (charclass_word) 1 << 63);
}

TEST (fillset_and_notset)
{
  charclass c;
  fillset (&c);
  for (unsigned b = 0; b < NOTCHAR; b++)
    CHECK (tstbit (b, &c));
  for (int i = 0; i < CHARCLASS_WORDS; i++)
    CHECK (c.w[i] == CHARCLASS_WORD_MASK);
  notset (&c);
  CHECK (emptyset (&c));
  setbit ('a', &c);
  notset (&c);
  CHECK (!tstbit ('a', &c));
  CHECK (tstbit ('b', &c));
  CHECK (tstbit (0, &c));
  CHECK (tstbit (255, &c));
  notset (&c);
  charclass a;
  zeroset (&a);
  setbit ('a', &a);
  CHECK (equal (&a, &c));
}

TEST (equal_compares_every_word)
{
  charclass a, b;
  zeroset (&a);
  zeroset (&b);
  CHECK (equal (&a, &b));
  for (unsigned bit = 0; bit < NOTCHAR; bit += 37)
    {
      setbit (bit, &a);
      CHECK (!equal (&a, &b));
      CHECK (!equal (&b, &a));
      setbit (bit, &b);
      CHECK (equal (&a, &b));
    }
  setbit (255, &a);
  CHECK (!equal (&a, &b));
}

TEST (emptyset_detects_any_word)
{
  for (unsigned bit = 0; bit < NOTCHAR; bit++)
    {
      charclass c;
      zeroset (&c);
      setbit (bit, &c);
      CHECK (!emptyset (&c));
    }
}

/* ---- maybe_realloc ---- */

TEST (maybe_realloc_keeps_array_with_room)
{
  idx_t n = 4;
  int *a = xnmalloc (n, sizeof *a);
  CHECK (maybe_realloc (a, 0, &n, -1, sizeof *a) == a);
  CHECK (maybe_realloc (a, 3, &n, -1, sizeof *a) == a);
  CHECK_INT (n, 4);
  free (a);
}

TEST (maybe_realloc_grows_when_full)
{
  idx_t n = 0;
  int *a = maybe_realloc (NULL, 0, &n, -1, sizeof *a);
  CHECK (a != NULL);
  CHECK (n >= 1);
  idx_t old = n;
  for (idx_t i = 0; i < old; i++)
    a[i] = i;
  a = maybe_realloc (a, old, &n, -1, sizeof *a);
  CHECK (n > old);
  for (idx_t i = 0; i < old; i++)
    CHECK_INT (a[i], i);
  a[n - 1] = 7;  /* the new space is usable */
  free (a);
}

TEST (maybe_realloc_respects_limit)
{
  /* Items big enough that xpalloc's small-allocation rounding does not
     apply: the array grows one item at a time up to NITEMS_MAX.  */
  struct big { char b[256]; };
  idx_t n = 0;
  struct big *a = maybe_realloc (NULL, 0, &n, 3, sizeof *a);
  CHECK_INT (n, 1);
  a = maybe_realloc (a, 1, &n, 3, sizeof *a);
  CHECK_INT (n, 2);
  a = maybe_realloc (a, 2, &n, 3, sizeof *a);
  CHECK_INT (n, 3);
  CHECK (maybe_realloc (a, 2, &n, 3, sizeof *a) == a);
  /* Growing past the limit is a memory-exhausted failure (xalloc_die,
     exit_failure is EXIT_FAILURE until grep's main sets it).  */
  capture (stderr, "err");
  CHECK_EXITS (EXIT_FAILURE, maybe_realloc (a, 3, &n, 3, sizeof *a));
  char *e = t_err ();
  CHECK_STR (e, "grep: memory exhausted\n");
  free (e);
  free (a);
}

/* ---- charclass_index ---- */

TEST (charclass_index_reuses_equal_sets)
{
  t_locale ("C");
  struct dfa *d = t_new (RE_SYNTAX_GREP, 0);
  charclass a, b;
  zeroset (&a);
  setbit ('a', &a);
  zeroset (&b);
  setbit ('b', &b);
  CHECK_INT (d->cindex, 0);
  CHECK_INT (charclass_index (d, &a), 0);
  CHECK_INT (charclass_index (d, &b), 1);
  CHECK_INT (charclass_index (d, &a), 0);
  CHECK_INT (d->cindex, 2);
  CHECK (equal (&d->charclasses[1], &b));
  /* Many distinct sets: storage grows, indexes are dense.  */
  for (unsigned i = 0; i < NOTCHAR; i++)
    {
      charclass c;
      zeroset (&c);
      setbit (i, &c);
      setbit ((i + 1) % NOTCHAR, &c);
      idx_t k = charclass_index (d, &c);
      CHECK_INT (k, 2 + i);
    }
  CHECK_INT (d->cindex, 2 + NOTCHAR);
  CHECK (d->calloc >= d->cindex);
  t_free (d);
}

/* ---- contexts ---- */

TEST (unibyte_word_constituent_c_locale)
{
  t_locale ("C");
  struct dfa *d = t_new (RE_SYNTAX_GREP, 0);
  for (int c = 0; c < NOTCHAR; c++)
    CHECK_INT (unibyte_word_constituent (d, c), isalnum (c) || c == '_');
  CHECK (unibyte_word_constituent (d, '_'));
  CHECK (unibyte_word_constituent (d, 'z'));
  CHECK (unibyte_word_constituent (d, '0'));
  CHECK (!unibyte_word_constituent (d, '-'));
  t_free (d);
}

TEST (unibyte_word_constituent_rejects_encoding_errors)
{
  /* A byte that is not a character (sbctowc WEOF) is never a word
     constituent, even if isalnum says so.  */
  t_locale ("C");
  t_li.sbctowc['a'] = WEOF;
  struct dfa *d = t_new (RE_SYNTAX_GREP, 0);
  CHECK (!unibyte_word_constituent (d, 'a'));
  CHECK (unibyte_word_constituent (d, 'b'));
  CHECK_INT (char_context (d, 'a'), CTX_NONE);
  t_free (d);
}

TEST (unibyte_word_constituent_utf8_high_bytes)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (RE_SYNTAX_GREP, 0);
  for (int c = 0x80; c < NOTCHAR; c++)
    CHECK (!unibyte_word_constituent (d, c));
  CHECK (unibyte_word_constituent (d, 'Q'));
  t_free (d);
}

TEST (char_context_newline_letter_none)
{
  t_locale ("C");
  struct dfa *d = t_new (RE_SYNTAX_GREP, 0);
  CHECK_INT (char_context (d, '\n'), CTX_NEWLINE);
  CHECK_INT (char_context (d, 'x'), CTX_LETTER);
  CHECK_INT (char_context (d, '_'), CTX_LETTER);
  CHECK_INT (char_context (d, '5'), CTX_LETTER);
  CHECK_INT (char_context (d, ' '), CTX_NONE);
  CHECK_INT (char_context (d, '\0'), CTX_NONE);
  CHECK_INT (char_context (d, 0xff), CTX_NONE);
  t_free (d);
}

TEST (char_context_eol_nul)
{
  t_locale ("C");
  struct dfa *d = t_new (RE_SYNTAX_GREP, DFA_EOL_NUL);
  CHECK_INT (char_context (d, '\0'), CTX_NEWLINE);
  CHECK_INT (char_context (d, '\n'), CTX_NONE);
  t_free (d);
}

TEST (char_context_anchor_has_no_newline_context)
{
  t_locale ("C");
  struct dfa *d = t_new (RE_SYNTAX_GREP, DFA_ANCHOR);
  CHECK_INT (char_context (d, '\n'), CTX_NONE);
  for (int c = 0; c < NOTCHAR; c++)
    CHECK (!tstbit (c, &d->syntax.newline));
  t_free (d);
}

TEST (constraint_field_extractors)
{
  CHECK_INT (newline_constraint (0700), 7);
  CHECK_INT (letter_constraint (0700), 0);
  CHECK_INT (other_constraint (0700), 0);
  CHECK_INT (newline_constraint (0050), 0);
  CHECK_INT (letter_constraint (0050), 5);
  CHECK_INT (other_constraint (0050), 0);
  CHECK_INT (other_constraint (0123), 3);
  CHECK_INT (letter_constraint (0123), 2);
  CHECK_INT (newline_constraint (0123), 1);
  CHECK_INT (newline_constraint (NO_CONSTRAINT), 7);
  CHECK_INT (newline_constraint (0), 0);
}

TEST (succeeds_in_context_table)
{
  /* NO_CONSTRAINT succeeds everywhere, 0 nowhere.  */
  for (int prev = 1; prev <= CTX_ANY; prev++)
    for (int curr = 1; curr <= 4; curr <<= 1)
      {
        CHECK (succeeds_in_context (NO_CONSTRAINT, prev, curr));
        CHECK (!succeeds_in_context (0, prev, curr));
      }
  /* ^ : the previous character is a newline, whatever comes next.  */
  CHECK (succeeds_in_context (BEGLINE_CONSTRAINT, CTX_NEWLINE, CTX_NONE));
  CHECK (succeeds_in_context (BEGLINE_CONSTRAINT, CTX_NEWLINE, CTX_LETTER));
  CHECK (succeeds_in_context (BEGLINE_CONSTRAINT, CTX_NEWLINE, CTX_NEWLINE));
  CHECK (!succeeds_in_context (BEGLINE_CONSTRAINT, CTX_LETTER, CTX_NONE));
  CHECK (!succeeds_in_context (BEGLINE_CONSTRAINT, CTX_NONE, CTX_NEWLINE));
  /* $ : the next character is a newline.  */
  CHECK (succeeds_in_context (ENDLINE_CONSTRAINT, CTX_ANY, CTX_NEWLINE));
  CHECK (!succeeds_in_context (ENDLINE_CONSTRAINT, CTX_ANY, CTX_LETTER));
  CHECK (!succeeds_in_context (ENDLINE_CONSTRAINT, CTX_ANY, CTX_NONE));
  /* \< : previous is not a letter, next is.  */
  CHECK (succeeds_in_context (BEGWORD_CONSTRAINT, CTX_NONE, CTX_LETTER));
  CHECK (succeeds_in_context (BEGWORD_CONSTRAINT, CTX_NEWLINE, CTX_LETTER));
  CHECK (!succeeds_in_context (BEGWORD_CONSTRAINT, CTX_LETTER, CTX_LETTER));
  CHECK (!succeeds_in_context (BEGWORD_CONSTRAINT, CTX_NONE, CTX_NONE));
  /* \> : previous is a letter, next is not.  */
  CHECK (succeeds_in_context (ENDWORD_CONSTRAINT, CTX_LETTER, CTX_NONE));
  CHECK (succeeds_in_context (ENDWORD_CONSTRAINT, CTX_LETTER, CTX_NEWLINE));
  CHECK (!succeeds_in_context (ENDWORD_CONSTRAINT, CTX_LETTER, CTX_LETTER));
  CHECK (!succeeds_in_context (ENDWORD_CONSTRAINT, CTX_NONE, CTX_NONE));
  /* \b and \B are complements.  */
  for (int prev = 1; prev <= 4; prev <<= 1)
    for (int curr = 1; curr <= 4; curr <<= 1)
      CHECK (succeeds_in_context (LIMWORD_CONSTRAINT, prev, curr)
             != succeeds_in_context (NOTLIMWORD_CONSTRAINT, prev, curr));
  CHECK (succeeds_in_context (LIMWORD_CONSTRAINT, CTX_LETTER, CTX_NONE));
  CHECK (succeeds_in_context (LIMWORD_CONSTRAINT, CTX_NONE, CTX_LETTER));
  CHECK (succeeds_in_context (NOTLIMWORD_CONSTRAINT, CTX_LETTER, CTX_LETTER));
  CHECK (succeeds_in_context (NOTLIMWORD_CONSTRAINT, CTX_NONE, CTX_NEWLINE));
}

TEST (prev_context_dependence)
{
  CHECK (!prev_newline_dependent (NO_CONSTRAINT));
  CHECK (!prev_letter_dependent (NO_CONSTRAINT));
  CHECK (!prev_newline_dependent (0));
  CHECK (!prev_letter_dependent (0));
  CHECK (prev_newline_dependent (BEGLINE_CONSTRAINT));
  CHECK (!prev_letter_dependent (BEGLINE_CONSTRAINT));
  CHECK (!prev_newline_dependent (ENDLINE_CONSTRAINT));
  CHECK (!prev_letter_dependent (ENDLINE_CONSTRAINT));
  CHECK (!prev_newline_dependent (BEGWORD_CONSTRAINT));
  CHECK (prev_letter_dependent (BEGWORD_CONSTRAINT));
  CHECK (prev_letter_dependent (ENDWORD_CONSTRAINT));
  CHECK (prev_letter_dependent (LIMWORD_CONSTRAINT));
  CHECK (prev_letter_dependent (NOTLIMWORD_CONSTRAINT));
  CHECK (!prev_newline_dependent (LIMWORD_CONSTRAINT));
  /* Bits 0-2 of each field: CTX_NONE, CTX_LETTER, CTX_NEWLINE.  A field
     depends on the previous newline if its NONE and NEWLINE bits differ,
     on the previous letter if its NONE and LETTER bits differ.  */
  CHECK (prev_newline_dependent (0004));
  CHECK (!prev_letter_dependent (0004));
  CHECK (prev_letter_dependent (0005));
  CHECK (!prev_newline_dependent (0005));
  CHECK (prev_newline_dependent (0003));
  CHECK (!prev_letter_dependent (0003));
  CHECK (prev_letter_dependent (0400 | 0200));
  CHECK (!prev_letter_dependent (0700));
}

/* ---- setbit_wc, setbit_case_fold_c ---- */

TEST (setbit_wc_single_byte_characters)
{
  t_locale ("C.UTF-8");
  charclass c;
  zeroset (&c);
  CHECK (setbit_wc (L'a', &c));
  CHECK (tstbit ('a', &c));
  CHECK (setbit_wc (0, &c));
  CHECK (tstbit (0, &c));
  /* U+00E9 and U+0100 are multibyte in UTF-8.  */
  charclass before = c;
  CHECK (!setbit_wc (0xe9, &c));
  CHECK (!setbit_wc (0x100, &c));
  CHECK (equal (&before, &c));
}

TEST (setbit_wc_c_locale_high_byte)
{
  t_locale ("C");
  charclass c;
  zeroset (&c);
  CHECK (setbit_wc (L'Z', &c));
  CHECK (tstbit ('Z', &c));
  CHECK (!setbit_wc (0x100, &c));
}

TEST (setbit_case_fold_c_sets_both_cases)
{
  t_locale ("C");
  charclass c;
  zeroset (&c);
  setbit_case_fold_c ('a', &c);
  CHECK (tstbit ('a', &c));
  CHECK (tstbit ('A', &c));
  int n = 0;
  for (int i = 0; i < NOTCHAR; i++)
    n += tstbit (i, &c);
  CHECK_INT (n, 2);
  zeroset (&c);
  setbit_case_fold_c ('Q', &c);
  CHECK (tstbit ('q', &c) && tstbit ('Q', &c));
  zeroset (&c);
  setbit_case_fold_c ('5', &c);
  n = 0;
  for (int i = 0; i < NOTCHAR; i++)
    n += tstbit (i, &c);
  CHECK_INT (n, 1);
  CHECK (tstbit ('5', &c));
}

/* ---- mbs_to_wchar ---- */

TEST (mbs_to_wchar_single_byte)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (RE_SYNTAX_GREP, 0);
  wint_t wc = 0;
  CHECK_INT (mbs_to_wchar (&wc, "ab", 2, d), 1);
  CHECK_INT (wc, L'a');
  CHECK_INT (mbs_to_wchar (&wc, "\0x", 2, d), 1);
  CHECK_INT (wc, 0);
  t_free (d);
}

TEST (mbs_to_wchar_multibyte)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (RE_SYNTAX_GREP, 0);
  wint_t wc = 0;
  CHECK_INT (mbs_to_wchar (&wc, "\xc3\xa9z", 3, d), 2);
  CHECK_INT (wc, 0xe9);
  CHECK_INT (mbs_to_wchar (&wc, "\xe2\x82\xac", 3, d), 3);
  CHECK_INT (wc, 0x20ac);
  CHECK_INT (mbs_to_wchar (&wc, "\xf0\x9f\x98\x80\n", 5, d), 4);
  CHECK_INT (wc, 0x1f600);
  t_free (d);
}

TEST (mbs_to_wchar_encoding_errors_take_one_byte)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (RE_SYNTAX_GREP, 0);
  wint_t wc = 0;
  /* Invalid lead byte.  */
  CHECK_INT (mbs_to_wchar (&wc, "\xff" "a", 2, d), 1);
  CHECK (wc == WEOF);
  /* Stray continuation byte.  */
  CHECK_INT (mbs_to_wchar (&wc, "\x80" "a", 2, d), 1);
  CHECK (wc == WEOF);
  /* Truncated sequence (N bytes end mid-character): incomplete, -2.  */
  CHECK_INT (mbs_to_wchar (&wc, "\xe2\x82", 2, d), 1);
  CHECK (wc == WEOF);
  /* Surrogate encoded in UTF-8 is invalid.  */
  CHECK_INT (mbs_to_wchar (&wc, "\xed\xa0\x80", 3, d), 1);
  CHECK (wc == WEOF);
  /* The conversion state is reset, so a following valid char decodes.  */
  mbstate_t zero;
  memset (&zero, 0, sizeof zero);
  CHECK (memcmp (&d->mbs, &zero, sizeof zero) == 0);
  CHECK_INT (mbs_to_wchar (&wc, "\xc3\xa9", 2, d), 2);
  CHECK_INT (wc, 0xe9);
  t_free (d);
}

TEST (mbs_to_wchar_c_locale_every_byte_is_a_character)
{
  t_locale ("C");
  struct dfa *d = t_new (RE_SYNTAX_GREP, 0);
  for (int b = 0; b < NOTCHAR; b++)
    {
      char s[2] = { (char) b, 0 };
      wint_t wc = 0;
      CHECK_INT (mbs_to_wchar (&wc, s, 2, d), 1);
      CHECK (wc != WEOF);
      CHECK (wc == t_li.sbctowc[b]);
    }
  t_free (d);
}

/* ---- find_pred ---- */

TEST (find_pred_every_class_name)
{
  static char const *const names[] = { "alpha", "upper", "lower", "digit",
    "xdigit", "space", "punct", "alnum", "print", "graph", "cntrl", "blank" };
  static predicate *const funcs[] = { isalpha, isupper, islower, isdigit,
    isxdigit, isspace, ispunct, isalnum, isprint, isgraph, iscntrl, isblank };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      struct dfa_ctype const *p = find_pred (names[i]);
      CHECK (p != NULL);
      CHECK_STR (p->name, names[i]);
      CHECK (p == &prednames[i]);
      CHECK_INT (p->single_byte_only, str_eq (names[i], "digit"));
      for (int c = 0; c < NOTCHAR; c++)
        CHECK_INT (!!p->func (c), !!funcs[i] (c));
    }
}

TEST (find_pred_unknown_names)
{
  CHECK (find_pred ("") == NULL);
  CHECK (find_pred ("Alpha") == NULL);
  CHECK (find_pred ("alph") == NULL);
  CHECK (find_pred ("alphas") == NULL);
  CHECK (find_pred ("word") == NULL);
}
