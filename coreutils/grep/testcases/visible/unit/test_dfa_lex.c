/* lib/dfa.c lexer: lex () for every token under grep's syntaxes (-G
   RE_SYNTAX_GREP, -E RE_SYNTAX_EGREP, --awk-style RE_SYNTAX_AWK and custom
   bit combinations), the 3.12 "stray \" warnings, the "at start of
   expression" warnings, intervals and RE_DUP_MAX, and the lexer's error
   messages; fetch_wc, bracket_fetch_wc, push_lex_state, pop_lex_state.
   Bracket expressions themselves are in test_dfa_bracket.c.  */
#include "dfa.c"
#include "unit.h"
#include "test_dfa_util.h"

SIGNATURE (lex, token, struct dfa *);
SIGNATURE (fetch_wc, int, struct dfa *);
SIGNATURE (bracket_fetch_wc, int, struct dfa *);
SIGNATURE (push_lex_state, void, struct dfa *, struct lexptr *, const char *);
SIGNATURE (pop_lex_state, void, struct dfa *, const struct lexptr *);

#define G RE_SYNTAX_GREP
#define E RE_SYNTAX_EGREP
#define A RE_SYNTAX_AWK

/* Lex PAT in the C locale with grep's options for BITS and compare the
   token names; also check that nothing was printed on stderr.  */
static void
lex_is (reg_syntax_t bits, char const *pat, char const *expected)
{
  capture (stderr, "err");
  struct dfa *d = t_new (bits, bits & RE_CONTEXT_INDEP_OPS ? T_EGREP_OPTS
                         : T_GREP_OPTS);
  char const *got = t_lex (d, pat);
  if (strcmp (got, expected) != 0)
    UNIT_FAIL ("lex \"%s\" = \"%s\", expected \"%s\"", pat, got, expected);
  char *e = t_err ();
  if (*e)
    UNIT_FAIL ("lex \"%s\" printed \"%s\"", pat, e);
  free (e);
  t_free (d);
}

/* Like lex_is, but the lexer must print exactly WARN.  */
static void
lex_warns (reg_syntax_t bits, int opts, char const *pat, char const *expected,
           char const *warn)
{
  capture (stderr, "err");
  struct dfa *d = t_new (bits, opts);
  char const *got = t_lex (d, pat);
  if (strcmp (got, expected) != 0)
    UNIT_FAIL ("lex \"%s\" = \"%s\", expected \"%s\"", pat, got, expected);
  char *e = t_err ();
  if (strcmp (e, warn) != 0)
    UNIT_FAIL ("lex \"%s\" printed \"%s\", expected \"%s\"", pat, e, warn);
  free (e);
  t_free (d);
}

#define W(msg) "grep: warning: " msg "\n"

/* ---- fetch_wc / bracket_fetch_wc / lexer state ---- */

TEST (fetch_wc_single_bytes)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  char const s[] = "a\xff";
  d->lex.ptr = s;
  d->lex.left = 2;
  CHECK_INT (fetch_wc (d), 'a');
  CHECK_INT (d->lex.wctok, L'a');
  CHECK (d->lex.ptr == s + 1);
  CHECK_INT (d->lex.left, 1);
  /* In the C locale every byte is a character, and the byte (not a
     negative char) is returned.  */
  CHECK_INT (fetch_wc (d), 0xff);
  CHECK (d->lex.wctok != WEOF);
  CHECK_INT (d->lex.left, 0);
  t_free (d);
}

TEST (fetch_wc_multibyte_returns_eof)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, 0);
  char const s[] = "\xe2\x82\xac" "b\xff";
  d->lex.ptr = s;
  d->lex.left = 5;
  CHECK_INT (fetch_wc (d), EOF);
  CHECK_INT (d->lex.wctok, 0x20ac);
  CHECK (d->lex.ptr == s + 3);
  CHECK_INT (d->lex.left, 2);
  CHECK_INT (fetch_wc (d), 'b');
  CHECK_INT (d->lex.wctok, L'b');
  /* An encoding error is one byte with wctok WEOF.  */
  CHECK_INT (fetch_wc (d), 0xff);
  CHECK (d->lex.wctok == WEOF);
  CHECK_INT (d->lex.left, 0);
  t_free (d);
}

