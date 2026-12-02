/* src/pcresearch.c: the -P matcher, as configured here (PCRE2 10.42, so no
   PCRE2_MATCH_INVALID_UTF and no PCRE2_EXTRA_ASCII_BSD; -x through
   PCRE2_EXTRA_MATCH_LINE).  Pcompile (flags, -w wrapper, its fatal errors),
   Pexecute (lines, exact matches, empty lines, encoding errors skipped by
   grep or reported by PCRE), jit_exec (growing the JIT stack),
   bad_utf8_from_pcre2, Pprint_version, private_malloc and private_free.
   test_pcresearch_faults.c injects the PCRE2 failures.  */
#include "pcresearch.c"
#include "unit.h"
#include "test_matchers_util.h"
#include "exitfail.h"
#include <malloc.h>

SIGNATURE (private_malloc, void *, size_t, void *);
SIGNATURE (private_free, void, void *, void *);
SIGNATURE (Pprint_version, void, void);
SIGNATURE (jit_exec, int, struct pcre_comp *, const char *, idx_t, idx_t, int);
SIGNATURE (bad_utf8_from_pcre2, bool, int);
SIGNATURE (Pcompile, void *, char *, idx_t, reg_syntax_t, bool);
SIGNATURE (Pexecute, ptrdiff_t, void *, const char *, idx_t, idx_t *, const char *);

static void
setup (char const *locale, bool icase, bool words, bool lines, char eol)
{
  use_locale (locale);
  match_icase = icase;
  match_words = words;
  match_lines = lines;
  eolbyte = eol;
  exit_failure = EXIT_TROUBLE;
}

static struct pcre_comp *
pcomp (char const *pat)
{
  idx_t len = strlen (pat);
  return Pcompile (mkpat (pat, len), len, 0, false);
}

static ptrdiff_t
pexec_n (void *pc, char const *text, idx_t len, idx_t *size)
{
  return Pexecute (pc, mkbuf_eol (text, len, eolbyte), len, size, NULL);
}

static ptrdiff_t
pexec (void *pc, char const *text, idx_t *size)
{
  return pexec_n (pc, text, strlen (text), size);
}

static ptrdiff_t
pexec_at (void *pc, char const *line, idx_t start, idx_t *size)
{
  idx_t len = strlen (line);
  char *buf = mkbuf_eol (line, len, eolbyte);
  return Pexecute (pc, buf, len, size, buf + start);
}

/* ---- private_malloc, private_free ---- */

TEST (pcresearch_private_malloc_and_free)
{
  char *p = private_malloc (100, NULL);
  CHECK (p != NULL);
  memset (p, 'x', 100);
  private_free (p, NULL);
  private_free (NULL, NULL);
  CHECK (private_malloc (0, &p) != NULL);
}

TEST (pcresearch_private_free_releases_memory)
{
  /* A thousand allocations of 4 KiB, each freed: memory use stays flat.  */
  for (int i = 0; i < 10; i++)
    private_free (private_malloc (4096, NULL), NULL);
  size_t before = mallinfo2 ().uordblks;
  for (int i = 0; i < 1000; i++)
    private_free (private_malloc (4096, NULL), NULL);
  size_t after = mallinfo2 ().uordblks;
  CHECK (after <= before + 8192);
}

TEST (pcresearch_private_malloc_too_big_dies)
{
  exit_failure = EXIT_TROUBLE;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"),
                              private_malloc ((size_t) IDX_MAX + 1, NULL)));
  CHECK_STR (read_file ("err"), "grep: memory exhausted\n");
  /* Within IDX_MAX but impossible: ximalloc dies too.  */
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"),
                              private_malloc ((size_t) IDX_MAX, NULL)));
  CHECK_STR (read_file ("err"), "grep: memory exhausted\n");
}

/* ---- Pprint_version, bad_utf8_from_pcre2 ---- */

TEST (pcresearch_Pprint_version)
{
  capture (stdout, "out");
  Pprint_version ();
  fflush (stdout);
  CHECK_STR (read_file ("out"), "\ngrep -P uses PCRE2 10.42 2022-12-11\n");
}

