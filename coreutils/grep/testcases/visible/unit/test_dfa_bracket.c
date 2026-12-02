/* lib/dfa.c: parse_bracket_exp (bracket expressions, character classes,
   equivalence classes, collating symbols, ranges, case folding, the
   [:space:] diagnostic) in unibyte, non-simple and UTF-8 locales.  */
#include "dfa.c"
#include "unit.h"
#include "test_dfa_util.h"

SIGNATURE (parse_bracket_exp, token, struct dfa *);
SIGNATURE (find_pred, const struct dfa_ctype *, const char *);

#define G RE_SYNTAX_GREP
#define E RE_SYNTAX_EGREP
#define A RE_SYNTAX_AWK

/* Parse the bracket expression whose text after the leading '[' is BODY.
   Return the token; *REST is set to what remains unparsed.  */
static token
brack (struct dfa *d, char const *body, char const **rest)
{
  d->lex.ptr = body;
  d->lex.left = strlen (body);
  token t = parse_bracket_exp (d);
  if (rest)
    *rest = d->lex.ptr;
  return t;
}

/* Members of the CSET a unibyte bracket expression BODY yields.  */
static char const *
brack_set (reg_syntax_t bits, char const *body)
{
  static char out[1100];
  struct dfa *d = t_new (bits, T_GREP_OPTS);
  char const *rest;
  token t = brack (d, body, &rest);
  if (*rest)
    UNIT_FAIL ("[%s: \"%s\" left over", body, rest);
  strcpy (out, t_tokset (d, t));
  t_free (d);
  return out;
}

static void
set_is (reg_syntax_t bits, char const *body, char const *expected)
{
  char const *got = brack_set (bits, body);
  if (strcmp (got, expected) != 0)
    UNIT_FAIL ("[%s = \"%s\", expected \"%s\"", body, got, expected);
}

/* The set from a predicate, in t_cset's notation.  */
static char const *
pred_set (int (*f) (int), bool invert)
{
  static char out[1100];
  size_t k = 0;
  for (int c = 0; c < NOTCHAR; c++)
    if (!!f (c) != invert)
      {
        if (0x21 <= c && c < 0x7f)
          out[k++] = c;
        else
          k += sprintf (out + k, "\\x%02x", c);
      }
  out[k] = '\0';
  return out;
}

/* ---- unibyte (C locale) ---- */

TEST (bracket_plain_lists)
{
  t_locale ("C");
  set_is (G, "abc]", "abc");
  set_is (G, "cba]", "abc");
  set_is (G, "aa]", "a");
  set_is (G, "]a]", "]a");
  set_is (G, "a-]", "-a");
  set_is (G, "-a]", "-a");
  set_is (G, "-]", "-");
  set_is (G, "a^]", "^a");            /* '^' not first is literal */
  set_is (G, ".*$]", "$*.");
  set_is (G, "[]", "[");
  set_is (G, "[a]", "[a");
}

TEST (bracket_rest_of_pattern_is_left)
{
  t_locale ("C");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  char const *rest;
  token t = brack (d, "ab]cd", &rest);
  CHECK_STR (rest, "cd");
  CHECK_STR (t_tokset (d, t), "ab");
  t_free (d);
}

TEST (bracket_negated)
{
  t_locale ("C");
  /* grep: RE_HAT_LISTS_NOT_NEWLINE is clear, so [^a] matches newline.  */
  struct dfa *d = t_new (G, 0);
  token t = brack (d, "^a]", NULL);
  CHECK (!tstbit ('a', &d->charclasses[t - CSET]));
  CHECK (tstbit ('\n', &d->charclasses[t - CSET]));
  CHECK (tstbit ('b', &d->charclasses[t - CSET]));
  CHECK (tstbit (0, &d->charclasses[t - CSET]));
  CHECK (tstbit (255, &d->charclasses[t - CSET]));
  t_free (d);
  d = t_new (G | RE_HAT_LISTS_NOT_NEWLINE, 0);
  t = brack (d, "^a]", NULL);
  CHECK (!tstbit ('a', &d->charclasses[t - CSET]));
  CHECK (!tstbit ('\n', &d->charclasses[t - CSET]));
  CHECK (tstbit ('b', &d->charclasses[t - CSET]));
  t_free (d);
  /* "[^]a]": ']' first after '^' is literal.  */
  d = t_new (G, 0);
  t = brack (d, "^]a]", NULL);
  CHECK (!tstbit (']', &d->charclasses[t - CSET]));
  CHECK (!tstbit ('a', &d->charclasses[t - CSET]));
  CHECK (tstbit ('b', &d->charclasses[t - CSET]));
  t_free (d);
}

