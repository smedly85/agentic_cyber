/* lib/dfa.c analysis: dfaanalyze, epsclosure, dfaoptimize, merge_nfa_state,
   reorder_tokens, state_index, state_separate_contexts, charclass_context,
   accepting, accepts_in_context.  */
#include "dfa.c"
#include "unit.h"
#include "test_dfa_util.h"

SIGNATURE (dfaanalyze, void, struct dfa *, bool);
SIGNATURE (epsclosure, void, const struct dfa *, position_set *);
SIGNATURE (dfaoptimize, void, struct dfa *);
SIGNATURE (merge_nfa_state, void, struct dfa *, idx_t, char *, position_set *);
SIGNATURE (reorder_tokens, void, struct dfa *);
SIGNATURE (state_index, state_num, struct dfa *, const position_set *, int);
SIGNATURE (state_separate_contexts, int, struct dfa *, const position_set *);
SIGNATURE (charclass_context, int, const struct dfa *, const charclass *);
SIGNATURE (accepting, bool, state_num, const struct dfa *);
SIGNATURE (accepts_in_context, bool, int, int, state_num, const struct dfa *);

#define G RE_SYNTAX_GREP
#define E RE_SYNTAX_EGREP

/* Follow set of position I as "i/c ...".  */
static char const *
F (struct dfa const *d, idx_t i)
{
  static char out[4][2048];
  static int k;
  char *o = out[k++ % 4];
  size_t n = 0;
  o[0] = '\0';
  for (idx_t j = 0; j < d->follows[i].nelem; j++)
    n += snprintf (o + n, 2048 - n, "%s%td/%o", j ? " " : "",
                   d->follows[i].elems[j].index,
                   d->follows[i].elems[j].constraint);
  return o;
}

static struct dfa *
analyzed (char const *pat, reg_syntax_t bits, bool searchflag)
{
  struct dfa *d = t_comp (pat, bits, 0, searchflag);
  if (d->dfaexec == dfaexec_noop)
    UNIT_FAIL ("\"%s\" was not analyzed", pat);
  return d;
}

/* ---- whole-pattern analysis (C locale) ---- */

TEST (analyze_single_character)
{
  t_locale ("C");
  struct dfa *d = analyzed ("a", G, true);
  /* END tokens and operators are gone; END became a constraint.  */
  CHECK_STR (t_tokens (d), "BEG a");
  CHECK_INT (d->tindex, 2);
  CHECK_INT (d->nleaves, 2);
  CHECK_STR (F (d, 0), "1/777");
  CHECK_STR (F (d, 1), "");
  CHECK_INT (d->constraints[0], 0);
  CHECK_INT (d->constraints[1], NO_CONSTRAINT);
  CHECK_INT (d->separates[0], 0);
  CHECK_INT (d->sindex, 1);
  CHECK_INT (d->min_trcount, 1);
  CHECK_INT (d->initstate_notbol, 0);
  CHECK_INT (d->states[0].context, CTX_ANY);
  CHECK_INT (d->states[0].constraint, 0);
  CHECK (d->searchflag);
  CHECK_INT (d->trcount, 0);
  t_free (d);
  d = analyzed ("a", G, false);
  CHECK (!d->searchflag);
  t_free (d);
}

TEST (analyze_line_anchors)
{
  t_locale ("C");
  struct dfa *d = analyzed ("^a$", G, true);
  CHECK_STR (t_tokens (d), "BEG a");
  CHECK_STR (F (d, 0), "1/444");
  CHECK_INT (d->constraints[1], ENDLINE_CONSTRAINT);
  CHECK_INT (d->separates[0], CTX_NEWLINE);
  /* Two initial states: after a newline, and otherwise.  */
  CHECK_INT (d->sindex, 2);
  CHECK_INT (d->states[0].context, CTX_NEWLINE);
  CHECK_INT (d->states[1].context, CTX_NONE | CTX_LETTER);
  CHECK_INT (d->initstate_notbol, 1);
  CHECK_INT (d->min_trcount, 2);
  t_free (d);
}