TEST (bracket_fetch_wc_fetches_or_dies)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  d->lex.ptr = "x";
  d->lex.left = 1;
  CHECK_INT (bracket_fetch_wc (d), 'x');
  CHECK_INT (d->lex.left, 0);
  CHECK_DFAERROR ("unbalanced [", bracket_fetch_wc (d));
  t_free (d);
}

TEST (push_and_pop_lex_state)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  char const *orig = "abcdef";
  d->lex.ptr = orig + 2;
  d->lex.left = 4;
  struct lexptr ls;
  push_lex_state (d, &ls, "xyz");
  CHECK (ls.ptr == orig + 2);
  CHECK_INT (ls.left, 4);
  CHECK_STR (d->lex.ptr, "xyz");
  CHECK_INT (d->lex.left, 3);
  d->lex.ptr++;
  d->lex.left--;
  pop_lex_state (d, &ls);
  CHECK (d->lex.ptr == orig + 2);
  CHECK_INT (d->lex.left, 4);
  t_free (d);
}

/* ---- ordinary characters, END ---- */

TEST (lex_ordinary_characters_and_end)
{
  t_locale ("C");
  lex_is (G, "", "");
  lex_is (G, "abc", "a b c");
  lex_is (G, "]}", "] }");
  lex_is (E, "]}", "] }");
  struct dfa *d = t_new (G, 0);
  d->lex.ptr = "";
  d->lex.left = 0;
  CHECK_INT (lex (d), END);
  CHECK_INT (d->lex.lasttok, END);
  CHECK_INT (lex (d), END);
  t_free (d);
}

TEST (lex_nul_byte_is_an_ordinary_character)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  d->lex.ptr = "a\0b";
  d->lex.left = 3;
  d->lex.lasttok = END;
  d->lex.laststart = true;
  CHECK_INT (lex (d), 'a');
  CHECK_INT (lex (d), 0);
  CHECK_INT (lex (d), 'b');
  CHECK_INT (lex (d), END);
  t_free (d);
}

TEST (lex_case_fold_letters_become_sets)
{
  t_locale ("C");
  struct dfa *d = t_new (G | RE_ICASE, T_GREP_OPTS);
  CHECK (d->syntax.case_fold);
  d->lex.ptr = "q1";
  d->lex.left = 2;
  d->lex.lasttok = END;
  token t = lex (d);
  CHECK_STR (t_tokset (d, t), "Qq");
  CHECK_INT (lex (d), '1');
  t_free (d);
}

TEST (lex_multibyte_returns_wchar)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_STR (t_lex (d, "a\xc3\xa9\xff"), "WCHAR(0061) WCHAR(00e9) WCHAR(WEOF)");
  /* Case folding is left to the parser: still WCHAR.  */
  t_free (d);
  d = t_new (G | RE_ICASE, T_GREP_OPTS);
  CHECK_STR (t_lex (d, "k"), "WCHAR(006b)");
  t_free (d);
}

/* ---- backslash ---- */

TEST (lex_trailing_backslash_is_an_error)
{
  t_locale ("C");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_DFAERROR ("unfinished \\ escape", t_lex (d, "a\\"));
  CHECK_DFAERROR ("unfinished \\ escape", t_lex (d, "\\"));
  t_free (d);
}

TEST (lex_escaped_backslash)
{
  t_locale ("C");
  lex_is (G, "\\\\", "\\");
  lex_is (E, "\\\\a", "\\ a");
}

/* ---- anchors ---- */

TEST (lex_caret_bre_context)
{
  t_locale ("C");
  lex_is (G, "^a", "BEGLINE a");
  lex_is (G, "a^", "a ^");
  lex_is (G, "\\(^a\\)", "LPAREN BEGLINE a RPAREN");
  lex_is (G, "a\\|^b", "a OR BEGLINE b");
  lex_is (G, "a\n^b", "a OR BEGLINE b");
  lex_is (G, "^^", "BEGLINE ^");
  lex_is (G, "\\^a", "^ a");
}

TEST (lex_caret_ere_anywhere)
{
  t_locale ("C");
  lex_is (E, "a^b", "a BEGLINE b");
  lex_is (E, "\\^", "^");
}

TEST (lex_dollar_bre_context)
{
  t_locale ("C");
  lex_is (G, "a$", "a ENDLINE");
  lex_is (G, "a$b", "a $ b");
  lex_is (G, "$a", "$ a");
  lex_is (G, "\\(a$\\)", "LPAREN a ENDLINE RPAREN");
  lex_is (G, "a$\\|b", "a ENDLINE OR b");
  lex_is (G, "a$\nb", "a ENDLINE OR b");
  lex_is (G, "a$)", "a $ )");
  lex_is (G, "a$|", "a $ |");
  lex_is (G, "\\$", "$");
}

