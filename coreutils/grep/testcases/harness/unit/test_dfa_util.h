/* Shared helpers for the test_dfa_*.c files (lib/dfa.c as grep uses it).
   Include after "dfa.c" and "unit.h".

   grep compiles every -G/-E/--awk pattern with
     dfasyntax (dfa, &localeinfo, syntax_bits,
                DFA_CONFUSING_BRACKETS_ERROR | DFA_STRAY_BACKSLASH_WARN
                | DFA_PLUS_WARN | (ERE ? DFA_STAR_WARN : 0)
                | (-z ? DFA_EOL_NUL : 0));
   (src/dfasearch.c:205); dfaerror () dies with status 2 and dfawarn () prints
   "grep: warning: MSG" (src/dfasearch.c:49-58).  The only locales in the
   agent-c image are C/POSIX and C.UTF-8, so other locale shapes (a non-simple
   single-byte locale, a multibyte non-UTF-8 locale) are modelled by editing the
   struct localeinfo that dfasyntax copies, which is exactly the information
   dfa.c derives from the locale.  */
#ifndef TEST_DFA_UTIL_H
#define TEST_DFA_UTIL_H

#include <locale.h>

enum { T_GREP_OPTS = (DFA_CONFUSING_BRACKETS_ERROR | DFA_STRAY_BACKSLASH_WARN
                      | DFA_PLUS_WARN),
       T_EGREP_OPTS = T_GREP_OPTS | DFA_STAR_WARN };

/* The locale information every helper below passes to dfasyntax.  */
static struct localeinfo t_li;

/* Switch to locale NAME ("C" or "C.UTF-8") and refresh t_li.  */
static void
t_locale (char const *name)
{
  if (!setlocale (LC_ALL, name))
    SKIP ("locale %s is not installed", name);
  init_localeinfo (&t_li);
}

/* A multibyte locale that is not UTF-8 (as EUC-JP or GB18030 would be):
   C.UTF-8's conversion functions, with using_utf8 cleared, so dfa.c takes
   its generic multibyte paths (ANYCHAR is not lowered, dfaexec_mb runs).  */
static void
t_locale_mb_generic (void)
{
  t_locale ("C.UTF-8");
  t_li.using_utf8 = false;
}

/* A real multibyte locale that is not UTF-8: a minimal EUC-JP locale
   ("xx") built with localedef in the test's directory, with ASCII plus
   U+3042 HIRAGANA A (bytes A4 A2) and U+3044 HIRAGANA I (A4 A4).  glibc
   converts with its EUC-JP gconv module, as in ja_JP.EUC-JP.  */
static void
t_locale_eucjp (void)
{
  FILE *f = fopen ("eucjp.cm", "w");
  if (!f)
    UNIT_FAIL ("cannot write eucjp.cm");
  fputs ("<comment_char> %\n<escape_char> /\n"
         "<code_set_name> EUC-JP\n<mb_cur_min> 1\n<mb_cur_max> 3\nCHARMAP\n", f);
  for (int i = 0; i < 128; i++)
    fprintf (f, "<U%04X> /x%02x\n", i, i);
  fputs ("<U3042> /xa4/xa2\n<U3044> /xa4/xa4\nEND CHARMAP\n", f);
  fclose (f);
  f = fopen ("eucjp.src", "w");
  if (!f)
    UNIT_FAIL ("cannot write eucjp.src");
  fputs ("LC_CTYPE\n"
         "upper <U0041>..<U005A>\n"
         "lower <U0061>..<U007A>\n"
         "alpha <U0041>..<U005A>;<U0061>..<U007A>;<U3042>;<U3044>\n"
         "digit <U0030>..<U0039>\n"
         "space <U0020>;<U000C>;<U000A>;<U000D>;<U0009>;<U000B>\n"
         "blank <U0020>;<U0009>\n"
         "punct <U0021>..<U002F>;<U003A>..<U0040>;<U005B>..<U0060>;"
         "<U007B>..<U007E>\n"
         "cntrl <U0000>..<U001F>;<U007F>\n"
         "xdigit <U0030>..<U0039>;<U0041>..<U0046>;<U0061>..<U0066>\n"
         "toupper (<U0061>,<U0041>);(<U0062>,<U0042>);(<U0063>,<U0043>);"
         "(<U0078>,<U0058>)\n"
         "tolower (<U0041>,<U0061>);(<U0042>,<U0062>);(<U0043>,<U0063>);"
         "(<U0058>,<U0078>)\n"
         "END LC_CTYPE\n", f);
  fclose (f);
  fflush (NULL);
  if (system ("mkdir -p loc && localedef -c -f eucjp.cm -i eucjp.src loc/xx"
              " >/dev/null 2>&1")
      < 0)
    SKIP ("cannot run localedef");
  char dir[4096];
  if (!getcwd (dir, sizeof dir - 8))
    UNIT_FAIL ("getcwd");
  strcat (dir, "/loc");
  setenv ("LOCPATH", dir, 1);
  if (!setlocale (LC_ALL, "xx") || MB_CUR_MAX != 3)
    SKIP ("cannot build an EUC-JP locale with localedef");
  init_localeinfo (&t_li);
  if (!t_li.multibyte || t_li.using_utf8)
    UNIT_FAIL ("the EUC-JP locale is not a non-UTF-8 multibyte locale");
}

