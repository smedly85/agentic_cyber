/* src/dfasearch.c: compiling -G/-E/-A patterns.  dfaerror, dfawarn,
   possible_backrefs_in_pattern, regex_compile (including its diagnostics
   with and without a pattern-file prefix), kwsmusts and GEAcompile (the
   back-reference split, the -w/-x wrappers, the kwset "must" strings, the
   regex kept for exact matching, the exit on a bad pattern).  */
#include "dfasearch.c"
#include "unit.h"
#include "test_matchers_util.h"
#include <malloc.h>

SIGNATURE (dfaerror, void, const char *);
SIGNATURE (dfawarn, void, const char *);
SIGNATURE (possible_backrefs_in_pattern, bool, const char *, idx_t, bool);
SIGNATURE (regex_compile, bool, struct dfa_comp *, const char *, idx_t, idx_t, idx_t,
           reg_syntax_t, bool);
SIGNATURE (kwsmusts, void, struct dfa_comp *);
SIGNATURE (GEAcompile, void *, char *, idx_t, reg_syntax_t, bool);

/* grep.c's main, renamed by the Makefile.  */
extern int grep_main (int, char **);

static void
setup (char const *locale, bool icase, bool words, bool lines, char eol)
{
  use_locale (locale);
  match_icase = icase;
  match_words = words;
  match_lines = lines;
  eolbyte = eol;
}

static struct dfa_comp *
gcomp (char const *pat, reg_syntax_t syntax, bool exact)
{
  idx_t len = strlen (pat);
  return GEAcompile (mkpat (pat, len), len, syntax, exact);
}

/* Run grep's main on ARGV (null-terminated) in a child; check its exit
   status and that its stderr is ERR.  */
static void
run_grep (char **argv, int status, char const *err)
{
  int argc = 0;
  while (argv[argc])
    argc++;
  CHECK_EXITS (status, (capture (stderr, "grep.err"), capture (stdout, "grep.out"),
                        exit (grep_main (argc, argv))));
  char *got = read_file ("grep.err");
  CHECK_STR (got, err);
}

/* ---- dfaerror, dfawarn ---- */

TEST (dfasearch_dfaerror_dies_with_message)
{
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), dfaerror ("bad thing")));
  CHECK_STR (read_file ("err"), "grep: bad thing\n");
  /* The message is printed with "%s": no format expansion.  */
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), dfaerror ("100%s %d")));
  CHECK_STR (read_file ("err"), "grep: 100%s %d\n");
}

TEST (dfasearch_dfawarn_warns_and_returns)
{
  capture (stderr, "err");
  dfawarn ("odd %s");
  dfawarn ("again");
  fflush (stderr);
  CHECK_STR (read_file ("err"), "grep: warning: odd %s\ngrep: warning: again\n");
}

/* ---- possible_backrefs_in_pattern ---- */

static bool
pb (char const *s, bool bs_safe)
{
  return possible_backrefs_in_pattern (s, strlen (s), bs_safe);
}

TEST (dfasearch_possible_backrefs_in_pattern)
{
  CHECK (!pb ("", true));
  CHECK (!pb ("\\", true));                /* the last byte is never checked */
  CHECK (!pb ("abc", true));
  CHECK (pb ("\\1", true));
  CHECK (pb ("\\(a\\)\\9", true));
  CHECK (!pb ("\\0", true));
  CHECK (!pb ("\\a\\.", true));
  CHECK (!pb ("a\\", true));
  CHECK (pb ("[\\2]", true));              /* a harmless false alarm */
  CHECK (pb ("x\\\\\\1", true));           /* \\ then \1 */
  /* An escaped backslash before a digit is no back-reference, when '\\'
     cannot end a multibyte character.  */
  CHECK (!pb ("\\\\1", true));
  CHECK (!pb ("a\\\\", true));             /* the pair ends the scan */
  CHECK (!pb ("\\\\\\", true));
  /* When it can (bs_safe false), the second '\\' might start an escape.  */
  CHECK (pb ("\\\\1", false));
  CHECK (pb ("\\1", false));
  CHECK (!pb ("\\\\", false));
  /* Only LEN bytes are looked at.  */
  CHECK (!possible_backrefs_in_pattern ("ab\\1", 3, true));
  CHECK (possible_backrefs_in_pattern ("ab\\1", 4, true));
}