TEST (pcresearch_Pprint_version_frees_buffer)
{
  if (!freopen ("/dev/null", "w", stdout))
    UNIT_FAIL ("freopen: %s", strerror (errno));
  for (int i = 0; i < 10; i++)
    Pprint_version ();
  size_t before = mallinfo2 ().uordblks;
  for (int i = 0; i < 1000; i++)
    Pprint_version ();
  CHECK (mallinfo2 ().uordblks <= before + 1024);
}

TEST (pcresearch_bad_utf8_from_pcre2)
{
  CHECK (bad_utf8_from_pcre2 (PCRE2_ERROR_UTF8_ERR1));
  CHECK (bad_utf8_from_pcre2 (PCRE2_ERROR_UTF8_ERR21));
  CHECK (bad_utf8_from_pcre2 (PCRE2_ERROR_UTF8_ERR10));
  CHECK (!bad_utf8_from_pcre2 (PCRE2_ERROR_UTF8_ERR21 - 1));
  CHECK (!bad_utf8_from_pcre2 (PCRE2_ERROR_UTF8_ERR1 + 1));
  CHECK (!bad_utf8_from_pcre2 (PCRE2_ERROR_NOMATCH));
  CHECK (!bad_utf8_from_pcre2 (0));
  CHECK (!bad_utf8_from_pcre2 (1));
}

/* ---- Pcompile ---- */

TEST (pcresearch_Pcompile_unibyte)
{
  setup ("C", false, false, false, '\n');
  struct pcre_comp *pc = pcomp ("a\\d+");
  CHECK (pc && pc->cre && pc->data && pc->gcontext);
  CHECK (pc->mcontext == NULL);
  CHECK (pc->jit_stack == NULL);
  CHECK_INT (pc->jit_stack_size, 32 << 10);
  CHECK_INT (pc->empty_match[false], PCRE2_ERROR_NOMATCH);
  CHECK_INT (pc->empty_match[true], PCRE2_ERROR_NOMATCH);
  uint32_t opts;
  pcre2_pattern_info (pc->cre, PCRE2_INFO_ARGOPTIONS, &opts);
  CHECK_INT (opts, PCRE2_DOLLAR_ENDONLY);
  /* JIT compiled.  */
  size_t jitsize = 0;
  pcre2_pattern_info (pc->cre, PCRE2_INFO_JITSIZE, &jitsize);
  CHECK (jitsize > 0);
}

TEST (pcresearch_Pcompile_utf8_and_icase_flags)
{
  setup ("C.UTF-8", true, false, false, '\n');
  struct pcre_comp *pc = pcomp ("x");
  uint32_t opts;
  pcre2_pattern_info (pc->cre, PCRE2_INFO_ARGOPTIONS, &opts);
  CHECK_INT (opts, PCRE2_DOLLAR_ENDONLY | PCRE2_CASELESS | PCRE2_UTF);
}

/* Pcompile frees its compile context (and, with -w, the wrapped pattern):
   a thousand compilations, each then taken apart, use no more memory than
   a few.  UTF-8, because in a unibyte locale the character tables from
   pcre2_maketables are kept for the life of the pattern and never freed.  */
TEST (pcresearch_Pcompile_frees_compile_context)
{
  for (int words = 0; words < 2; words++)
    {
      setup ("C.UTF-8", false, words, false, '\n');
      size_t used[2];
      for (int round = 0; round < 1010; round++)
        {
          if (round == 10 || round == 1009)
            used[round == 1009] = mallinfo2 ().uordblks;
          char *pat = mkpat ("a(b|c)+d", 8);
          struct pcre_comp *pc = Pcompile (pat, 8, 0, false);
          pcre2_match_data_free (pc->data);
          pcre2_code_free (pc->cre);
          pcre2_general_context_free (pc->gcontext);
          free (pc);
          free (pat);
        }
      if (used[1] > used[0] + 1024)
        UNIT_FAIL ("-w %d: %zu bytes more after 1000 compilations", words,
                   used[1] - used[0]);
    }
}

TEST (pcresearch_Pcompile_empty_match_table)
{
  setup ("C", false, false, false, '\n');
  struct pcre_comp *pc = pcomp ("^");
  CHECK_INT (pc->empty_match[false], PCRE2_ERROR_NOMATCH);  /* NOTBOL */
  CHECK_INT (pc->empty_match[true], 1);
  pc = pcomp ("x*");
  CHECK_INT (pc->empty_match[false], 1);
  CHECK_INT (pc->empty_match[true], 1);
}