TEST (bracket_ranges)
{
  t_locale ("C");
  set_is (G, "a-e]", "abcde");
  set_is (G, "0-9]", "0123456789");
  set_is (G, "a-cx-z]", "abcxyz");
  set_is (G, "a-a]", "a");
  set_is (G, "--/]", "-./");
  set_is (G, "!--]", "!\"#$%&'()*+,-");
  set_is (G, "]-a]", "]^_`a");
  /* A reversed range is empty here (grep's regex check rejects it
     first, with "Invalid range end").  */
  set_is (G, "z-a]", "");
  set_is (G, "a-b-]", "-ab");
  /* High bytes in the C locale.  */
  set_is (G, "\xfe-\xff]", "\\xfe\\xff");
}

TEST (bracket_ranges_case_fold)
{
  t_locale ("C");
  set_is (G | RE_ICASE, "a-c]", "ABCabc");
  set_is (G | RE_ICASE, "A-C]", "ABCabc");
  set_is (G | RE_ICASE, "x]", "Xx");
  set_is (G | RE_ICASE, "1-3]", "123");
  set_is (G | RE_ICASE, "Z-a]", "AZ[\\]^_`az");
}

TEST (bracket_character_classes)
{
  t_locale ("C");
  static struct { char const *name; int (*f) (int); } const cls[] = {
    { "alpha", isalpha }, { "upper", isupper }, { "lower", islower },
    { "digit", isdigit }, { "xdigit", isxdigit }, { "space", isspace },
    { "punct", ispunct }, { "alnum", isalnum }, { "print", isprint },
    { "graph", isgraph }, { "cntrl", iscntrl }, { "blank", isblank } };
  for (size_t i = 0; i < sizeof cls / sizeof *cls; i++)
    {
      char body[64];
      snprintf (body, sizeof body, "[:%s:]]", cls[i].name);
      char expected[1100];
      strcpy (expected, pred_set (cls[i].f, false));
      set_is (G, body, expected);
    }
}

TEST (bracket_classes_combined)
{
  t_locale ("C");
  set_is (G, "[:digit:]a-c_]", "0123456789_abc");
  set_is (G, "x[:blank:]]", "\\x09\\x20x");
}

TEST (bracket_case_fold_upper_lower_become_alpha)
{
  t_locale ("C");
  char alpha[1100];
  strcpy (alpha, pred_set (isalpha, false));
  set_is (G | RE_ICASE, "[:upper:]]", alpha);
  set_is (G | RE_ICASE, "[:lower:]]", alpha);
  /* Other classes are unchanged by -i.  */
  set_is (G | RE_ICASE, "[:digit:]]", "0123456789");
}

TEST (bracket_negated_class)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  token t = brack (d, "^[:alnum:]]", NULL);
  CHECK_STR (t_tokset (d, t), pred_set (isalnum, true));
  t_free (d);
}

TEST (bracket_invalid_class_name)
{
  t_locale ("C");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_DFAERROR ("invalid character class", brack (d, "[:foo:]]", NULL));
  CHECK_DFAERROR ("invalid character class", brack (d, "[:Alpha:]]", NULL));
  CHECK_DFAERROR ("invalid character class", brack (d, "[::]]", NULL));
  /* A name longer than 32 bytes is invalid even if it starts validly.  */
  CHECK_DFAERROR ("invalid character class",
                  brack (d, "[:alphaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa:]]", NULL));
  CHECK_DFAERROR ("invalid character class",
                  brack (d, "[:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaalpha:]]", NULL));
  t_free (d);
}

TEST (bracket_class_name_of_exactly_32_bytes_is_looked_up)
{
  /* 32 bytes fit in the buffer; the lookup simply fails.  33 bytes reset
     the name.  Either way: invalid class.  */
  t_locale ("C");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_DFAERROR ("invalid character class",
                  brack (d, "[:abcdefghijklmnopqrstuvwxyzabcdef:]]", NULL));
  t_free (d);
}