/* ---- regex_compile ---- */

TEST (dfasearch_regex_compile_syntax_only)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp dc = { 0 };
  struct re_pattern_buffer slot;
  memset (&slot, 0x5a, sizeof slot);
  dc.patterns = &slot;
  CHECK (regex_compile (&dc, "a\\(b\\)*", 7, 0, 0, RE_SYNTAX_GREP, true));
  /* Only checked, then freed: the slot is untouched.  */
  struct re_pattern_buffer fill;
  memset (&fill, 0x5a, sizeof fill);
  CHECK (memcmp (&slot, &fill, sizeof slot) == 0);
}

TEST (dfasearch_regex_compile_keeps_compiled_pattern)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp dc = { 0 };
  struct re_pattern_buffer slots[3];
  memset (slots, 0, sizeof slots);
  dc.patterns = slots;
  CHECK (regex_compile (&dc, "b+c", 3, 2, 0, RE_SYNTAX_EGREP, false));
  CHECK (slots[2].buffer != NULL);
  CHECK (slots[2].fastmap != NULL);        /* a fastmap without -i */
  CHECK (slots[0].buffer == NULL && slots[1].buffer == NULL);
  struct re_registers regs;
  CHECK_INT (re_search (&slots[2], "abbc", 4, 0, 4, &regs), 1);
  CHECK_INT (regs.end[0], 4);
  /* With -i no fastmap (glibc Bug#20381), and RE_ICASE is honoured.  */
  match_icase = true;
  CHECK (regex_compile (&dc, "b+c", 3, 0, 0, RE_SYNTAX_EGREP | RE_ICASE, false));
  CHECK (slots[0].fastmap == NULL);
  CHECK_INT (re_search (&slots[0], "aBbC", 4, 0, 4, &regs), 1);
}

TEST (dfasearch_regex_compile_syntax_bits_and_no_sub)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp dc = { 0 };
  struct re_pattern_buffer slot = { 0 };
  dc.patterns = &slot;
  /* BRE: "+" is literal unless escaped; ERE: special.  */
  CHECK (regex_compile (&dc, "a+", 2, 0, 0, RE_SYNTAX_GREP, false));
  struct re_registers regs;
  CHECK_INT (re_search (&slot, "aa+", 3, 0, 3, &regs), 1);
  CHECK (regex_compile (&dc, "a+", 2, 0, 0, RE_SYNTAX_EGREP, false));
  CHECK_INT (re_search (&slot, "xaa", 3, 0, 3, &regs), 1);
  CHECK_INT (regs.end[0], 3);
  CHECK_INT (re_syntax_options, RE_SYNTAX_EGREP);
  /* A syntax-only check adds RE_NO_SUB.  */
  CHECK (regex_compile (&dc, "a", 1, 0, 0, RE_SYNTAX_EGREP, true));
  CHECK_INT (re_syntax_options, RE_SYNTAX_EGREP | RE_NO_SUB);
}

TEST (dfasearch_regex_compile_error_without_location)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp dc = { 0 };
  struct re_pattern_buffer slot = { 0 };
  dc.patterns = &slot;
  capture (stderr, "err");
  /* LINENO < 0: the combined pattern, reported without a location.  */
  CHECK (!regex_compile (&dc, "a\\{1", 4, 0, -1, RE_SYNTAX_GREP, false));
  CHECK (!regex_compile (&dc, "(", 1, 0, -1, RE_SYNTAX_EGREP, true));
  fflush (stderr);
  CHECK_STR (read_file ("err"),
             "grep: Unmatched \\{\ngrep: Unmatched ( or \\(\n");
  CHECK (slot.buffer == NULL);
}

/* A failed compilation frees its fastmap: a thousand failures use no more
   memory than a few.  */