TEST (pcresearch_Pcompile_lines_and_words)
{
  setup ("C", false, false, true, '\n');
  struct pcre_comp *pc = pcomp ("a|ab");
  idx_t size;
  CHECK_INT (pexec (pc, "abc\nab\n", &size), 4);
  CHECK_INT (size, 3);
  setup ("C", false, true, false, '\n');
  pc = pcomp ("a|ab");
  CHECK_INT (pexec (pc, "abc\nx ab-\n", &size), 4);
  CHECK_INT (pexec (pc, "abc\nxab\n_ab\n", &size), -1);
  /* -x wins over -w (PCRE2_EXTRA_MATCH_LINE, no word wrapper).  */
  setup ("C", false, true, true, '\n');
  pc = pcomp ("b");
  CHECK_INT (pexec (pc, "a b\nb\n", &size), 4);
}

TEST (pcresearch_Pcompile_multiple_patterns_die)
{
  setup ("C", false, false, false, '\n');
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pcomp ("a\nb")));
  CHECK_STR (read_file ("err"), "grep: the -P option only supports a single pattern\n");
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pcomp ("\n")));
}

TEST (pcresearch_Pcompile_syntax_error_dies)
{
  setup ("C", false, false, false, '\n');
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pcomp ("a(b")));
  CHECK_STR (read_file ("err"), "grep: missing closing parenthesis\n");
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pcomp ("*")));
  CHECK_STR (read_file ("err"), "grep: quantifier does not follow a repeatable item\n");
  /* With -w the error comes from the wrapped pattern.  */
  setup ("C", false, true, false, '\n');
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pcomp ("a)")));
  CHECK_STR (read_file ("err"), "grep: unmatched closing parenthesis\n");
}

TEST (pcresearch_Pcompile_non_utf8_multibyte_dies)
{
  use_mb_locale ();
  match_icase = match_words = match_lines = false;
  eolbyte = '\n';
  exit_failure = EXIT_TROUBLE;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"), pcomp ("a")));
  CHECK_STR (read_file ("err"), "grep: -P supports only unibyte and UTF-8 locales\n");
}

/* ---- Pexecute ---- */

TEST (pcresearch_Pexecute_lines)
{
  setup ("C", false, false, false, '\n');
  struct pcre_comp *pc = pcomp ("b\\d");
  idx_t size;
  CHECK_INT (pexec (pc, "a1\nxb2y\nb3\n", &size), 3);
  CHECK_INT (size, 5);
  CHECK_INT (pexec (pc, "a1\nb\n", &size), -1);
  CHECK_INT (pexec (pc, "b9\n", &size), 0);
  CHECK_INT (size, 3);
}

TEST (pcresearch_Pexecute_anchors_per_line)
{
  setup ("C", false, false, false, '\n');
  idx_t size;
  struct pcre_comp *pc = pcomp ("^b");
  CHECK_INT (pexec (pc, "ab\nba\n", &size), 3);
  pc = pcomp ("a$");
  CHECK_INT (pexec (pc, "ab\nba\n", &size), 3);
  /* PCRE2_DOLLAR_ENDONLY: no "$" before a final newline inside a line.  */
  pc = pcomp ("\\Ax\\z");
  CHECK_INT (pexec (pc, "ax\nx\n", &size), 3);
}

TEST (pcresearch_Pexecute_empty_lines)
{
  setup ("C", false, false, false, '\n');
  idx_t size;
  struct pcre_comp *pc = pcomp ("^$");
  CHECK_INT (pexec (pc, "a\n\nb\n", &size), 2);
  CHECK_INT (size, 1);
  pc = pcomp ("a");
  CHECK_INT (pexec (pc, "\n\nb\n", &size), -1);
  /* grep's skip_empty_lines probe.  */
  char eolbytes[3] = { 0, '\n', 0 };
  pc = pcomp ("");
  CHECK_INT (Pexecute (pc, eolbytes + 1, 1, &size, NULL), 0);
  CHECK_INT (size, 1);
}