/* A single-byte locale whose collation is not byte order (as en_US.ISO-8859-1
   would be): C's tables with simple cleared.  */
static void
t_locale_nonsimple (void)
{
  t_locale ("C");
  t_li.simple = false;
}

static struct dfa *
t_new (reg_syntax_t bits, int opts)
{
  struct dfa *d = dfaalloc ();
  dfasyntax (d, &t_li, bits, opts);
  return d;
}

static struct dfa *
t_parse (char const *pat, reg_syntax_t bits, int opts)
{
  struct dfa *d = t_new (bits, opts);
  dfaparse (pat, strlen (pat), d);
  return d;
}

static struct dfa *
t_comp_len (char const *pat, idx_t len, reg_syntax_t bits, int opts,
            bool searchflag)
{
  struct dfa *d = t_new (bits, opts);
  dfacomp (pat, len, d, searchflag);
  return d;
}

static struct dfa *
t_comp (char const *pat, reg_syntax_t bits, int opts, bool searchflag)
{
  return t_comp_len (pat, strlen (pat), bits, opts, searchflag);
}

static void
t_free (struct dfa *d)
{
  dfafree (d);
  free (d);
}

/* Run dfaexec on the LEN bytes of TEXT (copied into a buffer with room for
   the sentinel).  Return the offset of the returned pointer, or -1 for NULL.
   Also check that the sentinel byte was restored.  */
static long
t_exec_len (struct dfa *d, char const *text, idx_t len, bool allow_nl,
            idx_t *count, bool *backref)
{
  char *buf = malloc (len + 1);
  memcpy (buf, text, len);
  buf[len] = 'Z';
  bool br = false;
  char *r = dfaexec (d, buf, buf + len, allow_nl, count, backref ? backref : &br);
  if (buf[len] != 'Z')
    UNIT_FAIL ("dfaexec did not restore the sentinel byte");
  long off = r ? r - buf : -1;
  free (buf);
  return off;
}

static long
t_exec (struct dfa *d, char const *text)
{
  return t_exec_len (d, text, strlen (text), false, NULL, NULL);
}

/* Whether the searching DFA for PAT finds a match in the line TEXT (a
   trailing newline is added): 1 = match, 0 = no match, -1 = the DFA
   cannot decide (*backref set or the noop matcher).  As in grep's
   EGexecute, a match reported at the end of the buffer (the sentinel
   after the newline) is no match.  */
static int
t_match (char const *pat, reg_syntax_t bits, int opts, char const *text)
{
  struct dfa *d = t_comp (pat, bits, opts, true);
  idx_t n = strlen (text);
  char *line = malloc (n + 2);
  memcpy (line, text, n);
  line[n] = '\n';
  line[n + 1] = '\0';
  bool backref = false;
  long r = t_exec_len (d, line, n + 1, false, NULL, &backref);
  free (line);
  t_free (d);
  return backref ? -1 : 0 <= r && r != n + 1;
}