TEST (dfasearch_regex_compile_error_frees_fastmap)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp dc = { 0 };
  struct re_pattern_buffer slot = { 0 };
  dc.patterns = &slot;
  if (!freopen ("/dev/null", "w", stderr))
    UNIT_FAIL ("freopen: %s", strerror (errno));
  size_t used[2];
  for (int round = 0; round < 1010; round++)
    {
      if (round == 10 || round == 1009)
        used[round == 1009] = mallinfo2 ().uordblks;
      CHECK (!regex_compile (&dc, "a\\{1", 4, 0, -1, RE_SYNTAX_GREP, false));
    }
  if (used[1] > used[0] + 1024)
    UNIT_FAIL ("%zu bytes more after 1000 failures", used[1] - used[0]);
}

/* LINENO >= 0 maps the pattern to its origin through grep.c's
   pattern_file_name, which only grep's main sets up: these go through it.  */
TEST (dfasearch_regex_compile_error_command_line_pattern)
{
  char *argv[] = { "grep", "-e", "ok", "-e", "a\\{1,0\\}", "/dev/null", NULL };
  run_grep (argv, EXIT_TROUBLE, "grep: Invalid content of \\{\\}\n");
}

TEST (dfasearch_regex_compile_error_pattern_file_location)
{
  write_file ("pats", "ok\nalso ok\n[z\n", 0644);
  write_file ("more", "x\n\\(\n", 0644);
  char *argv[] = { "grep", "-f", "pats", "-e", "*\\)", "-f", "more", "/dev/null",
                   NULL };
  run_grep (argv, EXIT_TROUBLE,
            "grep: pats:3: Unmatched [, [^, [:, [., or [=\n"
            "grep: Unmatched ) or \\)\n"
            "grep: more:2: Unmatched ( or \\(\n");
}

/* The first pattern (LINENO 0) still gets its file:line prefix.  */
TEST (dfasearch_regex_compile_error_first_pattern_file_line)
{
  write_file ("pats", "[z\nok\n", 0644);
  char *argv[] = { "grep", "-f", "pats", "/dev/null", NULL };
  run_grep (argv, EXIT_TROUBLE, "grep: pats:1: Unmatched [, [^, [:, [., or [=\n");
}

TEST (dfasearch_regex_compile_error_stdin_pattern_file)
{
  set_stdin ("a\nb\n[\n");
  char *argv[] = { "grep", "-f", "-", "/dev/null", NULL };
  /* glibc words a lone "[" differently from "[z" (as GNU grep 3.12 does).  */
  run_grep (argv, EXIT_TROUBLE, "grep: -:3: Invalid regular expression\n");
}

/* ---- GEAcompile ---- */

TEST (dfasearch_GEAcompile_simple_pattern)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("hello", RE_SYNTAX_GREP, false);
  CHECK (dc != NULL);
  CHECK (dc->dfa != NULL);
  CHECK (dc->kwset != NULL);               /* "hello" must occur */
  CHECK_INT (dc->kwset_exact_matches, 1);  /* ... and implies a match */
  CHECK (!dc->begline);
  CHECK_INT (dc->pcount, 0);               /* no regex needed */
  CHECK (dfasupported (dc->dfa));
}

TEST (dfasearch_GEAcompile_exact_keeps_regex)
{
  /* EXACT (-o, --color): the whole pattern list is also compiled as one
     regex, in slot 0.  */
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = gcomp ("ab*c\nxy", RE_SYNTAX_GREP, true);
  CHECK_INT (dc->pcount, 1);
  struct re_registers regs;
  CHECK_INT (re_search (&dc->patterns[0], "zzxy", 4, 0, 4, &regs), 2);
  CHECK_INT (re_search (&dc->patterns[0], "zabbbc", 6, 0, 6, &regs), 1);
}

TEST (dfasearch_GEAcompile_backrefs_split_patterns)
{
  setup ("C", false, false, false, '\n');
  /* Back-reference patterns get their own regex; the rest are combined
     into one more regex because the DFA cannot do back-references.  */
  struct dfa_comp *dc = gcomp ("a\n\\(b\\)\\1\nc\n\\(d\\)\\1", RE_SYNTAX_GREP,
                               false);
  CHECK (!dfasupported (dc->dfa));
  CHECK_INT (dc->pcount, 3);
  struct re_registers regs;
  /* patterns[0] is the back-reference-free rest: "a\nc".  */
  CHECK_INT (re_search (&dc->patterns[0], "xc", 2, 0, 2, &regs), 1);
  CHECK_INT (re_search (&dc->patterns[0], "xbb", 3, 0, 3, &regs), -1);
  CHECK_INT (re_search (&dc->patterns[1], "xbb", 3, 0, 3, &regs), 1);
  CHECK_INT (re_search (&dc->patterns[2], "dd", 2, 0, 2, &regs), 0);
  CHECK_INT (re_search (&dc->patterns[2], "bb", 2, 0, 2, &regs), -1);
}