TEST (bracket_unbalanced)
{
  t_locale ("C");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_DFAERROR ("unbalanced [", brack (d, "", NULL));
  CHECK_DFAERROR ("unbalanced [", brack (d, "^", NULL));
  CHECK_DFAERROR ("unbalanced [", brack (d, "a", NULL));
  CHECK_DFAERROR ("unbalanced [", brack (d, "ab", NULL));
  CHECK_DFAERROR ("unbalanced [", brack (d, "]", NULL));
  CHECK_DFAERROR ("unbalanced [", brack (d, "^]", NULL));   /* "[^]" */
  CHECK_DFAERROR ("unbalanced [", brack (d, "a-", NULL));
  CHECK_DFAERROR ("unbalanced [", brack (d, "a-b", NULL));
  CHECK_DFAERROR ("unbalanced [", brack (d, "[", NULL));
  CHECK_DFAERROR ("unbalanced [", brack (d, "[:alpha:]", NULL));
  CHECK_DFAERROR ("unbalanced [", brack (d, "[:alpha]", NULL));
  CHECK_DFAERROR ("unbalanced [", brack (d, "[:alpha:", NULL));
  CHECK_DFAERROR ("unbalanced [", brack (d, "[=a=]", NULL));
  t_free (d);
  d = t_new (A, T_GREP_OPTS);
  CHECK_DFAERROR ("unbalanced [", brack (d, "\\", NULL));
  CHECK_DFAERROR ("unbalanced [", brack (d, "a-\\", NULL));
  t_free (d);
}

TEST (bracket_equivalence_and_collating_are_unknown)
{
  t_locale ("C");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  char const *rest;
  CHECK_INT (brack (d, "[=a=]]x", &rest), BACKREF);
  CHECK_STR (rest, "x");
  CHECK_INT (brack (d, "[.a.]]", &rest), BACKREF);
  CHECK_INT (brack (d, "[.hyphen.]]", &rest), BACKREF);
  CHECK_INT (brack (d, "b[=a=]c]", &rest), BACKREF);
  CHECK_INT (brack (d, "^[.-.]]", &rest), BACKREF);
  /* [a-[.z.]] : a range ending in a collating symbol is unknown too.  */
  CHECK_INT (brack (d, "a-[.z.]]x", &rest), BACKREF);
  CHECK_STR (rest, "x");
  /* "[a-[]": '[' not followed by '.' ends the range normally.  */
  t_free (d);
  set_is (G, "Z-[]", "Z[");
}

TEST (bracket_without_re_char_classes)
{
  /* "[[:alpha:]]" is then the list "[:alph" followed by a literal ']'.  */
  t_locale ("C");
  struct dfa *d = t_new (G & ~RE_CHAR_CLASSES, T_GREP_OPTS);
  char const *rest;
  token t = brack (d, "[:alpha:]]", &rest);
  CHECK_STR (t_tokset (d, t), ":[ahlp");
  CHECK_STR (rest, "]");
  /* Equivalence classes do not depend on RE_CHAR_CLASSES.  */
  CHECK_INT (brack (d, "[=a=]]", &rest), BACKREF);
  t_free (d);
}

TEST (bracket_backslash_in_lists)
{
  t_locale ("C");
  /* grep: a backslash is an ordinary member.  */
  set_is (G, "\\]", "\\");
  set_is (G, "\\n]", "\\n");
  set_is (E, "a\\]", "\\a");
  /* awk: RE_BACKSLASH_ESCAPE_IN_LISTS.  */
  set_is (A, "\\]]", "]");
  set_is (A, "\\\\]", "\\");
  set_is (A, "a\\-z]", "-az");
  set_is (A, "a-\\z]", "abcdefghijklmnopqrstuvwxyz");
  set_is (A, "\\a-c]", "abc");
}

TEST (bracket_colon_warning)
{
  t_locale ("C");
  /* grep passes DFA_CONFUSING_BRACKETS_ERROR: "[:space:]" is fatal.  */
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_DFAERROR ("character class syntax is [[:space:]], not [:space:]",
                  brack (d, ":space:]", NULL));
  CHECK_DFAERROR ("character class syntax is [[:space:]], not [:space:]",
                  brack (d, ":alpha:]", NULL));
  CHECK_DFAERROR ("character class syntax is [[:space:]], not [:space:]",
                  brack (d, ":x:]", NULL));
  CHECK_DFAERROR ("character class syntax is [[:space:]], not [:space:]",
                  brack (d, "^:a:]", NULL));
  t_free (d);
  /* Without that option it is a warning and the set is the listed bytes. */
  d = t_new (G, 0);
  capture (stderr, "err");
  token t = brack (d, ":space:]", NULL);
  char *e = t_err ();
  CHECK_STR (e, "grep: warning: character class syntax is [[:space:]], "
             "not [:space:]\n");
  free (e);
  CHECK_STR (t_tokset (d, t), ":aceps");
  t_free (d);
}