TEST (pcresearch_Pexecute_start_ptr)
{
  setup ("C", false, false, false, '\n');
  struct pcre_comp *pc = pcomp ("b+");
  idx_t size;
  CHECK_INT (pexec_at (pc, "abbcb\n", 0, &size), 1);
  CHECK_INT (size, 2);
  CHECK_INT (pexec_at (pc, "abbcb\n", 3, &size), 4);
  CHECK_INT (size, 1);
  CHECK_INT (pexec_at (pc, "abbcb\n", 5, &size), -1);
  /* "^" after a start pointer: not at a line start (NOTBOL).  */
  pc = pcomp ("^b");
  CHECK_INT (pexec_at (pc, "bb\n", 1, &size), -1);
  CHECK_INT (pexec_at (pc, "bb\n", 0, &size), 0);
  /* An empty match at the start pointer.  */
  pc = pcomp ("x*");
  CHECK_INT (pexec_at (pc, "ab\n", 1, &size), 1);
  CHECK_INT (size, 0);
  /* An empty match at the end of the line (the p == line_end shortcut).  */
  CHECK_INT (pexec_at (pc, "ab\n", 2, &size), 2);
  CHECK_INT (size, 0);
  /* Lookbehind sees bytes before the start pointer.  */
  pc = pcomp ("(?<=a)b");
  CHECK_INT (pexec_at (pc, "abab\n", 2, &size), 3);
}

/* Without a start pointer, whether the buffer starts a line is read from
   the byte before it (grep's buffer always has the eol there).  */
TEST (pcresearch_Pexecute_bol_from_byte_before_buffer)
{
  setup ("C", false, false, false, '\n');
  struct pcre_comp *pc = pcomp ("^a");
  char *buf = mkbuf ("xab\nab\n", 7);
  idx_t size;
  /* Searching from "ab" inside the first line: "^" does not match there,
     only at the real start of the next line.  */
  CHECK_INT (Pexecute (pc, buf + 1, 6, &size, NULL), 3);
  CHECK_INT (size, 3);
  CHECK_INT (Pexecute (pc, buf + 1, 3, &size, NULL), -1);
  CHECK_INT (Pexecute (pc, buf + 4, 3, &size, NULL), 0);
  /* The empty-match shortcut uses it too.  */
  pc = pcomp ("^$");
  buf = mkbuf ("x\n", 2);
  CHECK_INT (Pexecute (pc, buf + 1, 1, &size, NULL), -1);
}

TEST (pcresearch_Pexecute_icase_and_words)
{
  setup ("C", true, true, false, '\n');
  struct pcre_comp *pc = pcomp ("foo");
  idx_t size;
  CHECK_INT (pexec (pc, "FOOD\nthe Foo.\n", &size), 5);
  CHECK_INT (size, 9);
  /* -w with -o: the character before the start pointer is checked.  */
  setup ("C", false, true, false, '\n');
  pc = pcomp ("a|-");
  CHECK_INT (pexec_at (pc, "a-\n", 1, &size), -1);
}

TEST (pcresearch_Pexecute_nul_eol)
{
  setup ("C", false, false, false, '\0');
  struct pcre_comp *pc = pcomp ("^b$");
  char text[] = "a\nb\0b\0";
  idx_t size;
  CHECK_INT (pexec_n (pc, text, 6, &size), 4);
  CHECK_INT (size, 2);
  /* The newline inside a NUL-terminated record is ordinary data.  */
  pc = pcomp ("a\\nb");
  CHECK_INT (pexec_n (pc, text, 6, &size), 0);
  CHECK_INT (size, 4);
}

TEST (pcresearch_Pexecute_unibyte_high_bytes)
{
  /* In the C locale every byte is a character: no encoding errors.  */
  setup ("C", false, false, false, '\n');
  struct pcre_comp *pc = pcomp ("\\xff.\\x80");
  idx_t size;
  CHECK_INT (pexec (pc, "a\n\xff\xc3\x80\n", &size), 2);
  pc = pcomp ("\\w");
  CHECK_INT (pexec (pc, "\xe9\n", &size), -1);    /* C tables: é is no \w */
}

/* In other unibyte locales Pcompile gives PCRE character tables built
   from the locale (pcre2_maketables), so \w and [[:alpha:]] follow its
   letters: in the private Latin-5 locale 0xFF is y with diaeresis.  */