TEST (dfasearch_GEAcompile_backref_patterns_first_and_last)
{
  setup ("C", false, false, false, '\n');
  /* Only back-reference patterns: no combined regex.  */
  struct dfa_comp *dc = gcomp ("\\(a\\)\\1\n\\(b\\)\\1", RE_SYNTAX_GREP, false);
  CHECK_INT (dc->pcount, 2);
  /* A back-reference pattern first, plain ones after it.  */
  dc = gcomp ("\\(a\\)\\1\nx\ny", RE_SYNTAX_GREP, false);
  CHECK_INT (dc->pcount, 2);
  struct re_registers regs;
  CHECK_INT (re_search (&dc->patterns[0], "-y", 2, 0, 2, &regs), 1);
  CHECK_INT (re_search (&dc->patterns[0], "-x", 2, 0, 2, &regs), 1);
  CHECK_INT (re_search (&dc->patterns[1], "aa", 2, 0, 2, &regs), 0);
  /* Plain patterns around one with a back-reference.  */
  dc = gcomp ("p\nq\n\\(r\\)\\1\ns", RE_SYNTAX_GREP, false);
  CHECK_INT (dc->pcount, 2);
  CHECK_INT (re_search (&dc->patterns[0], "-s", 2, 0, 2, &regs), 1);
  CHECK_INT (re_search (&dc->patterns[0], "-q", 2, 0, 2, &regs), 1);
  CHECK_INT (re_search (&dc->patterns[0], "-r", 2, 0, 2, &regs), -1);
}

TEST (dfasearch_GEAcompile_many_patterns_grow_array)
{
  setup ("C", false, false, false, '\n');
  char pat[4096] = "";
  for (int i = 0; i < 40; i++)
    {
      char one[32];
      snprintf (one, sizeof one, "%s\\(x%d\\)\\1", i ? "\n" : "", i);
      strcat (pat, one);
    }
  struct dfa_comp *dc = gcomp (pat, RE_SYNTAX_GREP, false);
  CHECK_INT (dc->pcount, 40);
  struct re_registers regs;
  CHECK_INT (re_search (&dc->patterns[39], "x39x39", 6, 0, 6, &regs), 0);
}

TEST (dfasearch_GEAcompile_bs_unsafe_encoding)
{
  /* In GBK, 0x81 0x5C is one character, so "\x81\\1" has no
     back-reference, but GEAcompile cannot tell: a separate regex.  */
  use_mb_locale ();
  match_icase = match_words = match_lines = false;
  eolbyte = '\n';
  struct dfa_comp *dc = gcomp ("\x81\\1", RE_SYNTAX_GREP, false);
  CHECK_INT (dc->pcount, 1);
  struct re_registers regs;
  CHECK_INT (re_search (&dc->patterns[0], "-\x81\\1", 4, 0, 4, &regs), 1);
  /* An escaped backslash then '1': the second '\\' might end a character,
     so "\\1" counts as a possible back-reference too.  */
  dc = gcomp ("ab\\\\1", RE_SYNTAX_GREP, false);
  CHECK_INT (dc->pcount, 1);
  /* In UTF-8, '\\' is never part of a character.  */
  setup ("C.UTF-8", false, false, false, '\n');
  dc = gcomp ("ab\\\\1", RE_SYNTAX_GREP, false);
  CHECK_INT (dc->pcount, 0);
}

TEST (dfasearch_GEAcompile_icase_sets_re_icase)
{
  setup ("C", true, false, false, '\n');
  struct dfa_comp *dc = gcomp ("abc", RE_SYNTAX_GREP, true);
  CHECK_INT (dc->pcount, 1);
  CHECK (re_syntax_options & RE_ICASE);
  struct re_registers regs;
  CHECK_INT (re_search (&dc->patterns[0], "xABC", 4, 0, 4, &regs), 1);
}

