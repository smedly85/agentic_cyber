/* lib/dfa.c smoke test: the signature of every function in it, and one call.  */
#include "dfa.c"
#include "unit.h"

/* lib/dfa.c */
SIGNATURE (accepting, bool, state_num, const struct dfa *);
SIGNATURE (accepts_in_context, bool, int, int, state_num, const struct dfa *);
SIGNATURE (addlists, char **, char **, char **);
SIGNATURE (addtok, void, struct dfa *, token);
SIGNATURE (addtok_mb, void, struct dfa *, token, char);
SIGNATURE (addtok_wc, void, struct dfa *, wint_t);
SIGNATURE (add_utf8_anychar, void, struct dfa *);
SIGNATURE (allocmust, must *, must *, idx_t);
SIGNATURE (alloc_position_set, void, position_set *, idx_t);
SIGNATURE (append, void, position, position_set *);
SIGNATURE (atom, void, struct dfa *);
SIGNATURE (bracket_fetch_wc, int, struct dfa *);
SIGNATURE (branch, void, struct dfa *);
SIGNATURE (build_state, state_num, state_num, struct dfa *, unsigned char);
SIGNATURE (charclass_context, int, const struct dfa *, const charclass *);
SIGNATURE (charclass_index, idx_t, struct dfa *, const charclass *);
SIGNATURE (char_context, int, const struct dfa *, unsigned char);
SIGNATURE (c_isdigit, bool, char);
SIGNATURE (closure, void, struct dfa *);
SIGNATURE (clrbit, void, unsigned int, charclass *);
SIGNATURE (compare, int, const void *, const void *);
SIGNATURE (comsubs, char **, char *, const char *);
SIGNATURE (copy, void, const position_set *, position_set *);
SIGNATURE (copytoks, void, struct dfa *, idx_t, idx_t);
SIGNATURE (delete, unsigned int, idx_t, position_set *);
SIGNATURE (dfaalloc, struct dfa *, void);
SIGNATURE (dfaanalyze, void, struct dfa *, bool);
SIGNATURE (dfacomp, void, const char *, idx_t, struct dfa *, bool);
SIGNATURE (dfacopysyntax, void, struct dfa *, const struct dfa *);
SIGNATURE (dfaexec, char *, struct dfa *, const char *, char *, bool, idx_t *, bool *);
SIGNATURE (dfaexec_main, char *, struct dfa *, const char *, char *, bool, idx_t *,
           bool);
SIGNATURE (dfaexec_mb, char *, struct dfa *, const char *, char *, bool, idx_t *,
           bool *);
SIGNATURE (dfaexec_noop, char *, struct dfa *, const char *, char *, bool, idx_t *,
           bool *);
SIGNATURE (dfaexec_sb, char *, struct dfa *, const char *, char *, bool, idx_t *,
           bool *);
SIGNATURE (dfafree, void, struct dfa *);
SIGNATURE (dfaisfast, bool, const struct dfa *);
SIGNATURE (dfamust, struct dfamust *, const struct dfa *);
SIGNATURE (dfamustfree, void, struct dfamust *);
SIGNATURE (dfaoptimize, void, struct dfa *);
SIGNATURE (dfaparse, void, const char *, idx_t, struct dfa *);
SIGNATURE (dfassbuild, void, struct dfa *);
SIGNATURE (dfasuperset, struct dfa *, const struct dfa *);
SIGNATURE (dfasupported, bool, const struct dfa *);
SIGNATURE (dfasyntax, void, struct dfa *, const struct localeinfo *, reg_syntax_t, int);
SIGNATURE (emptyset, bool, const charclass *);
SIGNATURE (enlist, char **, char **, const char *, idx_t);
SIGNATURE (enlistnew, char **, char **, char *);
SIGNATURE (epsclosure, void, const struct dfa *, position_set *);
SIGNATURE (equal, bool, const charclass *, const charclass *);
SIGNATURE (fetch_wc, int, struct dfa *);
SIGNATURE (fillset, void, charclass *);
SIGNATURE (find_pred, const struct dfa_ctype *, const char *);
SIGNATURE (freelist, void, char **);
SIGNATURE (free_mbdata, void, struct dfa *);
SIGNATURE (freemust, void, must *);
SIGNATURE (icatalloc, char *, char *, const char *);
SIGNATURE (inboth, char **, char **, char **);
SIGNATURE (insert, void, position, position_set *);
SIGNATURE (letter_constraint, int, int);
SIGNATURE (lex, token, struct dfa *);
SIGNATURE (maybe_disable_superset_dfa, void, struct dfa *);
SIGNATURE (maybe_realloc, void *, void *, idx_t, idx_t *, ptrdiff_t, idx_t);
SIGNATURE (mbs_to_wchar, int, wint_t *, const char *, idx_t, struct dfa *);
SIGNATURE (merge, void, const position_set *, const position_set *, position_set *);
SIGNATURE (merge2, void, position_set *, const position_set *, position_set *);
SIGNATURE (merge_constrained, void, const position_set *, const position_set *,
           unsigned int, position_set *);