TEST (pcresearch_Pcompile_unibyte_locale_tables)
{
  use_sb_locale ();
  match_icase = match_words = match_lines = false;
  eolbyte = '\n';
  exit_failure = EXIT_TROUBLE;
  idx_t size;
  struct pcre_comp *pc = pcomp ("\\w");
  CHECK_INT (pexec (pc, "-\n\xff\n", &size), 2);
  CHECK_INT (pexec (pc, "-\n\xa7\n", &size), -1);
  pc = pcomp ("^[[:alpha:]]+$");
  CHECK_INT (pexec (pc, "\xe0\xfd\xff\n", &size), 0);
  /* -w: the letter before "b" makes it no word.  */
  match_words = true;
  pc = pcomp ("b");
  CHECK_INT (pexec (pc, "\xe0" "b\n\xa7" "b\n", &size), 3);
}

TEST (pcresearch_Pexecute_utf8_characters)
{
  setup ("C.UTF-8", false, false, false, '\n');
  idx_t size;
  struct pcre_comp *pc = pcomp ("^.$");
  CHECK_INT (pexec (pc, "ab\n\xc3\xa9\n", &size), 3);
  CHECK_INT (size, 3);
  /* \d is ASCII only with PCRE2 10.42 (no PCRE2_UCP).  */
  pc = pcomp ("\\d");
  CHECK_INT (pexec (pc, "\xd9\xa1\n7\n", &size), 3);
  setup ("C.UTF-8", true, false, false, '\n');
  pc = pcomp ("\xc3\xa9t\xc3\xa9");
  CHECK_INT (pexec (pc, "\xc3\x89T\xc3\x89\n", &size), 0);
}

TEST (pcresearch_Pexecute_utf8_error_bytes_skipped)
{
  /* Bytes that are never valid in UTF-8 (sbclen -1) are skipped before
     PCRE sees them, and a match cannot span them.  */
  setup ("C.UTF-8", false, false, false, '\n');
  idx_t size;
  struct pcre_comp *pc = pcomp ("ab");
  CHECK_INT (pexec (pc, "a\x80" "b\nzab\n", &size), 4);
  CHECK_INT (pexec (pc, "\xff\xfe" "ab\n", &size), 0);
  CHECK_INT (size, 5);
  /* After a skipped byte "^" no longer matches.  */
  pc = pcomp ("^a");
  CHECK_INT (pexec (pc, "\x80" "a\n", &size), -1);
  /* A line of nothing but error bytes reaches the line end: the empty-match
     table, with bol false.  */
  pc = pcomp ("^");
  CHECK_INT (pexec (pc, "\x80\x80\n", &size), -1);
  pc = pcomp ("$");
  CHECK_INT (pexec (pc, "\x80\x80\n", &size), 0);
  CHECK_INT (size, 3);
  /* -o: the match after the skipped bytes.  */
  pc = pcomp ("b+");
  CHECK_INT (pexec_at (pc, "a\x80\x80" "bb\n", 0, &size), 3);
  CHECK_INT (size, 2);
}

TEST (pcresearch_Pexecute_utf8_errors_reported_by_pcre)
{
  /* An invalid sequence starting with a possible lead byte (sbclen -2):
     PCRE reports it; grep matches the valid bytes before it (with NOTEOL),
     then treats the bad byte as unmatchable data and goes on after it.  */
  setup ("C.UTF-8", false, false, false, '\n');
  idx_t size;
  struct pcre_comp *pc = pcomp ("b");
  CHECK_INT (pexec (pc, "ab\xc3x\n", &size), 0);
  CHECK_INT (size, 5);
  pc = pcomp ("x");
  CHECK_INT (pexec (pc, "ab\xc3x\n", &size), 0);
  pc = pcomp ("b$");
  CHECK_INT (pexec (pc, "ab\xc3x\n", &size), -1);      /* NOTEOL */
  pc = pcomp ("^x");
  CHECK_INT (pexec (pc, "ab\xc3x\n", &size), -1);      /* not bol after it */
  pc = pcomp ("bx");
  CHECK_INT (pexec (pc, "ab\xc3x\n", &size), -1);      /* cannot span it */
  /* Several errors in one line.  */
  pc = pcomp ("q");
  CHECK_INT (pexec (pc, "\xe2\x82" "a\xc3" "b\xf0" "q\n", &size), 0);
  CHECK_INT (pexec (pc, "\xe2\x82" "a\xc3" "b\xf0" "z\n", &size), -1);
  /* -o through an error.  */
  pc = pcomp ("[a-z]+");
  CHECK_INT (pexec_at (pc, "\xc3" "ab\xc3" "cd\n", 0, &size), 1);
  CHECK_INT (size, 2);
  CHECK_INT (pexec_at (pc, "\xc3" "ab\xc3" "cd\n", 3, &size), 4);
  CHECK_INT (size, 2);
}