TEST (bracket_colon_forms_that_do_not_warn)
{
  t_locale ("C");
  set_is (G, ":]", ":");            /* only a colon */
  set_is (G, "::]", ":");           /* first and last colon, nothing else */
  set_is (G, ":a]", ":a");          /* last is not a colon */
  set_is (G, "a:]", ":a");          /* first is not a colon */
  set_is (G, ":a-c:]", ":abc");     /* contains a range */
  set_is (G, ":[:digit:]:]", "0123456789:");   /* contains a class */
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_INT (brack (d, ":[=a=]:]", NULL), BACKREF);   /* equivalence class */
  t_free (d);
}

/* ---- non-simple single-byte locale ---- */

TEST (bracket_nonsimple_locale_ranges_and_negation_are_unknown)
{
  t_locale_nonsimple ();
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_INT (brack (d, "a-c]", NULL), BACKREF);
  CHECK_INT (brack (d, "^a]", NULL), BACKREF);
  /* Digit ranges are still known.  */
  token t = brack (d, "0-3]", NULL);
  CHECK_STR (t_tokset (d, t), "0123");
  /* Plain lists and classes are known.  */
  t = brack (d, "ab]", NULL);
  CHECK_STR (t_tokset (d, t), "ab");
  t = brack (d, "[:digit:]]", NULL);
  CHECK_STR (t_tokset (d, t), "0123456789");
  /* A digit range in case-fold mode.  */
  t_free (d);
  d = t_new (G | RE_ICASE, T_GREP_OPTS);
  t = brack (d, "5-6]", NULL);
  CHECK_STR (t_tokset (d, t), "56");
  CHECK_INT (brack (d, "0-a]", NULL), BACKREF);
  t_free (d);
}

/* ---- UTF-8 ---- */

TEST (bracket_utf8_single_byte_members_are_cset)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  token t = brack (d, "ab]", NULL);
  CHECK (t >= CSET);
  CHECK_STR (t_tokset (d, t), "ab");
  t = brack (d, "[:digit:]]", NULL);
  CHECK_STR (t_tokset (d, t), "0123456789");
  t = brack (d, "0-9]", NULL);
  CHECK_STR (t_tokset (d, t), "0123456789");
  t_free (d);
}

TEST (bracket_utf8_multibyte_member_is_mbcset)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  token t = brack (d, "\xc3\xa9]", NULL);
  CHECK_INT (t, MBCSET);
  CHECK_INT (d->lex.brack.nchars, 1);
  CHECK_INT (d->lex.brack.chars[0], 0xe9);
  CHECK_INT (d->lex.brack.cset, -1);
  CHECK (!d->lex.brack.invert);
  /* Mixed: the single-byte part goes into a charclass.  */
  t = brack (d, "a\xe2\x82\xac" "b]", NULL);
  CHECK_INT (t, MBCSET);
  CHECK_INT (d->lex.brack.nchars, 1);
  CHECK_INT (d->lex.brack.chars[0], 0x20ac);
  CHECK (d->lex.brack.cset >= 0);
  CHECK_STR (t_cset (d, d->lex.brack.cset), "ab");
  /* nchars is reset at each bracket expression; chars grow.  */
  t = brack (d, "\xce\xb1\xce\xb2\xce\xb3\xce\xb4\xce\xb5\xce\xb6]", NULL);
  CHECK_INT (t, MBCSET);
  CHECK_INT (d->lex.brack.nchars, 6);
  CHECK_INT (d->lex.brack.chars[5], 0x3b6);
  t_free (d);
}

TEST (bracket_utf8_unknown_forms_are_backref)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_INT (brack (d, "^a]", NULL), BACKREF);          /* not simple */
  CHECK_INT (brack (d, "a-c]", NULL), BACKREF);         /* letter range */
  CHECK_INT (brack (d, "[:alpha:]]", NULL), BACKREF);   /* multibyte class */
  CHECK_INT (brack (d, "[:space:]]", NULL), BACKREF);
  CHECK_INT (brack (d, "\xff]", NULL), BACKREF);        /* encoding error */
  CHECK_INT (brack (d, "a\x80]", NULL), BACKREF);
  /* Range with an invalid byte endpoint.  */
  CHECK_INT (brack (d, "\xff-\xff]", NULL), BACKREF);
  t_free (d);
}