/* In a BRE, '|' and ')' are ordinary characters, so '$' before them is
   an ordinary character too (POSIX; glibc regcomp agrees: "a$|b" and
   "a$)b" match the lines "a$|b" and "a$)b").  dfa.c's look-ahead indexes
   ptr[!(syntax_bits & RE_NO_BK_VBAR) & (ptr[0] == '\\')], which is ptr[0]
   whenever ptr[0] is not a backslash, so an unescaped '|' or ')' after '$'
   makes it ENDLINE; grep -G 'a$|b' then fails to match the line "a$|b"
   (GNU grep 3.12 prints nothing; checked against /opt/gnu/bin/grep).  */
TEST_XFAIL (lex_bre_dollar_before_plain_bar_is_ordinary,
            "lib/dfa.c:1257-1261: in RE_SYNTAX_GREP '$' followed by an "
            "unescaped '|' is lexed as ENDLINE although '|' is literal in a "
            "BRE, so grep 'a$|b' does not match the line 'a$|b'")
{
  t_locale ("C");
  lex_is (G, "a$|b", "a $ | b");
}

TEST_XFAIL (lex_bre_dollar_before_plain_paren_is_ordinary,
            "lib/dfa.c:1252-1256: in RE_SYNTAX_GREP '$' followed by an "
            "unescaped ')' (not at the end of the pattern) is lexed as "
            "ENDLINE although ')' is literal in a BRE, so grep 'a$)b' does "
            "not match the line 'a$)b'")
{
  t_locale ("C");
  lex_is (G, "a$)b", "a $ ) b");
}

TEST_GNU_PIN (lex_bre_dollar_before_plain_bar_current_behaviour, "lex_bre_dollar_before_plain_bar_is_ordinary")
{
  /* What 3.12 does (see the XFAILs above): ENDLINE, so the pattern can
     never match the literal line.  */
  t_locale ("C");
  lex_is (G, "a$|b", "a ENDLINE | b");
  lex_is (G, "a$)b", "a ENDLINE ) b");
  CHECK_INT (t_match ("a$|b", G, T_GREP_OPTS, "a$|b"), 0);
  CHECK_INT (t_match ("a$)b", G, T_GREP_OPTS, "a$)b"), 0);
  /* At the very end of the pattern the look-ahead needs two bytes, so
     the '$' stays ordinary.  */
  CHECK_INT (t_match ("a$|", G, T_GREP_OPTS, "a$|"), 1);
}

TEST (lex_dollar_unescaped_paren_and_bar_syntax)
{
  /* With RE_NO_BK_PARENS / RE_NO_BK_VBAR but context-dependent anchors,
     "$)" and "$|" end the line, "$\)" and "$\|" do not.  */
  t_locale ("C");
  reg_syntax_t bits = G | RE_NO_BK_PARENS | RE_NO_BK_VBAR;
  struct dfa *d = t_new (bits, 0);
  CHECK_STR (t_lex (d, "(a$)"), "LPAREN a ENDLINE RPAREN");
  CHECK_STR (t_lex (d, "a$|b"), "a ENDLINE OR b");
  CHECK_STR (t_lex (d, "a$\\)"), "a $ )");
  CHECK_STR (t_lex (d, "a$\\|"), "a $ |");
  t_free (d);
  /* Without RE_NEWLINE_ALT a newline after $ is not an alternation.  */
  d = t_new (bits & ~RE_NEWLINE_ALT, 0);
  CHECK_STR (t_lex (d, "a$\n"), "a $ x0a");
  t_free (d);
}

TEST (lex_dollar_ere_anywhere)
{
  t_locale ("C");
  lex_is (E, "a$b", "a ENDLINE b");
  lex_is (E, "$", "ENDLINE");
  lex_is (A, "$a", "ENDLINE a");
}

/* ---- GNU backslash operators ---- */

TEST (lex_gnu_operators)
{
  t_locale ("C");
  for (int i = 0; i < 2; i++)
    {
      reg_syntax_t bits = i ? E : G;
      lex_is (bits, "\\`", "BEGLINE");
      lex_is (bits, "\\'", "ENDLINE");
      lex_is (bits, "\\<", "BEGWORD");
      lex_is (bits, "\\>", "ENDWORD");
      lex_is (bits, "\\b", "LIMWORD");
      lex_is (bits, "\\B", "NOTLIMWORD");
      lex_is (bits, "`'<>bB", "` ' < > b B");
    }
}