/* Name of token T, for comparing parse trees as strings.  */
static void
t_tokname (struct dfa const *d, token t, char *buf, size_t size)
{
  static char const *const names[] = {
    [EMPTY - EMPTY] = "EMPTY", [QMARK - EMPTY] = "QMARK", [STAR - EMPTY] = "STAR",
    [PLUS - EMPTY] = "PLUS", [REPMN - EMPTY] = "REPMN", [CAT - EMPTY] = "CAT",
    [OR - EMPTY] = "OR", [LPAREN - EMPTY] = "LPAREN", [RPAREN - EMPTY] = "RPAREN",
    [WCHAR - EMPTY] = "WCHAR", [ANYCHAR - EMPTY] = "ANYCHAR", [BEG - EMPTY] = "BEG",
    [BEGLINE - EMPTY] = "BEGLINE", [ENDLINE - EMPTY] = "ENDLINE",
    [BEGWORD - EMPTY] = "BEGWORD", [ENDWORD - EMPTY] = "ENDWORD",
    [LIMWORD - EMPTY] = "LIMWORD", [NOTLIMWORD - EMPTY] = "NOTLIMWORD",
    [BACKREF - EMPTY] = "BACKREF", [MBCSET - EMPTY] = "MBCSET",
  };
  (void) d;
  if (t == END)
    snprintf (buf, size, "END");
  else if (t < END)
    snprintf (buf, size, "END%td", -t);
  else if (t < NOTCHAR)
    {
      if (0x21 <= t && t < 0x7f)
        snprintf (buf, size, "%c", (int) t);
      else
        snprintf (buf, size, "x%02x", (unsigned) t);
    }
  else if (t >= CSET)
    snprintf (buf, size, "CSET%td", t - CSET);
  else
    snprintf (buf, size, "%s", names[t - EMPTY]);
}

/* The token array of D as a space-separated string (static buffer).  */
static char const *
t_tokens (struct dfa const *d)
{
  static char out[16384];
  size_t n = 0;
  out[0] = '\0';
  for (idx_t i = 0; i < d->tindex; i++)
    {
      char name[32];
      t_tokname (d, d->tokens[i], name, sizeof name);
      n += snprintf (out + n, sizeof out - n, "%s%s", i ? " " : "", name);
    }
  return out;
}

/* Run the lexer over PAT the way dfaparse starts it, returning the token
   names (space separated, END excluded) in a static buffer.  */
static char const *
t_lex (struct dfa *d, char const *pat)
{
  static char out[4096];
  size_t n = 0;
  out[0] = '\0';
  d->lex.ptr = pat;
  d->lex.left = strlen (pat);
  d->lex.lasttok = END;
  d->lex.laststart = true;
  for (int i = 0; i < 200; i++)
    {
      token t = lex (d);
      if (t == END)
        break;
      char name[32];
      if (t == WCHAR)
        snprintf (name, sizeof name, d->lex.wctok == WEOF ? "WCHAR(WEOF)"
                  : "WCHAR(%04x)", (unsigned) d->lex.wctok);
      else if (t == REPMN)
        snprintf (name, sizeof name, "REPMN(%d,%d)", d->lex.minrep,
                  d->lex.maxrep);
      else
        t_tokname (d, t, name, sizeof name);
      n += snprintf (out + n, sizeof out - n, "%s%s", n ? " " : "", name);
    }
  return out;
}

/* Charclass N of D as a list of member bytes ("abc", non-printables as
   \xHH); a compact way to compare sets.  */
static char const *
t_cset (struct dfa const *d, idx_t n)
{
  static char out[1100];
  size_t k = 0;
  for (int c = 0; c < NOTCHAR; c++)
    if (tstbit (c, &d->charclasses[n]))
      {
        if (0x21 <= c && c < 0x7f)
          out[k++] = c;
        else
          k += sprintf (out + k, "\\x%02x", c);
      }
  out[k] = '\0';
  return out;
}

/* Charclass of a token returned by lex in a unibyte locale.  */
static char const *
t_tokset (struct dfa const *d, token t)
{
  if (t < CSET)
    UNIT_FAIL ("token %td is not a CSET", t);
  return t_cset (d, t - CSET);
}

/* Read back what a test wrote to stderr after capture (stderr, "err").  */
static char *
t_err (void)
{
  fflush (stderr);
  char *s = read_file ("err");
  if (!s)
    UNIT_FAIL ("cannot read err");
  return s;
}

/* Check that STMT dies with status 2 and the diagnostic "grep: MSG\n".  */
#define CHECK_DFAERROR(msg, stmt)                                           \
  do {                                                                      \
    CHECK_EXITS (2, (capture (stderr, "err"), (stmt)));                     \
    char *e_ = read_file ("err");                                           \
    CHECK_STR (e_, "grep: " msg "\n");                                      \
    free (e_);                                                              \
  } while (0)

/* Check that compiling PAT prints exactly the warnings in EXPECTED
   (each "grep: warning: ...\n"; "" for none) and does not die.  */
static void
t_check_warn (char const *pat, reg_syntax_t bits, int opts, char const *expected)
{
  capture (stderr, "err");
  struct dfa *d = t_parse (pat, bits, opts);
  char *e = t_err ();
  if (strcmp (e, expected) != 0)
    UNIT_FAIL ("pattern \"%s\": stderr \"%s\", expected \"%s\"", pat, e, expected);
  free (e);
  t_free (d);
  capture (stderr, "err");
}

#endif