TEST (pcresearch_Pexecute_utf8_error_at_line_start)
{
  /* The error is the first byte (valid_bytes == 0): the empty-match table
     answers for the empty prefix.  */
  setup ("C.UTF-8", false, false, false, '\n');
  idx_t size;
  struct pcre_comp *pc = pcomp ("^");
  CHECK_INT (pexec (pc, "\xc3x\n", &size), 0);
  pc = pcomp ("x");
  CHECK_INT (pexec (pc, "\xc3x\n", &size), 0);
  pc = pcomp ("^x");
  CHECK_INT (pexec (pc, "\xc3x\n", &size), -1);
  /* With a start pointer the shortcut's match is empty, at the error.  */
  pc = pcomp ("x*");
  CHECK_INT (pexec_at (pc, "\xc3" "b\n", 0, &size), 0);
  CHECK_INT (size, 0);
}

/* When PCRE reports an encoding error, Pexecute matches the valid bytes
   before it with PCRE2_NOTEOL, so "$" does not match just before the bad
   byte ("a$" does not match "a\xc3").  But when the error is the first
   byte (valid_bytes == 0) it takes the shortcut e = pc->empty_match[bol]
   (pcresearch.c:327-334), a table computed without PCRE2_NOTEOL, so "$"
   and "^$" do match there.  GNU grep 3.12, LC_ALL=C.UTF-8:
     printf '\303\n' | grep -cP '^$'   prints 1
     printf '\303\n' | grep -cE '^$'   prints 0  */
TEST_XFAIL (pcresearch_Pexecute_utf8_error_at_line_start_is_not_eol,
            "src/pcresearch.c:327-334: the valid_bytes == 0 shortcut uses "
            "empty_match[bol], computed without PCRE2_NOTEOL")
{
  setup ("C.UTF-8", false, false, false, '\n');
  idx_t size;
  struct pcre_comp *pc = pcomp ("a$");
  CHECK_INT (pexec (pc, "a\xc3\n", &size), -1);       /* NOTEOL: right */
  pc = pcomp ("^$");
  CHECK_INT (pexec (pc, "\xc3\n", &size), -1);
}

TEST (pcresearch_Pexecute_utf8_error_before_start_ptr)
{
  /* With a start pointer past an error, PCRE reports the error before the
     search offset; grep moves the subject past it and searches again.  */
  setup ("C.UTF-8", false, false, false, '\n');
  idx_t size;
  struct pcre_comp *pc = pcomp ("b");
  CHECK_INT (pexec_at (pc, "a\xc3" "ab\n", 2, &size), 3);
  CHECK_INT (size, 1);
  pc = pcomp ("(?<=a)b");
  CHECK_INT (pexec_at (pc, "a\xc3" "ab\n", 3, &size), 3);
}

/* ---- jit_exec ---- */

TEST (pcresearch_jit_exec_plain_match)
{
  setup ("C", false, false, false, '\n');
  struct pcre_comp *pc = pcomp ("b+");
  CHECK_INT (jit_exec (pc, "abbc", 4, 0, 0), 1);
  PCRE2_SIZE *ov = pcre2_get_ovector_pointer (pc->data);
  CHECK_INT (ov[0], 1);
  CHECK_INT (ov[1], 3);
  CHECK_INT (jit_exec (pc, "abbc", 4, 3, 0), PCRE2_ERROR_NOMATCH);
  pc = pcomp ("^a");
  CHECK_INT (jit_exec (pc, "a", 1, 0, PCRE2_NOTBOL), PCRE2_ERROR_NOMATCH);
}