TEST (lex_gnu_operators_without_gnu_ops_are_stray)
{
  t_locale ("C");
  int o = T_GREP_OPTS;
  lex_warns (A, o, "\\`", "`", W ("stray \\ before `"));
  lex_warns (A, o, "\\'", "'", W ("stray \\ before '"));
  lex_warns (A, o, "\\<", "<", W ("stray \\ before <"));
  lex_warns (A, o, "\\>", ">", W ("stray \\ before >"));
  lex_warns (A, o, "\\b", "b", W ("stray \\ before b"));
  lex_warns (A, o, "\\B", "B", W ("stray \\ before B"));
  lex_warns (A, o, "\\s", "s", W ("stray \\ before s"));
  lex_warns (A, o, "\\S", "S", W ("stray \\ before S"));
  lex_warns (A, o, "\\w", "w", W ("stray \\ before w"));
  lex_warns (A, o, "\\W", "W", W ("stray \\ before W"));
  /* Without DFA_STRAY_BACKSLASH_WARN they are silently literal.  */
  lex_warns (A, 0, "\\<\\w", "< w", "");
}

TEST (lex_backreferences)
{
  t_locale ("C");
  lex_is (G, "\\1\\9", "BACKREF BACKREF");
  lex_is (E, "(a)\\1", "LPAREN a RPAREN BACKREF");
  lex_is (G, "1", "1");
  /* RE_NO_BK_REFS: \1 is a stray backslash.  */
  lex_warns (A, T_GREP_OPTS, "\\1", "1", W ("stray \\ before 1"));
  lex_warns (A, 0, "\\9", "9", "");
  /* \0 is not a back-reference.  */
  lex_warns (G, T_GREP_OPTS, "\\0", "0", W ("stray \\ before 0"));
  /* A back-reference ends the "at start" state: a following * is STAR. */
  lex_is (G, "\\1*", "BACKREF STAR");
}

/* ---- repetition operators ---- */

TEST (lex_star)
{
  t_locale ("C");
  lex_is (G, "a*", "a STAR");
  lex_is (G, "*a", "* a");                 /* BRE: leading * is literal */
  lex_is (G, "\\(*a\\)", "LPAREN * a RPAREN");
  lex_is (G, "a\\|*b", "a OR * b");
  lex_is (G, "^*", "BEGLINE *");            /* ^ is zero-width: still at start */
  lex_is (G, "\\*", "*");
  lex_is (G, "a**", "a STAR STAR");
  lex_warns (E, T_EGREP_OPTS, "*a", "STAR a",
             W ("* at start of expression"));
  lex_warns (E, T_EGREP_OPTS, "a|*b", "a OR STAR b",
             W ("* at start of expression"));
  lex_warns (E, T_GREP_OPTS, "*a", "STAR a", "");   /* no DFA_STAR_WARN */
  lex_is (E, "a*", "a STAR");
}

TEST (lex_question_mark)
{
  t_locale ("C");
  lex_is (G, "a?", "a ?");
  lex_is (G, "a\\?", "a QMARK");
  /* BRE \? at the start: not an operator, a stray backslash
     (grep: "warning: stray \ before ?").  */
  lex_warns (G, T_GREP_OPTS, "\\?a", "? a", W ("stray \\ before ?"));
  lex_is (E, "a?", "a QMARK");
  lex_is (E, "a\\?", "a ?");
  lex_warns (E, T_EGREP_OPTS, "?a", "QMARK a",
             W ("? at start of expression"));
  lex_warns (E, 0, "?a", "QMARK a", "");
  /* RE_LIMITED_OPS: never an operator.  */
  lex_warns (G | RE_LIMITED_OPS, T_GREP_OPTS, "a\\?", "a ?",
             W ("stray \\ before ?"));
  lex_is (E | RE_LIMITED_OPS, "a?", "a ?");
}