TEST (analyze_word_anchor)
{
  t_locale ("C");
  struct dfa *d = analyzed ("\\<a", G, true);
  CHECK_STR (F (d, 0), "1/50");
  CHECK_INT (d->separates[0], CTX_LETTER);
  CHECK_INT (d->sindex, 2);
  CHECK_INT (d->states[0].context, CTX_NONE | CTX_NEWLINE);
  CHECK_INT (d->states[1].context, CTX_LETTER);
  CHECK_INT (d->initstate_notbol, 0);
  CHECK_INT (d->min_trcount, 2);
  t_free (d);
  /* ^\b only depends on the newline (0444 & 0252 == 0040).  */
  d = analyzed ("^\\ba", G, true);
  CHECK_STR (F (d, 0), "1/40");
  CHECK_INT (d->separates[0], CTX_NEWLINE);
  t_free (d);
  /* ^a|\bb depends on both: three initial states.  */
  d = analyzed ("^a|\\bb", E, true);
  CHECK_INT (d->separates[0], CTX_NEWLINE | CTX_LETTER);
  CHECK_INT (d->sindex, 3);
  CHECK_INT (d->states[0].context, CTX_NEWLINE);
  CHECK_INT (d->states[1].context, CTX_NONE);
  CHECK_INT (d->states[2].context, CTX_LETTER);
  CHECK_INT (d->initstate_notbol, 1);
  CHECK_INT (d->min_trcount, 3);
  t_free (d);
}

TEST (analyze_nullable_pattern_accepts_initially)
{
  t_locale ("C");
  struct dfa *d = analyzed ("a*", E, true);
  CHECK_STR (F (d, 0), "1/777");
  CHECK_STR (F (d, 1), "1/777");
  CHECK_INT (d->constraints[0], NO_CONSTRAINT);
  CHECK_INT (d->states[0].constraint, NO_CONSTRAINT);
  CHECK (accepting (0, d));
  t_free (d);
  d = analyzed ("", G, true);
  CHECK_STR (t_tokens (d), "BEG");
  CHECK_INT (d->constraints[0], NO_CONSTRAINT);
  t_free (d);
  d = analyzed ("a?b?", E, true);
  CHECK_INT (d->constraints[0], NO_CONSTRAINT);
  t_free (d);
  d = analyzed ("(a|)", E, true);
  CHECK_INT (d->constraints[0], NO_CONSTRAINT);
  t_free (d);
  d = analyzed ("a+", E, true);
  CHECK_INT (d->constraints[0], 0);
  CHECK_STR (F (d, 1), "1/777");
  t_free (d);
}

TEST (analyze_optimize_merges_common_prefix)
{
  t_locale ("C");
  /* ab|ac: the two 'a' positions merge into one following b and c.  */
  struct dfa *d = analyzed ("ab|ac", E, true);
  CHECK_STR (t_tokens (d), "BEG a b c");
  CHECK_STR (F (d, 0), "1/777");
  CHECK_STR (F (d, 1), "2/777 3/777");
  t_free (d);
}

TEST (analyze_optimize_merges_repeated_positions)
{
  t_locale ("C");
  /* x(a+|a+): both a+ positions repeat; they merge into one.  */
  struct dfa *d = analyzed ("x(a+|a+)", E, true);
  CHECK_STR (t_tokens (d), "BEG x a");
  CHECK_STR (F (d, 1), "2/777");
  CHECK_STR (F (d, 2), "2/777");
  CHECK_INT (d->constraints[2], NO_CONSTRAINT);
  t_free (d);
}

TEST (analyze_optimize_skips_flagged_merge_target)
{
  /* (x|y)a|xab: the two x positions merge, so x's follow set holds the
     first 'a' (reached from x and y: flagged) and the second 'a'.  The
     second is not merged into the flagged first one.  */
  t_locale ("C");
  struct dfa *d = analyzed ("(x|y)a|xab", E, true);
  CHECK_STR (t_tokens (d), "BEG x y a a b");
  CHECK_STR (F (d, 1), "3/777 4/777");
  CHECK_INT (t_exec (d, "xa\n"), 2);
  CHECK_INT (t_exec (d, "ya\n"), 2);
  CHECK_INT (t_exec (d, "yb\n"), -1);
  t_free (d);
}

TEST (analyze_optimize_keeps_distinct_positions)
{
  t_locale ("C");
  /* Different constraint, different repeat flag, or a loop back: kept. */
  struct dfa *d = analyzed ("x(a|a*)", E, true);
  CHECK_STR (t_tokens (d), "BEG x a a");
  t_free (d);
  d = analyzed ("x(^a|a)", E, true);
  CHECK_STR (t_tokens (d), "BEG x a a");
  CHECK_STR (F (d, 1), "2/444 3/777");
  t_free (d);
  d = analyzed ("(ab)*c", E, true);
  CHECK_STR (t_tokens (d), "BEG a c b");
  CHECK_STR (F (d, 0), "1/777 2/777");
  CHECK_STR (F (d, 3), "1/777 2/777");
  t_free (d);
  d = analyzed ("x(ab|ab)", E, true);
  CHECK_STR (t_tokens (d), "BEG x a b");
  t_free (d);
}