SIGNATURE (merge_nfa_state, void, struct dfa *, idx_t, char *, position_set *);
SIGNATURE (newline_constraint, int, int);
SIGNATURE (notset, void, charclass *);
SIGNATURE (nsubtoks, idx_t, const struct dfa *, idx_t);
SIGNATURE (other_constraint, int, int);
SIGNATURE (parse_bracket_exp, token, struct dfa *);
SIGNATURE (pop_lex_state, void, struct dfa *, const struct lexptr *);
SIGNATURE (prev_letter_dependent, bool, int);
SIGNATURE (prev_newline_dependent, bool, int);
SIGNATURE (push_lex_state, void, struct dfa *, struct lexptr *, const char *);
SIGNATURE (realloc_trans_if_necessary, void, struct dfa *);
SIGNATURE (regexp, void, struct dfa *);
SIGNATURE (reorder_tokens, void, struct dfa *);
SIGNATURE (replace, void, position_set *, idx_t, position_set *, unsigned int,
           position_set *);
SIGNATURE (resetmust, void, must *);
SIGNATURE (setbit, void, unsigned int, charclass *);
SIGNATURE (setbit_case_fold_c, void, int, charclass *);
SIGNATURE (setbit_wc, bool, char32_t, charclass *);
SIGNATURE (skip_remains_mb, const unsigned char *, struct dfa *, const unsigned char *,
           const unsigned char *, const char *);
SIGNATURE (state_index, state_num, struct dfa *, const position_set *, int);
SIGNATURE (state_separate_contexts, int, struct dfa *, const position_set *);
SIGNATURE (str_eq, bool, const char *, const char *);
SIGNATURE (succeeds_in_context, bool, int, int, int);
SIGNATURE (to_uchar, unsigned char, char);
SIGNATURE (transit_state, state_num, struct dfa *, state_num, const unsigned char **,
           const unsigned char *);
SIGNATURE (transit_state_singlebyte, state_num, struct dfa *, state_num,
           const unsigned char **);
SIGNATURE (tstbit, bool, unsigned int, const charclass *);
SIGNATURE (unibyte_word_constituent, bool, const struct dfa *, unsigned char);
SIGNATURE (zeroset, void, charclass *);

TEST (smoke_dfa_compiles_and_matches)
{
  struct localeinfo li;
  init_localeinfo (&li);
  struct dfa *d = dfaalloc ();
  dfasyntax (d, &li, RE_SYNTAX_GREP, 0);
  dfacomp ("b.d", 3, d, true);
  CHECK (dfasupported (d));
  char yes[] = "xxbcd\n";
  char no[] = "xxbd\n";
  idx_t count = 0;
  bool backref = false;
  CHECK (dfaexec (d, yes, yes + 6, false, &count, &backref) != NULL);
  CHECK (!backref);
  CHECK (dfaexec (d, no, no + 5, false, &count, &backref) == NULL);
  dfafree (d);
  free (d);
}