TEST (lex_plus)
{
  t_locale ("C");
  lex_is (G, "a+", "a +");
  lex_is (G, "a\\+", "a PLUS");
  lex_warns (G, T_GREP_OPTS, "\\+a", "+ a", W ("stray \\ before +"));
  lex_is (E, "a+", "a PLUS");
  lex_is (E, "a\\+", "a +");
  lex_warns (E, T_EGREP_OPTS, "+a", "PLUS a",
             W ("+ at start of expression"));
  lex_warns (E, 0, "(+a)", "LPAREN PLUS a RPAREN", "");
  lex_is (E | RE_LIMITED_OPS, "a+", "a +");
  lex_warns (G | RE_LIMITED_OPS, T_GREP_OPTS, "a\\+", "a +",
             W ("stray \\ before +"));
}

/* ---- intervals ---- */

TEST (lex_interval_forms_bre)
{
  t_locale ("C");
  lex_is (G, "a\\{2\\}", "a REPMN(2,2)");
  lex_is (G, "a\\{2,\\}", "a REPMN(2,-1)");
  lex_is (G, "a\\{,3\\}", "a REPMN(0,3)");
  lex_is (G, "a\\{,\\}", "a REPMN(0,-1)");
  lex_is (G, "a\\{2,3\\}", "a REPMN(2,3)");
  lex_is (G, "a\\{0\\}", "a REPMN(0,0)");
  lex_is (G, "a\\{007\\}", "a REPMN(7,7)");
  lex_is (G, "a\\{3,3\\}b", "a REPMN(3,3) b");
  lex_is (G, "a{2}", "a { 2 }");
}

TEST (lex_interval_forms_ere)
{
  t_locale ("C");
  lex_is (E, "a{2}", "a REPMN(2,2)");
  lex_is (E, "a{2,}", "a REPMN(2,-1)");
  lex_is (E, "a{,3}", "a REPMN(0,3)");
  lex_is (E, "a{,}", "a REPMN(0,-1)");
  lex_is (E, "a{1,2}{3}", "a REPMN(1,2) REPMN(3,3)");
  lex_is (E, "a\\{2\\}", "a { 2 }");
}

TEST (lex_interval_invalid_ere_is_literal)
{
  /* RE_INVALID_INTERVAL_ORD: an invalid interval is an ordinary '{'.  */
  t_locale ("C");
  lex_is (E, "a{", "a {");
  lex_is (E, "a{1", "a { 1");
  lex_is (E, "a{1,", "a { 1 ,");
  lex_is (E, "a{x}", "a { x }");
  lex_is (E, "a{2,1}", "a { 2 , 1 }");
  lex_is (E, "a{1a}", "a { 1 a }");
  lex_is (E, "{", "{");
}

TEST (lex_interval_invalid_bre_is_an_error)
{
  t_locale ("C");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_DFAERROR ("invalid content of \\{\\}", t_lex (d, "a\\{2,1\\}"));
  CHECK_DFAERROR ("invalid content of \\{\\}", t_lex (d, "a\\{1"));
  CHECK_DFAERROR ("invalid content of \\{\\}", t_lex (d, "a\\{"));
  CHECK_DFAERROR ("invalid content of \\{\\}", t_lex (d, "a\\{x\\}"));
  CHECK_DFAERROR ("invalid content of \\{\\}", t_lex (d, "a\\{1}"));
  CHECK_DFAERROR ("invalid content of \\{\\}", t_lex (d, "a\\{1\\x"));
  CHECK_DFAERROR ("invalid content of \\{\\}", t_lex (d, "a\\{1\\"));
  t_free (d);
  /* ERE without RE_INVALID_INTERVAL_ORD (POSIX awk style).  */
  d = t_new (E & ~RE_INVALID_INTERVAL_ORD, 0);
  CHECK_DFAERROR ("invalid content of \\{\\}", t_lex (d, "a{1"));
  CHECK_DFAERROR ("invalid content of \\{\\}", t_lex (d, "a{2,1}"));
  t_free (d);
}