TEST (analyze_epsilon_closure_word_and_line_tokens)
{
  t_locale ("C");
  struct dfa *d = analyzed ("a\\>b", G, true);
  CHECK_STR (t_tokens (d), "BEG a b");
  CHECK_STR (F (d, 1), "2/202");
  t_free (d);
  d = analyzed ("a\\bb", G, true);
  CHECK_STR (F (d, 1), "2/252");
  t_free (d);
  d = analyzed ("a\\Bb", G, true);
  CHECK_STR (F (d, 1), "2/525");
  t_free (d);
  /* Constraints combine: ^\< is 0444 & 0050 = 0040.  */
  d = analyzed ("^\\<a", G, true);
  CHECK_STR (F (d, 0), "1/40");
  t_free (d);
  /* \<\> can never succeed: the path is pruned.  */
  d = analyzed ("\\<\\>a", G, true);
  CHECK_STR (F (d, 0), "");
  t_free (d);
  /* Epsilon tokens under a closure.  */
  d = analyzed ("x\\(^a\\)*b", G, true);
  CHECK_STR (t_tokens (d), "BEG x a b");
  CHECK_STR (F (d, 1), "2/444 3/777");
  CHECK_STR (F (d, 2), "2/444 3/777");
  t_free (d);
  d = analyzed ("x(\\<a)+", E, true);
  CHECK_STR (F (d, 1), "2/50");
  CHECK_STR (F (d, 2), "2/50");
  CHECK_INT (d->constraints[2], NO_CONSTRAINT);
  t_free (d);
}

TEST (analyze_epsilon_direct_call)
{
  /* epsclosure on a parsed tree, with the backward sets dfaanalyze would
     build, replaces BEGLINE's position by its follow set.  Driven through
     dfaanalyze, whose results are checked: the BEGLINE token is gone from
     every follow set.  */
  t_locale ("C");
  struct dfa *d = t_parse ("a^b", E, 0);
  dfaanalyze (d, true);
  for (idx_t i = 0; i < d->tindex; i++)
    {
      CHECK (d->tokens[i] != BEGLINE);
      for (idx_t j = 0; j < d->follows[i].nelem; j++)
        CHECK (d->tokens[d->follows[i].elems[j].index] != BEGLINE);
    }
  CHECK_STR (t_tokens (d), "BEG a b");
  CHECK_STR (F (d, 1), "2/444");
  t_free (d);
}

TEST (analyze_backref_position_is_nullable)
{
  /* dfaanalyze treats BACKREF as a nullable leaf; analysing a parse tree
     with one (dfacomp would not) gives it a real position.  */
  t_locale ("C");
  struct dfa *d = t_parse ("a\\(b\\)\\1c", G, 0);
  dfaanalyze (d, true);
  CHECK_STR (t_tokens (d), "BEG a b BACKREF c");
  CHECK_STR (F (d, 2), "3/777 4/777");
  CHECK_STR (F (d, 3), "4/777");
  /* A state containing the BACKREF position accepts unconditionally.  */
  position_set s;
  alloc_position_set (&s, 1);
  append ((position) { 3, NO_CONSTRAINT }, &s);
  state_num st = state_index (d, &s, CTX_ANY);
  CHECK_INT (d->states[st].constraint, NO_CONSTRAINT);
  /* build_state skips a BACKREF position when grouping by character:
     from the state after 'b', only 'c' leads anywhere new.  */
  realloc_trans_if_necessary (d);
  s.nelem = 0;
  append ((position) { 2, NO_CONSTRAINT }, &s);
  state_num sb = state_index (d, &s, CTX_ANY);
  realloc_trans_if_necessary (d);
  state_num sc = build_state (sb, d, 'c');
  CHECK (sc >= 0);
  CHECK (accepting (sc, d));
  free (s.elems);
  t_free (d);
}

TEST (analyze_multibyte_props_follow_reordering)
{
  t_locale_mb_generic ();
  struct dfa *d = analyzed ("x\xc3\xa9.", G, true);
  CHECK_STR (t_tokens (d), "BEG x xc3 xa9 ANYCHAR");
  CHECK_INT (d->multibyte_prop[1], 3);
  CHECK_INT (d->multibyte_prop[2], 1);
  CHECK_INT (d->multibyte_prop[3], 2);
  CHECK_INT (d->multibyte_prop[4], 3);
  t_free (d);
}