TEST (dfasearch_GEAcompile_words_and_lines_wrappers)
{
  /* The DFA gets a wrapped pattern; the regex keeps the original.  */
  setup ("C", false, true, false, '\n');
  struct dfa_comp *dc = gcomp ("ab", RE_SYNTAX_GREP, true);
  CHECK_INT (dc->pcount, 1);
  struct re_registers regs;
  CHECK_INT (re_search (&dc->patterns[0], "xabx", 4, 0, 4, &regs), 1);
  char *buf = mkbuf ("xabx\n-ab-\n", 10);
  idx_t size;
  CHECK_INT (EGexecute (dc, buf, 10, &size, NULL), 5);
  CHECK_INT (size, 5);
  setup ("C", false, false, true, '\n');
  dc = gcomp ("a|b", RE_SYNTAX_EGREP, false);
  CHECK_INT (dc->pcount, 0);
  buf = mkbuf ("ab\nb\n", 5);
  CHECK_INT (EGexecute (dc, buf, 5, &size, NULL), 3);
  CHECK_INT (size, 2);
  /* BRE wrappers use \( \); a BRE pattern with a group still works.  */
  setup ("C", false, true, false, '\n');
  dc = gcomp ("\\(a\\|b\\)c", RE_SYNTAX_GREP, false);
  CHECK (dc != NULL);
}

TEST (dfasearch_GEAcompile_nul_eol)
{
  setup ("C", false, false, false, '\0');
  struct dfa_comp *dc = gcomp ("a.c", RE_SYNTAX_GREP, false);
  /* With -z, records end in NUL and "." matches a newline.  */
  char *buf = mkbuf_eol ("x\0a\nc\0", 6, '\0');
  idx_t size;
  CHECK_INT (EGexecute (dc, buf, 6, &size, NULL), 2);
  CHECK_INT (size, 4);
}

TEST (dfasearch_GEAcompile_dfa_error_dies)
{
  setup ("C", false, false, false, '\n');
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"),
                              gcomp ("[:space:]", RE_SYNTAX_GREP, false)));
  CHECK_STR (read_file ("err"),
             "grep: character class syntax is [[:space:]], not [:space:]\n");
}

TEST (dfasearch_GEAcompile_dfa_warnings)
{
  setup ("C", false, false, false, '\n');
  capture (stderr, "err");
  gcomp ("a\\%", RE_SYNTAX_GREP, false);
  gcomp ("*x", RE_SYNTAX_EGREP, false);        /* DFA_STAR_WARN with -E */
  gcomp ("*x", RE_SYNTAX_GREP, false);         /* no star warning for -G */
  gcomp ("a\\+", RE_SYNTAX_GREP, false);
  fflush (stderr);
  CHECK_STR (read_file ("err"),
             "grep: warning: stray \\ before %\n"
             "grep: warning: * at start of expression\n");
}

TEST (dfasearch_GEAcompile_bad_regex_exits)
{
  /* A pattern the regex compiler rejects makes GEAcompile exit after it has
     checked every pattern.  The diagnostic's location comes from grep.c's
     pattern list, which only grep's main fills in.  */
  char *argv[] = { "grep", "-E", "-e", "(", "-e", "a{2,1}", "/dev/null", NULL };
  run_grep (argv, EXIT_TROUBLE,
            "grep: Unmatched ( or \\(\ngrep: Invalid content of \\{\\}\n");
}

/* ---- kwsmusts ---- */

static struct dfa_comp *
parsed (char const *pat, reg_syntax_t syntax)
{
  struct dfa_comp *dc = xzalloc (sizeof *dc);
  dc->dfa = dfaalloc ();
  dfasyntax (dc->dfa, &localeinfo, syntax | (match_icase ? RE_ICASE : 0),
             eolbyte ? 0 : DFA_EOL_NUL);
  char *p = mkpat (pat, strlen (pat));
  dfaparse (p, strlen (pat), dc->dfa);
  return dc;
}