TEST (pcresearch_jit_exec_grows_jit_stack)
{
  /* Each iteration of the capturing group pushes a backtracking frame on
     the JIT stack, so a long subject overflows the default 32 KiB; jit_exec
     doubles the stack until the match completes.  */
  setup ("C", false, false, false, '\n');
  struct pcre_comp *pc = pcomp ("(a|b)*c");
  idx_t n = 200000;
  char *s = malloc (n + 1);
  memset (s, 'a', n);
  s[n - 1] = 'c';
  CHECK_INT (jit_exec (pc, s, n, 0, 0), 2);
  CHECK (pc->jit_stack != NULL);
  CHECK (pc->mcontext != NULL);
  CHECK (pc->jit_stack_size > 32 << 10);
  idx_t grown = pc->jit_stack_size;
  /* A longer subject grows it again, reusing the match context.  */
  pcre2_match_context *mc = pc->mcontext;
  idx_t n2 = 8 * n;
  char *s2 = malloc (n2);
  memset (s2, 'b', n2);
  s2[n2 - 1] = 'c';
  CHECK_INT (jit_exec (pc, s2, n2, 0, 0), 2);
  CHECK (pc->jit_stack_size > grown);
  CHECK (pc->mcontext == mc);
  /* Through Pexecute.  */
  char *line = malloc (n + 2);
  memset (line, 'a', n);
  line[n] = 'c';
  line[n + 1] = '\n';
  idx_t size;
  CHECK_INT (pexec_n (pc, line, n + 2, &size), 0);
  CHECK_INT (size, n + 2);
}

TEST (pcresearch_Pexecute_jit_stack_exhausted_dies)
{
  /* Once the stack would exceed its maximum, the error is fatal.  */
  setup ("C", false, false, false, '\n');
  struct pcre_comp *pc = pcomp ("(a|b)*c");
  pc->jit_stack_size = IDX_MAX;           /* no room to double */
  idx_t n = 200000;
  char *line = malloc (n + 2);
  memset (line, 'a', n);
  line[n] = 'c';
  line[n + 1] = '\n';
  idx_t size;
  CHECK_EXITS (EXIT_TROUBLE, (capture (stderr, "err"),
                              pexec_n (pc, line, n + 2, &size)));
  CHECK_STR (read_file ("err"), "grep: (standard input): exhausted PCRE JIT stack\n");
}

/* ---- comparison: -P against -E semantics on simple patterns ---- */

TEST (pcresearch_Pexecute_matches_simple_reference)
{
  /* For patterns made of literals, '.', classes and '*' (where Perl and
     POSIX agree on whether a line matches), compare line selection with
     glibc's regex.  */
  static char const *const atoms[] = { "a", "b", ".", "[ab]", "[^a]", "_" };
  static char const pieces[] = "ab_- ";
  rng_seed (77);
  for (int round = 0; round < 1500; round++)
    {
      bool utf8 = round & 1;
      setup (utf8 ? "C.UTF-8" : "C", round % 3 == 0, false, round % 5 == 0, '\n');
      char pat[64] = "";
      int natoms = 1 + rng_below (4);
      for (int i = 0; i < natoms; i++)
        {
          strcat (pat, atoms[rng_below (6)]);
          if (rng_below (3) == 0)
            strcat (pat, "*");
        }
      struct pcre_comp *pc = pcomp (pat);
      struct re_pattern_buffer re = { 0 };
      re_set_syntax (RE_SYNTAX_EGREP | (match_icase ? RE_ICASE : 0));
      if (re_compile_pattern (pat, strlen (pat), &re))
        UNIT_FAIL ("reference cannot compile %s", pat);
      char text[128];
      idx_t tlen = 0, starts[8];
      int nlines = 1 + rng_below (6);
      for (int l = 0; l < nlines; l++)
        {
          starts[l] = tlen;
          for (int j = rng_below (7); j > 0; j--)
            text[tlen++] = pieces[rng_below (5)];
          text[tlen++] = '\n';
        }
      starts[nlines] = tlen;
      bool hit[8];
      exec_lines (Pexecute, pc, text, tlen, '\n', hit, 8);
      for (int l = 0; l < nlines; l++)
        {
          idx_t len = starts[l + 1] - starts[l] - 1;
          struct re_registers regs;
          bool want = match_lines
            ? re_match (&re, text + starts[l], len, 0, &regs) == len
            : 0 <= re_search (&re, text + starts[l], len, 0, len, &regs);
          if (hit[l] != want)
            UNIT_FAIL ("round %d: -P \"%s\" on \"%.*s\": %d, expected %d", round,
                       pat, (int) len, text + starts[l], hit[l], want);
        }
      regfree (&re);
    }
}