TEST (analyze_depth_stack_is_large_enough)
{
  /* Deeply nested groups and long alternations analyse without
     overrunning the stack sized from d->depth.  */
  t_locale ("C");
  char pat[4000];
  size_t n = 0;
  for (int i = 0; i < 500; i++)
    pat[n++] = '(';
  pat[n++] = 'a';
  for (int i = 0; i < 500; i++)
    pat[n++] = ')';
  pat[n] = '\0';
  struct dfa *d = analyzed (pat, E, true);
  CHECK_STR (t_tokens (d), "BEG a");
  t_free (d);
  n = 0;
  for (int i = 0; i < 600; i++)
    {
      pat[n++] = 'a' + i % 26;
      pat[n++] = 'a' + i / 26 % 26;
      pat[n++] = '|';
    }
  pat[n - 1] = '\0';
  d = analyzed (pat, E, true);
  CHECK (d->tindex > 26);
  t_free (d);
}

/* ---- state_index ---- */

TEST (state_index_finds_or_creates)
{
  t_locale ("C");
  struct dfa *d = analyzed ("abc", G, true);
  CHECK_INT (d->sindex, 1);
  position_set s;
  alloc_position_set (&s, 2);
  append ((position) { 0, NO_CONSTRAINT }, &s);
  CHECK_INT (state_index (d, &s, CTX_ANY), 0);
  CHECK_INT (d->sindex, 1);
  /* Same positions, different context: a new state.  */
  CHECK_INT (state_index (d, &s, CTX_NEWLINE), 1);
  CHECK_INT (d->states[1].context, CTX_NEWLINE);
  CHECK_INT (state_index (d, &s, CTX_NEWLINE), 1);
  /* Different set.  */
  s.elems[0].index = 3;     /* 'c', followed by END */
  state_num c = state_index (d, &s, CTX_ANY);
  CHECK_INT (c, 2);
  CHECK_INT (d->states[c].constraint, NO_CONSTRAINT);
  CHECK (accepting (c, d));
  CHECK_INT (d->states[c].mb_trindex, -1);
  CHECK_INT (d->states[c].mbps.nelem, 0);
  CHECK (d->states[c].elems.elems != s.elems);
  CHECK_INT (d->states[c].hash, 3 + NO_CONSTRAINT);
  t_free (d);
  free (s.elems);
}

TEST (state_index_hash_collision_compares_elements)
{
  t_locale ("C");
  struct dfa *d = analyzed ("abc", G, true);
  /* {0/2, 1/1} and {1/2, 2/1} both hash to (0+2)^(1+1) == (1+2)^(2+1).  */
  position_set s, t;
  alloc_position_set (&s, 2);
  append ((position) { 0, 2 }, &s);
  append ((position) { 1, 1 }, &s);
  alloc_position_set (&t, 2);
  append ((position) { 1, 2 }, &t);
  append ((position) { 2, 1 }, &t);
  state_num a = state_index (d, &s, CTX_ANY);
  state_num b = state_index (d, &t, CTX_ANY);
  CHECK (a != b);
  CHECK_INT (d->states[a].hash, d->states[b].hash);
  CHECK_INT (state_index (d, &t, CTX_ANY), b);
  CHECK_INT (state_index (d, &s, CTX_ANY), a);
  /* Same index, different constraint.  */
  t.elems[1].constraint = 3;
  t.elems[0].constraint = 0;     /* (1+0)^(2+3) = 4: different hash anyway */
  CHECK (state_index (d, &t, CTX_ANY) != b);
  free (s.elems);
  free (t.elems);
  t_free (d);
}

TEST (state_index_constraint_depends_on_context)
{
  t_locale ("C");
  /* "a^b" (ERE): position 1 ('a') is accepting never; use "^$", whose
     BEG position accepts only after a newline and before a newline.  */
  struct dfa *d = analyzed ("^$", G, true);
  CHECK_INT (d->constraints[0], 0400);
  CHECK_INT (d->states[0].context, CTX_NEWLINE);
  CHECK_INT (d->states[0].constraint, 0400);
  CHECK_INT (d->states[1].constraint, 0);      /* not after a newline */
  CHECK (accepting (0, d));
  CHECK (!accepting (1, d));
  CHECK (accepts_in_context (CTX_NEWLINE, CTX_NEWLINE, 0, d));
  CHECK (!accepts_in_context (CTX_NEWLINE, CTX_NONE, 0, d));
  CHECK (!accepts_in_context (CTX_NONE, CTX_NEWLINE, 0, d));
  CHECK (!accepts_in_context (CTX_NEWLINE, CTX_NEWLINE, 1, d));
  t_free (d);
}