TEST (bracket_utf8_case_fold_counterparts)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G | RE_ICASE, T_GREP_OPTS);
  /* s folds to S and U+017F LATIN SMALL LETTER LONG S (whose upper case
     is S): the latter is multibyte.  */
  token t = brack (d, "s]", NULL);
  CHECK_INT (t, MBCSET);
  CHECK_STR (t_cset (d, d->lex.brack.cset), "Ss");
  CHECK_INT (d->lex.brack.nchars, 1);
  CHECK_INT (d->lex.brack.chars[0], 0x17f);
  /* x has only X.  */
  t = brack (d, "x]", NULL);
  CHECK (t >= CSET);
  CHECK_STR (t_tokset (d, t), "Xx");
  /* e-acute: both cases are multibyte.  */
  t = brack (d, "\xc3\xa9]", NULL);
  CHECK_INT (t, MBCSET);
  CHECK_INT (d->lex.brack.nchars, 2);
  CHECK_INT (d->lex.brack.chars[0], 0xe9);
  CHECK_INT (d->lex.brack.chars[1], 0xc9);
  CHECK_INT (d->lex.brack.cset, -1);
  t_free (d);
}

TEST (bracket_utf8_same_endpoint_range_is_one_char)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  token t = brack (d, "\xc3\xa9-\xc3\xa9]", NULL);
  CHECK_INT (t, MBCSET);
  CHECK_INT (d->lex.brack.nchars, 1);
  CHECK_INT (d->lex.brack.chars[0], 0xe9);
  t_free (d);
}

TEST (bracket_multibyte_generic_locale_negation_is_unknown)
{
  t_locale_mb_generic ();
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_INT (brack (d, "^a]", NULL), BACKREF);
  token t = brack (d, "a]", NULL);
  CHECK (t >= CSET);
  t_free (d);
}

TEST (bracket_multibyte_invert_known_in_simple_multibyte_model)
{
  /* The MBCSET-with-invert path: a multibyte locale that claims to be
     simple (no such real locale; dfa.c still handles it) returns MBCSET
     with invert set and the single-byte part as cset.  */
  t_locale ("C.UTF-8");
  t_li.simple = true;
  struct dfa *d = t_new (G, T_GREP_OPTS);
  token t = brack (d, "^a]", NULL);
  CHECK_INT (t, MBCSET);
  CHECK (d->lex.brack.invert);
  CHECK_INT (d->lex.brack.nchars, 0);
  CHECK_STR (t_cset (d, d->lex.brack.cset), "a");
  t_free (d);
}

TEST (bracket_utf8_literal_bracket_then_member_keeps_lookahead)
{
  /* "b[a]": the second '[' is not followed by ':', '.' or '=', so it is an
     ordinary member and the character after it (already fetched as the
     lookahead, with its wide value) must be the next member, not '['
     again.  Unibyte locales use the byte, multibyte ones the wide value.  */
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  token t = brack (d, "b[a]", NULL);
  CHECK (t >= CSET);
  CHECK_STR (t_tokset (d, t), "[ab");
  t = brack (d, "b[\xc3\xa9]", NULL);
  CHECK_INT (t, MBCSET);
  CHECK_INT (d->lex.brack.nchars, 1);
  CHECK_INT (d->lex.brack.chars[0], 0xe9);
  CHECK_STR (t_cset (d, d->lex.brack.cset), "[b");
  t_free (d);
  t_locale_mb_generic ();
  d = t_new (G, T_GREP_OPTS);
  t = brack (d, "b[\xc3\xa9]", NULL);
  CHECK_INT (t, MBCSET);
  CHECK_INT (d->lex.brack.nchars, 1);
  CHECK_INT (d->lex.brack.chars[0], 0xe9);
  t_free (d);
}

TEST (bracket_class_among_colons_does_not_warn)
{
  /* A class sets bit 3 of the [:space:] heuristic, so "[:a[:digit:]:]"
     (first and last ':' plus other characters) is not the confusing
     form, even with DFA_CONFUSING_BRACKETS_ERROR.  */
  t_locale ("C");
  capture (stderr, "err");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  token t = brack (d, ":a[:digit:]:]", NULL);
  CHECK (t >= CSET);
  CHECK_STR (t_tokset (d, t), "0123456789:a");
  t = brack (d, ":a[=a=]:]", NULL);
  CHECK_INT (t, BACKREF);
  t = brack (d, ":a[.a.]:]", NULL);
  CHECK_INT (t, BACKREF);
  char *e = t_err ();
  CHECK_STR (e, "");
  free (e);
  t_free (d);
}