TEST (lex_interval_re_dup_max)
{
  t_locale ("C");
  CHECK_INT (RE_DUP_MAX, 32767);
  lex_is (G, "a\\{32767\\}", "a REPMN(32767,32767)");
  lex_is (G, "a\\{0,32767\\}", "a REPMN(0,32767)");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_DFAERROR ("regular expression too big", t_lex (d, "a\\{32768\\}"));
  CHECK_DFAERROR ("regular expression too big", t_lex (d, "a\\{1,32768\\}"));
  /* Huge counts saturate at RE_DUP_MAX + 1 rather than overflowing.  */
  CHECK_DFAERROR ("regular expression too big",
                  t_lex (d, "a\\{99999999999999999999\\}"));
  CHECK_DFAERROR ("regular expression too big",
                  t_lex (d, "a\\{1,99999999999999999999\\}"));
  t_free (d);
  /* Only the maximum is checked: {32768,} is accepted by the lexer (grep
     rejects it earlier, in its regex syntax check).  */
  lex_is (G, "a\\{32768,\\}", "a REPMN(32768,-1)");
  lex_is (G, "a\\{99999999999,\\}", "a REPMN(32768,-1)");
  /* ERE: an over-large but well-formed interval is an error too, not
     an ordinary '{'.  */
  d = t_new (E, T_EGREP_OPTS);
  CHECK_DFAERROR ("regular expression too big", t_lex (d, "a{32768}"));
  t_free (d);
}

TEST (lex_interval_at_start)
{
  t_locale ("C");
  /* BRE: "\{" at the start is a stray backslash; "\}" is quietly '}'.  */
  lex_warns (G, T_GREP_OPTS, "\\{1\\}", "{ 1 }", W ("stray \\ before {"));
  lex_warns (E, T_EGREP_OPTS, "{1}a", "REPMN(1,1) a",
             W ("{...} at start of expression"));
  lex_warns (E, 0, "{1}a", "REPMN(1,1) a", "");
  /* An invalid interval at the start is literal before any warning.  */
  lex_is (E, "{1a", "{ 1 a");
  /* A valid-looking but bad interval at the start of an ERE without
     RE_INVALID_INTERVAL_ORD: the warning comes first, then the error.  */
  struct dfa *d = t_new (E & ~RE_INVALID_INTERVAL_ORD, T_EGREP_OPTS);
  CHECK_EXITS (2, (capture (stderr, "err"), t_lex (d, "{2,1}")));
  char *e = read_file ("err");
  CHECK_STR (e, W ("{...} at start of expression")
             "grep: invalid content of \\{\\}\n");
  free (e);
  t_free (d);
}

TEST (lex_interval_without_re_intervals)
{
  t_locale ("C");
  lex_is (A, "a{2}", "a { 2 }");
  lex_warns (A, T_GREP_OPTS, "a\\{2\\}", "a { 2 }", W ("stray \\ before {"));
}

TEST (lex_interval_updates_pointer)
{
  t_locale ("C");
  struct dfa *d = t_new (E, 0);
  char const *pat = "a{12,34}bc";
  d->lex.ptr = pat;
  d->lex.left = strlen (pat);
  d->lex.lasttok = END;
  d->lex.laststart = true;
  CHECK_INT (lex (d), 'a');
  CHECK_INT (lex (d), REPMN);
  CHECK_INT (d->lex.minrep, 12);
  CHECK_INT (d->lex.maxrep, 34);
  CHECK (d->lex.ptr == pat + 8);
  CHECK_INT (d->lex.left, 2);
  CHECK (!d->lex.laststart);
  t_free (d);
}

/* ---- alternation, grouping ---- */

TEST (lex_alternation)
{
  t_locale ("C");
  lex_is (G, "a\\|b", "a OR b");
  lex_is (G, "a|b", "a | b");
  lex_is (E, "a|b", "a OR b");
  lex_is (E, "a\\|b", "a | b");
  lex_is (G, "a\nb", "a OR b");
  lex_is (E, "a\nb", "a OR b");
  /* Escaped newline is a literal newline character.  */
  lex_is (G, "a\\\nb", "a x0a b");
  lex_is (E | RE_LIMITED_OPS, "a|b", "a | b");
  lex_warns (G | RE_LIMITED_OPS, T_GREP_OPTS, "a\\|b", "a | b",
             W ("stray \\ before |"));
}

TEST (lex_newline_without_newline_alt)
{
  t_locale ("C");
  lex_is (A, "a\nb", "a x0a b");
  lex_warns (A, T_GREP_OPTS, "a\\\nb", "a x0a b",
             W ("stray \\ before unprintable character"));
}

TEST (lex_alternation_sets_laststart)
{
  t_locale ("C");
  struct dfa *d = t_new (E, 0);
  d->lex.ptr = "a|";
  d->lex.left = 2;
  d->lex.lasttok = END;
  d->lex.laststart = true;
  CHECK_INT (lex (d), 'a');
  CHECK (!d->lex.laststart);
  CHECK_INT (lex (d), OR);
  CHECK (d->lex.laststart);
  t_free (d);
}