TEST (state_separate_contexts_unions_positions)
{
  t_locale ("C");
  struct dfa *d = analyzed ("^a|\\bb", E, true);
  position_set s;
  alloc_position_set (&s, 2);
  CHECK_INT (state_separate_contexts (d, &s), 0);
  append ((position) { 1, NO_CONSTRAINT }, &s);
  CHECK_INT (state_separate_contexts (d, &s), d->separates[1]);
  append ((position) { 0, NO_CONSTRAINT }, &s);
  CHECK_INT (state_separate_contexts (d, &s),
             d->separates[0] | d->separates[1]);
  CHECK_INT (d->separates[0], CTX_NEWLINE | CTX_LETTER);
  free (s.elems);
  t_free (d);
}

TEST (charclass_context_classifies_members)
{
  t_locale ("C");
  struct dfa *d = t_new (G, 0);
  charclass c;
  zeroset (&c);
  CHECK_INT (charclass_context (d, &c), 0);
  setbit ('\n', &c);
  CHECK_INT (charclass_context (d, &c), CTX_NEWLINE);
  setbit ('x', &c);
  CHECK_INT (charclass_context (d, &c), CTX_NEWLINE | CTX_LETTER);
  setbit (0xff, &c);
  CHECK_INT (charclass_context (d, &c), CTX_ANY);
  zeroset (&c);
  setbit ('-', &c);
  CHECK_INT (charclass_context (d, &c), CTX_NONE);
  fillset (&c);
  CHECK_INT (charclass_context (d, &c), CTX_ANY);
  t_free (d);
  /* With DFA_EOL_NUL, '\n' is CTX_NONE and NUL is the newline.  */
  d = t_new (G, DFA_EOL_NUL);
  zeroset (&c);
  setbit ('\n', &c);
  CHECK_INT (charclass_context (d, &c), CTX_NONE);
  setbit (0, &c);
  CHECK_INT (charclass_context (d, &c), CTX_NONE | CTX_NEWLINE);
  t_free (d);
}

/* ---- direct calls of the optimisation passes ---- */

TEST (dfaoptimize_and_reorder_on_hand_built_follows)
{
  /* Run dfaanalyze's steps by hand on "ab|ac" so dfaoptimize and
     reorder_tokens can be observed separately.  */
  t_locale ("C");
  struct dfa *d = t_parse ("ab|ac", E, 0);
  /* Tokens: BEG a b CAT a c CAT OR END CAT, plus dfaanalyze's CAT.  */
  CHECK_STR (t_tokens (d), "BEG a b CAT a c CAT OR END CAT");
  dfaanalyze (d, true);
  CHECK_STR (t_tokens (d), "BEG a b c");
  /* reorder_tokens alone is idempotent on an optimised automaton.  */
  reorder_tokens (d);
  CHECK_STR (t_tokens (d), "BEG a b c");
  CHECK_STR (F (d, 1), "2/777 3/777");
  t_free (d);
}

TEST (merge_nfa_state_moves_end_into_constraints)
{
  t_locale ("C");
  struct dfa *d = t_parse ("a", G, 0);
  addtok (d, CAT);
  /* tokens: BEG a END CAT CAT ; build follows by hand.  */
  d->follows = xicalloc (d->tindex, sizeof *d->follows);
  for (idx_t i = 0; i < d->tindex; i++)
    alloc_position_set (&d->follows[i], 4);
  append ((position) { 1, NO_CONSTRAINT }, &d->follows[0]);
  append ((position) { 2, 0700 }, &d->follows[1]);
  d->constraints = xicalloc (d->tindex, sizeof *d->constraints);
  char flags[5] = { OPT_QUEUED, 0, 0, 0, 0 };
  position_set merged;
  alloc_position_set (&merged, 4);
  merge_nfa_state (d, 0, flags, &merged);
  CHECK_INT (d->follows[0].nelem, 1);
  CHECK (flags[1] & OPT_QUEUED);
  merge_nfa_state (d, 1, flags, &merged);
  CHECK_INT (d->follows[1].nelem, 0);
  CHECK_INT (d->constraints[1], 0700);
  /* A zero constraint is pruned without touching constraints.  */
  append ((position) { 2, 0 }, &d->follows[0]);
  merge_nfa_state (d, 0, flags, &merged);
  CHECK_INT (d->follows[0].nelem, 1);
  CHECK_INT (d->constraints[0], 0);
  free (merged.elems);
  t_free (d);
}