TEST (dfasearch_kwsmusts_no_must_string)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = parsed ("a|b", RE_SYNTAX_EGREP);
  kwsmusts (dc);
  CHECK (dc->kwset == NULL);
  CHECK_INT (dc->kwset_exact_matches, 0);
  dc = parsed ("x*", RE_SYNTAX_EGREP);
  kwsmusts (dc);
  CHECK (dc->kwset == NULL);
}

TEST (dfasearch_kwsmusts_exact_must_string)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = parsed ("abc", RE_SYNTAX_GREP);
  kwsmusts (dc);
  CHECK (dc->kwset != NULL);
  CHECK_INT (dc->kwset_exact_matches, 1);
  CHECK (!dc->begline);
  struct kwsmatch m;
  CHECK_INT (kwsexec (dc->kwset, "xxabc", 5, &m, true), 2);
  CHECK_INT (m.size, 3);
  CHECK_INT (m.index, 0);
}

TEST (dfasearch_kwsmusts_inexact_must_string)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = parsed ("a.*bcd", RE_SYNTAX_GREP);
  kwsmusts (dc);
  CHECK (dc->kwset != NULL);
  CHECK_INT (dc->kwset_exact_matches, 0);
  struct kwsmatch m;
  CHECK_INT (kwsexec (dc->kwset, "zbcd", 4, &m, true), 1);
  CHECK_INT (m.size, 3);
}

TEST (dfasearch_kwsmusts_anchored_must_strings)
{
  setup ("C", false, false, false, '\n');
  struct dfa_comp *dc = parsed ("^abc", RE_SYNTAX_GREP);
  kwsmusts (dc);
  CHECK (dc->begline);
  CHECK_INT (dc->kwset_exact_matches, 1);
  struct kwsmatch m;
  /* The must string is "\nabc": the line start is part of it.  */
  CHECK_INT (kwsexec (dc->kwset, "xabc\nabc", 8, &m, true), 4);
  CHECK_INT (m.size, 4);
  dc = parsed ("abc$", RE_SYNTAX_GREP);
  kwsmusts (dc);
  CHECK (!dc->begline);
  CHECK_INT (kwsexec (dc->kwset, "abcd\nabc\n", 9, &m, true), 5);
  CHECK_INT (m.size, 4);
  /* Both ends, with -z's NUL end-of-line byte.  */
  setup ("C", false, false, false, '\0');
  dc = parsed ("^ab$", RE_SYNTAX_GREP);
  kwsmusts (dc);
  CHECK (dc->begline);
  CHECK_INT (kwsexec (dc->kwset, "abc\0ab\0", 7, &m, true), 3);
  CHECK_INT (m.size, 4);
}

/* kwsmusts frees everything it allocates except the kwset it keeps (the
   dfamust result and the framed copy of an exact must string): a thousand
   rounds on the same parsed DFA, each kwset freed, use no more memory than
   a few rounds (malloc's per-thread caches make single rounds noisy).  */
TEST (dfasearch_kwsmusts_frees_must)
{
  setup ("C", false, false, false, '\n');
  static char const *const pats[] = { "abc", "^ab$", "a.*bcd" };
  for (int i = 0; i < 3; i++)
    {
      struct dfa_comp *dc = parsed (pats[i], RE_SYNTAX_EGREP);
      size_t used[2];
      for (int round = 0; round < 1010; round++)
        {
          if (round == 10 || round == 1009)
            used[round == 1009] = mallinfo2 ().uordblks;
          dc->kwset = NULL;
          dc->kwset_exact_matches = 0;
          kwsmusts (dc);
          CHECK (dc->kwset != NULL);
          kwsfree (dc->kwset);
        }
      if (used[1] > used[0] + 1024)
        UNIT_FAIL ("%s: %zu bytes more after 1000 rounds", pats[i],
                   used[1] - used[0]);
    }
}

TEST (dfasearch_kwsmusts_icase_uses_no_table)
{
  /* kwsinit (false): in a unibyte locale -i still gets a table.  */
  setup ("C", true, false, false, '\n');
  struct dfa_comp *dc = parsed ("abc", RE_SYNTAX_GREP);
  kwsmusts (dc);
  struct kwsmatch m;
  CHECK (dc->kwset != NULL);
  CHECK_INT (kwsexec (dc->kwset, "xABC", 4, &m, true), 1);
}