TEST (lex_parentheses)
{
  t_locale ("C");
  lex_is (G, "\\(a\\)", "LPAREN a RPAREN");
  lex_is (G, "(a)", "( a )");
  lex_is (E, "(a)", "LPAREN a RPAREN");
  lex_is (E, "\\(a\\)", "( a )");
  /* Unmatched ) in ERE (RE_UNMATCHED_RIGHT_PAREN_ORD) is literal.  */
  lex_is (E, ")", ")");
  lex_is (E, "(a))", "LPAREN a RPAREN )");
  /* BRE has no such bit: an unmatched \) is RPAREN.  */
  lex_is (G, "\\)", "RPAREN");
}

TEST (lex_paren_counting)
{
  t_locale ("C");
  struct dfa *d = t_new (E, 0);
  d->lex.ptr = "((";
  d->lex.left = 2;
  d->lex.lasttok = END;
  d->lex.parens = 0;
  CHECK_INT (lex (d), LPAREN);
  CHECK_INT (d->lex.parens, 1);
  CHECK (d->lex.laststart);
  CHECK_INT (lex (d), LPAREN);
  CHECK_INT (d->lex.parens, 2);
  d->lex.ptr = ")";
  d->lex.left = 1;
  CHECK_INT (lex (d), RPAREN);
  CHECK_INT (d->lex.parens, 1);
  CHECK (!d->lex.laststart);
  t_free (d);
}

/* ---- period ---- */

TEST (lex_period_c_locale_sets)
{
  t_locale ("C");
  /* grep: RE_DOT_NEWLINE set, RE_DOT_NOT_NULL clear: every byte.  */
  struct dfa *d = t_new (G, 0);
  d->lex.ptr = "..";
  d->lex.left = 2;
  d->lex.lasttok = END;
  token t = lex (d);
  CHECK (t >= CSET);
  charclass all;
  fillset (&all);
  CHECK (equal (&d->charclasses[t - CSET], &all));
  CHECK_INT (d->canychar, t - CSET);
  CHECK_INT (lex (d), t);        /* reused */
  CHECK_INT (d->cindex, 1);
  t_free (d);
  /* awk: RE_DOT_NOT_NULL.  */
  d = t_new (A, 0);
  d->lex.ptr = ".";
  d->lex.left = 1;
  t = lex (d);
  CHECK (!tstbit ('\0', &d->charclasses[t - CSET]));
  CHECK (tstbit ('\n', &d->charclasses[t - CSET]));
  t_free (d);
  /* No RE_DOT_NEWLINE.  */
  d = t_new (G & ~RE_DOT_NEWLINE, 0);
  d->lex.ptr = ".";
  d->lex.left = 1;
  t = lex (d);
  CHECK (!tstbit ('\n', &d->charclasses[t - CSET]));
  CHECK (tstbit ('\0', &d->charclasses[t - CSET]));
  t_free (d);
  lex_is (G, "\\.", ".");
}

TEST (lex_period_multibyte_is_anychar)
{
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, 0);
  d->lex.ptr = ".";
  d->lex.left = 1;
  CHECK_INT (lex (d), ANYCHAR);
  CHECK (d->canychar >= 0);
  charclass const *c = &d->charclasses[d->canychar];
  for (int b = 0; b < 0x80; b++)
    CHECK (tstbit (b, c));
  for (int b = 0x80; b < NOTCHAR; b++)
    CHECK (!tstbit (b, c));
  t_free (d);
}

/* ---- \s \S \w \W ---- */

TEST (lex_space_and_word_classes_c_locale)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  d->lex.ptr = "\\s\\S\\w\\W";
  d->lex.left = 8;
  d->lex.lasttok = END;
  d->lex.laststart = true;
  token s = lex (d);
  CHECK (!d->lex.laststart);
  token S = lex (d), w = lex (d), Wt = lex (d);
  for (int c = 0; c < NOTCHAR; c++)
    {
      CHECK_INT (tstbit (c, &d->charclasses[s - CSET]), !!isspace (c));
      CHECK_INT (tstbit (c, &d->charclasses[S - CSET]), !isspace (c));
      bool word = isalnum (c) || c == '_';
      CHECK_INT (tstbit (c, &d->charclasses[w - CSET]), word);
      CHECK_INT (tstbit (c, &d->charclasses[Wt - CSET]), !word);
    }
  t_free (d);
}

TEST (lex_space_and_word_classes_multibyte)
{
  /* In a multibyte locale they are lexed as [[:space:]] etc., which the
     DFA cannot handle: BACKREF.  */
  t_locale ("C.UTF-8");
  struct dfa *d = t_new (G, T_GREP_OPTS);
  CHECK_STR (t_lex (d, "\\s\\S\\w\\Wa"),
             "BACKREF BACKREF BACKREF BACKREF WCHAR(0061)");
  CHECK (!d->lex.laststart);
  t_free (d);
  /* Each of them is an operand, so a following '*' is an operator even
     at the start of a BRE (it would otherwise be an ordinary '*').  */
  static char const *const pats[] = { "\\s*", "\\S*", "\\w*", "\\W*" };
  for (int i = 0; i < 4; i++)
    {
      d = t_new (G, T_GREP_OPTS);
      char const *got = t_lex (d, pats[i]);
      if (strcmp (got, "BACKREF STAR") != 0)
        UNIT_FAIL ("lex \"%s\" = \"%s\"", pats[i], got);
      t_free (d);
    }
}

/* ---- [ ---- */

TEST (lex_bracket_and_escaped_bracket)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  d->lex.ptr = "[ab]\\[";
  d->lex.left = 6;
  d->lex.lasttok = END;
  d->lex.laststart = true;
  token t = lex (d);
  CHECK_STR (t_tokset (d, t), "ab");
  CHECK (!d->lex.laststart);
  CHECK_INT (lex (d), '[');
  t_free (d);
}

/* ---- stray backslashes ---- */

TEST (lex_stray_backslash_messages)
{
  t_locale ("C");
  int o = T_GREP_OPTS;
  lex_warns (G, o, "\\a", "a", W ("stray \\ before a"));
  lex_warns (G, o, "\\%", "%", W ("stray \\ before %"));
  lex_warns (G, o, "\\ ", "x20", W ("stray \\ before white space"));
  lex_warns (G, o, "\\\t", "x09", W ("stray \\ before unprintable character"));
  lex_warns (G, o, "\\\x01", "x01", W ("stray \\ before unprintable character"));
  lex_warns (E, o, "\\d", "d", W ("stray \\ before d"));
  lex_warns (E, o, "x\\-", "x -", W ("stray \\ before -"));
  /* ']' and '}' are quietly literal after a backslash.  */
  lex_warns (G, o, "\\]\\}", "] }", "");
  lex_warns (E, o, "\\]\\}", "] }", "");
  /* Without the option, no warnings at all.  */
  lex_warns (G, 0, "\\a\\ \\\t", "a x20 x09", "");
}

TEST (lex_stray_backslash_multibyte_messages)
{
  t_locale ("C.UTF-8");
  int o = T_GREP_OPTS;
  lex_warns (G, o, "\\\xc3\xa9", "WCHAR(00e9)", W ("stray \\ before \xc3\xa9"));
  lex_warns (G, o, "\\\xe2\x80\x83", "WCHAR(2003)",
             W ("stray \\ before white space"));   /* EM SPACE */
  lex_warns (G, o, "\\\xff", "WCHAR(WEOF)",
             W ("stray \\ before unprintable character"));
  lex_warns (G, o, "\\\xc2\x85", "WCHAR(0085)",
             W ("stray \\ before unprintable character"));   /* NEL */
  lex_warns (G, o, "\\q", "WCHAR(0071)", W ("stray \\ before q"));
}

TEST (lex_stray_backslash_c_locale_high_byte)
{
  /* In the C locale a high byte is a character; its wide value is not
     printable, so the unprintable-character message applies.  */
  t_locale ("C");
  CHECK (t_li.sbctowc[0xe9] != WEOF);
  lex_warns (G, T_GREP_OPTS, "\\\xe9", "xe9",
             W ("stray \\ before unprintable character"));
}

/* ---- consumption limit ---- */

TEST (lex_each_call_consumes_at_most_two_characters)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  char const *pat = "\\(\\)ab";
  d->lex.ptr = pat;
  d->lex.left = 6;
  d->lex.lasttok = END;
  CHECK_INT (lex (d), LPAREN);
  CHECK (d->lex.ptr == pat + 2);
  CHECK_INT (lex (d), RPAREN);
  CHECK (d->lex.ptr == pat + 4);
  CHECK_INT (lex (d), 'a');
  CHECK (d->lex.ptr == pat + 5);
  t_free (d);
}
